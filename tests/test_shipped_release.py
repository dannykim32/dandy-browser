"""Check shipped-release reporting with synthetic public records. No network."""
import base64
from datetime import datetime, timedelta, timezone
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
from pathlib import Path
import re
import socket
import sys
import tempfile
import threading
import unittest
from unittest import mock
from urllib.request import Request

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import check_shipped_release as shipped

COLLECTED = datetime(2026, 3, 1, 12, tzinfo=timezone.utc)
DAY = timedelta(days=1)
SECOND = timedelta(seconds=1)
VERSION = "150.0.7000.80"
TAG = "v0.1.0-beta.42"
COMMIT = "a" * 40
STEM = f"Dandy-Browser-{VERSION}-{'b' * 12}-mac-arm64"  # Not the tag's commit.
URL = f"{shipped.RELEASES}/{TAG}/{STEM}.zip"
STABLE = ("https://versionhistory.googleapis.com/v1/chrome/platforms/mac_arm64/channels/"
          "stable/versions/all/releases?filter=endtime=none&order_by=version%20desc")
RELEASE = f"{shipped.API}/releases/tags/{TAG}"
REF = f"{shipped.API}/git/ref/tags/{TAG}"
LOCK = f"{shipped.RAW}/{COMMIT}/chromium.lock.json"
TABLE = f"{shipped.RAW}/{COMMIT}/personal/reported_hosts.inc"


def feed():
    signature = base64.b64encode(bytes(64)).decode()
    return f"""<?xml version="1.0"?>
<rss xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle"><channel>
<sparkle:bundleIdentifier>{shipped.BUNDLE_ID}</sparkle:bundleIdentifier>
<item><sparkle:version>7000.80.42</sparkle:version>
<sparkle:shortVersionString>{VERSION}</sparkle:shortVersionString>
<sparkle:hardwareRequirements>arm64</sparkle:hardwareRequirements>
<enclosure url="{URL}" length="1234" sparkle:edSignature="{signature}"/></item>
</channel></rss>"""


def lock(version=VERSION):
    return {"chromium": {"version": version, "release_source": STABLE,
                         "platform": "mac_arm64", "channel": "stable"}}


def table(collected=COLLECTED):
    return (f"constexpr int64_t kCollected = {int(collected.timestamp())};\n"
            f'constexpr std::string_view kHosts[] = {{\n    "{"0" * 32}",\n}};\n')


def stable(*versions):
    return {"releases": [{"version": version, "fraction": fraction, "pinnable": fraction == 1}
                         for version, fraction in versions]}


class ShippedReleaseTests(unittest.TestCase):
    def setUp(self):
        self.records = {
            shipped.FEED: feed(),
            RELEASE: {"tag_name": TAG, "draft": False, "prerelease": True,
                      "published_at": "2026-03-02T00:00:00Z",
                      "assets": [{"name": name, "state": "uploaded", "size": 1234,
                                  "browser_download_url": f"{shipped.RELEASES}/{TAG}/{name}"}
                                 for name in (STEM + ".zip", STEM + ".dmg", "SHA256SUMS")]},
            REF: {"ref": f"refs/tags/{TAG}", "object": {"type": "commit", "sha": COMMIT}},
            LOCK: lock(),
            TABLE: table(),
            STABLE: stable((VERSION, 1)),
        }
        self.local = (lock()["chromium"], VERSION, COLLECTED)

    def fetch(self, url):
        value = self.records.get(url, shipped.Missing("no such record"))
        if isinstance(value, Exception):
            raise value
        return (value if isinstance(value, str) else json.dumps(value)).encode()

    def run_check(self, now=COLLECTED + DAY):
        lines = []
        code = shipped.main(self.fetch, now, lambda: self.local, lines.append)
        return code, "\n".join(lines)

    def expect(self, code, text, now=COLLECTED + DAY):
        actual, output = self.run_check(now)
        self.assertEqual(code, actual, output)
        self.assertIn(text, output)
        return output

    def test_current_release(self):
        output = self.expect(0, "Nothing needs attention")
        for text in ("7000.80.42 (v0.1.0-beta.42)", COMMIT, "active, collected 2026-03-01 12:00:00 UTC",
                     "1 days 0 hours", "2026-03-15 12:00:00 UTC", "2026-03-31 12:00:00 UTC",
                     "does not verify signatures"):
            self.assertIn(text, output)

    def test_exact_age_boundaries(self):
        for now, code, state in (
                (COLLECTED - DAY - SECOND, 2, "future"), (COLLECTED - DAY, 0, "active"),
                (COLLECTED + 14 * DAY - SECOND, 0, "active"), (COLLECTED + 14 * DAY, 2, "outdated"),
                (COLLECTED + 30 * DAY - SECOND, 2, "outdated"), (COLLECTED + 30 * DAY, 2, "expired")):
            with self.subTest(now=now):
                self.expect(code, f"Shipped list:        {state},", now)

    def test_limits_match_the_browser(self):
        header = (shipped.ROOT / "personal/site_protection_list.h").read_text()
        days = {name: int(count or 1) for name, count in
                re.findall(r"int64_t (k\w+) = (?:(\d+) \* )?kDay;", header)}
        self.assertEqual({"kOutdatedAfter": shipped.OUTDATED_DAYS,
                          "kUnusableAfter": shipped.UNUSABLE_DAYS,
                          "kMaxClockSkew": shipped.SKEW_DAYS}, days)

    def test_fresh_checkout_cannot_hide_a_stale_release(self):
        for days, text in ((20, "is outdated and stops working"), (40, "has expired")):
            now = COLLECTED + days * DAY
            self.local = (lock()["chromium"], "151.0.7100.10", now)
            self.records[STABLE] = stable(("151.0.7100.10", 1))
            output = self.expect(2, text, now)
            self.assertIn("newer, not shipped yet", output)
            self.assertIn("behind fully rolled Stable 151.0.7100.10", output)

    def test_staged_and_full_rollouts_differ(self):
        self.records[STABLE] = stable(("151.0.7100.10", 0.01), (VERSION, 1))
        self.assertNotIn("behind", self.expect(2, "151.0.7100.10 is in early rollout"))
        self.records[STABLE] = stable(("151.0.7100.10", 1), (VERSION, 1))
        self.assertNotIn("early rollout", self.expect(2, "behind fully rolled"))
        self.records[STABLE] = stable(("151.0.7100.10", 0), (VERSION, 1))
        self.expect(0, "Nothing needs attention")

    def test_release_and_asset_mismatches(self):
        def asset(index, **change):
            return lambda release: release["assets"][index].update(change)
        for change, text in (
                (asset(0, name="other.zip"), f"missing {STEM}.zip"),
                (asset(0, state="starter"), f"missing {STEM}.zip"),
                (asset(0, size=1), "different download sizes"),
                (asset(0, browser_download_url="https://example.com/"), "different downloads"),
                (asset(1, name="other.dmg"), f"missing {STEM}.dmg"),
                (lambda release: release.update(draft=True), "not published"),
                (lambda release: release.update(prerelease=False), "not marked as a prerelease"),
                (lambda release: release.update(tag_name="v0.1.0-beta.41"), "different release"),
                (lambda release: release.update(assets=None), "no readable asset list")):
            with self.subTest(text=text):
                self.setUp()
                change(self.records[RELEASE])
                self.expect(3, text)

    def test_missing_records_are_not_a_connection_problem(self):
        for url in (shipped.FEED, RELEASE, REF, LOCK, TABLE):
            with self.subTest(url=url):
                self.setUp()
                del self.records[url]
                self.expect(3, "no such record")

    def test_malformed_feed(self):
        good = feed()
        item = good[good.index("<item>"):good.index("</channel>")]
        for bad in ("<rss>", "<rss/>", "<!DOCTYPE rss>" + good.split("?>")[1],
                    good.replace(item, ""), good.replace(item, item * 2),
                    good.replace(shipped.BUNDLE_ID, "com.example.other"),
                    good.replace(">arm64<", ">x86_64<"),
                    good.replace("<item>", "<item><sparkle:channel>test</sparkle:channel>"),
                    good.replace("https://github.com/", "https://example.com/"),
                    good.replace("beta.42/", "beta.43/"), good.replace("7000.80.42<", "7000.80.41<"),
                    good.replace('length="1234"', 'length="-1"'),
                    good.replace("AAAA", "", 1)):
            with self.subTest(bad=bad[:80]):
                self.assertNotEqual(good, bad)
                self.records[shipped.FEED] = bad
                self.expect(3, "RELEASE RECORDS DISAGREE")

    def test_malformed_tagged_source(self):
        for url, bad in ((LOCK, "{"), (LOCK, "[]"), (LOCK, lock("150.0")), (LOCK, lock("150.0.7000.81")),
                         (TABLE, ""), (TABLE, table() + table()), (RELEASE, "[]"), (RELEASE, "oops"),
                         (TABLE, table().replace("kCollected = ", "kCollected = -")),
                         (REF, {"ref": "refs/tags/other"}),
                         (REF, {"ref": f"refs/tags/{TAG}", "object": {"type": "tree", "sha": COMMIT}})):
            with self.subTest(url=url, bad=str(bad)[:60]):
                self.setUp()
                self.records[url] = bad
                self.expect(3, "RELEASE RECORDS DISAGREE")

    def test_annotated_tag(self):
        self.records[REF]["object"] = {"type": "tag", "sha": "c" * 40}
        annotated = f"{shipped.API}/git/tags/{'c' * 40}"
        self.records[annotated] = {"object": {"type": "commit", "sha": COMMIT}}
        self.expect(0, COMMIT)
        self.records[annotated] = {"object": {"type": "tag", "sha": "c" * 40}}
        self.expect(3, "not a commit")

    def test_unavailable_services(self):
        for url in (shipped.FEED, RELEASE, REF, LOCK, TABLE, STABLE):
            with self.subTest(url=url):
                self.setUp()
                self.records[url] = shipped.Unavailable("timed out")
                self.assertNotIn("Nothing needs attention", self.expect(1, "CHECK UNAVAILABLE"))

    def test_partial_failure_keeps_a_known_alert(self):
        now = COLLECTED + 30 * DAY
        for bad in (shipped.Unavailable("timed out"), {"releases": []}, "oops"):
            self.records[STABLE] = bad
            self.assertIn("CHECK UNAVAILABLE", self.expect(2, "has expired", now))

    def test_unreadable_checkout_is_reported(self):
        with tempfile.TemporaryDirectory() as empty:
            code = shipped.main(self.fetch, COLLECTED + DAY,
                                lambda: shipped.read_checkout(Path(empty)), lambda line: None)
        self.assertEqual(1, code)
        self.assertEqual("mac_arm64", shipped.read_checkout()[0]["platform"])


class ClientTests(unittest.TestCase):
    """The real transport against a server on this machine."""

    def serve(self, status=200, headers=(), body=b"ok"):
        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                self.send_response(status)
                for name, value in headers:
                    self.send_header(name, value)
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *args):
                pass
        server = HTTPServer(("127.0.0.1", 0), Handler)
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        threading.Thread(target=server.serve_forever, args=(0.01,), daemon=True).start()
        return Request(f"http://127.0.0.1:{server.server_port}/")

    def test_responses(self):
        self.assertEqual(b"ok", shipped.Client().read(self.serve(), "host"))
        for error, text, arguments in (
                (shipped.Missing, "no such record", {"status": 404}),
                (shipped.Unavailable, "HTTP 503", {"status": 503}),
                (shipped.Unavailable, "request limit", {"status": 403}),
                (shipped.Unavailable, "redirected", {"status": 302, "headers": [("Location", "/x")]}),
                (shipped.Unavailable, "host", {"headers": [("Content-Length", "9")]}),
                (shipped.Unavailable, "oversized", {"body": bytes(shipped.MAX_BYTES + 1)})):
            with self.subTest(text=text), self.assertRaisesRegex(error, text):
                shipped.Client().read(self.serve(**arguments), "host")

    def test_timeouts_and_refused_connection(self):
        with socket.create_server(("127.0.0.1", 0)) as silent:
            request = Request(f"http://127.0.0.1:{silent.getsockname()[1]}/")
            with mock.patch.object(shipped, "SOCKET_TIMEOUT", 0.05):
                with self.assertRaisesRegex(shipped.Unavailable, "timed out"):
                    shipped.Client().read(request, "host")
        with self.assertRaisesRegex(shipped.Unavailable, "refused"):
            shipped.Client().read(request, "host")
        client = shipped.Client()
        client.deadline = 0
        with self.assertRaisesRegex(shipped.Unavailable, "took too long"):
            client.read(request, "host")

    def test_only_named_hosts_and_token_scope(self):
        client = shipped.Client("synthetic")
        for url in ("http://api.github.com/", "https://api.github.com.example.com/",
                    "https://user@api.github.com/", "file:///etc/hosts"):
            with self.assertRaises(ValueError):
                client(url)
        with mock.patch.object(client, "read", return_value=b"") as read:
            for host in shipped.HOSTS:
                client(f"https://{host}/")
        self.assertEqual({"api.github.com"}, {call.args[1] for call in read.call_args_list
                                              if call.args[0].has_header("Authorization")})


if __name__ == "__main__":
    unittest.main()
