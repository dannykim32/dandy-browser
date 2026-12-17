"""Check release selection and fail-closed handling with synthetic feed data."""

import sys
from pathlib import Path
import unittest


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

    def test_rejects_unexpected_feed_destination(self):
        with self.assertRaisesRegex(ValueError, "release_source"):
            upstream.validate_source(
                "https://example.invalid/collect", "mac_arm64", "stable")


if __name__ == "__main__":
    unittest.main()
