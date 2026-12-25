# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Run the production list core, and the signed files that feed it, offline.

Keys are generated per run in a temporary directory and discarded.
"""
from datetime import datetime, timedelta, timezone
import hashlib
from pathlib import Path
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


class DevelopmentOnlyTest(unittest.TestCase):
    def test_updates_stay_off_in_every_configuration(self):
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
            self.assertIn(hashlib.sha256(b"reported.example.org").hexdigest()[:32].encode(), data)
            for host in ("reported.example.org", "example.org", "real-site.com"):
                with self.assertRaises(ValueError):
                    fixture.write(user_data, host, collected)
        updater = (ROOT / "personal/site_protection_updater.cc").read_text()
        self.assertIn(f'"{fixture.FOLDER}"', updater)
        self.assertIn(f'.id = "{fixture.KEY_ID}"', updater)

    def test_no_network(self):
        with mock.patch("socket.socket", side_effect=AssertionError("network")):
            feed.build(self.table, 3, "test-key", self.keys[0], self.public, NOW)


if __name__ == "__main__":
    unittest.main()
