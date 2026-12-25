import json
import tempfile
import unittest
from pathlib import Path

import operation_receipt as op


class ReceiptTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.bodies = self.root / "mission-bodies"
        self.bodies.mkdir()
        self.mid = "2c883889-38cf-4245-b700-80962e6ce794"
        self.start = dict(planetIndex=3, operationId=2, missionIndex=0, territoryIndex=77)
        self.end = dict(**self.start, missionId=self.mid, difficultyType=12, missionSuccess=False,
                        objectives=[dict(id=55, succeeded=i == 0) for i in range(3)],
                        participants=[dict(extracted=False, platformAccountId="do-not-export")])
        self.create = dict(operations=[dict(planetIndex=3, id=2, difficulty=12, missions=[dict(index=0)])])
        self.add(op.CREATE, self.create, 0)
        self.add(op.START, self.start, 1)

    def add(self, route, body, second, status=200):
        time = f"00:00:{second:02}"
        date = "2026-12-06"
        if second == 0:
            time, date = "23:59:59", "2026-12-05"
        row = dict(path=route, timeUtc=date + "T" + time + ".997+00:00", method="POST",
                   status=status, outcome=op.OUTCOMES[route], mode="LocalSession", authorization="session_known")
        with (self.root / "requests.jsonl").open("a") as f:
            print(json.dumps(row), file=f)
        path = self.bodies / (time.replace(":", "") + "990-" + route.strip("/").replace("/", "_") + ".json")
        path.write_text(json.dumps(body))

    def cap(self):
        self.add(op.CAP, dict(missionId=self.mid, maxRewards=12), 2)

    def test_replay_and_later_abandon(self):
        self.cap()
        self.add(op.END, self.end, 3)
        self.add(op.END, self.end, 10)
        self.add(op.ABANDON, dict(operationIds=[2]), 11)
        data = op.receipt(self.root)
        self.assertFalse(data["qualified"] or data["paymentVerified"])
        self.assertNotIn("do-not-export", json.dumps(data))
        m, = data["missions"]
        self.assertEqual((m["state"], len(m["retries"]), len(m["afterEnd"])), ("ended", 1, 1))
        self.assertEqual(m["objectives"], self.end["objectives"])
        self.assertEqual(m["projectedBaseOnly"], dict(experience=1175, medals=0, requisition=0))

    def test_ready_reads_only_through_the_accepted_start(self):
        stamp = "2026-12-06T00:00:01.997+00:00"
        # The next body may already exist before its request completion is logged.
        (self.bodies / "000002990-Operation_Mission_SetMaxRewards.json").write_text("{}")
        mission, = op.receipt(self.root, through_start=stamp)["missions"]
        self.assertEqual((mission["difficulty"], mission["state"]), (12, "started"))
        with self.assertRaisesRegex(ValueError, "orphan"):
            op.receipt(self.root)

    def test_start_cannot_disagree_with_the_operation_difficulty(self):
        path = self.bodies / "000001990-Operation_Mission_Start.json"
        for field in ("difficulty", "difficultyType"):
            with self.subTest(field=field):
                path.write_text(json.dumps(dict(self.start, **{field: 11})))
                with self.assertRaisesRegex(ValueError, "difficulty"):
                    op.receipt(self.root, through_start="2026-12-06T00:00:01.997+00:00")
        path.write_text(json.dumps(self.start))
        with self.assertRaisesRegex(ValueError, "accepted start not found"):
            op.receipt(self.root, through_start="2026-12-06T00:00:02.997+00:00")

    def test_abandon_then_start(self):
        self.cap()
        self.add(op.ABANDON, dict(operationIds=[2]), 3)
        self.add(op.CREATE, self.create, 4)
        self.add(op.START, self.start, 5)
        a, b = op.receipt(self.root)["missions"]
        self.assertEqual((a["state"], b["state"]), ("abandoned", "started"))
        self.assertNotIn("missionId", b)

    def test_unrelated_abandon(self):
        self.add(op.ABANDON, dict(operationIds=[3]), 2)
        self.assertEqual(op.receipt(self.root)["missions"][0]["state"], "started")

    def test_success_without_extraction(self):
        self.cap()
        self.add(op.END, dict(self.end, missionSuccess=True), 3)
        m, = op.receipt(self.root)["missions"]
        self.assertEqual((m["missionSuccess"], m["extracted"]), (True, 0))
        self.assertEqual(m["projectedBaseOnly"], dict(experience=2300, medals=15, requisition=2200))

    def test_conflicting_retry(self):
        self.cap()
        self.add(op.END, self.end, 3)
        self.add(op.END, dict(self.end, missionSuccess=True), 10)
        with self.assertRaisesRegex(ValueError, "changed retry"):
            op.receipt(self.root)

    def test_wrong_difficulty(self):
        self.cap()
        self.add(op.END, dict(self.end, difficultyType=11), 3)
        with self.assertRaisesRegex(ValueError, "difficultyType"):
            op.receipt(self.root)

    def test_wrong_id(self):
        self.cap()
        self.add(op.END, dict(self.end, missionId="0" + self.mid[1:]), 3)
        with self.assertRaisesRegex(ValueError, "matching start"):
            op.receipt(self.root)

    def test_missing_cap(self):
        self.add(op.END, self.end, 3)
        with self.assertRaisesRegex(ValueError, "reward cap"):
            op.receipt(self.root)

    def test_bad_status(self):
        self.add(op.ABANDON, dict(operationIds=[2]), 3, status=401)
        with self.assertRaisesRegex(ValueError, "unaccepted"):
            op.receipt(self.root)

    def test_no_mission_success_field(self):
        self.cap()
        self.end.pop("missionSuccess")
        self.add(op.END, self.end, 3)
        with self.assertRaises(KeyError):
            op.receipt(self.root)

    def test_end_after_abandon(self):
        self.cap()
        self.add(op.ABANDON, dict(operationIds=[2]), 3)
        self.add(op.END, self.end, 4)
        with self.assertRaisesRegex(ValueError, "matching start"):
            op.receipt(self.root)


if __name__ == "__main__":
    unittest.main()
