# SPDX-License-Identifier: MPL-2.0
from datetime import datetime, timedelta, timezone
import hashlib
from http.client import HTTPException
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import site_protection as protection


class SiteProtectionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.now = datetime(2026, 12, 23, tzinfo=timezone.utc)
        cls.feeds = {
            name: ("".join(f"shared{i}.example.org\n" for i in range(140)) +
                   "".join(f"unique{j}-{i}.example.org\n" for i in range(10000))).encode()
            for j, name in enumerate(protection.SOURCES)
        }
        cls.table = protection.build(cls.feeds, cls.now)

    def test_exact_intersection_and_reproducibility(self):
        self.assertEqual(protection.check(self.table, self.now), 140)
        self.assertEqual(self.table, protection.build(dict(reversed(list(self.feeds.items()))), self.now))
        for name, listed in [(b"shared1.example.org", True), (b"example.org", False),
                             (b"unique0-1.example.org", False), (b"x.shared1.example.org", False)]:
            self.assertEqual(hashlib.sha256(name).hexdigest()[:32] in self.table, listed)
        self.assertNotIn("shared1.example.org", self.table)

    def test_invalid_hosts_dropped(self):
        bad = b"# entry\n*.example.org\na..com\n-bad.org\nhost.test\n1.2.3.4\nhttps://foo.org\n"
        self.assertEqual(protection.hosts(bad + b" A.Example.Org \na.example.org"), {"a.example.org"})

    def test_bad_feed_never_replaces_good_snapshot(self):
        with self.assertRaises(ValueError):
            protection.build(dict.fromkeys(self.feeds, b"example.org"), self.now)
        with self.assertRaises(ValueError):
            protection.build({}, self.now)
        with self.assertRaises(ValueError):
            protection.build({k: v.replace(b"shared", k.lower().encode()) for k, v in self.feeds.items()}, self.now)

    def test_check_rejects_stale_future_or_corrupt_data(self):
        for delta in (timedelta(days=7), timedelta(seconds=-1)):
            with self.assertRaises(ValueError):
                protection.check(self.table, self.now + delta)
        for table in (self.table.replace('    "', '    "g', 1),
                      self.table.replace("SHA256", "missing"), self.table.split("MIT License")[0]):
            with self.assertRaises(ValueError):
                protection.check(table, self.now)

    def test_snapshot_age_boundaries(self):
        limit = timedelta(days=7)
        self.assertEqual(protection.check(self.table, self.now + limit - timedelta(seconds=1)), 140)
        with self.assertRaises(ValueError):
            protection.check(self.table, self.now + limit)

    def test_sources_are_https(self):
        for url in protection.SOURCES.values():
            self.assertTrue(url.startswith("https://"))


class FeedHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.seen.append(self.path)
        if self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "/target")
            self.end_headers()
            return
        self.send_response(204 if self.path == "/empty" else 200)
        if self.path == "/short":
            self.send_header("Content-Length", "100")
        self.end_headers()
        try:
            if self.path == "/drip":
                for _ in range(50):
                    self.wfile.write(b"x")
                    time.sleep(0.02)
            elif self.path != "/empty":
                self.wfile.write(b"12345")
        except OSError:
            pass  # The client stopped reading, as intended.

    def log_message(self, *args):
        pass


class FetchTest(unittest.TestCase):
    """Uses a loopback server. No provider is contacted."""

    def setUp(self):
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), FeedHandler)
        self.server.seen = []
        thread = threading.Thread(target=self.server.serve_forever, kwargs={"poll_interval": 0.01})
        thread.start()
        self.addCleanup(thread.join)
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.base = f"http://127.0.0.1:{self.server.server_port}"

    def test_redirect_target_is_never_requested(self):
        with self.assertRaisesRegex(ValueError, "redirected"):
            protection.fetch(self.base + "/redirect")
        self.assertEqual(self.server.seen, ["/redirect"])

    def test_size_limit_is_inclusive(self):
        with mock.patch.object(protection, "MAX_BYTES", 5):
            self.assertEqual(protection.fetch(self.base + "/"), b"12345")
        with mock.patch.object(protection, "MAX_BYTES", 4), self.assertRaisesRegex(ValueError, "Oversized"):
            protection.fetch(self.base + "/")

    def test_rejects_other_status_truncation_and_slow_drip(self):
        for path in ("/empty", "/short"):
            with self.subTest(path), self.assertRaises((ValueError, HTTPException)):
                protection.fetch(self.base + path)
        with mock.patch.object(protection, "MAX_SECONDS", 0.1), self.assertRaisesRegex(ValueError, "too long"):
            protection.fetch(self.base + "/drip")


class ReplaceTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / "reported_hosts.inc"
        self.path.write_bytes(b"previous")
        self.path.chmod(0o640)

    def assertPreserved(self):
        self.assertEqual(self.path.read_bytes(), b"previous")
        self.assertEqual(list(self.path.parent.iterdir()), [self.path])

    def test_replaces_whole_file_and_keeps_mode(self):
        protection.replace_file(self.path, b"next")
        self.assertEqual(self.path.read_bytes(), b"next")
        self.assertEqual(self.path.stat().st_mode & 0o777, 0o640)
        self.assertEqual(list(self.path.parent.iterdir()), [self.path])

    def test_failed_or_interrupted_write_keeps_previous_file(self):
        for step in ("fsync", "replace"):
            for error in (OSError("disk full"), KeyboardInterrupt()):
                with self.subTest(step=step, error=error), \
                        mock.patch.object(protection.os, step, side_effect=error), \
                        self.assertRaises(type(error)):
                    protection.replace_file(self.path, b"next")
                self.assertPreserved()

    def test_refresh_keeps_previous_file_on_any_bad_input(self):
        now = datetime(2026, 12, 23, tzinfo=timezone.utc)
        for result in ([ValueError("redirected")], [b"a.example.org\n", KeyboardInterrupt()],
                       [b"not a feed", b"\xff\xfe"], [b"", b""]):
            with self.subTest(result=result), \
                    mock.patch.object(protection, "fetch", side_effect=result), \
                    self.assertRaises((ValueError, KeyboardInterrupt)):
                protection.refresh(now, self.path)
            self.assertPreserved()

    def test_refresh_installs_validated_table(self):
        SiteProtectionTest.setUpClass()
        with mock.patch.object(protection, "fetch", side_effect=list(SiteProtectionTest.feeds.values())):
            protection.refresh(SiteProtectionTest.now, self.path)
        self.assertEqual(self.path.read_text(), SiteProtectionTest.table)


if __name__ == "__main__":
    unittest.main()
