from copy import deepcopy
import unittest

import paired_performance as p


def case(tag):
    freeze = {k: "same" for k in p.LOCKS}
    freeze["pack"] = dict(mode="commandos", options={}, manifest="orig", texture="full", version="one",
                          files=[["one", 5, "digest"], ["two", 10, "file"]])
    bind(freeze)
    field = dict(round=1, planet=70, mission=73, difficulty=12, startSeconds=50, throughSeconds=354,
                 endedBy="return-intent", afterWarmup={"available": False},
                 postReturn={"privateBytes": {"stats": {"count": 3, "median": 100}}})
    draw = dict(planet=70, mission=73, difficulty=12, mission_type=3, race=3, region_tags=[1], seed=333)
    chain = dict(seconds=300, fps=65, intervalMs=dict(p95=20, p99=40, max=250))
    frame = dict(groups={"1": {"chain": chain}}, slow=[dict(phase="1"), dict(phase="other")])
    report = dict(fields=[field], frameMode="presents", requestedSeconds=400, hashes={"session.json":tag}, frameBreakdown=frame)
    return dict(harness="same", runner="private", session=tag, draws=[draw], report=report, freeze=freeze)


def bind(freeze):
    freeze["artifact"] = p.qa.digest({k: freeze[k] for k in p.PAYLOAD})


class Pairs(unittest.TestCase):
    def test_return_schedule_must_match(self):
        from diagnostic_revisits import schedule
        self.a["schedule"] = schedule()
        with self.assertRaisesRegex(ValueError, "different return schedules"):
            p.compare(self.a, self.b)
        self.b["schedule"] = schedule()
        self.assertEqual(p.compare(self.a, self.b)["schedule"], schedule())
        self.b["schedule"]["returnAtSeconds"][0] += 5
        with self.assertRaisesRegex(ValueError, "different return schedules"):
            p.compare(self.a, self.b)

    def setUp(self):
        self.a, self.b = case("a"), case("b")
        self.f = self.b["freeze"]
        self.pack = self.f["pack"]
        self.frames = self.b["report"]["frameBreakdown"]

    def test_repeat_inclusive_boundary(self):
        self.frames["groups"]["1"]["chain"]["intervalMs"].update(p95=22, p99=46)
        r = p.compare(self.a, self.b)
        self.assertEqual(r["paired"], 1)
        self.assertFalse(r["qualified"])
        self.assertFalse(any(d["above"] for d in r["rounds"][0]["referenceFlags"].values()))
        self.assertEqual(r["rounds"][0]["observations"][0]["perMinute"], .2)

    def test_flags_and_missing_return(self):
        self.frames["groups"]["1"]["chain"]["intervalMs"].update(p95=22.01, p99=46.01)
        self.b["report"]["fields"][0]["postReturn"]["privateBytes"]["stats"]["count"] = 2
        flags = p.compare(self.a, self.b)["rounds"][0]["referenceFlags"]
        self.assertTrue(flags["p95"]["above"] and flags["p99"]["above"])
        self.assertIsNone(flags["retainedMedian"])

    def test_must_declare_each_file(self):
        self.pack.update(manifest="test", version="two")
        self.pack["files"][0] = ["one", 7, "other"]
        bind(self.f)
        for names in ((), ("two",), ("one", "two"), ("one", "one")):
            with self.assertRaises(ValueError):
                p.compare(self.a, self.b, names=names)
        r = p.compare(self.a, self.b, names=["one"])
        self.assertEqual(r["change"]["deltaBytes"], 2)
        with self.assertRaises(ValueError):
            p.compare(self.a, self.b, tier=True)

    def test_tier_only(self):
        self.pack["texture"] = "lighter"
        self.pack["files"][1] = ["two", 4, "other"]
        bind(self.f)
        self.assertEqual(p.compare(self.a, self.b, tier=True)["change"]["deltaBytes"], -6)
        self.pack["options"]["aim"] = True
        bind(self.f)
        with self.assertRaises(ValueError):
            p.compare(self.a, self.b, tier=True)

    def test_duplicate_or_changed_receipts(self):
        for key in (*p.LOCKS, "artifact"):
            b = deepcopy(self.b)
            b["freeze"][key] = "other"
            with self.assertRaises(ValueError):
                p.compare(self.a, b)
        for key in ("runner", "harness"):
            with self.assertRaises(ValueError):
                p.compare(self.a, self.b | {key: "other"})
        with self.assertRaises(ValueError):
            p.compare(self.a, self.a)
        self.pack["files"].append(["ONE", 10, "third"])
        bind(self.f)
        with self.assertRaises(ValueError):
            p.compare(self.a, self.b)

    def test_board_landing_and_seed(self):
        draw = self.b["draws"][0]
        fields = self.b["report"]["fields"]
        event = dict(event="board-match", fixture=draw)
        self.assertEqual(p.boards([event], fields), [draw])
        for rows in ([], [event, event], [event | dict(fixture=draw | dict(planet=114))],
                     [event | dict(fixture=draw | dict(seed=True))]):
            with self.assertRaises(ValueError):
                p.boards(rows, fields)
        draw["seed"] = 334
        result = p.compare(self.a, self.b)
        self.assertEqual(result["paired"], 0)
        self.assertEqual(result["rounds"][0]["unmatched"], ["seed"])
        self.assertNotIn("referenceFlags", result["rounds"][0])

    def test_must_pair_same_recorder_mode(self):
        self.b["report"]["frameMode"] = "full"
        with self.assertRaisesRegex(ValueError, "frame route"):
            p.compare(self.a, self.b)

    def test_chain_or_coverage(self):
        self.frames["groups"]["1"]["extra"] = {}
        with self.assertRaises(ValueError):
            p.compare(self.a, self.b)
        del self.frames["groups"]["1"]["extra"]
        self.frames["groups"]["1"]["chain"]["seconds"] = 290
        with self.assertRaises(ValueError):
            p.compare(self.a, self.b)

    def test_exit_or_duration_mismatch(self):
        self.b["report"]["fields"][0].update(endedBy="loss", throughSeconds=320)
        self.frames["groups"]["1"]["chain"].update(seconds=266)
        r = p.compare(self.a, self.b)
        self.assertEqual(r["rounds"][0]["unmatched"], ["field duration", "field termination"])
        self.assertNotIn("referenceFlags", r["rounds"][0])


if __name__ == "__main__":
    unittest.main()
