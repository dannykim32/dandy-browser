#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Run the four macOS browsers serially and retain per-trial statistics."""

import argparse
import json
from pathlib import Path
from statistics import mean, median
import subprocess

# Change the first and last browser between trials. No simultaneous browsers.
ORDERS = (("candidate", "chrome", "brave", "baseline"),
          ("brave", "baseline", "chrome", "candidate"),
          ("baseline", "candidate", "brave", "chrome"))
PROBE = Path(__file__).with_name("tab-footprint.mjs")


def collect(directory):
    times = json.loads((directory / "timings.json").read_text())
    if len(times["openMs"]) != 19:
        raise ValueError("Incomplete 20-tab workload")
    result = {"launch_ms": round(times["launchMs"], 2),
              "open_ms": round(median(times["openMs"]), 2)}
    for phase in ("one", "tabs-20", "idle-20", "closed"):
        data = json.loads((directory / (phase + ".json")).read_text())
        cpu = [x for x in data["interval_cpu_percent"] if x is not None]
        if len(cpu) < 3:
            raise ValueError(f"Too few complete CPU intervals in {directory}/{phase}")
        result[phase] = {
            "footprint_mib": round(data["median_summed_physical_footprint_bytes"] / 2**20, 2),
            "median_cpu": round(median(cpu), 3),
            "mean_cpu": round(mean(cpu), 3),
            "intervals": len(cpu),
        }
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("src", type=Path, help="Pinned Chromium src directory")
    parser.add_argument("output", type=Path, help="New results directory")
    for name in ORDERS[0]:
        parser.add_argument("--" + name, type=Path, required=True, help="Browser executable or Dandy.app")
    args = parser.parse_args()
    args.output.mkdir(parents=True)
    report = {"order": ORDERS, "trials": {name: [] for name in ORDERS[0]}}
    for number, order in enumerate(ORDERS, 1):
        for name in order:
            directory = args.output / f"{name}-{number}"
            print(directory.name, flush=True)
            subprocess.run(["node", PROBE, args.src, getattr(args, name), directory,
                            "20", "--idle"], check=True)
            report["trials"][name].append(collect(directory))
    (args.output / "resources.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
