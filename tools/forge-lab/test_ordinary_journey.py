"""Synthetic navigation, lifecycle and pause tests. Never start a session or contact the desktop."""
from contextlib import nullcontext
import json
from pathlib import Path
import sys
import tempfile
import journey_coverage
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import ordinary_journey as j
import operation_receipt as op
import test_ordinary_actions as base
from idle_desktop import IdleGuard


class FocusTests(unittest.TestCase):
    def attempt(self, samples, offer=True, validate=lambda: None):
        samples = iter(samples)
        self.offer = Mock(return_value=False)
        seconds = 0.

        def sleep(delay):
            nonlocal seconds
            seconds += delay

        return j._initial_gate(9, validate, lambda: next(samples, 3), self.offer if offer else None,
                               clock=lambda: seconds, sleep=sleep)

    def test_already_active(self):
        result = self.attempt([9]*4)
        self.assertTrue(result["foreground"])
        self.offer.assert_not_called()

    def test_passive(self):
        self.assertTrue(self.attempt([3, 9, 9, 9], False)["foreground"])
        self.offer.assert_not_called()

    def test_delayed_natural_activation_after_refusal(self):
        result = self.attempt([3]*76 + [9]*3)
        self.assertTrue(result["foreground"])
        self.offer.assert_called_once_with(9)

    def test_refusal(self):
        with self.assertRaisesRegex(RuntimeError, "not granted"):
            self.attempt([])
        self.offer.assert_called_once_with(9)

    def test_loss(self):
        with self.assertRaisesRegex(RuntimeError, "lost"):
            self.attempt([3, 3, 9, 3])
        self.offer.assert_called_once_with(9)

    def test_another_window(self):
        with self.assertRaisesRegex(RuntimeError, "changed"):
            self.attempt([3, 4])
        self.offer.assert_not_called()

    def test_activity(self):
        with self.assertRaisesRegex(RuntimeError, "input"):
            self.attempt([], validate=Mock(side_effect=[None, RuntimeError("input")]))
        self.offer.assert_not_called()


class InitialShipTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name) / "ship"
        self.folder.mkdir()
        self.manifest = dict(base.manifest(self.folder), hellforge_root=str(self.folder))
        self.paths = SimpleNamespace(game=self.folder, target="hellforge", profile="clonedivers-armory",
                                     hellforge=self.folder, runs=self.folder.parent, state=self.folder)
        self.guard = Mock(spec=IdleGuard, return_value=True)
        self.user = Mock()
        self.user.GetForegroundWindow.side_effect = [2, 2, 99, 99, 99]
        self.user.IsIconic.return_value = False
        self.user.GetWindowThreadProcessId.side_effect = self.owner
        self.qa = Mock(HARNESS=self.folder)
        self.qa.winapi.user32 = self.user
        self.qa.capture.game_window.return_value = 99
        self.qa.winapi.Process.return_value = nullcontext(Mock(creation_time=lambda: 98))
        self.qa.winapi.image_path.return_value = self.folder/"bin/helldivers2.exe"
        self.qa.State.return_value.load.return_value = self.manifest
        self.qa.session.live_reads.return_value = dict(state=3, privacy=2)
        self.qa.builds.KNOWN = {j.ordinary.BUILD: "fixture"}

    @staticmethod
    def owner(hwnd, out):
        out._obj.value = 11
        return 1

    def attempt(self):
        with patch.dict(sys.modules, {"holistic_qa": self.qa}), \
                patch.object(j.ordinary, "verify_harness", return_value=True), \
                patch.object(j, "harness_root", return_value=self.folder), patch.object(j.time, "sleep"):
            return j.initial_foreground(self.paths, self.manifest, self.guard, request=True)

    def test_largest_visible_game_handle_only(self):
        self.assertTrue(self.attempt()["foreground"])
        self.user.SetForegroundWindow.assert_called_once()
        self.assertEqual(self.user.SetForegroundWindow.call_args.args[0].value, 99)
        self.user.SendInput.assert_not_called()

    def test_fresh_ship_only(self):
        (self.folder/"player-input.jsonl").touch()
        with self.assertRaisesRegex(RuntimeError, "past"):
            self.attempt()
        self.user.SetForegroundWindow.assert_not_called()

    def test_wrong_owner(self):
        self.user.GetWindowThreadProcessId.side_effect = lambda *_: 1
        with self.assertRaisesRegex(RuntimeError, "changed"):
            self.attempt()
        self.user.SetForegroundWindow.assert_not_called()

    def test_visibility(self):
        self.user.IsIconic.return_value = True
        with self.assertRaisesRegex(RuntimeError, "minimized"):
            self.attempt()
        self.user.SetForegroundWindow.assert_not_called()

    def test_reuse(self):
        self.qa.winapi.Process.return_value = nullcontext(Mock(creation_time=lambda: 99))
        with self.assertRaisesRegex(RuntimeError, "reused"):
            self.attempt()
        self.user.SetForegroundWindow.assert_not_called()

    def test_not_invite_only(self):
        self.qa.session.live_reads.return_value = dict(state=3, privacy=1)
        with self.assertRaisesRegex(RuntimeError, "invite"):
            self.attempt()
        self.user.SetForegroundWindow.assert_not_called()


def tactical(**changes):
    return dict(dict(state=4, ready=True, life=3, avatar=4, stratagems=base.SLOTS,
                     position=[100, 20, 7], camera=dict(position=[100, 18, 10], forward=[0, 1, 0])), **changes)


class RouteTests(unittest.TestCase):
    def test_turn_or_step(self):
        cur = j.pose(tactical(), 4, base.SLOTS)
        self.assertEqual(j.short_step(cur, [100, 40]), dict(keys=["W"], seconds=.8))
        self.assertEqual(j.short_step(cur, [90, 20]), dict(dx=-480, seconds=.06))
        for point in [[100, 21], [0, 0], [0, float("nan")], [True, 1]]:
            with self.assertRaises(RuntimeError):
                j.short_step(cur, point)

    def test_input_limits(self):
        cur = j.pose(tactical(), 4, base.SLOTS)
        for command in ({"mouse": "left"}, {"keys": ["ALT"]}, {"keys": ["W", "E"]}, {"keys": ["F7"]},
                        {"dx": 9999}, {"keys": ["E"], "seconds": 2}, {"keys": ["W"], "dy": 3}):
            with self.assertRaises(RuntimeError):
                j.field_action(dict(input=command, observed="review"), cur, cur)
        with self.assertRaisesRegex(RuntimeError, "moved"):
            j.field_action(dict(input={"keys": ["E"]}, observed="on foot"), cur, dict(cur, position=[110, 20, 7]))

    def test_actor_id_is_distinct_from_resource(self):
        actor = {"item": 27, **base.entity(27)}
        state = j.actor_observation(actor, [base.entity(27)])
        self.assertEqual(state["status"], "nearby")
        self.assertEqual(j.actor_observation(actor, [dict(actor, entity=777)])["status"], "not-nearby")
        with self.assertRaisesRegex(RuntimeError, "changed"):
            j.actor_observation(actor, [base.entity(10)])

    def test_dead_or_other_avatar(self):
        for view in (tactical(life=0), tactical(avatar=8), tactical(ready=False), tactical(state=3),
                     tactical(stratagems=[3, 2, 1, 4])):
            with self.assertRaises(RuntimeError):
                j.pose(view, 4, base.SLOTS)

    def test_terminal_id(self):
        case = dict(mission=dict(planet=7, mission=4, difficulty=12, race=3), missionStart=dict(timeUtc="T"))
        mission = dict(start=dict(timeUtc="T"), state="ended", race=3, planetIndex=7, territoryIndex=4,
                       difficulty=12, missionId="id", cap=True)
        self.assertEqual(j.terminal_report(dict(missions=[mission]), case), mission)
        for m in (dict(mission, state="abandoned"), dict(mission, difficulty=11), dict(mission, territoryIndex=2),
                  dict(mission, start=dict(timeUtc="wrong")), dict(mission, missionId=None), dict(mission, race=4)):
            with self.assertRaises(RuntimeError):
                j.terminal_report(dict(missions=[m]), case)


class JourneyTests(unittest.TestCase):
    def setUp(self):
        self.case = base.CaseTests()
        self.case.setUp()
        self.addCleanup(self.case.doCleanups)
        self.path = self.case.folder.parent/"requests.jsonl"
        self.start = dict(path=op.START, timeUtc="T", outcome="mission_started")
        self.path.write_bytes((json.dumps(self.start)+"\n").encode())
        self.live = self.case.live
        self.live.cursor = SimpleNamespace(path=self.path, identity=self.path.stat().st_ino,
                                           prefix=self.path.read_bytes())
        self.live.ready.return_value = self.start
        self.live.controls.call.return_value = tactical()
        self.live.fixture.return_value.update(planet=100, race=3)
        self.case.answers["field"] = dict(finish="observation")
        self.case.answers["debrief"] = dict(debriefVisible=True)
        self.guard = Mock(spec=IdleGuard, return_value=True)

    def journey(self, review=None, mark=None, *, record_only=False, mode="empire", visual_only_hmg=False,
                review_ship_return=False):
        recipe = SimpleNamespace(objective_recipe=lambda fixture: {"family": "fixture"})
        with patch.dict(sys.modules, {"hd2h.objective_recipe": recipe}), \
                patch.object(j.ordinary, "verify_harness", return_value=dict(head=j.ordinary.REVISION, treeSha256=j.ordinary.TREE, controls=j.ordinary.CONTROLS)), \
                patch.object(j, "initial_foreground", return_value={"foreground": True}), \
                patch.object(j, "harness_root", return_value=Path(".")), \
                patch.object(j, "Windows", return_value=nullcontext(self.live)):
            return j.run_journey(fixture=self.case.fixture, plan=self.case.plan, output=self.case.folder,
                                 mode=mode, guard=self.guard, mark=mark, record_only=record_only,
                                 review=review or self.case.review, timeout=30, visual_only_hmg=visual_only_hmg,
                                 review_ship_return=review_ship_return)

    def prepare_recording(self, item):
        self.case.plan.update(item=item, planet=100, mission_type=84)
        self.live.navigation.return_value = {"view": {"menu": 11}}
        menu = self.case.answers["call-menu"]
        menu.update(item=item, inControl=True)
        self.case.answers["deployed"]["item"] = item
        self.live.nearby.side_effect = [[], [base.entity(item)], [base.entity(item)]]
        if item == 32:
            menu.update(itemName="FWMB-10K Heavy Repeating Blaster", code="SAWSS")
            self.case.answers["equipped"]["itemName"] = menu["itemName"]
        self.case.answers.pop("landed")
        self.case.answers.pop("field")

    def test_short_hmg(self):
        self.prepare_recording(32)
        marks = []
        result = self.journey(mark=lambda *args: marks.append(args), record_only=True)
        self.assertTrue(result["recordingOnly"] and result["ordinaryObservation"])
        self.assertFalse(result["qualified"])
        self.assertEqual(marks, [(event, "FWMB-10K Heavy Repeating Blaster", 32)
                                 for event in ("identity", "trigger", "effect", "stop")])

    def test_short_clones_hmg(self):
        self.prepare_recording(32)
        self.case.answers["call-menu"]["itemName"] = "DC-15LE Heavy Repeater"
        self.case.answers["equipped"]["itemName"] = "DC-15LE Heavy Repeater"
        marks = []
        self.journey(mark=lambda *args: marks.append(args), record_only=True, mode="clonedivers")
        self.assertEqual(marks[2], ("effect", "DC-15LE Heavy Repeater", 32))

    def test_short_relay(self):
        self.prepare_recording(22)
        result = self.journey(mark=lambda *args: None, record_only=True)
        self.assertTrue(result["recordingOnly"])
        self.live.fire_sample.assert_not_called()

    def test_short_wrong_appearance(self):
        self.prepare_recording(32)
        with self.assertRaisesRegex(RuntimeError, "item name"):
            self.journey(mark=Mock(), record_only=True, mode="clonedivers")
        self.live.dial.assert_not_called()

    def test_short_missing_landing(self):
        self.prepare_recording(22)
        self.case.answers["call-menu"].pop("inControl")
        with self.assertRaisesRegex(RuntimeError, "landed view"):
            self.journey(mark=Mock(), record_only=True)
        self.live.dial.assert_not_called()

    def visual_record(self, *, existing=False, authorize=True):
        self.prepare_recording(32)
        self.live.nearby.side_effect = None
        self.live.nearby.return_value = [base.entity(32)] if existing else []
        self.case.answers["visual-drop"] = dict(item=32, itemName="FWMB-10K Heavy Repeating Blaster",
                                                delivered=True, visualOnly=authorize)
        clock = Mock()
        clock.monotonic.return_value = 0.
        def advance(t):
            clock.monotonic.return_value += t
        clock.sleep.side_effect = advance
        with patch.object(j.ordinary, "time", clock):
            return self.journey(mark=Mock(return_value={}), record_only=True, visual_only_hmg=True)

    def test_no_entity_visual_only(self):
        result = self.visual_record()
        self.assertFalse(result["ordinaryObservation"] or result["qualified"])
        self.assertEqual(result["status"], "visual-only")
        self.assertNotIn("deployment", result)
        self.assertNotIn("deployment", self.case.fixture.before)
        self.live.fire_sample.assert_called_once()
        with self.assertRaisesRegex(RuntimeError, "not a completed"):
            journey_coverage.read(self.case.folder)

    def test_prior_entity_blocks_fallback(self):
        with self.assertRaisesRegex(RuntimeError, "existing matching"):
            self.visual_record(existing=True)
        self.live.fire_sample.assert_not_called()

    def test_visual_only_requires_review(self):
        with self.assertRaisesRegex(RuntimeError, "pickup authorization"):
            self.visual_record(authorize=False)
        self.live.fire_sample.assert_not_called()

    def test_relay_fallback_refused(self):
        self.prepare_recording(22)
        with self.assertRaisesRegex(RuntimeError, "fallback"):
            self.journey(mark=Mock(), record_only=True, visual_only_hmg=True)
        self.live.begin.assert_not_called()

    def test_wrong_held_label(self):
        self.prepare_recording(32)
        self.case.answers["equipped"]["itemName"] = "DC-15LE Heavy Repeater"
        with self.assertRaisesRegex(RuntimeError, "pickup or test action"):
            self.journey(mark=Mock(), record_only=True)
        self.live.fire_sample.assert_not_called()

    def test_short_without_plan(self):
        with self.assertRaisesRegex(RuntimeError, "mission type"):
            self.journey(mark=Mock(), record_only=True)
        self.live.begin.assert_not_called()

    def test_unassisted_observation_and_audio(self):
        marks = []
        result = self.journey(mark=lambda event, name, item: marks.append(event))
        self.assertTrue(result["ordinaryObservation"])
        self.assertFalse(result["qualified"] or result["paymentVerified"])
        self.assertEqual(marks, ["identity", "trigger", "effect", "stop"])
        self.assertEqual(result["restoration"], base.CLEAN)

    def test_coverage_and_frame_tamper(self):
        self.journey()
        matrix = journey_coverage.coverage([self.case.folder])["matrix"]
        self.assertEqual(matrix["empire-d12"]["ordinaryObservations"], 1)
        self.assertEqual(matrix["empire-d12"]["reviewedEnds"], 0)
        self.assertEqual(matrix["clonedivers-d12"]["ordinaryObservations"], 0)
        with self.assertRaisesRegex(RuntimeError, "duplicate session"):
            journey_coverage.coverage([self.case.folder]*2)
        next(self.case.folder.glob("journey-*.png")).write_bytes(b"wrong")
        with self.assertRaisesRegex(RuntimeError, "changed review"):
            journey_coverage.read(self.case.folder)

    def test_series_without_input(self):
        first = True
        def review(path, deadline, check):
            nonlocal first
            req = json.loads(path.read_bytes())
            if first and req["stage"] == "field":
                first = False
                return dict(nonce=req["nonce"], sha256=req["sha256"], action="recapture", frames=3)
            return self.case.review(path, deadline, check)
        self.journey(review)
        self.assertEqual(journey_coverage.read(self.case.folder)["otherStills"], 3)
        self.assertEqual(self.live.input.call_count, 2)

    def test_return_refuses_recordings(self):
        for flags in (dict(record_only=True), dict(mark=Mock()), dict(visual_only_hmg=True)):
            with self.subTest(flags=flags), self.assertRaisesRegex(RuntimeError, "separate ordinary"):
                self.journey(review_ship_return=True, **flags)
        self.live.input.assert_not_called()

    def test_return_refuses_early_observation(self):
        with patch("ordinary_return.review_after_end") as action:
            with self.assertRaisesRegex(RuntimeError, "reviewed debrief"):
                self.journey(review_ship_return=True)
            action.assert_not_called()

    def test_diagnostic_rejected(self):
        self.case.fixture.manifest["missions"] = [{"started": True}]
        with self.assertRaisesRegex(RuntimeError, "diagnostic"):
            self.journey()
        self.live.input.assert_not_called()

    def test_failure_after_observation(self):
        self.case.fixture.after["settingsRestored"] = False
        with self.assertRaisesRegex(RuntimeError, "cleanup"):
            self.journey()
        self.assertFalse(json.loads((self.case.folder/"journey.json").read_bytes())["ordinaryObservation"])

    def test_no_input_after_focus_lost(self):
        def review(path, deadline, check):
            req = json.loads(path.read_bytes())
            if req["stage"] == "field":
                self.live.inputs.foreground.side_effect = RuntimeError("lost focus")
                return dict(nonce=req["nonce"], sha256=req["sha256"], action="input",
                            input={"keys": ["E"]}, observed="fixture")
            return self.case.review(path, deadline, check)
        with self.assertRaisesRegex(RuntimeError, "lost focus"):
            self.journey(review)
        self.assertEqual(self.live.input.call_count, 2)  # carousel and loadout only

    def test_last_step_and_failure_result(self):
        def review(path, deadline, check):
            req = json.loads(path.read_bytes())
            if req["stage"] == "field":
                return dict(nonce=req["nonce"], sha256=req["sha256"], action="input",
                            input={"keys": ["W"]}, observed="fixture", lastStep=True)
            return self.case.review(path, deadline, check)

        def action(data, check):
            if data.get("keys") == ["W"]:
                check()
                event = dict(path=op.END, method="POST", outcome=op.OUTCOMES[op.END], status=200,
                             authorization="session_known", mode="LocalSession")
                with self.path.open("a") as f:
                    print(json.dumps(event), file=f)
        self.live.input.side_effect = action
        mission = dict(start=self.start, state="ended", planetIndex=100, territoryIndex=263,
                       difficulty=12, race=3, missionId="id", cap=True, missionSuccess=False, extracted=0,
                       retries=[], afterEnd=[], sameRoster=True, extractionOfStarters=0, objectives=[])
        with patch("operation_lifecycle.assess", return_value=dict(missions=[mission])):
            result = self.journey(review)
        self.assertFalse(result["backend"]["missionSuccess"] or result["qualified"])
        self.assertFalse(result["reviewShipReturn"])
        self.assertNotIn("shipReturn", result)
        self.assertEqual(self.live.input.call_count, 3)
        reviewed = journey_coverage.coverage([self.case.folder])["matrix"]["empire-d12"]
        self.assertEqual(reviewed["reviewedEnds"], 1)
        self.assertEqual(reviewed["successfulWithStarterExtraction"], 0)
        data = self.case.folder/"journey.json"
        stored = json.loads(data.read_bytes())
        stored["backend"].update(missionSuccess=True, extracted=1)
        data.write_text(json.dumps(stored))
        with self.assertRaisesRegex(RuntimeError, "debrief differs"):
            journey_coverage.read(self.case.folder)

    def test_changed_trace(self):
        for route in (op.ABANDON, op.START):
            self.path.write_text(json.dumps(dict(path=route))+"\n")
            with self.assertRaisesRegex(RuntimeError, "changed or abandoned"):
                j.end_seen(self.path, b"", self.path.stat().st_ino)


if __name__ == "__main__":
    unittest.main()
