# SPDX-License-Identifier: MPL-2.0
"""Keep in-product comparisons tied to their published measurements."""
import json
from pathlib import Path
import re
import statistics
import unittest

ROOT = Path(__file__).resolve().parents[1]
RESULTS = ROOT / "experiments" / "results"
PAGE = (ROOT / "personal" / "start_page.cc").read_text()


class SwitchingEvidenceTest(unittest.TestCase):
    def test_privacy_rows_match_both_fixtures(self):
        rows = dict((browser, (cookie, ping)) for browser, cookie, ping in re.findall(
            r'<th scope="row">([^<]+)</th><td>(Yes|No)</td><td>(Yes|No)</td>', PAGE))
        self.assertEqual(set(rows), {"Chrome", "Dandy", "Brave", "Firefox"})

        def compare(browser, cookie, ping):
            self.assertEqual(rows[browser], tuple("Yes" if item else "No" for item in (cookie, ping)))

        matched = json.loads((RESULTS / "beta-12-privacy.json").read_text())["results"]
        for name in ("Dandy", "Chrome", "Brave"):
            observed = matched[name]["afterComponentStartup"]["linkAndStorage"]
            self.assertTrue(observed["firstParty"])
            compare(name, observed["thirdParty"], observed["ping"])

        repeated = json.loads((RESULTS / "beta-13.json").read_text())["site_boundaries"]
        for label in ("Dandy development", "Signed Beta 12", "Firefox 162.0.2", "Signed Beta 11"):
            self.assertEqual(len(repeated[label]), 2)
            for run in repeated[label]:
                self.assertTrue(run["navigation"] and run["first_party"])
                if label == "Signed Beta 11":
                    self.assertTrue(run["third_party"] and run["ping"])
                else:
                    compare("Firefox" if label.startswith("Firefox") else "Dandy",
                            run["third_party"], run["ping"])

    def test_connector_chart_uses_browser_traffic_only(self):
        trials = json.loads((RESULTS / "beta-12.json").read_text())["workflows"]["resume after rejected action"]
        medians = []
        for name, label in (("Dandy Beta 12", "Dandy"), ("agent-browser", "agent-browser on Chrome")):
            self.assertEqual(len(trials[name]), 3)
            counts = []
            for chat in trials[name]:
                self.assertCountEqual(chat["verified"], ["DOCS", "HR", "SHOP", "STATS"])
                self.assertCountEqual(chat["result_tabs"], chat["verified"])
                counts.append(chat["request_tokens"] + chat["reply_tokens"])
            medians.append(statistics.median(counts))
            self.assertIn(f"{label} <b>{medians[-1]:,}</b>", PAGE)
        self.assertIn(f"width: {100 * medians[0] / medians[1]:.2f}%", PAGE)
