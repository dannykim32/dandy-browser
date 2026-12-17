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
