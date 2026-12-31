"""Check release selection and fail-closed handling with synthetic feed data."""

import json
from pathlib import Path
import sys
import unittest
from unittest import mock


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import check_upstream_release as upstream


def release(version, fraction=1, pinnable=True):
    return {"version": version, "fraction": fraction, "pinnable": pinnable}


class UpstreamReleaseTests(unittest.TestCase):
    def test_ignores_staged_versions_when_deciding_update(self):
        feed = {"releases": [
            release("158.0.8127.37", 0, False),
            release("158.0.8127.36", 0.005, False),
            release("157.0.8103.80", 0.005, False),
            release("157.0.8103.79"),
        ], "nextPageToken": ""}
        result = upstream.summarize("157.0.8103.79", feed)
        self.assertEqual(result["latest_fully_rolled"], "157.0.8103.79")
        self.assertEqual(result["latest_live"], "158.0.8127.36")
        self.assertFalse(result["behind_fully_rolled"])
        self.assertTrue(result["newer_staged"])

    def test_early_warning_only_for_a_newer_live_version(self):
        import json
        locked = json.loads((upstream.ROOT / "chromium.lock.json").read_text())["chromium"]
        pin = locked["version"]
        staged = str(int(pin.split(".")[0]) + 1) + ".0.1.1"
        feed = {"releases": [release(pin), release(staged, 0.02, False)]}
        with mock.patch.object(upstream, "fetch_feed", return_value=feed):
            self.assertEqual(0, upstream.main([]))
            self.assertEqual(2, upstream.main(["--include-staged"]))
            feed["releases"][1]["fraction"] = 0
            self.assertEqual(0, upstream.main(["--include-staged"]))

    def test_numeric_version_order_and_update_warning(self):
        feed = {"releases": [
            release("157.0.8103.100"), release("157.0.8103.99"),
        ], "nextPageToken": ""}
        result = upstream.summarize("157.0.8103.79", feed)
        self.assertEqual(result["latest_fully_rolled"], "157.0.8103.100")
        self.assertTrue(result["behind_fully_rolled"])

    def test_incomplete_feed_cannot_report_pin_current(self):
        with self.assertRaisesRegex(ValueError, "paginated"):
            upstream.summarize("157.0.8103.79", {
                "releases": [release("157.0.8103.79")],
                "nextPageToken": "more",
            })
        with self.assertRaisesRegex(ValueError, "No live, fully rolled"):
            upstream.summarize("157.0.8103.79", {
                "releases": [release("158.0.8127.37", 0.005, False)],
            })

    def test_windows_channel_and_early_candidate(self):
        pin = json.loads((upstream.ROOT / "chromium.lock.json").read_text())["chromium"]["version"]

        def record(v, fraction=1):
            return dict(release(v, fraction, fraction == 1),
                        name=f"chrome/platforms/win64/channels/stable/versions/{v}/releases/12")

        with mock.patch.object(upstream, "fetch_feed") as fetch:
            fetch.return_value = {"releases": [record(pin, 0.1), record("1.2.3.4")]}
            self.assertEqual(upstream.main(["--windows-x64"]), 2)
            self.assertIn("/platforms/win64/", fetch.call_args.args[0])
            fetch.return_value = {"releases": [record(pin)]}
            self.assertEqual(upstream.main(["--windows-x64"]), 0)
            fetch.return_value["releases"][0]["name"] = "chrome/platforms/mac_arm64/"
            self.assertEqual(upstream.main(["--windows-x64"]), 1)

    def test_rejects_unexpected_feed_destination(self):
        with self.assertRaisesRegex(ValueError, "release_source"):
            upstream.validate_source(
                "https://example.invalid/collect", "mac_arm64", "stable")


if __name__ == "__main__":
    unittest.main()
