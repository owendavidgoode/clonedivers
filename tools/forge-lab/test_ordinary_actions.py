"""Offline ordinary action contract. No live keyboard, process or session access."""
from contextlib import nullcontext
import json
from pathlib import Path
from types import SimpleNamespace
import tempfile
import unittest
from unittest.mock import Mock, patch

import ordinary_actions as oa
from ordinary_windows import Windows, checked_action, foreground_input, require_private, verify_pointer

SLOTS = [107, 32, 22, 121]
CLEAN = dict(sessionClean=True, profilesRestored=True, settingsRestored=True, guardAssistedQuit=False)


def manifest(folder):
    return dict(pid=11, created=98, profile='clonedivers-armory', preset='private', target='hellforge',
                privacy='invite', agent=True, condition='mods', session='a', run=str(folder),
                hellforge_run=str(folder/'server'), facts={'build': oa.BUILD})


class Fixture:
    def __init__(self, folder):
        self.folder = folder
        self.manifest = manifest(folder)
        self.restoration = {}
        self.after = CLEAN.copy()

    def __enter__(self):
        return object(), self.manifest

    def __exit__(self, *_):
        self.before = json.loads((self.folder/'ordinary-case.json').read_text())
        self.restoration.update(self.after)


def entity(item):
    return dict(resource=oa.ITEMS[item][1], entity=543, distance=2.0, position=[1, 2, 3])


class CaseTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)/'case'
        self.fixture = Fixture(self.folder)
        self.plan = {'difficulty': 12, 'item': 22, 'slots': SLOTS}
        self.guard = Mock(return_value=True)
        self.live = Mock()
        self.live.capture.side_effect = lambda path, **kw: path.write_bytes(b'frame')
        self.live.fixture.return_value = dict(mission=263, difficulty=12, mission_type=84)
        self.live.ready.return_value = dict(outcome='mission_started')
        self.live.landing.return_value = 4
        self.live.nearby.side_effect = [[], [entity(22)], [entity(22)]]
        self.live.dial.side_effect = lambda code, check, trigger: trigger() if trigger else None
        self.live.fire_sample.side_effect = lambda check, trigger, effect: (trigger(), effect())
        self.pending_inputs = {'carousel', 'loadout'}
        self.answers = {
            'ship': dict(onShip=True),
            'carousel': dict(ordinary=True, difficulty=12),
            'drop-zone': dict(valid=True, cursorVisible=True, confirm={'keys': ['ENTER']}),
            'loadout': dict(dropConfirmed=True, fourVisible=True, slots=SLOTS),
            'landed': dict(inControl=True),
            'call-menu': dict(item=22, available=True, code='SSADAD', itemName=oa.ITEMS[22][0]),
            'deployed': dict(item=22, entity=543, delivered=True),
            'objective': dict(objectiveVisible=True),
            'equipped': dict(equipped=True, item=32, fireApproved=True, itemName="DC-15LE Heavy Repeater"),
            'effect': dict(fired=True)
        }

    def review(self, path, deadline, check):
        req = json.loads(path.read_text())
        answer = dict(action='accept', observed='fixture-only', **self.answers[req['stage']])
        if req['stage'] in self.pending_inputs:
            self.pending_inputs.remove(req['stage'])
            answer = dict(action='input', input={'keys':['ENTER']})
        oa.submit(self.folder, req['nonce'], answer)
        with self.assertRaises(FileExistsError):
            oa.submit(self.folder, req['nonce'], answer)
        return oa.file_review(path, deadline, check)

    def execute(self, mark=None):
        with patch.object(oa, 'verify_harness', return_value={'pin': 'test'}):
            return oa._run(self.fixture, self.plan, self.folder, self.guard, self.review, 10,
                           lambda *_: nullcontext(self.live), None, mark)

    def reject(self, reason):
        with self.assertRaisesRegex(Exception, reason):
            self.execute()
        receipt = json.loads((self.folder/'ordinary-case.json').read_text())
        self.assertFalse(receipt['qualified'])
        self.assertEqual(receipt['status'], 'failed')
        self.assertTrue(json.loads((self.folder/'pending.json').read_text())['closed'])
        return receipt

    def test_audio_view_only_allows_reviewed_pitch_and_fresh_menu(self):
        original = self.review
        seen = []

        def adjust(path, deadline, check):
            req = json.loads(path.read_text())
            if req["stage"] == "call-menu":
                seen.append(req["nonce"])
                self.assertTrue(req["context"]["reviewCamera"])
                if len(seen) <= 2:
                    moves = [{"dx":-1150,"dy":900}, {"dy":360}]
                    oa.submit(self.folder, req["nonce"], dict(action="input", observed="rock obscures ground",
                                                             input=moves[len(seen)-1]))
                    return oa.file_review(path, deadline, check)
            return original(path, deadline, check)

        self.review = adjust
        self.assertTrue(self.execute(Mock(return_value={}))["qualified"])
        self.assertEqual(len(set(seen)), 3)
        self.assertEqual(self.live.input.call_args_list[-2].args[0], {"dx":-1150,"dy":900})
        self.assertEqual(self.live.input.call_args.args[0], {"dy":360})

    def test_menu_rejects_overlong_pan(self):
        original = self.review

        def adjust(path, deadline, check):
            req = json.loads(path.read_text())
            if req["stage"] == "call-menu":
                oa.submit(self.folder, req["nonce"], dict(action="input", observed="rock", input=move))
                return oa.file_review(path, deadline, check)
            return original(path, deadline, check)

        self.review = adjust
        move = {"dx":1201}
        with self.assertRaisesRegex(RuntimeError, "only a reviewed camera"):
            self.execute(Mock(return_value={}))
        self.live.dial.assert_not_called()

    def test_menu_rejects_unreviewed_input_even_with_audio(self):
        self.pending_inputs.add("call-menu")
        with self.assertRaisesRegex(RuntimeError, "only a reviewed camera"):
            self.execute(Mock(return_value={}))
        self.live.dial.assert_not_called()

    def test_menu_forbids_input_when_audio_disabled(self):
        self.pending_inputs.add("call-menu")
        self.reject("input forbidden")

    def test_stop_delivered_to_waiting_case_and_restored(self):
        def stop(path, deadline, check):
            packet = json.loads(path.read_text())
            oa.submit(self.folder, packet["nonce"], {"action":"stop", "observed":"no current fixture"})
            return oa.file_review(path, deadline, check)

        self.review = stop
        result = self.reject("reviewer stopped case")
        self.assertEqual(result["restoration"], CLEAN)
        self.live.input.assert_not_called()
        self.live.ready.assert_not_called()

    def test_relay_only_after_restoration(self):
        mark = Mock(return_value={})
        result = self.execute(mark)
        self.assertEqual(result['deployment']['item'], 22)
        self.assertTrue(result['qualified'])
        self.assertFalse(self.fixture.before['qualified'])
        self.assertEqual([args[0][0] for args in mark.call_args_list], ['identity','trigger','effect','stop'])

    def test_repeater(self):
        self.plan['item'] = 32
        self.answers['call-menu'].update(item=32, code='SAWSS', itemName='DC-15LE Heavy Repeater')
        self.answers['deployed']['item'] = 32
        self.live.nearby.side_effect = [[], [entity(32)], [entity(32)]]
        self.assertEqual(self.execute(Mock(return_value={}))['deployment']['item'], 32)
        self.live.fire_sample.assert_called_once()

    def test_objective_without_special_item(self):
        self.plan = {'difficulty': 11}
        self.answers['carousel']['difficulty'] = 11
        result = self.execute()
        self.assertEqual(result['stage'], 'objective')
        self.assertFalse(result['successfulMissionCompletionClaimed'])
        self.live.dial.assert_not_called()

    def test_skipped_carousel(self):
        self.pending_inputs.clear()
        self.reject('missing ordinary reviewed input for carousel')
        self.live.fixture.assert_not_called()

    def test_empty_slots(self):
        self.answers['loadout']['slots'] = {}
        self.reject('four distinct')
        self.live.ready.assert_not_called()

    def test_invalid_drop(self):
        self.answers['drop-zone']['valid'] = False
        self.reject('invalid zone')
        self.live.confirm_zone.assert_not_called()

    def test_wrong_shield(self):
        self.answers['loadout']['slots'] = [107,32,22,43]
        self.reject('personal shield')
        self.live.ready.assert_not_called()

    def test_wrong_sequence(self):
        self.answers['call-menu']['code'] = 'SWADAD'
        self.reject('wrong FX')
        self.live.dial.assert_not_called()

    def test_changed_deployment(self):
        self.live.nearby.side_effect = [[], [entity(22)], [entity(32)]]
        self.reject('disappeared')

    def test_helper_exception(self):
        self.live.dial.side_effect = NameError("name 'chosen' is not defined")
        self.assertEqual(self.reject('chosen')['restoration'], CLEAN)
        self.assertIn('chosen', self.fixture.before['observationError'])

    def test_missing_start(self):
        self.live.ready.side_effect = TimeoutError('no start')
        self.reject('no start')
        self.live.landing.assert_not_called()

    def test_guarded_quit_separate(self):
        self.fixture.after['guardAssistedQuit'] = True
        self.assertTrue(self.reject('unassisted')['observationComplete'])

    def test_cleanup_failure(self):
        self.fixture.after['profilesRestored'] = False
        self.reject('cleanup')

    def test_interruption(self):
        self.guard.side_effect = [True, False]
        self.assertEqual(self.reject('pause')['restoration'], CLEAN)
        self.live.capture.assert_not_called()

    def test_review_timeout(self):
        self.review = lambda path, _, check: oa.file_review(path, 0, check)
        self.assertEqual(self.reject('review timeout')['restoration'], CLEAN)

    def test_unbound(self):
        self.review = lambda *_: dict(action='accept')
        self.reject('unbound')

    def test_diagnostic(self):
        self.fixture.manifest['missions'] = [{}]
        self.reject('diagnostic')
        self.live.begin.assert_not_called()


class BoundaryTests(unittest.TestCase):
    def test_physical_pointer_must_hit_the_unobscured_game_client(self):
        user = Mock()
        user.WindowFromPoint.return_value = 2
        pos = [-700, 132]
        def set_point(p, x, y):
            p._obj.x, p._obj.y = x, y
            return True
        def rect(h, r):
            r._obj.right, r._obj.bottom = 1280, 720
            return True
        user.GetClientRect.side_effect = rect
        user.GetCursorPos.side_effect = lambda p: set_point(p, *pos)
        user.ClientToScreen.side_effect = lambda h, p: set_point(p, p._obj.x-800, p._obj.y+32)
        user.ScreenToClient.side_effect = lambda h, p: set_point(p, p._obj.x+800, p._obj.y-32)
        verify_pointer(user, 2, expected=[100, 100])
        verify_pointer(user, 2, destination=(0, 0))
        verify_pointer(user, 2, destination=(1279, 719))
        for point in ((-1, 0), (0, -1), (0, 720), (1280, 719)):
            with self.assertRaisesRegex(RuntimeError, 'outside QA client'):
                verify_pointer(user, 2, destination=point)
        with self.assertRaisesRegex(RuntimeError, 'moved'):
            verify_pointer(user, 2, expected=[101, 100])
        for wrong in (None, 1):
            user.WindowFromPoint.return_value = wrong
            with self.assertRaisesRegex(RuntimeError, 'does not target'):
                verify_pointer(user, 2)
        user.WindowFromPoint.return_value = 2
        user.GetCursorPos.side_effect = lambda _: False
        with self.assertRaisesRegex(RuntimeError, 'cannot check'):
            verify_pointer(user, 2)
        user.SetCursorPos.assert_not_called()
        user.SendInput.assert_not_called()

    def test_hmg_delivery_is_its_unique_rack(self):
        rack = dict(entity(32), resource='0fd8b759412815dd')
        pickup = dict(entity(32), resource='2152d5147b0ac418', entity=44)
        self.assertIsNone(oa.new_entity([], [pickup], 32))
        self.assertIsNone(oa.new_entity([rack], [rack, pickup], 32))
        self.assertIsNone(oa.new_entity([], [rack], 22))
        self.assertEqual(oa.new_entity([], [pickup, rack], 32), rack)
        with self.assertRaisesRegex(RuntimeError, 'ambiguous'):
            oa.new_entity([], [rack, dict(rack, entity=45)], 32)
        with self.assertRaisesRegex(RuntimeError, 'invalid'):
            oa.new_entity([], [dict(rack, distance=80)], 32)

    def test_wrong_and_old_entity(self):
        self.assertIsNone(oa.new_entity([entity(22)], [entity(22)], 22))
        self.assertIsNone(oa.new_entity([], [entity(32)], 22))
        with self.assertRaisesRegex(RuntimeError, 'ambiguous'):
            oa.new_entity([], [entity(22), dict(entity(22), entity=567)], 22)

    def test_invalid_keys_and_mouse(self):
        for action in [{'keys':['ALT']}, {'keys':['SHIFT','TAB']}, {'keys':['B']}, {'keys':['X']},
                       {'keys':['W'],'seconds':float('nan')}, {'click': [100,0]}, {'wheel': 13}]:
            with self.assertRaises(RuntimeError):
                checked_action(action, ['SHIFT','TAB','ALT','B','W'], [100,100])

    def test_private(self):
        with self.assertRaisesRegex(RuntimeError, 'invite'):
            require_private(manifest(Path('.')), {'privacy': 1})

    def test_ship_or_death(self):
        live = Windows(None, {}, None)
        live.controls = Mock()
        for state, life, ids in [(3,3,SLOTS), (4,1,SLOTS), (4,3,{}), (4,3,SLOTS[::-1])]:
            live.controls.call.return_value = dict(state=state, life=life, avatar=4, stratagems=ids)
            with self.assertRaises(RuntimeError):
                live.inspect(4, SLOTS, 4)

    def test_transition(self):
        live = Windows(None, {}, None)
        live.qa, live.driver = Mock(), Mock()
        live.boundary = lambda: {'state':4}
        live.driver.view.return_value = {'mission_type': 4, 'control': {'avatar': 6}}
        for avatar, level in [(5,4),(6,7)]:
            live.runtime_type = level
            with self.assertRaisesRegex(RuntimeError, 'avatar or level'):
                live.check('objective', {'mission_type': level}, avatar, SLOTS)

    def test_different_catalogue_and_runtime_types(self):
        live = Windows(None, {}, None)
        live.qa, live.driver, live.controls = Mock(), Mock(), Mock()
        live.boundary = lambda: {'state': 4}
        live.driver.view.return_value = {'mission_type': 2, 'control': {'avatar': 6}}
        live.controls.call.return_value = dict(state=4, life=3, avatar=6, stratagems=SLOTS)
        with patch('ordinary_windows.time.sleep'):
            avatar = live.landing(lambda: None, oa.time.monotonic()+5, SLOTS)
        live.check('objective', {'mission_type': 125}, avatar, SLOTS)
        self.assertEqual(live.runtime_type, 2)

    def test_diagnostic_log(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            live = Windows(None, manifest(p), None)
            (p/'controls.jsonl').write_text(json.dumps(dict(revision=oa.CONTROLS, action='loadout')))
            with self.assertRaisesRegex(RuntimeError, 'diagnostic'):
                live.audit_controls()


class PinnedAdapterTests(unittest.TestCase):
    def setUp(self):
        import mission_driver as driver
        self.driver = driver
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.trace = self.folder/'backend/requests.jsonl'
        self.trace.parent.mkdir()
        self.trace.write_bytes(b'{}\n')

    def start(self, **fields):
        return dict(dict(path='/Operation/Mission/Start', method='POST', status=200,
                         authorization='session_known', mode='LocalSession',
                         outcome='mission_started', timeUtc=oa.utc()), **fields)

    def append(self, row):
        with self.trace.open('ab') as f:
            f.write(json.dumps(row).encode()+b'\n')

    def test_fresh_ready_observation(self):
        self.append(self.start())
        sent = []
        def press(keys, seconds, before_send):
            self.assertEqual(keys, ('B',))
            before_send(seconds)
            sent.append(self.trace.stat().st_size)
            self.append(self.start())
        result = self.driver.qa.ordinary_ready(dict(hellforge_run=self.folder, run=self.folder),
                                              inputs=SimpleNamespace(perform=press), check=lambda _: None)
        self.assertEqual(sent, [result[2].accepted['readyOffset']])

    def test_no_new_start(self):
        self.append(self.start())
        self.assertIsNone(self.driver.MissionTrace(self.trace).read())

    def test_duplicate_and_ended(self):
        for path in ('/Operation/Mission/Start','/Operation/Mission/end'):
            cursor = self.driver.MissionTrace(self.trace)
            self.append(self.start())
            self.assertIsNotNone(cursor.read())
            self.append(self.start(path=path))
            with self.assertRaises(RuntimeError):
                cursor.read()

    def test_stale_invalid_and_replaced(self):
        for wrong in [dict(authorization='unknown'), dict(method='GET'), dict(status=500),
                      dict(mode='Remote'), dict(timeUtc='2000-01-01T00:00:00Z')]:
            cursor = self.driver.MissionTrace(self.trace)
            self.append(self.start(**wrong))
            with self.assertRaises(RuntimeError):
                cursor.read()
        cursor = self.driver.MissionTrace(self.trace)
        self.trace.write_bytes(b'{}\n')
        with self.assertRaisesRegex(RuntimeError, 'truncated'):
            cursor.read()
        self.trace.write_bytes(b'{')
        with self.assertRaisesRegex(RuntimeError, 'incomplete'):
            self.driver.MissionTrace(self.trace)

    def test_refuse_off_window_mouse_before_dispatch_but_always_release(self):
        from hd2h import player_input, winapi
        raw = Mock()
        raw.GetForegroundWindow.return_value = 2
        raw.GetWindowThreadProcessId.side_effect = lambda hwnd, out: setattr(out._obj, 'value', 11)
        def init(self, m):
            self.user, self.manifest, self.window = raw, m, 2
        sent = []
        with patch.object(player_input.PlayerInput, '__init__', init), \
                patch.object(player_input.PlayerInput, '_send', lambda _, event: sent.append(event)), \
                patch.object(winapi, 'Process') as process, \
                patch('ordinary_windows.verify_pointer', side_effect=RuntimeError('outside')) as hit:
            proc = process.return_value.__enter__.return_value
            proc.creation_time.return_value = 98
            inputs = foreground_input(manifest(self.folder), lambda: True)
            for side in ('left', 'right'):
                with self.assertRaisesRegex(RuntimeError, 'outside'):
                    inputs.perform(mouse=side)
            with self.assertRaisesRegex(RuntimeError, 'outside'):
                inputs.scroll(1)
            self.assertFalse(sent)
            for flag in (4, 16):
                inputs._send(player_input.Input(0, player_input.Payload(mouse=player_input.Mouse(0, 0, 0, flag, 0, 0))))
            self.assertEqual(hit.call_count, 3)
            self.assertEqual([value.payload.mouse.flags for value in sent], [4, 16])
            raw.SetForegroundWindow.assert_not_called()

    def test_focus_loss_pid_reuse_and_guard_during_hold(self):
        # Replace every external seam before constructing the adapter.
        from hd2h import player_input, winapi
        raw = Mock()
        raw.GetForegroundWindow.return_value = 1
        raw.MapVirtualKeyW.side_effect = lambda vk, _: vk
        raw.GetWindowThreadProcessId.side_effect = lambda hwnd, out: setattr(out._obj, 'value', 11)
        def init(self, m):
            self.user, self.manifest, self.window = raw, m, 2
        sent = []
        interrupted = lambda: len(sent) == 0
        with patch.object(player_input.PlayerInput, '__init__', init), \
                patch.object(player_input.PlayerInput, '_send', lambda _, event: sent.append(event)), \
                patch.object(winapi, 'Process') as process:
            proc = process.return_value.__enter__.return_value
            inputs = foreground_input(manifest(self.folder), interrupted)
            with self.assertRaisesRegex(RuntimeError, 'lost focus'):
                inputs.perform(keys=('W',))
            raw.GetForegroundWindow.return_value = 2
            proc.creation_time.return_value = 97
            with self.assertRaisesRegex(RuntimeError, 'PID reused'):
                inputs.perform(keys=('W',))
            self.assertFalse(sent)
            proc.creation_time.return_value = 98
            with self.assertRaisesRegex(RuntimeError, 'interruption'):
                inputs.perform(keys=('W',))
            self.assertEqual(len(sent), 2)
            self.assertEqual(sent[-1].payload.key.flags & 2, 2)
            raw.SetForegroundWindow.assert_not_called()

class MenuNavigationTests(unittest.TestCase):
    def setUp(self):
        self.host = Mock()
        self.host.driver.probe.board.return_value = dict(ready=True, host=True, op_array_planet=70,
                                                        sel_difficulty=11, sel_mission=3, sel_op=0, sel_planet=70)
        self.host.driver.catalogue.return_value = [
            dict(planet=70, mission=i, mission_type=40+i, operation_index=0) for i in (2,3)]
        self.plan = dict(planet=70, mission_type=43, difficulty=11)
        self.menu = dict(menu=11, popup=0, transition=0)
        self.host.menu_identity.return_value = self.menu

    def test_focus_required(self):
        details = Windows.navigation(self.host, "carousel", dict(self.plan, planet=68))
        self.assertNotIn("candidates", details)
        self.host.driver.catalogue.assert_not_called()
        self.assertEqual(Windows.navigation(self.host, "carousel", self.plan)["candidates"],
                         self.host.driver.catalogue.return_value[1:])

    def test_type_is_binding(self):
        with self.assertRaisesRegex(RuntimeError, "selected mission"):
            Windows.fixture(self.host, dict(self.plan, mission_type=42))
        self.assertEqual(Windows.fixture(self.host, self.plan)["mission_type"], 43)

    def taps(self, arrow="RIGHT", count=3):
        Windows.arrow_sequence(self.host, {"arrow": arrow, "count": count}, "carousel",
                               {"view": self.menu}, Mock())

    def test_bounded(self):
        self.taps()
        self.assertEqual(self.host.input.call_count, 3)
        for args in [("ENTER", 1), ("DOWN", 5), ("DOWN", True)]:
            with self.assertRaises(RuntimeError):
                self.taps(*args)
        self.assertEqual(self.host.input.call_count, 3)

    def test_stop_on_menu_change(self):
        self.host.menu_identity.side_effect = [self.menu, dict(self.menu, popup=1)]
        with self.assertRaisesRegex(RuntimeError, "screen changed"):
            self.taps()
        self.assertEqual(self.host.input.call_count, 1)
