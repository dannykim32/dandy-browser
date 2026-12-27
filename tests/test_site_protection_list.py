# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Run the production list core, and the signed files that feed it, offline.

Keys are generated per run in a temporary directory and discarded.
"""
from datetime import datetime, timedelta, timezone
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import site_protection as protection
import site_protection_feed as feed
import site_protection_fixture as fixture
import site_protection_publish as publishing

NOW = datetime(2026, 12, 23, tzinfo=timezone.utc)


def snapshot():
    """A synthetic table with 140 shared hosts."""
    return protection.build({
        name: "".join([f"shared{i}.example.org\n" for i in range(140)] +
                      [f"unique{j}-{i}.example.org\n" for i in range(10000)]).encode()
        for j, name in enumerate(protection.SOURCES)}, NOW)


def sanitizers(compiler, directory):
    """AddressSanitizer from older Command Line Tools aborts on newer macOS."""
    source, probe = Path(directory) / "probe.cc", Path(directory) / "probe"
    source.write_text("int main() {}\n")
    for flags in ("address,undefined", "undefined"):
        built = subprocess.run([compiler, f"-fsanitize={flags}", source, "-o", probe], capture_output=True)
        if not built.returncode and not subprocess.run([probe], capture_output=True).returncode:
            if flags == "undefined":
                print("AddressSanitizer cannot start here. Using UBSan only.", file=sys.stderr)
            return [f"-fsanitize={flags}", "-fno-sanitize-recover=all"]
    print("No sanitizer can start here.", file=sys.stderr)
    return []


def ed25519_available():
    if not shutil.which("openssl"):
        return False
    with tempfile.TemporaryDirectory() as directory:
        key, data = Path(directory) / "key", Path(directory) / "data"
        data.write_bytes(b"probe")
        return not (subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", key],
                                   capture_output=True).returncode or
                    subprocess.run(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", data],
                                   capture_output=True).returncode)


class ListCoreTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = shutil.which("clang++") or shutil.which("g++")
        if not compiler:
            raise unittest.SkipTest("A C++20 compiler is required")
        directory = tempfile.TemporaryDirectory(prefix="site-protection-")
        cls.addClassCleanup(directory.cleanup)
        cls.work = Path(directory.name)
        cls.binary = cls.work / "list_test"
        subprocess.run([compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g",
                        *sanitizers(compiler, cls.work), "-I", ROOT,
                        ROOT / "personal/site_protection_list.cc",
                        ROOT / "personal/site_protection_policy.cc",
                        ROOT / "personal/site_protection_store.cc",
                        ROOT / "tests/site_protection_list_test.cc", "-o", cls.binary], check=True)
        cls.table = snapshot()

    def test_core_contract(self):
        subprocess.run([self.binary], check=True, stdout=subprocess.DEVNULL)

    def test_cpp_reads_what_the_tool_writes(self):
        data = feed.payload(self.table, 7, NOW)
        names = ["shared1.example.org", "unique0-1.example.org", "example.org", protection.CANARY]
        keys = [hashlib.sha256(name.encode()).hexdigest()[:32] for name in names]
        paths = [self.work / "update", self.work / "payload"]

        def run(signed, now):
            for path, content in zip(paths, (b"signature: test-key " + b"0" * 128 + b"\n" + signed, data)):
                path.write_bytes(content)
            return subprocess.check_output([self.binary, *paths, str(int(now.timestamp())), *keys], text=True).split()

        version, count, notices, *found = run(data, NOW)
        self.assertEqual((version, count, found), ("7", "140", ["1", "0", "0", "0"]))
        self.assertGreater(int(notices), 1000)
        self.assertEqual(run(data.replace(b"count: 140", b"count: 141"), NOW), ["rejected"])
        self.assertEqual(run(data, NOW + timedelta(days=30)), ["rejected"])
        self.assertEqual(run(data, NOW + timedelta(days=30, seconds=-1))[0], "7")


    def test_browser_and_tools_read_a_channel_the_same_way(self):
        key, other = "ab" * 32, "0" + "1" * 63
        url = "https://lists.example.org/v1/phishing-list.txt"
        for address, keys in ((url, f"a {key}"), (url, f"\na {key}\nb-2 {other}\n"),
                              ("https://x-1.example.org/a", f"{'k' * 32} {key}")):
            with self.subTest(address=address, keys=keys):
                parsed = feed.parse_channel(address, keys)
                expected = [address.split("/")[2]] + [part for name, value in parsed.keys.items()
                                                      for part in (name, value.hex())]
                self.assertEqual(subprocess.check_output([self.binary, "channel", address, keys], text=True).split(),
                                 expected)
        good = f"a {key}"
        bad = [(address, good) for address in (
            "", "http://lists.example.org/a", "HTTPS://lists.example.org/a", "https://lists.example.org",
            "https://lists.example.org/", "https://lists.example.org/a/", "https://lists.example.org/../a",
            "https://lists.example.org/a//b", "https://lists.example.org/a?b", "https://lists.example.org/a#b",
            "https://lists.example.org/%61", "https://lists.example.org:8443/a", "https://u@lists.example.org/a",
            "https://localhost/a", "https://127.0.0.1/a", "https://[::1]/a", "https://Lists.example.org/a",
            "https://-a.example.org/a", "https://a..example.org/a", "https://example.org./a",
            "https://lists.example.org/a b", "https://lists.example.org/a\n", "https://lists.example.org/é",
            "https://lists.example.org/" + "a" * 200)]
        bad += [(url, keys) for keys in (
            "", key, f"a  {key}", f"a {key} ", f"a {key.upper()}", f"a {key[:-1]}", f"A {key}", f" {key}",
            f"development {key}", f"test {key}", f"{'k' * 33} {key}", f"a {key}\r\n", f"a {key}\na {other}",
            f"a {key}\nb {key}", "\n".join(f"k{i} {i:064x}" for i in range(5)))]
        for address, keys in bad:
            with self.subTest(address=address, keys=keys):
                self.assertEqual(subprocess.check_output([self.binary, "channel", address, keys]), b"off")
                with self.assertRaises(ValueError):
                    feed.parse_channel(address, keys)


class DistributionChannelTest(unittest.TestCase):
    def test_production_channel_has_only_the_reviewed_pins(self):
        channel = feed.channel()
        self.assertEqual(channel.url, "https://dannykim32.github.io/dandy-lists/hosts.txt")
        self.assertEqual({role: key.hex() for role, key in channel.keys.items()}, {
            "weekly": "7597589525b861bd533e3c93b81340a4557dee8d71aea38a82ebb3cd8aabd004",
            "recovery": "f855226df1a013cf9773f367131f69ac13d52dbe31ae6e1c305e403c6d2d1e55",
        })
        self.assertFalse(feed.parse_channel("", ""))

    def test_half_filled_channel_is_an_error_not_silently_off(self):
        text = ('constexpr std::string_view kChannelUrl = "";\n'
                'constexpr std::string_view kChannelKeys = R"()";\n')
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "channel.inc"
            for old, new in (('kChannelUrl = ""', 'kChannelUrl = "https://a.example.org/b"'),
                             ('R"()"', f'R"(a {"1" * 64})"'), ('R"()"', '""')):
                with self.subTest(new=new):
                    self.assertEqual(text.count(old), 1)
                    path.write_text(text.replace(old, new))
                    with self.assertRaises(ValueError):
                        feed.channel(path)

    def test_preferences_are_registered_under_the_names_in_use(self):
        patch = (ROOT / "patches/0064-register-site-protection-preferences.patch").read_text()
        source = "".join((ROOT / "personal" / name).read_text()
                         for name in ("site_protection_updater.h", "site_protection_updates.cc"))
        used = set(re.findall(r'"(personal\.site_protection\.\w+)"', source))
        self.assertEqual(len(used), 3)
        self.assertEqual(set(re.findall(r'"(personal\.site_protection\.\w+)"', patch)), used)


class PublishingTest(unittest.TestCase):
    def test_rehearsal(self):
        if not ed25519_available():
            self.skipTest("This OpenSSL cannot sign with Ed25519")
        steps = []
        publishing.rehearse(steps.append)
        self.assertGreater(len(steps), 30)

    def test_commands_do_nothing_without_a_channel(self):
        with mock.patch.object(feed, "channel", return_value=feed.Channel()), \
                mock.patch("socket.socket", side_effect=AssertionError("network")), \
                mock.patch("builtins.print"), tempfile.TemporaryDirectory() as directory:
            with mock.patch.object(sys, "argv", ["publish", "status"]):
                publishing.main()
            for command in (["prepare"], ["publish", "--key-id", "a", "--private-key", "b"]):
                with mock.patch.object(sys, "argv", ["publish", *command, "--site", directory, "--candidate",
                                                     f"{directory}/candidate", "--first"]):
                    with self.assertRaisesRegex(ValueError, "Nothing was done"):
                        publishing.main()
            self.assertEqual(list(Path(directory).iterdir()), [])

    def test_prepare_leaves_the_bundled_list_alone(self):
        before = protection.TABLE.read_bytes()
        names = "".join(f"shared{i}.example.org\n" for i in range(140))
        data = {url: (names + "".join(f"only{j}-{i}.example.org\n" for i in range(10000))).encode()
                for j, url in enumerate(protection.SOURCES.values())}
        with tempfile.TemporaryDirectory() as directory, \
                mock.patch.object(protection, "fetch", side_effect=data.__getitem__):
            site, candidate = Path(directory) / "site", Path(directory) / "candidate"
            site.mkdir()
            result = publishing.prepare(site, candidate, feed.Channel("https://a.example.org/b"), NOW, first=True)
            self.assertEqual(result, (140, 140, 0, 0.0))
            self.assertEqual(protection.check(candidate.read_text(), NOW), 140)
        self.assertEqual(protection.TABLE.read_bytes(), before)

    def test_exceptions_are_left_out_and_refused(self):
        names = ["accounts.google.com", "www.paypal.com", *(f"shared{i}.example.org" for i in range(140))]
        sources = {name: "\n".join([*names, *(f"only{j}-{i}.example.org" for i in range(10000))]).encode()
                   for j, name in enumerate(protection.SOURCES)}
        table = protection.build(sources, NOW)
        self.assertEqual(protection.check(table, NOW), 140)
        with mock.patch.object(protection, "exceptions", return_value=set()):
            unsafe = protection.build(sources, NOW)
        with self.assertRaisesRegex(ValueError, "exceptions"):
            protection.check(unsafe, NOW)


class DevelopmentOnlyTest(unittest.TestCase):
    def test_development_override_stays_off_in_every_configuration(self):
        self.assertIn("dandy_site_protection_dev_updates = false", (ROOT / "personal/BUILD.gn").read_text())
        for config in (ROOT / "config").iterdir():
            with self.subTest(config=config.name):
                self.assertNotIn("dandy_site_protection_dev_updates", config.read_text())


class SignedFeedTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not ed25519_available():
            raise unittest.SkipTest("This OpenSSL cannot sign with Ed25519")
        directory = tempfile.TemporaryDirectory(prefix="site-protection-")
        cls.addClassCleanup(directory.cleanup)
        cls.table = snapshot()
        cls.keys = [Path(directory.name) / name for name in ("one.pem", "two.pem")]
        for key in cls.keys:
            subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", key], check=True)
        cls.public, cls.other = map(feed.public_key, cls.keys)
        cls.file = feed.build(cls.table, 2, "test-key", cls.keys[0], cls.public, NOW)

    def verify(self, file, now=NOW, key_id="test-key", public=None):
        return feed.verify(file, key_id, public or self.public, now)

    def test_round_trip_keeps_notices_and_hides_names(self):
        self.assertEqual(self.verify(self.file), 2)
        self.assertIn(b"Phishing.Database Contributors", self.file)
        self.assertIn(b"PhishDestroy", self.file)
        self.assertNotIn(b"shared1.example.org", self.file)

    def test_tampering_anywhere_is_rejected(self):
        for index in range(0, len(self.file), 97):
            changed = bytearray(self.file)
            changed[index] ^= 1
            with self.subTest(index=index), self.assertRaises(ValueError):
                self.verify(bytes(changed))
        with self.assertRaises(ValueError):
            self.verify(self.file + b"\n")

    def test_wrong_key_and_wrong_id_are_rejected(self):
        with self.assertRaises(ValueError):
            self.verify(self.file, public=self.other)
        with self.assertRaises(ValueError):
            self.verify(self.file, key_id="another")
        with self.assertRaises(ValueError):
            feed.build(self.table, 3, "test-key", self.keys[1], self.public, NOW)

    def test_date_boundaries(self):
        for delta, valid in ((timedelta(days=30, seconds=-1), True), (timedelta(days=30), False),
                             (timedelta(days=-1), True), (timedelta(days=-1, seconds=-1), False)):
            with self.subTest(delta=delta):
                if valid:
                    self.assertEqual(self.verify(self.file, NOW + delta), 2)
                else:
                    with self.assertRaises(ValueError):
                        self.verify(self.file, NOW + delta)

    def test_version_must_increase_over_an_authentic_previous_update(self):
        def build(version, previous):
            return feed.build(self.table, version, "test-key", self.keys[0], self.public, NOW, previous)
        self.assertEqual(self.verify(build(3, self.file)), 3)
        for version, previous in ((2, self.file), (1, self.file), (3, self.file[:-1])):
            with self.subTest(version=version), self.assertRaises(ValueError):
                build(version, previous)

    def test_stale_snapshot_is_never_signed(self):
        with self.assertRaisesRegex(ValueError, "Refresh"):
            feed.build(self.table, 3, "test-key", self.keys[0], self.public, NOW + timedelta(days=7))

    def test_key_inside_repository_is_refused(self):
        with self.assertRaisesRegex(ValueError, "outside"):
            feed.sign(b"", "test-key", ROOT / "key.pem")

    def test_cold_start_fixture_is_a_valid_saved_list(self):
        with tempfile.TemporaryDirectory() as directory:
            user_data = Path(directory)
            collected = NOW - timedelta(days=5)
            public = fixture.write(user_data, "reported.example.org", collected)
            data = (user_data / fixture.FOLDER / "list").read_bytes()
            self.assertEqual(feed.verify(data, fixture.KEY_ID, public, NOW), 1)
            self.assertIn(b"\ncount: 5600\n", data)
            self.assertIn(hashlib.sha256(b"reported.example.org").hexdigest()[:32].encode(), data)
            for host in ("reported.example.org", "example.org", "real-site.com"):
                with self.assertRaises(ValueError):
                    fixture.write(user_data, host, collected)
        updater = (ROOT / "personal/site_protection_updates.cc").read_text()
        self.assertIn(f'"{fixture.FOLDER}"', updater)
        self.assertIn(f'.id = "{fixture.KEY_ID}"', updater)

    def test_no_network(self):
        with mock.patch("socket.socket", side_effect=AssertionError("network")):
            feed.build(self.table, 3, "test-key", self.keys[0], self.public, NOW)


if __name__ == "__main__":
    unittest.main()
