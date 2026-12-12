import csv
import os
import json
import subprocess
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import perf_capture as perf


class PerfTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.out = Path(tmp.name)
        self.csv = self.out / "frames.csv"

    def write(self, rows):
        with self.csv.open("w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(["Application", "ProcessID", "SwapChainAddress", "MsBetweenPresents"])
            for row in rows:
                writer.writerow(["helldivers2.exe", *row])

    def test_separate_chains(self):
        self.write([(10, "A", 10), (10, "B", 900), (10, "A", 10), (10, "B", 1200), (10, "A", "NA")])
        data = perf.frames(self.csv, 10)
        self.assertEqual(data["A"]["fps"], 100)
        self.assertEqual(data["A"]["missingIntervals"], 1)
        self.assertEqual(data["B"]["intervalMs"]["p99"], 1200)
        self.assertEqual(data["B"]["longestConsecutiveAtLeast900Ms"], 2)

    def test_rejects_missing_or_invalid_frames(self):
        for rows in ([], [(11, "A", 100)], [(10, "A", "NA")], [(10, "A", -2)], [(10, "A", "nan")]):
            self.write(rows)
            with self.assertRaises(ValueError):
                perf.frames(self.csv, 10)

    def test_uses_elapsed_time(self):
        self.write([(10, "A", 10), (10, "A", 90)])
        a = perf.frames(self.csv, 10)["A"]
        self.assertEqual(a["fps"], 20)
        self.assertEqual(a["over50Ms"], 1)

    def test_pool_occupancy(self):
        trace = self.out / "pools.jsonl"
        trace.write_text('{"utc":"2026-12-01T00:00:00Z","capacity":80,"used":70}\n'
                         '{"utc":"2026-12-01T00:00:01Z"}')
        result = perf.pool_archive(trace)
        self.assertEqual(result["capacities"][80]["peakFraction"], .875)
        self.assertEqual(result["missing"], 1)

    def test_pid_change_rejected(self):
        trace = self.out / "memory.jsonl"
        trace.write_text('{"utc":"2026-12-01T00:00:00Z","pid":10}\n'
                         '{"utc":"2026-12-01T00:00:01Z","pid":11}')
        with self.assertRaisesRegex(ValueError, "Mixed"):
            perf.memory_archive(trace)

    def test_missing_memory_is_unknown(self):
        data = perf.memory_summary([{"privateBytes": 40}, {}, {"privateBytes": 2, "gpuSharedBytes": 0}])
        self.assertEqual(data["privateBytes"]["delta"], -38)
        self.assertIsNone(data["gpuDedicatedBytes"]["stats"])
        self.assertEqual(data["gpuSharedBytes"]["missing"], 2)
        self.assertEqual(data["gpuSharedBytes"]["stats"]["median"], 0)

    @unittest.skipUnless(os.name == "nt", "Windows capture")
    def test_unrelated_process_rejected(self):
        process = perf.Process(os.getpid())
        try:
            self.assertGreater(process.sample()["workingSetBytes"], 0)
            with self.assertRaisesRegex(ValueError, "identity"):
                process.check(1)
        finally:
            process.close()

    @unittest.skipUnless(os.name == "nt", "Windows capture")
    def test_application_only_mode_is_explicit_and_pinned(self):
        for requested in (False, True):
            out = self.out/str(requested)
            out.mkdir()
            with patch.object(perf.subprocess, "Popen") as child, patch.object(perf, "Process") as process, \
                    patch.object(perf, "Counters") as gpu, patch.object(perf.time, "sleep"), \
                    patch.object(perf.subprocess, "CREATE_NO_WINDOW", 0, create=True):
                process.exited.side_effect = [False, True]
                process.sample.return_value = {"privateBytes": 10}
                gpu.sample.return_value = {}
                child.return_value.wait.return_value = 0
                with self.assertRaisesRegex(RuntimeError, "Incomplete capture"):
                    perf.record(process, gpu, 10, 23, out, 50, presents_only=requested)
                command = child.call_args.args[0]
                for flag in ("--no_track_display", "--no_track_gpu"):
                    self.assertEqual(flag in command, requested)
                self.assertIn("--no_track_input", command)
                self.assertEqual(command[command.index("--process_id")+1], "10")
                for name in ("capture.json", "summary.json"):
                    meta = json.loads((out/name).read_bytes())
                    self.assertEqual(meta["frameMode"], "presents" if requested else "full")
                    self.assertFalse(meta["qualified"])

    def test_recorder_failure_preserves_memory(self):
        with patch.object(perf.subprocess, "Popen") as child, patch.object(perf, "Process") as process, \
                patch.object(perf, "Counters") as gpu, patch.object(perf.time, "sleep"):
            process.exited.side_effect = [False, True, True]
            process.sample.return_value = {"privateBytes": 10}
            gpu.sample.return_value = {}
            child.return_value.wait.return_value = 1
            with self.assertRaisesRegex(RuntimeError, "Incomplete capture"):
                perf.record(process, gpu, 10, 23, self.out, 10)
            command = child.call_args.args[0]
            self.assertNotIn("--stop_existing_session", command)
            self.assertIn("--no_track_input", command)
            self.assertEqual(command[command.index("--process_id")+1], "10")
            self.assertTrue((self.out / "memory.jsonl").exists())
            self.assertTrue((self.out / "summary.json").exists())


    def interrupted(self, waits, *, interrupt=False, stop_failure=False):
        self.write([(10, "A", 10), (10, "A", 16)])
        with patch.object(perf.subprocess, "Popen") as start, patch.object(perf.subprocess, "run") as stop, \
                patch.object(perf, "Process") as process, patch.object(perf, "Counters") as gpu, \
                patch.object(perf.time, "sleep") as sleep, \
                patch.object(perf.subprocess, "CREATE_NO_WINDOW", 0, create=True):
            child = start.return_value
            child.wait.side_effect = waits
            child.poll.return_value = None
            stop.return_value.returncode = 0
            if interrupt:
                sleep.side_effect = KeyboardInterrupt
            if stop_failure:
                stop.side_effect = subprocess.TimeoutExpired("stop", 5)
            process.exited.side_effect = [False, True]
            process.sample.return_value = {"privateBytes": 123}
            gpu.sample.return_value = {}
            with self.assertRaises(KeyboardInterrupt if interrupt else RuntimeError):
                perf.record(process, gpu, 10, 23, self.out, 1810)
            report = json.loads((self.out / "summary.json").read_bytes())
            self.assertFalse(report["complete"] or report["qualified"])
            self.assertEqual(report["chains"]["A"]["intervalMs"]["count"], 2)
            self.assertEqual(report["memory"]["privateBytes"]["stats"]["max"], 123)
            if stop.called:
                stop.assert_called_once()
                cmd = start.call_args.args[0]
                name = cmd[cmd.index("--session_name") + 1]
                self.assertEqual(name, report["sessionName"])
                self.assertEqual(stop.call_args.args[0], [str(perf.PRESENTMON), "--session_name", name,
                                                         "--terminate_existing_session"])
            process.kill.assert_not_called()
            return report, child

    def test_single_long_capture_is_limited_to_the_fixed_presents_route(self):
        for seconds, mode in ((1, False), (3600, False), (3600, True), (5400, True)):
            perf.validate_duration(seconds, presents_only=mode)
        for seconds, mode in ((True, False), (0, False), (3601, True), (5399, True), (5401, True),
                              (5400, False), (5400, 1), (5400., True), (7200, True)):
            with self.subTest(seconds=seconds, mode=mode), self.assertRaises(ValueError):
                perf.validate_duration(seconds, presents_only=mode)

    def test_game_crash_recorder_timeout(self):
        report, child = self.interrupted([subprocess.TimeoutExpired("record", 1), 0])
        self.assertTrue(report["processExited"] and report["waitTimedOut"] and report["stopRequested"])
        child.kill.assert_not_called()

    def test_early_game_exit_even_with_clean_recorder_is_incomplete(self):
        report, child = self.interrupted([0])
        self.assertTrue(report["processExited"])
        self.assertFalse(report["stopRequested"])
        child.kill.assert_not_called()

    def test_control_c_preserves_partial_capture(self):
        report, child = self.interrupted([0], interrupt=True)
        self.assertIn("KeyboardInterrupt", report["interruption"])
        self.assertTrue(report["stopRequested"])
        child.kill.assert_not_called()

    def test_stop_timeout_reaps_only_own_recorder(self):
        report, child = self.interrupted([subprocess.TimeoutExpired("record", 1),
                                          subprocess.TimeoutExpired("record", 5), 1], stop_failure=True)
        self.assertTrue(report["recorderForced"])
        self.assertIn("stopError", report)
        child.kill.assert_called_once_with()
        self.assertEqual(child.wait.call_count, 3)


if __name__ == "__main__":
    unittest.main()
