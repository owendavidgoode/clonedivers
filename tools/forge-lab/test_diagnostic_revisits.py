"""Synthetic schedule and receipt controls, with no process or game dependencies."""
from copy import deepcopy
from datetime import datetime, timedelta, timezone
import unittest

import diagnostic_revisits as d


def trial(duration=d.WINDOW):
    origin = datetime(2026, 12, 12, 23, 50, 0, tzinfo=timezone.utc)
    stages, requests = [], []

    def stamp(t):
        return (origin+timedelta(seconds=t)).isoformat().replace("+00:00", "Z")

    def stage(t, event, **kw):
        stages.append(dict(utc=stamp(t), elapsed=t, event=event, **kw))

    def op(t, path):
        requests.append(dict(timeUtc=stamp(t), path=path, outcome=d.OUTCOMES[path],
                             method="POST", status=200))

    stage(0, "start", assisted=True, ordinary=False, extraFrames=False, frameMode="presents",
          duration=duration, schedule=d.schedule(duration))
    returns = d.schedule(duration)["returnAtSeconds"]
    for i, end in enumerate(returns, 1):
        draw = dict(difficulty=12, mission=28+i, planet=70, seed=i, region_tags=[1], race=3,
                    operation_index=6+i, record_index=9+i, mission_type=3)
        t = end-412 if (i-1) % 4 == 0 else end-420
        stage(t, "board-match", fixture=draw)
        op(t+4, d.CREATE)
        op(t+20, d.START)
        stage(t+50, "landed-fixture", fixture=deepcopy(draw))
        stage(t+50, "landing", round=i, mission=28+i, planet=70, difficulty=12,
              in_control=stamp(t+50))
        stage(t+90, "status", state=4)
        stage(end+.1, "return-intent", state=4, phase="active")
        op(end+1, d.ABANDON)
        stage(end+11, "return", round=i)
    stage(duration+4, "finished", rounds=len(returns), observedState=3)
    return stages, requests


class RevisitTests(unittest.TestCase):
    def setUp(self):
        self.s, self.r = trial()

    def rejected(self, change):
        s, r = deepcopy(self.s), deepcopy(self.r)
        change(s, r)
        with self.assertRaises((ValueError, KeyError)):
            d.timeline(s, r)

    def test_independent_deadlines(self):
        self.assertEqual([d.deadline(i+1, t) for i, t in enumerate((60, 540, 960, 1410))],
                         [422, 862, 1302, 1742])
        self.assertEqual(d.deadline(1, 182), 422)
        self.assertEqual(d.deadline(4, 1502), 1742)
        for args in ((0, 0), (5, 2000), (1, 182.001), (2, 421), (1, -1), (3, 1062.1),
                     (True, 0), (2.0, 500), (1, False), (1, float("nan")), (1, float("inf"))):
            with self.subTest(args=args), self.assertRaises(ValueError):
                d.deadline(*args)

    def test_single_clock_through_three_blocks(self):
        self.assertEqual(d.LONG_WINDOW, 5400)
        self.assertEqual(d.schedule(5400)["returnAtSeconds"],
                         [422, 862, 1302, 1742, 2222, 2662, 3102, 3542, 4022, 4462, 4902, 5342])
        stages, requests = trial(5400)
        self.assertEqual(len(d.timeline(stages, requests)), 12)
        self.assertEqual(d.deadline(9, 3660, duration=5400), 4022)
        for bad in (True, 5400., 5401, 5399, 3600, 900, -1):
            with self.subTest(duration=bad), self.assertRaises(ValueError):
                d.schedule(bad)
        for n, t in ((5, 1799), (9, 3599.9), (12, 5102.1), (13, 5500)):
            with self.assertRaises(ValueError):
                d.deadline(n, t, duration=5400)
        for n in (4, 8):
            late = deepcopy(stages)
            board = late[1+6*n]
            board["elapsed"] -= 3
            board["utc"] = (datetime.fromisoformat(board["utc"])-timedelta(seconds=3)).isoformat()
            with self.assertRaisesRegex(ValueError, "ship time"):
                d.timeline(late, requests)
            with self.assertRaises(ValueError):
                d.timeline(stages[:1+6*n]+stages[-1:], requests[:3*n])
        stages[0]["schedule"]["returnAtSeconds"][-1] += 1
        with self.assertRaisesRegex(ValueError, "unregistered"):
            d.timeline(stages, requests)

    def test_long_control_proof(self):
        for supplied in (False, None, "2026-12-13T00:00:00", "2025-02-01T00:00:00Z"):
            s, r = trial(d.LONG_WINDOW)
            next(row for row in s if row["event"] == "landing")["in_control"] = supplied
            with self.subTest(supplied=supplied), self.assertRaises(ValueError):
                d.timeline(s, r)

    def test_positive_across_utc_midnight(self):
        records = d.timeline(self.s, self.r)
        self.assertEqual([r["round"] for r in records], [1, 2, 3, 4])
        self.assertEqual([r["fieldSeconds"] for r in records], [362.1, 370.1, 370.1, 370.1])
        self.assertEqual([r["returnSeconds"] for r in records], [10.9]*4)

    def test_registration(self):
        for k, v in (("duration", 1799), ("extraFrames", True), ("assisted", False),
                     ("frameMode", "full"), ("ordinary", True), ("schedule", {})):
            self.rejected(lambda s, _: s[0].update({k:v}))
        self.rejected(lambda s, _: s[0]["schedule"]["returnAtSeconds"].reverse())
        self.rejected(lambda s, _: s[0]["schedule"].update(rewards=0))

    def test_mission_and_transition_identity(self):
        for i in range(4):
            start = 1+i*6
            for j in (0, 1, 2, 4, 5):
                self.rejected(lambda s, _: s.pop(start+j))
                self.rejected(lambda s, _: s.insert(start+j, s[start+j]))
            self.rejected(lambda s, _: s[start+1]["fixture"].update(seed=111))
            self.rejected(lambda s, _: s[start+2].update(planet=71))
            self.rejected(lambda s, _: s[start+2].update(round=True))
            self.rejected(lambda s, _: s[start+4].update(phase="ended"))
            self.rejected(lambda s, _: s[start+4].update(state=3))
            self.rejected(lambda s, _: s[start+5].update(round=0))
            self.rejected(lambda s, _: s[start+3].update(event="actor-retired"))
            for key, value in (("region_tags", [True]), ("difficulty", 11), ("race", 1),
                               ("seed", 2**32), ("mission_type", 43), ("operation_index", -1)):
                def alter(stages, _):
                    for item in stages[start:start+2]:
                        item["fixture"][key] = value
                self.rejected(alter)

    def test_closed_replay_and_unclean_controls(self):
        self.closed_replay(d.WINDOW)

    def test_closed_endurance_and_unclean_controls(self):
        self.s, self.r = trial(d.LONG_WINDOW)
        self.closed_replay(d.LONG_WINDOW)

    def closed_replay(self, duration):
        import json
        from pathlib import Path
        import tempfile
        import paired_performance as paired
        from perf_capture import PIN, frames, memory_summary
        from qa_manifest import POLICY_HASH

        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            perf = folder/"perf-01"
            run = folder/"synthetic"
            perf.mkdir()
            (run/"backend").mkdir(parents=True)

            def write(name, doc):
                (folder/name).write_text(json.dumps(doc), encoding="utf-8")

            def rows(name, data):
                (folder/name).write_text("".join(json.dumps(row)+"\n" for row in data), encoding="utf-8")

            def at(t):
                return (datetime.fromisoformat(self.s[0]["utc"].replace("Z", "+00:00"))+
                        timedelta(seconds=t)).isoformat()

            self.s[0].update(mode="commandos", tier="full")
            rows("stages.jsonl", self.s)
            rows("synthetic/backend/requests.jsonl", self.r)
            frozen = dict.fromkeys(paired.LOCKS, "synthetic")
            frozen.update(format=1, criteria=POLICY_HASH,
                          pack=dict(mode="commandos", texture="full", files=[["one", 5, "digest"]]))
            frozen["artifact"] = d.digest({k:frozen[k] for k in paired.PAYLOAD})
            for name in ("before.json", "after.json"):
                write(name, frozen)
            write("harness-pin.json", {"kind":"synthetic"})
            write("session.json", dict(session="demo", profile="clonedivers-armory", pid=7, created=3,
                                       hellforge_run=str(run)))
            write("process.json", dict(runId=run.name, process=7, created=3, events=[
                dict(event="attached", utc=at(0)), dict(event="terminated", code=0, utc=at(duration+10))]))
            outcome = dict(processCode=0, clean=True, run=run.name, interrupted=False, engineLogError=False,
                           shutdown=dict(reason="unassisted-quit", runnerIntervention=False, guardAssistedQuit=False))
            restore = dict(unassisted=True, settingsRestored=True, profilesRestored=True,
                           guardAssistedQuit=False, sessionClean=True)
            write("outcome.json", outcome)
            write("restoration.json", restore)
            capture = dict(pid=7, created=3, startedUtc=at(0), seconds=duration, frameMode="presents",
                           presentMonSha256=PIN)
            write("perf-01/capture.json", capture)
            mem = [dict(pid=7, elapsedSeconds=t, utc=at(t), privateBytes=100, workingSetBytes=50)
                   for t in range(0, duration, 2)]
            rows("perf-01/memory.jsonl", mem)
            frame = perf/"frames.csv"
            frame.write_text("Application,ProcessID,SwapChainAddress,TimeInMs,MsBetweenPresents\n"+
                             "".join(f"helldivers2.exe,7,A,{t},100\n" for t in range(100, duration*1000+1, 100)),
                             encoding="utf-8")
            meta = dict(capture, complete=True, sampledSeconds=duration, memory=memory_summary(mem),
                        processExited=False, stopRequested=False, presentMonExit=0, chains=frames(frame, 7))
            write("perf-01/summary.json", meta)
            report = d.review(folder, duration=duration)
            self.assertTrue(report["coverage"]["wholeDuration"])
            self.assertFalse(report["qualified"] or report["paymentVerified"])
            self.assertEqual([r["observation"]["retainedMedian"] for r in report["records"]], [100]*len(d.schedule(duration)["returnAtSeconds"]))
            if duration == d.LONG_WINDOW:
                with self.assertRaisesRegex(ValueError, "different schedule"):
                    d.review(folder)
                restart = folder/"perf-02"
                restart.mkdir()
                with self.assertRaisesRegex(ValueError, "restarted"):
                    d.review(folder, duration=duration)
                restart.rmdir()
                for tamper in (dict(recorderForced=True), dict(processExited=True), dict(stopRequested=True),
                               dict(presentMonExit=False), dict(presentMonExit=-1)):
                    write("perf-01/summary.json", dict(meta, **tamper))
                    with self.assertRaisesRegex(ValueError, "recorder retirement"):
                        d.review(folder, duration=duration)
                write("perf-01/summary.json", meta)
            write("restoration.json", dict(restore, sessionClean=False))
            with self.assertRaisesRegex(ValueError, "assistance"):
                d.review(folder, duration=duration)
            write("restoration.json", restore)
            write("outcome.json", dict(outcome, shutdown=dict(outcome["shutdown"], guardAssistedQuit=True)))
            with self.assertRaisesRegex(ValueError, "assistance"):
                d.review(folder, duration=duration)
            write("outcome.json", dict(outcome, interrupted=True))
            with self.assertRaisesRegex(ValueError, "assistance"):
                d.review(folder, duration=duration)
            write("outcome.json", outcome)
            rows("synthetic/backend/requests.jsonl", self.r[:-1])
            with self.assertRaisesRegex(ValueError, "missing abandon"):
                d.review(folder, duration=duration)

    def test_terminal_controls(self):
        for i in range(len(self.r)):
            self.rejected(lambda _, r: r[i].update(status=503))
            self.rejected(lambda _, r: r[i].update(method="GET"))
            self.rejected(lambda _, r: r[i].update(outcome="unknown"))
            self.rejected(lambda _, r: r[i].update(timeUtc=self.s[0]["utc"]))
            self.rejected(lambda _, r: r.pop(i))
        self.rejected(lambda _, r: r[-1].update(path=d.END, outcome=d.OUTCOMES[d.END]))
        self.rejected(lambda _, r: r.append(r[-1]))
        self.rejected(lambda s, _: s[-1].update(observedState=4))
        self.rejected(lambda s, _: s[-1].update(rounds=3))
        self.rejected(lambda s, _: s.pop())

    def test_clock_and_schedule_fail_closed(self):
        def delay(row, dt):
            row["elapsed"] += dt
            row["utc"] = (datetime.fromisoformat(row["utc"].replace("Z", "+00:00"))+
                          timedelta(seconds=dt)).isoformat()
        for dt in (-.11, 5):
            self.rejected(lambda s, _: delay(s[5], dt))
        self.rejected(lambda s, _: delay(s[-1], -5))
        self.rejected(lambda s, _: delay(s[-1], 7))
        self.rejected(lambda s, _: s[5].update(utc=s[4]["utc"]))
        self.rejected(lambda s, _: s[5].update(elapsed=float("nan")))
        self.rejected(lambda s, _: s[-1].update(utc=s[-1]["utc"].rstrip("Z")))
        self.rejected(lambda _, r: r[3].update(timeUtc=r[1]["timeUtc"]))


if __name__ == "__main__":
    unittest.main()
