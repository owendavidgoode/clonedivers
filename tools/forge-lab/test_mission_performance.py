import json
from pathlib import Path
import tempfile
import unittest

from mission_performance import (awaited_coverage, classify, field_frames, growth, memory_check,
                                 split_fields, utc, review, presentation_tail)
from perf_capture import PIN, frames, memory_summary


def at(sec):
    return f"2026-12-12T00:{int(sec)//60:02d}:{int(sec)%60:02d}+00:00"


def landing(index, sec):
    return dict(event="landing", round=index, mission=111+index, planet=70, difficulty=12, utc=at(sec))


def stage(kind, sec, **kw):
    return dict(event=kind, utc=at(sec), **kw)


def memory(t):
    return dict(pid=7, elapsedSeconds=t, utc=at(t), privateBytes=100, workingSetBytes=50)


class Review(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)/"frames.csv"
        self.prefix = "Application,ProcessID,SwapChainAddress,TimeInMs,MsBetweenPresents\n"

    def write(self, *values):
        self.path.write_text(self.prefix + "".join("helldivers2.exe,7," + row + "\n" for row in values))

    def test_low_rate_exact_average(self):
        cases = [([3000], True), ([2999], False), ([1000]*3, True), ([900]*10, False),
                 ([999]*4, False), ([1900, 1500], True), ([780, 1230, 1030], True),
                 ([1100, 950, 940, 1100], True), ([900, 900, 1199], False)]
        for intervals, expected in cases:
            with self.subTest(intervals=intervals):
                t = 0
                records = []
                for interval in intervals:
                    t += interval
                    records.append(f"A,{t},{interval}")
                self.write(*records)
                r = field_frames(self.path, 7, 0, [], 20)["oneFps"]
                self.assertEqual(r["secondsThreshold"], 3)
                self.assertEqual(r["flagged"], expected)
                for sample in r["firstByChainAndPhase"]:
                    self.assertLessEqual(sample["fps"], 1)
                    self.assertGreaterEqual(sample["seconds"], 3)

    def test_no_joining_presents_across_gaps_chains_or_phases(self):
        self.write("A,1800,1800", "B,2400,1800", "A,3000,NA", "A,4800,1800")
        r = field_frames(self.path, 7, 0, [], 8)
        self.assertFalse(r["oneFps"]["flagged"])
        self.assertEqual(r["missing"], {"A": 1})
        self.write("A,1800,3600")
        r = field_frames(self.path, 7, 0, [], 8)
        self.assertFalse(r["oneFps"]["flagged"])
        self.assertEqual(r["slow"][0]["intervalMs"], 3600)
        self.write("A,2500,1700", "A,4200,1700", "A,5900,1700")
        fields = [dict(round=1, start=1, through=10)]
        r = field_frames(self.path, 7, 0, fields, 12)
        self.assertIn(("A", "whole"), {(i["chain"], i["phase"]) for i in r["oneFps"]["firstByChainAndPhase"]})
        self.assertNotIn("1", {i["phase"] for i in r["oneFps"]["firstByChainAndPhase"]})

    def test_detects_second_field_after_first_stall(self):
        fields = [dict(round=1, start=0, through=10), dict(round=2, start=11, through=21)]
        self.write("A,6100,3500", "A,14000,7900", "A,17300,3300")
        report = field_frames(self.path, 7, 0, fields, 22)["oneFps"]
        self.assertEqual({r["phase"] for r in report["firstByChainAndPhase"]}, {"whole", "1", "2", "other"})

    def test_low_rate_window_against_full_enumeration(self):
        from itertools import product
        from mission_performance import LowRateWindow

        for intervals in product((15, 850, 999, 1000, 1150, 1700, 3000), repeat=5):
            t = 0
            monitor = LowRateWindow(3)
            for end, dt in enumerate(intervals, 1):
                result = monitor.add(t/1000, (t+dt)/1000)
                t += dt
                expected = any(sum(intervals[i:end]) >= max(3000, 1000*(end-i)) for i in range(end))
                self.assertEqual(bool(result), expected, (intervals, end))

    def test_two_rounds_and_early_backend_end(self):
        stages = [landing(1, 10), stage("status", 17, state=4), stage("return-intent", 20),
                  stage("return", 21, round=1), landing(2, 33), stage("status", 45, state=4)]
        end = dict(timeUtc=at(15), method="POST", path="/Operation/Mission/end", status=200,
                   outcome="mission_ended")
        first, second = split_fields(stages, [end, end | dict(timeUtc=at(39), status=500)])
        self.assertEqual(first["through"], utc(at(15)))
        self.assertEqual(second["through"], utc(at(45)))
        self.assertEqual(second["endedBy"], "last observation")
        with self.assertRaises(ValueError):
            split_fields([stages[0], stages[4]], [])
        with self.assertRaises(ValueError):
            split_fields([stages[0], stage("status", 5, state=4)], [])

    def test_clock_margins_exclude_but_retain_slow_intervals(self):
        self.write("A,1500,10", "B,3000,10", "A,2500,1000", "A,3510,1010", "A,3520,10", "A,3620,100")
        fields = [dict(start=0, through=6, round=1)]
        report = field_frames(self.path, 7, 0, fields, 9)
        self.assertEqual([s["phase"] for s in report["slow"]], ["other", "1"])
        self.assertEqual(set(report["groups"]["1"]), {"A", "B"})
        self.assertEqual(report["groups"]["1"]["A"]["intervalMs"]["count"], 3)
        self.assertEqual(classify(3.9, 4.01, fields), "other")
        with self.assertRaises(ValueError):
            field_frames(self.path, 8, 0, fields, 9)

    def test_frame_anomalies(self):
        for wrong in ("A,1400,100", "A,1900,100", "A,25000,23500", "A,nan,10", "A,1510,inf"):
            self.write("A,1500,10", wrong)
            with self.subTest(wrong=wrong), self.assertRaises(ValueError):
                field_frames(self.path, 7, 0, [], 8)
        self.write("A,500,NA", "A,510,10")
        self.assertEqual(field_frames(self.path, 7, 0, [], 8)["missing"], {"A": 1})

    def test_rate_preserves_outliers_without_extrapolating_short_warmups(self):
        steady = [memory(t) for t in range(0, 1800, 2)]
        self.assertFalse(growth(steady[:550])["available"])
        steady[638]["privateBytes"] = 10**10
        self.assertEqual(growth(steady)["MiBPerHour"], 0)
        rising = [memory(t) | dict(privateBytes=t*2**17) for t in range(0, 1800, 2)]
        self.assertTrue(growth(rising)["flagAbove256"])
        self.assertAlmostEqual(growth(rising)["MiBPerHour"], 450)

    def test_process_memory_identity_and_clocks(self):
        for bad in (dict(pid=9), dict(privateBytes=-5), dict(elapsedSeconds=9),
                    dict(utc=at(18)), dict(utc="2026-12-12T00:00:13"), dict(privateBytes=True)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                memory_check([memory(10), memory(13) | bad], dict(pid=7), utc(at(0)), 30)

    def test_terminal_silence_is_separate_from_completed_intervals(self):
        # Later signal time must not pad a stalled interval. A pressure
        # annotation has a string code and cannot end the observation.
        events = [stage("attached", 0), stage("code", 1, code=None),
                  stage("pressure cutoff", 40, code="host-commit-reserve"),
                  stage("code", 55, code=1), stage("terminated", 59, code=1)]
        samples = [memory(t) | {"gpuEnginePeakPercent": 0} for t in [12, 24, 54, 56]]
        result = presentation_tail({"A": 10, "B": 20}, utc(at(0)), dict(sampledSeconds=60),
                                   dict(events=events), samples, 10)
        self.assertTrue(result["reviewRequired"])
        self.assertEqual(35, result["secondsWithoutRecordedPresent"])
        self.assertEqual("exit code observed", result["endSource"])
        self.assertEqual((2, 2), (result["memorySamples"], result["zeroGpuSamples"]))

    def test_terminal_recorder_end_and_chain_switch(self):
        base = dict(events=[stage("attached", 0), stage("terminated", 90, code=0)])
        meta = dict(sampledSeconds=60)
        self.write("A,10000,10", "B,45000,11", "C,58500,NA")
        split = field_frames(self.path, 7, 0, [], 60)
        self.assertFalse(split["oneFps"]["flagged"])
        result = presentation_tail(split["lastByChain"], utc(at(0)), meta, base, [], 5)
        self.assertEqual(1.5, result["secondsWithoutRecordedPresent"])
        self.assertFalse(result["reviewRequired"])
        self.assertIsNone(result["exitCodeSeconds"])
        self.assertEqual("capture", result["endSource"])
        result = presentation_tail({"A": 10}, utc(at(0)), meta | dict(recorderExitedAtSeconds=12),
                                   base, [], 5)
        self.assertEqual(2, result["secondsWithoutRecordedPresent"])
        self.assertEqual("recorder exit observed", result["endSource"])
        self.assertFalse(result["reviewRequired"])

    def test_terminal_threshold_signal_and_clock_mismatch(self):
        process = dict(events=[stage("terminated", 40, code=0)])
        meta = dict(sampledSeconds=41)
        for latest, flag, delta in ((29.999, True, 10.001), (30, True, 10), (30.001, False, 9.999),
                                    (40.1, True, None)):
            with self.subTest(latest=latest):
                result = presentation_tail({"A": latest}, utc(at(0)), meta, process, [], 10)
                self.assertEqual(flag, result["reviewRequired"])
                self.assertEqual("terminal signal", result["endSource"])
                if delta is None:
                    self.assertIsNone(result["secondsWithoutRecordedPresent"])
                else:
                    self.assertAlmostEqual(delta, result["secondsWithoutRecordedPresent"])

    def test_terminal_rejections(self):
        meta = dict(sampledSeconds=50)
        process = dict(events=[stage("terminated", 45, code=1)])
        for chains in ({}, {"X": -1}, {"": 1}, {"A": float("nan")}, {"A": 55}):
            with self.assertRaises(ValueError):
                presentation_tail(chains, utc(at(0)), meta, process, [], 5)
        for t in (-1, True, float("nan"), 51):
            with self.assertRaises(ValueError):
                presentation_tail({"X": 1}, utc(at(0)), meta | dict(recorderExitedAtSeconds=t), process, [], 5)
        for prefix in ([stage("code", 42, code=0)], [stage("code", 46, code=1)],
                       [stage("code", 42, code=1), stage("code", 43, code=None)],
                       [stage("code", 44, code=True)], [stage("code", 41, code=None), stage("code", 39, code=1)]):
            with self.assertRaises(ValueError):
                presentation_tail({"X": 1}, utc(at(0)), meta, dict(events=prefix+process["events"]), [], 5)

    def test_replay_bound_files_even_on_aborted_run(self):
        root = self.path.parent
        perf = root/"perf-01"
        run = root/"source"
        perf.mkdir()
        (run/"backend").mkdir(parents=True)
        (run/"backend"/"requests.jsonl").write_text("")
        def write(path, obj):
            (root/path).write_text(json.dumps(obj))
        def rows(path, data):
            (root/path).write_text("".join(json.dumps(r)+"\n" for r in data))
        case = dict(session="abc", profile="clonedivers-armory", pid=7, created=11, hellforge_run=str(run))
        write("session.json", case)
        before = dict(match="example", pack=dict(mode="empire", texture="lighter"), machine=dict(os="Windows"))
        for p in ("before.json", "after.json"):
            write(p, before)
        write("process.json", dict(created=11, process=7, runId="source", events=[
            dict(event="attached", utc=at(0)), dict(event="terminated", code=1, utc=at(40))]))
        write("outcome.json", dict(run="source", processCode=1, shutdown=dict(reason="fault")))
        write("restoration.json", dict(settingsRestored=True, profilesRestored=True))
        rows("stages.jsonl", [stage("start", 0, assisted=True, ordinary=False, mode="empire", tier="lighter"),
                              landing(1, 3), stage("status", 21, state=4)])
        capture = dict(pid=7, created=11, startedUtc=at(0), seconds=600, presentMonSha256=PIN)
        write("perf-01/capture.json", capture)
        mem = [memory(t) for t in range(0, 31, 2)]
        rows("perf-01/memory.jsonl", mem)
        self.path = perf/"frames.csv"
        self.write("A,6500,10", "A,6510,10")
        write("perf-01/summary.json", capture | dict(memory=memory_summary(mem), chains=frames(self.path, 7),
                                                     sampledSeconds=30, complete=False))
        r = review(root)
        self.assertFalse(r["qualified"] or r["complete"] or r["trialFinished"])
        self.assertFalse(r["coverage"]["wholeDuration"])
        terminal = r["frameBreakdown"]["terminal"]
        self.assertTrue(terminal["reviewRequired"])
        self.assertAlmostEqual(23.490, terminal["secondsWithoutRecordedPresent"])
        self.assertFalse(r["frameBreakdown"]["oneFps"]["flagged"])
        self.write("A,6500,10", "A,6511,11")
        with self.assertRaisesRegex(ValueError, "summary"):
            review(root)
        with self.assertRaisesRegex(ValueError, "frame capture present"):
            review(root, memory_only=True)
        self.path.unlink()
        (perf/"presentmon.log").write_text("Stopped recording.")
        with self.assertRaisesRegex(ValueError, "not acknowledged"):
            review(root, memory_only=True)
        write("perf-01/summary.json", capture | dict(memory=memory_summary(mem), frameError="no file",
                                                     sampledSeconds=30, complete=False, presentMonExit=0))
        with self.assertRaises(FileNotFoundError):
            review(root)
        m = review(root, memory_only=True)
        self.assertTrue(m["memoryOnly"])
        self.assertIn("presentmon.log", m["hashes"])
        self.assertFalse(m["qualified"] or m["complete"] or m["coverage"]["wholeDuration"])
        self.assertIsNone(m["frameBreakdown"])
        self.assertIsNone(m["wholeRun"])
        self.assertEqual(m["coverage"]["maxMemoryGapSeconds"], 2)
        self.assertEqual(m["fields"][0]["memory"]["privateBytes"]["stats"]["count"], 9)
        self.write("A,6500,10", "A,6511,11")
        write("after.json", before | dict(match="drift"))
        with self.assertRaisesRegex(ValueError, "unbound"):
            review(root)

    def test_complete_flag_cannot_hide_gaps_or_wrong_duration(self):
        normal = [memory(t) for t in range(0, 60, 2)]
        chain = {"A": {"observedSeconds": 59.5, "missingIntervals": 0}}
        self.assertTrue(awaited_coverage(normal, chain, 60, 60, True)["wholeDuration"])
        for rows, traces, duration, completed in (
                (normal[10:], chain, 60, True), (normal[:10]+normal[20:], chain, 60, True),
                (normal, {"A": dict(observedSeconds=10, missingIntervals=0)}, 60, True),
                (normal, chain, 52, True), (normal, chain, 60, False)):
            self.assertFalse(awaited_coverage(rows, traces, duration, 60, completed)["wholeDuration"])


if __name__ == "__main__":
    unittest.main()
