# SPDX-License-Identifier: MPL-2.0
from datetime import datetime, timedelta, timezone
import hashlib
from pathlib import Path
import sys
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

    def test_fetch_rejects_redirect_or_oversize(self):
        with mock.patch.object(protection, "urlopen") as request, mock.patch.object(protection, "MAX_BYTES", 5):
            response = request.return_value.__enter__.return_value
            response.status = 200
            response.url = "https://another.test/"
            with self.assertRaises(ValueError):
                protection.fetch("https://feed.test/")
            response.read.assert_not_called()
            response.url = "https://feed.test/"
            response.read.return_value = b"123456"
            with self.assertRaises(ValueError):
                protection.fetch(response.url)
            response.read.assert_called_once_with(6)
