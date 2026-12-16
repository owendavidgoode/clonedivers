from copy import deepcopy
import json
from pathlib import Path
import tempfile
import unittest

import qa_manifest as q
import release_review as review


class ReleaseReview(unittest.TestCase):
    def setUp(self):
        self.scope = review.scope.baseline_scope()
        self.scope["routes"]["full"].update(revision="1"*40, content={
            "mandatoryOff": {"experimental": False},
            "promoted25": {k: True for k in review.scope.PROMOTED_FLAGS},
        })
        self.scope["routes"]["repair"].update(reason="suspended")
        self.matrix = review.registry()
        self.rows = self.scope["routes"]["full"]["required"]
        self.board = {"plan": self.scope["plan"], "items": {k: {"state": "Verified locally"} for k in self.rows}}
        self.doc = {"binding": review.binding(self.scope, self.matrix), "reviews": []}
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.packet = self.root / "packet.json"

    def run_review(self):
        self.packet.write_text(json.dumps(self.doc), encoding="utf-8")
        return review.reconcile(self.scope, self.matrix, self.board, self.packet)

    def add(self, key, evidence, status="PASS"):
        path = self.root / f'record{len(self.doc["reviews"])}.json'
        path.write_text(json.dumps(evidence), encoding="utf-8")
        row = dict(id=key, status=status, owner="test operator", evidence=path.name, sha256=q.sha(path))
        self.doc["reviews"].append(row)
        return row

    def test_work_log_is_never_acceptance(self):
        a = self.run_review()
        self.assertEqual(a["rowTotals"], {"BLOCKED": 48})
        self.assertEqual([len(a[k]) for k in ("gates", "requests", "issues", "cases")], [57, 93, 11, 266])
        self.assertEqual(a["caseTotals"], {"BLOCKED": 266})
        self.assertEqual(a["missingEmpireOrigin"], "BLOCKED")
        self.assertEqual(a["gates"]["G39"]["status"], "BLOCKED")
        self.assertEqual(a["prototypes"], [])
        self.assertEqual(a["promoted25"], ["C04b", "C07b", "W03b", "X01"])
        self.assertEqual(a["deferred"], ["W05b", "X02"])
        self.assertEqual(a["decision"], "HOLD")
        self.assertFalse(a["authorizedForRelease"])
        live = review.reconcile(review.scope.snapshot(), self.matrix)
        self.assertEqual(live["promoted25"], ["C04b", "C07b", "W03b", "X01"])
        self.assertEqual(live["deferred"], ["W05b", "X02"])

    def test_no_circular_or_unsourced_pass(self):
        for key in self.rows:
            self.add(key, {"row": key})
        self.board["items"]["R01"]["state"] = "Failed"
        a = self.run_review()
        self.assertEqual(a["rows"]["R01"]["status"], "FAIL")
        self.assertEqual(a["rows"]["Q04"]["status"], "FAIL")
        for k in ["W04", "Q01", "Q02", "Q03"]:
            self.assertEqual(a["rows"][k]["status"], "BLOCKED")
        self.assertEqual(a["decision"], "HOLD")

    def test_changed_binding(self):
        for key in self.doc["binding"]:
            with self.subTest(key=key), self.assertRaises(ValueError):
                before = deepcopy(self.doc["binding"])
                self.doc["binding"][key] = "other"
                try:
                    self.run_review()
                finally:
                    self.doc["binding"] = before

    def test_reject_unknown_or_repeated_row(self):
        row = self.add("X02", {"x": 1})
        with self.assertRaises(ValueError):
            self.run_review()
        row["id"] = "R03"
        self.doc["reviews"].append(deepcopy(row))
        with self.assertRaises(ValueError):
            self.run_review()

    def test_duplicate_field_is_an_error(self):
        self.packet.write_text('{"final":"FAIL","final":"PASS"}', encoding="utf-8")
        with self.assertRaises(ValueError):
            review.load_object(self.packet)

    def test_evidence_and_board_drift(self):
        row = self.add("G07", {"ok": 1})
        self.board["plan"] = "invalid"
        with self.assertRaises(ValueError):
            self.run_review()
        self.board["plan"] = self.scope["plan"]
        (self.root / row["evidence"]).write_text("null")
        with self.assertRaises(ValueError):
            self.run_review()
        row["evidence"] = "../unexpected"
        with self.assertRaises(ValueError):
            self.run_review()

    def test_activated_experiment(self):
        self.scope["routes"]["full"]["content"]["mandatoryOff"]["experimental"] = True
        with self.assertRaises(ValueError):
            self.run_review()

    def test_each_client_and_case_independently_bound(self):
        case = next(x for x in self.matrix["cases"] if len(x["slots"]) == 3)
        report = dict(binding=self.doc["binding"], status="PASS", case=case["id"], caseDigest=q.digest(case),
                      assisted=False, restored=True,
                      participants=[dict(slot, machine=str(i), status="PASS") for i, slot in enumerate(case["slots"])])
        key = "case/" + case["id"]
        self.add(key, report)
        self.assertEqual(self.run_review()["caseTotals"], {"PASS": 1, "BLOCKED": 265})
        for name, value in (("case", "another"), ("assisted", True), ("restored", False),
                            ("caseDigest", "stale"), ("participants", report["participants"][1:]),
                            ("participants", [dict(p, machine="same") for p in report["participants"]])):
            self.doc["reviews"].clear()
            self.add(key, {**report, name: value})
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.run_review()


if __name__ == "__main__":
    unittest.main()
