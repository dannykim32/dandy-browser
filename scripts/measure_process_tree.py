#!/usr/bin/env python3
"""Sample one running browser process tree; this never launches a browser.

RSS includes shared pages in each process, so its sum is not unique physical
memory. A synthetic local workload is not a Chrome/Arc performance comparison.
"""
import argparse
import ctypes
from datetime import datetime, timezone
from functools import cache
import json
from pathlib import Path
import platform
import statistics
import subprocess
import time


class RUsageInfoV0(ctypes.Structure):
    # Public macOS sys/resource.h ABI; CPU counters use Mach absolute ticks.
    _fields_ = [("uuid", ctypes.c_uint8 * 16)] + [
        (name, ctypes.c_uint64) for name in (
            "user_time", "system_time", "pkg_idle_wkups", "interrupt_wkups",
            "pageins", "wired_size", "resident_size", "phys_footprint",
            "proc_start_abstime", "proc_exit_abstime")]


@cache
def libproc():
    library = ctypes.CDLL("/usr/lib/libproc.dylib", use_errno=True)
    library.proc_pid_rusage.argtypes = [ctypes.c_int, ctypes.c_int,
                                       ctypes.c_void_p]
    library.proc_pid_rusage.restype = ctypes.c_int
    return library


class MachTimebase(ctypes.Structure):
    _fields_ = [("numer", ctypes.c_uint32), ("denom", ctypes.c_uint32)]


@cache
def mach_timebase():
    library = ctypes.CDLL("/usr/lib/libSystem.B.dylib")
    library.mach_timebase_info.argtypes = [ctypes.POINTER(MachTimebase)]
    library.mach_timebase_info.restype = ctypes.c_int
    info = MachTimebase()
    if library.mach_timebase_info(ctypes.byref(info)) or not info.denom:
        raise OSError("Mach timebase unavailable")
    return info.numer, info.denom


def macos_usage(pid):
    usage = RUsageInfoV0()
    if libproc().proc_pid_rusage(pid, 0, ctypes.byref(usage)):
        raise OSError(ctypes.get_errno(), "proc_pid_rusage unavailable")
    numer, denom = mach_timebase()
    return {"pid": pid, "start_abstime": usage.proc_start_abstime,
            "cpu_time_ns": (usage.user_time + usage.system_time) * numer // denom,
            "physical_footprint_bytes": usage.phys_footprint}


def sample(root_pid):
    output = subprocess.check_output(
        ["ps", "-axo", "pid=,ppid=,rss=,pcpu="], text=True)
    rows = {}
    for line in output.splitlines():
        pid, parent, rss, cpu = line.split()
        rows[int(pid)] = (int(parent), int(rss), float(cpu))
    if root_pid not in rows:
        raise RuntimeError("The measured browser process exited.")
    owned = {root_pid}
    while True:
        expanded = owned | {pid for pid, row in rows.items() if row[0] in owned}
        if expanded == owned:
            break
        owned = expanded
    result = {"time_utc": datetime.now(timezone.utc).isoformat(),
            "monotonic_seconds": time.monotonic(),
            "process_count": len(owned),
            "summed_rss_kib": sum(rows[pid][1] for pid in owned),
            "summed_ps_cpu_percent": sum(rows[pid][2] for pid in owned)}
    if platform.system() == "Darwin":
        usages, unavailable = [], []
        for pid in sorted(owned):
            try:
                usages.append(macos_usage(pid))
            except OSError:
                # Exit/permission races must not silently become a partial sum.
                unavailable.append(pid)
        result["macos_process_usage"] = usages
        result["unavailable_usage_pids"] = unavailable
        result["summed_physical_footprint_bytes"] = (
            sum(row["physical_footprint_bytes"] for row in usages)
            if not unavailable else None)
    return result


def interval_cpu(previous, current):
    """Only compare complete, unchanged process identities, not recycled PIDs."""
    elapsed = current["monotonic_seconds"] - previous["monotonic_seconds"]
    if (elapsed <= 0 or "macos_process_usage" not in previous or
            "macos_process_usage" not in current or
            previous["unavailable_usage_pids"] or
            current["unavailable_usage_pids"]):
        return None
    counters = lambda row: {
        (p["pid"], p["start_abstime"]): p["cpu_time_ns"]
        for p in row["macos_process_usage"]}
    before, after = counters(previous), counters(current)
    if before.keys() != after.keys() or any(after[p] < before[p] for p in before):
        return None
    return sum(after[p] - before[p] for p in before) / (elapsed * 1e9) * 100


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--label", required=True, help="Describe the fixed workload")
    parser.add_argument("--samples", type=int, default=5)
    parser.add_argument("--interval", type=float, default=1)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    if args.pid <= 1 or not 1 <= args.samples <= 10 or not 0.1 <= args.interval <= 5:
        parser.error("Use a browser PID >1, 1–10 samples and 0.1–5 second intervals")
    rows = []
    root_identity = None
    for i in range(args.samples):
        if i:
            time.sleep(args.interval)
        row = sample(args.pid)
        for usage in row.get("macos_process_usage", []):
            if usage["pid"] == args.pid:
                if root_identity is not None and usage["start_abstime"] != root_identity:
                    raise RuntimeError("The measured root PID was reused; refusing the report.")
                root_identity = usage["start_abstime"]
        rows.append(row)
    report = {"kind": "live-process-tree-snapshot", "workload": args.label,
              "platform": platform.platform(), "root_pid": args.pid,
              "interval_seconds": args.interval, "samples": rows,
              "median_summed_rss_kib": statistics.median(
                  row["summed_rss_kib"] for row in rows),
              "limits": ["Summed RSS double-counts shared pages.",
                         "ps CPU percentages are OS-reported averages.",
                         "Not a startup, unique-footprint or competing-browser benchmark."]}
    if platform.system() == "Darwin":
        footprints = [row["summed_physical_footprint_bytes"] for row in rows]
        report["median_summed_physical_footprint_bytes"] = (
            statistics.median(footprints) if all(p is not None for p in footprints)
            else None)
        report["interval_cpu_percent"] = [
            interval_cpu(before, after) for before, after in zip(rows, rows[1:])]
        report["limits"] += [
            "Physical footprint is the sum of macOS per-process ledger charges, not global unique memory.",
            "Interval CPU uses cumulative user+system nanoseconds; 100% is one core.",
            "CPU intervals with changed/inaccessible process identities are null, never partial estimates."]
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
