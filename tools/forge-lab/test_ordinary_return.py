"""Simulation only. No desktop, game, profile or real input."""

from types import SimpleNamespace as Obj
from pathlib import Path
import copy
import json
import tempfile
import unittest
from unittest.mock import Mock, patch
from operation_receipt import END, START
import ordinary_return as p


class Sim(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = f = Path(tmp.name)
        ident = dict(session="r66", pid=110, created=3, run="mock", hellforge_run="offline")
        self.view = dict(state=3, menu=13, popup=0)
        trace = f / "fixture.jsonl"
        trace.write_bytes(
            (
                json.dumps(
                    dict(
                        path=END,
                        status=200,
                        method="POST",
                        mode="LocalSession",
                        authorization="session_known",
                        outcome="mission_ended",
                    )
                )
                + "\n"
            ).encode()
        )
        self.trace = Obj(path=trace, identity=trace.stat().st_ino)
        self.plan = dict(difficulty=12, planet=70, mission=389)
        self.case = dict(
            session=ident.copy(),
            mission={**self.plan, "race": 3},
            trace=str(trace),
            plan=self.plan.copy(),
            observationComplete=True,
            missionStart=dict(timeUtc="s"),
        )
        self.original = dict(
            start=dict(timeUtc="s"),
            end=dict(sha256="a" * 64),
            state="ended",
            missionId="mission",
            cap={"accepted": True},
            retries=[],
            afterEnd=[],
            planetIndex=70,
            territoryIndex=389,
            difficulty=12,
            race=3,
            participants=1,
            sameRoster=True,
            joined=0,
            absent=0,
        )
        self.backend = copy.deepcopy(self.original)
        self.data = dict(
            observed="reviewed debrief",
            stage="debrief",
            mode="clonedivers",
            qualified=False,
            backend=copy.deepcopy(self.original),
            session=ident.copy(),
            plan=self.plan.copy(),
        )
        self.now = 0
        self.driver = Mock()
        self.driver.view.side_effect = lambda: self.view.copy()
        self.guard = Mock(spec=p.IdleGuard, return_value=True)
        self.live = Obj(
            guard=self.guard,
            manifest=ident.copy(),
            driver=self.driver,
            cursor=self.trace,
            inputs=Mock(),
            boundary=Mock(return_value={"privacy": 2, "state": 3}),
            audit_controls=Mock(),
            size=(1280, 720),
            client_size=Mock(return_value=p.SIZE),
            capture=Mock(side_effect=self.shoot),
            input=Mock(side_effect=self.issue),
        )
        self.field = Obj(
            folder=f,
            data=self.data,
            case=self.case,
            live=self.live,
            trace=self.trace,
            before=b"",
            review=self.review,
            deadline=300,
        )
        self.receipts = []
        self.post = 0
        self.mutate = lambda: None
        self.during = lambda: None
        self.answer = dict(
            action="accept",
            observed="selected Return to Ship",
            button=p.LABEL,
            center=[175, 634],
            alone=True,
            debriefVisible=True,
            highlighted=True,
            returnToShip=True,
        )

    def shoot(self, frame, menu, check):
        self.assertIs(menu, False)
        frame.write_bytes(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x05\x00\x00\x00\x02\xd0synthetic")

    def review(self, path, deadline, check):
        req = json.loads(path.read_bytes())
        self.assertFalse(req["inputAllowed"])
        self.assertEqual(req["stage"], "confirm-return-to-ship")
        self.assertTrue(0.5 <= self.now < deadline)
        check()
        self.mutate()
        answer = {"nonce": req["nonce"], "sha256": req["sha256"], **self.answer}
        path.with_suffix(".reply.json").write_bytes(json.dumps(answer).encode())
        return answer

    def issue(self, intent, check):
        check(0.6)
        self.during()
        check(0.2)
        self.receipts.append(intent)
        self.view["menu"] = self.post

    def invoke(self):
        def sleep(dt):
            self.now += dt

        with patch.object(
            p, "assess", side_effect=lambda *a, **k: dict(missions=[copy.deepcopy(self.backend)])
        ):
            return p.review_after_end(self.field, clock=lambda: self.now, pause=sleep)

    def reject(self):
        with self.assertRaises((RuntimeError, ValueError, FileExistsError)):
            self.invoke()
        self.assertEqual(self.receipts, [])

    def test_once(self):
        out = self.invoke()
        self.assertTrue(out["uiReturnObserved"])
        self.assertFalse(out["qualified"] or out["rewardVerified"] or out["ordinaryAccepted"])
        self.assertEqual(self.receipts, [dict(click=[175, 634])])
        self.view.update(menu=13)
        with self.assertRaises(FileExistsError):
            self.invoke()
        self.live.input.assert_called_once()

    def test_changed_client(self):
        self.mutate = lambda: setattr(self.live.client_size, "return_value", (960, 540))
        self.reject()

    def test_resize_during_dispatch(self):
        self.during = lambda: setattr(self.live.client_size, "return_value", (1600, 900))
        self.reject()

    def test_changed_backend_during_dispatch(self):
        self.during = lambda: self.backend.update(missionId="replaced")
        self.reject()

    def test_changed_origin(self):
        self.case["route"] = "diagnostic"
        self.reject()

    def test_changed_privacy(self):
        self.mutate = lambda: setattr(self.live.boundary, "return_value", dict(privacy=0, state=3))
        self.reject()

    def test_wrong_trace(self):
        self.mutate = lambda: setattr(self.live, "cursor", None)
        self.reject()

    def test_stale_case(self):
        self.mutate = lambda: self.case["session"].update(session="another")
        self.reject()

    def test_archive(self):
        def file(name):
            return (self.folder / name).read_bytes()

        self.assertFalse(p.verify_archive(self.folder, file, self.data, set()))
        out = self.invoke()
        with self.assertRaises(RuntimeError):
            p.verify_archive(self.folder, file, self.data, set())
        self.data.update(reviewShipReturn=True, shipReturn=out)
        used = set()
        self.assertTrue(p.verify_archive(self.folder, file, self.data, used))
        self.assertEqual(len(used), 1)
        with self.assertRaises(RuntimeError):
            p.verify_archive(self.folder, file, self.data, used)
        with self.assertRaises(RuntimeError):
            p.verify_archive(self.folder, file, dict(self.data, shipReturn={}), set())
        with (self.folder / out["frame"]).open("ab") as fp:
            fp.write(b"edited")
        with self.assertRaises(RuntimeError):
            p.verify_archive(self.folder, file, self.data, set())

    def test_wrong_roster(self):
        for edits in (
            dict(joined=1),
            dict(absent=1),
            dict(participants=True),
            dict(participants=2),
            dict(sameRoster=False),
        ):
            self.data["backend"] = {**self.original, **edits}
            self.reject()
        self.live.capture.assert_not_called()

    def test_unrelated_archived_return(self):
        out = self.invoke()
        self.data.update(reviewShipReturn=True, shipReturn=out)

        def file(name):
            return (self.folder / name).read_bytes()

        for changes in (
            dict(session={**self.data["session"], "pid": 101}),
            dict(backend={**self.data["backend"], "missionId": "unrelated"}),
        ):
            with self.assertRaisesRegex(RuntimeError, "wrong return"):
                p.verify_archive(self.folder, file, dict(self.data, **changes), set())
        path = self.folder / out["request"].replace(".json", ".reply.json")
        path.write_bytes(b"{}")
        with self.assertRaisesRegex(RuntimeError, "reply changed"):
            p.verify_archive(self.folder, file, self.data, set())

    def test_terminal_at_dispatch(self):
        self.during = lambda: self.backend.update(difficulty=11)
        self.reject()

    def test_stale_image(self):
        self.mutate = lambda: (self.folder / "return-visible.png").write_bytes(b"changed")
        self.reject()

    def test_stale_terminal(self):
        self.mutate = lambda: self.backend.update(missionId="wrong")
        self.reject()

    def test_next_operation(self):
        def change():
            with self.trace.path.open("ab") as f:
                f.write((json.dumps(dict(path=START)) + "\n").encode())

        self.mutate = change
        self.reject()

    def test_wrong_source(self):
        self.case["route"] = "visual-only"
        self.reject()

    def test_not_accepted(self):
        self.data["stage"] = "awaiting-end"
        self.reject()

    def test_nonstable(self):
        self.driver.view.side_effect = [self.view, self.view, dict(self.view, popup=1)]
        self.reject()

    def test_user_activity(self):
        self.mutate = lambda: setattr(self.guard, "return_value", False)
        self.reject()

    def test_interrupted_dispatch(self):
        self.during = lambda: setattr(self.guard, "return_value", False)
        self.reject()

    def test_menu_change_during_dispatch(self):
        self.during = lambda: self.view.update(menu=11)
        self.reject()

    def test_lost_focus(self):
        self.mutate = lambda: setattr(self.live.inputs.foreground, "side_effect", RuntimeError("lost"))
        self.reject()

    def test_too_late(self):
        self.mutate = lambda: setattr(self, "now", 39)
        self.reject()

    def test_no_fallback(self):
        self.post = 13
        with self.assertRaisesRegex(RuntimeError, "deadline"):
            self.invoke()
        self.assertEqual(len(self.receipts), 1)
        self.live.input.assert_called_once()
        record = json.loads((self.folder / "return-observation.json").read_bytes())
        self.assertFalse(record["uiReturnObserved"])
        self.assertEqual(record["status"], "failed")

    def test_popup_after_click(self):
        self.post = 5
        with self.assertRaisesRegex(RuntimeError, "menu"):
            self.invoke()
        self.live.input.assert_called_once()


def add(kind, key, value):
    def test(self):
        if kind == "answer":
            self.answer[key] = value
        else:
            self.mutate = lambda: getattr(self, kind).update({key: value})
        self.reject()

    setattr(Sim, "test_" + kind + "_" + key, test)


for k, v in dict(
    sha256="bad",
    nonce="old",
    action="input",
    button="STATS",
    center=[175, 570],
    input=dict(keys=["ENTER"]),
    highlighted=False,
    alone=False,
    debriefVisible=False,
    returnToShip=1,
).items():
    add("answer", k, v)
for k, v in dict(state=4, popup=1, menu=0).items():
    add("view", k, v)
for k, v in dict(pid=12, created=44, session="new", run="changed").items():

    def identity(self, key=k, val=v):
        self.mutate = lambda: self.live.manifest.update({key: val})
        self.reject()

    setattr(Sim, "test_changed_" + k, identity)

if __name__ == "__main__":
    unittest.main(verbosity=2)
