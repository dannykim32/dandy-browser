#!/usr/bin/env python3
# Copyright 2026 Personal Chromium Authors.
# SPDX-License-Identifier: MPL-2.0
"""Run the Dandy native suites in disposable profiles and record coverage."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import subprocess
import tempfile

from chromium import Checkout, ROOT

VISIBLE = {
    # Exercise AppKit's dead-key event while a real window has focus.
    "ExternalLinkAddressBrowserTest.MacOptionNOpensLookup",
    # Native window alpha and ordering cannot be verified headlessly.
    "WorkspaceBrowserTest.SpaceHandoffKeepsWindowVisible",
    "WorkspaceBrowserTest.IsolatedSpaceHandoffKeepsWindowVisible",
    "WorkspaceBrowserTest.RapidSpaceSwitchKeepsFinalSelection",
    "WorkspaceBrowserTest.ExtensionPopupInSidebar",
    "WorkspaceBrowserTest.MultipleExtensionsAcrossProfileAndSharedSpace",
    "WorkspaceBrowserTest.TextInputThenSpaceSwitch",
}


# The standalone organization binary has no gtest inventory. Keep these
# messages in sync with personal/tests/organization_prefs_test.cc.
ORGANIZATION_CASES = frozenset({
    "corrupt organization preserved",
    "organization round trip and independent space/profile stores",
    "unchanged refresh keeps saved organization intact",
    "existing organization migrates without losing tabs",
    "saved-page and Favorite intent round trip, unpin and malformed schema refusal",
    "future schema preserved on read and write",
})


def summarize_organization(log):
    results = Counter(line.removeprefix("PASS: ").strip()
                      for line in log.splitlines() if line.startswith("PASS:"))
    missing = sorted(ORGANIZATION_CASES - results.keys())
    unexpected = sorted(results.keys() - ORGANIZATION_CASES)
    repeated = sorted(name for name, count in results.items() if count > 1)
    return {"cases": len(ORGANIZATION_CASES & results.keys()), "missing": missing,
            "unexpected": unexpected, "repeated": repeated,
            "passed": not (missing or unexpected or repeated)}


def summarize(data, mode, log):
    """A successful process alone could mean a filter matched no tests."""
    enabled = set(data["all_tests"]) - set(data["disabled_tests"])
    expected = {"headless": enabled - VISIBLE, "visible": VISIBLE,
                "session": enabled}[mode]
    iterations = data["per_iteration_data"]
    if not expected or len(iterations) != 1:
        raise ValueError("Missing test inventory or unexpected iteration count")
    results = iterations[0]
    failures = sorted(name for name, attempts in results.items()
                      if len(attempts) != 1 or attempts[0]["status"] != "SUCCESS")
    # Chromium runs PRE_ phases in separate processes and only records the
    # final result in per_iteration_data. Verify their execution in the log.
    setup = {name for name in expected if ".PRE_" in name}
    completed = set(re.findall(r"^\[\d+/\d+\] (\S+) ", log, re.MULTILINE))
    missing = sorted((expected - setup - set(results)) | (setup - completed))
    extra = sorted(set(results) - expected)
    return {"phases": len(set(results) | (setup & completed)),
            "cases": sum(".PRE_" not in n for n in results),
            "failed": failures, "missing": missing, "unexpected": extra,
            "passed": not (missing or extra or failures)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--configuration", choices=("development", "distribution"),
                        default="development")
    parser.add_argument("--include-visible", action="store_true",
                        help="Also open disposable windows for native focus and Space transition tests")
    args = parser.parse_args()
    checkout = Checkout(configuration=args.configuration)
    out = checkout.src / checkout.out
    targets = ["workspace_browser_tests", "personal_session_unit_tests", "organization_prefs_tests"]
    if not all((out / name).is_file() for name in targets):
        parser.error("Build these targets first in " + str(out) + ": " + " ".join(targets))
    for path in (ROOT / "personal").rglob("*"):
        if path.is_file():
            copied = checkout.src / path.relative_to(ROOT)
            if not copied.is_file() or copied.read_bytes() != path.read_bytes():
                parser.error(f"Refresh the Chromium overlay and rebuild first ({path.name} differs)")
    parent = ROOT / ".build" / "qualification"
    parent.mkdir(parents=True, exist_ok=True)
    run = Path(tempfile.mkdtemp(dir=parent))
    print(f"Reports: {run}", flush=True)
    report = {"configuration": args.configuration, "binaries": str(out),
              "deferred": [] if args.include_visible else sorted(VISIBLE), "suites": {}}
    suites = report["suites"]
    for mode in ["organization", "session", "headless"] + (["visible"] if args.include_visible else []):
        binary = targets[2] if mode == "organization" else targets[1] if mode == "session" else targets[0]
        command = [out / binary]
        result = run / (mode + ".json")
        if mode != "organization":
            command.extend(["--test-launcher-jobs=1", "--test-launcher-retry-limit=0",
                            "--test-launcher-summary-output=" + str(result)])
        if mode in ("headless", "visible"):
            command.extend(["--use-mock-keychain", "--test-launcher-timeout=130000",
                            "--ui-test-action-timeout=60000"])
            if mode == "headless":
                command.extend(["--headless", "--screen-info={1600x1000}"])
            prefix = "-" if mode == "headless" else ""
            command.append("--gtest_filter=" + prefix + ":".join(sorted(VISIBLE)))
        log = run / (mode + ".log")
        with log.open("wb") as stream:
            code = subprocess.run(command, cwd=checkout.src, stdout=stream, stderr=subprocess.STDOUT).returncode
        if mode == "organization":
            status = summarize_organization(log.read_text(errors="replace"))
        else:
            try:
                status = summarize(json.loads(result.read_text()), mode, log.read_text(errors="replace"))
            except (OSError, KeyError, TypeError, ValueError) as error:
                status = {"passed": False, "error": str(error)}
        status["returncode"] = code
        status["passed"] &= code == 0
        suites[mode] = status
        print(mode, status, flush=True)
        (run / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    if report["deferred"]:
        print("Deferred visible checks:", *report["deferred"])
    return int(any(not suite["passed"] for suite in suites.values()))


if __name__ == "__main__":
    raise SystemExit(main())
