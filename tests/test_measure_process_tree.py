import copy
import ctypes
from pathlib import Path
import sys
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import measure_process_tree as measure


class ProcessMeasurementTests(unittest.TestCase):
    def test_native_mach_cpu_ticks_are_converted_to_nanoseconds(self):
        def native_usage(pid, flavor, buffer):
            native = ctypes.cast(buffer, ctypes.POINTER(measure.RUsageInfoV0)).contents
            native.user_time = 24
            native.system_time = 6
            native.proc_start_abstime = 123
            native.phys_footprint = 8192
            return 0

        library = mock.Mock()
        library.proc_pid_rusage.side_effect = native_usage
        with mock.patch.object(measure, "libproc", return_value=library), \
                mock.patch.object(measure, "mach_timebase", return_value=(125, 3)):
            row = measure.macos_usage(20)
        self.assertEqual(row["cpu_time_ns"], 1250)
        self.assertEqual(row["start_abstime"], 123)
        self.assertEqual(row["physical_footprint_bytes"], 8192)

    def test_cpu_uses_elapsed_counters_and_refuses_changed_or_partial_trees(self):
        before = {"monotonic_seconds": 10, "unavailable_usage_pids": [],
                  "macos_process_usage": [
                      {"pid": 20, "start_abstime": 1, "cpu_time_ns": 1_000_000_000},
                      {"pid": 21, "start_abstime": 2, "cpu_time_ns": 2_000_000_000}]}
        after = copy.deepcopy(before)
        after["monotonic_seconds"] = 12
        after["macos_process_usage"][1]["cpu_time_ns"] += 1_000_000_000
        self.assertEqual(measure.interval_cpu(before, after), 50)
        for change in ("reused", "new", "exited", "unavailable", "counter_reset"):
            with self.subTest(change=change):
                changed = copy.deepcopy(after)
                if change == "reused":
                    changed["macos_process_usage"][1]["start_abstime"] = 3
                elif change == "new":
                    changed["macos_process_usage"].append(
                        {"pid": 22, "start_abstime": 4, "cpu_time_ns": 0})
                elif change == "exited":
                    changed["macos_process_usage"].pop()
                elif change == "unavailable":
                    changed["unavailable_usage_pids"] = [21]
                else:
                    changed["macos_process_usage"][1]["cpu_time_ns"] = 0
                self.assertIsNone(measure.interval_cpu(before, changed))

    def test_only_descendants_are_counted_and_missing_usage_has_no_partial_sum(self):
        table = "20 1 100 2\n21 20 200 3\n22 21 300 4\n99 1 9000 90\n"

        def usage(pid):
            return {"pid": pid, "start_abstime": pid, "cpu_time_ns": 0,
                    "physical_footprint_bytes": pid * 1024}

        with mock.patch.object(measure.subprocess, "check_output", return_value=table), \
                mock.patch.object(measure.platform, "system", return_value="Darwin"), \
                mock.patch.object(measure, "macos_usage", side_effect=usage):
            row = measure.sample(20)
        self.assertEqual(row["process_count"], 3)
        self.assertEqual(row["summed_rss_kib"], 600)
        self.assertEqual(row["summed_physical_footprint_bytes"], 63 * 1024)

        def missing(pid):
            if pid == 21:
                raise OSError("process exited")
            return usage(pid)

        with mock.patch.object(measure.subprocess, "check_output", return_value=table), \
                mock.patch.object(measure.platform, "system", return_value="Darwin"), \
                mock.patch.object(measure, "macos_usage", side_effect=missing):
            row = measure.sample(20)
        self.assertIsNone(row["summed_physical_footprint_bytes"])
        self.assertEqual(row["unavailable_usage_pids"], [21])
        with mock.patch.object(measure.subprocess, "check_output", return_value=table):
            with self.assertRaisesRegex(RuntimeError, "exited"):
                measure.sample(999)


if __name__ == "__main__":
    unittest.main()
