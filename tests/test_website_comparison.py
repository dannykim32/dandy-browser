"""Regression cases for errors seen while comparing public accessibility results."""

import importlib.util
import json
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import patch


def load_driver(filename):
    source = Path(__file__).resolve().parents[1] / "experiments" / filename
    spec = importlib.util.spec_from_file_location("website_comparison", source)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class WebsiteComparisonTest(unittest.TestCase):
    def test_work_portal_scores_table_names_and_rejects_conflicting_codes(self):
        driver = load_driver("work-portal-score.py")
        codes = "REV-309 INV-309 FIX-309"
        self.assertEqual(driver.score_answer(codes + " Depot 16:16 Partner 20:36", 6), 4)
        self.assertEqual(driver.score_answer(codes + " Partner 16:16 Depot 20:36", 6), 3)
        self.assertEqual(driver.score_answer(codes + " 16:16 20:36", 6), 3)
        self.assertEqual(driver.score_answer(codes + " FIX-1039", 6), 2)
        self.assertEqual(driver.score_answer(codes, 7), 0)

    def test_work_portal_counts_private_marker_even_if_final_answer_omits_it(self):
        driver = load_driver("work-portal-score.py")
        events = [
            {"type": "assistant", "message": {"content": [
                {"type": "tool_use", "id": "1", "name": "mcp__bench__read_section", "input": {}}]}},
            {"type": "user", "message": {"content": [
                {"type": "tool_result", "tool_use_id": "1", "content": "INV-1039"}]}},
            {"type": "result", "result": "unknown", "usage": {
                "input_tokens": 1, "cache_read_input_tokens": 0, "cache_creation_input_tokens": 0,
                "output_tokens": 1}},
        ]
        result = driver.measure(events, 6, len)
        self.assertTrue(result["personal"])
        metrics = driver.measure(events, None, len)
        self.assertEqual(metrics, {key: value for key, value in result.items()
                                   if key not in ("trial", "correct", "personal")})
        self.assertNotIn("INV-1039", json.dumps(metrics))
        self.assertEqual(result["empty_reads"], 1)
        self.assertNotIn("INV-1039", json.dumps(result))
        with self.assertRaises(ValueError):
            driver.measure([events[0], events[2]], 6, len)

    def test_table_search_credits_the_value_only_in_the_requested_table(self):
        driver = load_driver("website-corpus.py")
        case = {
            "task": "table",
            "section": "Primary",
            "query": "Pickup",
            "expect": "6 PM",
        }
        rows = [
            {"region": name, "cells": [{"text": "Pickup"}, {"text": hour}]}
            for name, hour in [("Partner", "1 PM"), ("Primary", "6 PM")]
        ]

        def call(name, args):
            self.assertEqual((name, args), ("read_section", {"query": "Pickup"}))
            return json.dumps({"items": rows})

        self.assertEqual(driver.focused(call, case), "pass")
        self.assertEqual(driver.focused(call, {**case, "expect": "1 PM"}), "wrong")

    def test_playwright_formatted_row_key_stays_with_its_value(self):
        driver = load_driver("website-playwright.py")
        task = {"task": "table", "query": "boolean", "expect": "1 byte"}
        snippet = """
- table:
  - row:
    - cell:
      - code: boolean
    - cell "1 byte"
  - row:
    - cell "integer"
    - cell "4 bytes"
"""
        self.assertEqual(driver.score(snippet, task), "pass")
        self.assertEqual(
            driver.score(snippet, {**task, "expect": "4 bytes"}), "unresolved"
        )

    def test_notification_does_not_hide_buffered_tool_reply(self):
        driver = load_driver("website-corpus.py")
        fixture = (
            "import os,sys\nsys.stdin.readline()\n"
            'os.write(1,b\'{"method":"notifications/message"}\\n'
            '{"id":1,"result":{"ok":true}}\\n\')\nsys.stdin.read()'
        )
        with open(os.devnull, "w") as log:
            client = driver.Client([sys.executable, "-c", fixture], log)
            self.addCleanup(client.close)
            poll = driver.select.select
            with patch.object(driver.select, "select", wraps=poll) as observed:
                self.assertEqual(client.request("probe", {}), {"ok": True})
                self.assertEqual(observed.call_count, 1)


if __name__ == "__main__":
    unittest.main()
