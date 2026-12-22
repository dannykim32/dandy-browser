# Copyright 2026 Personal Chromium Authors.
# SPDX-License-Identifier: MPL-2.0
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from qualify_beta import ORGANIZATION_CASES, VISIBLE, summarize, summarize_organization


class QualificationTests(unittest.TestCase):
    def setUp(self):
        self.results = {"Browser.Restore": [{"status": "SUCCESS"}]}
        self.data = {"all_tests": ["Browser.PRE_Restore", "Browser.Restore", *VISIBLE],
                     "disabled_tests": [], "per_iteration_data": [self.results]}
        self.log = "[1/2] Browser.PRE_Restore (23 ms)\n[2/2] Browser.Restore (24 ms)\n"

    def test_setup_is_a_phase_and_visible_tests_are_separate(self):
        report = summarize(self.data, "headless", self.log)
        self.assertTrue(report["passed"])
        self.assertEqual((report["cases"], report["phases"]), (1, 2))
        self.assertFalse(summarize(self.data, "visible", self.log)["passed"])

    def test_missing_setup_skips_failures_and_retries_cannot_pass(self):
        self.assertFalse(summarize(self.data, "headless", "")["passed"])
        for attempts in ([], ["SKIPPED"], ["FAILURE"], ["FAILURE", "SUCCESS"]):
            self.results["Browser.Restore"] = [{"status": value} for value in attempts]
            self.assertFalse(summarize(self.data, "headless", self.log)["passed"])

    def test_filter_matching_no_final_cases_cannot_pass(self):
        self.results.clear()
        self.assertFalse(summarize(self.data, "headless", self.log)["passed"])


class OrganizationQualificationTest(unittest.TestCase):
    def test_each_named_check_must_complete_exactly_once(self):
        lines = ["PASS: " + name for name in sorted(ORGANIZATION_CASES)]
        report = summarize_organization("\n".join(["diagnostic", *lines]))
        self.assertTrue(report["passed"])
        self.assertEqual(report["cases"], 6)
        for bad in ([], lines[:1], lines[:-1], lines + lines[:1],
                    lines[:-1] + lines[:1], lines + ["PASS: unknown"]):
            with self.subTest(results=bad):
                self.assertFalse(summarize_organization("\n".join(bad))["passed"])
