"""Regression tests for aiming before firing and preserving failed-run evidence."""
import math
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import mission_driver as driver


class Aiming(unittest.TestCase):
    def setUp(self):
        # Unit boundary fixtures without a live adapter use a stable empty identity.
        active = mock.patch.object(driver.qa, 'active', return_value={})
        active.start()
        self.addCleanup(active.stop)

    def test_slow_input_focus_rechecks_boundary_before_sending(self):
        for cause in ('deadline', 'mission-end'):
            with self.subTest(cause=cause), tempfile.TemporaryDirectory() as temp:
                clock, ended, sent = [0.0], [False], []
                raw = object.__new__(driver.PlayerInput)
                raw.manifest, raw.window = {'run': temp}, 7
                raw.user = mock.Mock()
                raw.user.MapVirtualKeyW.side_effect = lambda vk, _: vk
                raw.user.GetForegroundWindow.return_value = 7
                raw._send = sent.append
                def focus():
                    if cause == 'deadline':
                        clock[0] = 2.0
                    else:
                        ended[0] = True
                raw._focus = focus
                def sleep(seconds):
                    clock[0] += seconds
                with mock.patch.object(driver.time, 'monotonic', side_effect=lambda: clock[0]), \
                     mock.patch.object(driver.time, 'sleep', side_effect=sleep), \
                     mock.patch.object(driver, 'mission_ended', side_effect=lambda _: ended[0]):
                    guarded = driver._DriveBoundary(mock.Mock(), raw, {}, 1.0, {'status': 'timeout'})
                    try:
                        guarded.perform(keys=('W',), seconds=.1)
                    except driver._DriveStopped:
                        pass
                self.assertEqual(sent, [], 'No gameplay input after focus consumed approval')

    def test_recovery_cannot_vault_when_alignment_consumes_remaining_budget(self):
        clock = [0.0]
        result = {'status': 'timeout'}
        raw = mock.Mock()
        raw.perform.side_effect = lambda **kw: clock.__setitem__(0, clock[0] + kw['seconds'] + .15)
        faces = [0.0, 1.0]
        def face(*args):
            clock[0] += faces.pop(0)
            return True
        with mock.patch.object(driver.time, 'monotonic', side_effect=lambda: clock[0]), \
             mock.patch.object(driver, 'mission_ended', return_value=False), \
             mock.patch.object(driver, 'face_waypoint', side_effect=face):
            guarded = driver._DriveBoundary(mock.Mock(), raw, {}, 4.0, result)
            with self.assertRaises(driver._DriveStopped):
                driver.recover_waypoint(guarded, guarded, 10, 20, 'D')
        self.assertEqual(raw.perform.call_count, 1)
        self.assertEqual(raw.perform.call_args.kwargs['keys'], ('D', 'SHIFT'))
        self.assertEqual(result['status'], 'timeout')

    def test_guard_reserves_full_fire_sequence_and_allows_with_budget(self):
        clock = [0.0]
        raw = mock.Mock()
        with mock.patch.object(driver.time, 'monotonic', side_effect=lambda: clock[0]), \
             mock.patch.object(driver, 'mission_ended', return_value=False):
            guarded = driver._DriveBoundary(mock.Mock(), raw, {}, 3.0, {'status': 'timeout'})
            guarded.fire(seconds=1.1)
            raw.fire.assert_called_once_with(seconds=1.1, before_send=guarded.check)
            raw.reset_mock()
            clock[0] = 1.7
            with self.assertRaises(driver._DriveStopped):
                guarded.fire(seconds=1.1)
            raw.fire.assert_not_called()

    def test_slow_backend_boundary_read_cannot_authorize_late_input(self):
        clock = [0.0]
        raw = mock.Mock()
        def read_end(_):
            clock[0] = 4.0
            return False
        with mock.patch.object(driver.time, 'monotonic', side_effect=lambda: clock[0]), \
             mock.patch.object(driver, 'mission_ended', side_effect=read_end):
            guarded = driver._DriveBoundary(mock.Mock(), raw, {}, 3.0, {'status': 'timeout'})
            with self.assertRaises(driver._DriveStopped):
                guarded.perform(keys=('W',), seconds=.7)
            raw.perform.assert_not_called()

    def test_slow_tactical_read_cannot_send_input_after_drive_deadline(self):
        clock = [0.0]
        def observe(*args):
            clock[0] = 2.0
            return {'ready': True, 'position': [0, 20, 0],
                    'health': {'current': 100, 'maximum': 100}}
        with tempfile.TemporaryDirectory() as temp, \
             mock.patch.object(driver.qa, 'active', return_value={'run': temp}), \
             mock.patch.object(driver, 'PlayerInput') as inputs, \
             mock.patch.object(driver, 'Controls') as controls, \
             mock.patch.object(driver, 'mission_ended', return_value=False), \
             mock.patch.object(driver.time, 'monotonic', side_effect=lambda: clock[0]), \
             mock.patch.object(driver, 'face_waypoint', return_value=True):
            controls.return_value.call.side_effect = observe
            result = driver._drive(0, 0, 1, 'slow-read')
            self.assertEqual(result['status'], 'timeout')
            inputs.return_value.perform.assert_not_called()
            inputs.return_value.fire.assert_not_called()

    def test_mission_end_during_aiming_prevents_fire(self):
        clock = [0.0]
        ended = [False]
        def observe(*args):
            clock[0] += 3
            return {'ready': True, 'position': [0, 20, 0],
                    'health': {'current': 100, 'maximum': 100},
                    'targets': [{'position': [1, 20, 0], 'distance': 1,
                                 'health': {'current': 100, 'maximum': 100, 'life': 0}}]}
        def align(*args):
            ended[0] = True
            return True
        with tempfile.TemporaryDirectory() as temp, \
             mock.patch.object(driver.qa, 'active', return_value={'run': temp}), \
             mock.patch.object(driver, 'PlayerInput') as inputs, \
             mock.patch.object(driver, 'Controls') as controls, \
             mock.patch.object(driver, 'mission_ended', side_effect=lambda _: ended[0]), \
             mock.patch.object(driver.time, 'monotonic', side_effect=lambda: clock[0]), \
             mock.patch.object(driver, 'aim_at', side_effect=align):
            controls.return_value.call.side_effect = observe
            result = driver._drive(0, 0, 10, 'end-during-aim')
            self.assertEqual(result['status'], 'mission-ended')
            inputs.return_value.perform.assert_not_called()
            inputs.return_value.fire.assert_not_called()

    def run_simulated_drive(self, views, *, travel=False, aim=True, tick=3):
        clock = 0.0
        def observe(*args):
            nonlocal clock
            clock += tick
            return views.pop(0) if views else {'ready': True, 'position': [0, 0, 0],
                                             'health': {'current': 100, 'maximum': 100}}
        with tempfile.TemporaryDirectory() as temp, \
             mock.patch.object(driver.qa, 'active', return_value={'run': temp}), \
             mock.patch.object(driver, 'PlayerInput') as inputs, \
             mock.patch.object(driver, 'Controls') as controls, \
             mock.patch.object(driver, 'mission_ended', return_value=False), \
             mock.patch.object(driver.time, 'monotonic', side_effect=lambda: clock), \
             mock.patch.object(driver.time, 'sleep'), \
             mock.patch.object(driver, 'aim_at', return_value=aim) as aiming, \
             mock.patch.object(driver, 'face_waypoint', return_value=True), \
             mock.patch.object(driver, 'recover_waypoint', return_value=True) as recovery:
            controls.return_value.call.side_effect = observe
            result = driver._drive(0, 0, 60, 'simulation', travel=travel)
            return result, inputs.return_value, recovery.call_count, aiming.call_count

    def test_failed_aiming_allows_movement_on_next_tick(self):
        view = {'ready': True, 'position': [0, 20, 0],
                'health': {'current': 100, 'maximum': 100},
                'targets': [{'position': [5, 20, 0], 'distance': 5,
                             'health': {'current': 100, 'maximum': 100, 'life': 0}}]}
        result, inputs, _, attempts = self.run_simulated_drive([view]*10, aim=False, tick=.5)
        self.assertEqual(result['status'], 'arrived')
        self.assertEqual(attempts, 1)
        inputs.fire.assert_not_called()
        self.assertTrue(any(c.kwargs.get('keys') == ('W', 'SHIFT')
                            for c in inputs.perform.call_args_list))

    def test_respawn_resets_distance_baseline_while_new_avatar_makes_progress(self):
        def view(distance):
            return {'ready': True, 'position': [0, distance, 0],
                    'health': {'current': 100, 'maximum': 100}}
        result, _, recoveries, _ = self.run_simulated_drive(
            [view(10), {'ready': False}, *[view(d) for d in (100, 90, 80, 70, 60)]],
            travel=True)
        self.assertEqual(result['status'], 'arrived')
        self.assertEqual(recoveries, 0)

    def test_recovery_faces_waypoint_before_each_movement(self):
        controls, inputs = mock.Mock(), mock.Mock()
        events = []
        inputs.perform.side_effect = lambda **kw: events.append(kw['keys'])
        def face(*args):
            events.append('face')
            return True
        with mock.patch.object(driver, 'face_waypoint', side_effect=face):
            self.assertTrue(driver.recover_waypoint(controls, inputs, 10, 20, 'D'))
        self.assertEqual(events, ['face', ('D', 'SHIFT'), 'face', ('W', 'SPACE')])

    def test_recovery_does_not_move_after_failed_alignment_or_lost_control(self):
        for alignment, expected in [([False], 0), ([True, False], 1)]:
            with self.subTest(alignment=alignment):
                controls, inputs = mock.Mock(), mock.Mock()
                with mock.patch.object(driver, 'face_waypoint', side_effect=alignment):
                    self.assertFalse(driver.recover_waypoint(controls, inputs, 10, 20, 'A'))
                self.assertEqual(inputs.perform.call_count, expected)

    def test_combat_skips_depleted_or_unsigned_health_before_live_target(self):
        def target(entity, current, maximum=130, life=0, distance=10):
            return {'entity': entity, 'distance': distance,
                    'health': {'current': current, 'maximum': maximum, 'life': life}}
        live = target(8, 100)
        bad = [target(1, 4294967245, life=1), target(2, -51, life=1),
               target(3, 0), target(4, 100, life=2), target(5, 100, maximum=-1),
               target(6, 100, distance=40), target(7, 100, maximum=800)]
        self.assertIs(driver.select_combat_target(bad+[live]), live)
        self.assertIsNone(driver.select_combat_target(bad))
        downed = target(9, 10, life=1)
        self.assertIs(driver.select_combat_target([downed]), downed)

    def test_extraction_approach_follows_console_facing(self):
        landmark = {'resource': 'acc611541cd839db', 'position': [12, -30, 8],
                    'forward': [1, 0, 0]}
        self.assertEqual(driver.terminal_approach(landmark), (14, -30))
        landmark['forward'] = [0, -1, 0]
        self.assertEqual(driver.terminal_approach(landmark), (12, -32))
        landmark['resource'] = 'support-pod'
        with self.assertRaises(ValueError):
            driver.terminal_approach(landmark)

    def test_extraction_rejects_invalid_pose(self):
        for facing in ([0, 0, 0], [float('nan'), 1, 0], [100, 0, 0]):
            with self.subTest(facing=facing), self.assertRaises(ValueError):
                driver.terminal_approach({'resource': 'acc611541cd839db',
                                         'position': [0, 0, 0], 'forward': facing})

    def test_backend_end_stops_inputs_until_a_new_accepted_start(self):
        with tempfile.TemporaryDirectory() as temp:
            trace = Path(temp)/'backend/requests.jsonl'
            trace.parent.mkdir()
            events = [dict(path='/Operation/Mission/Start', status=200),
                      dict(path='/Operation/Mission/end', status=200)]
            def write():
                trace.write_text('\n'.join(json.dumps(e) for e in events)+'\n{', encoding='utf-8')
            write()
            self.assertTrue(driver.mission_ended({'hellforge_run':temp}))
            events.append(dict(path='/Operation/Mission/Start', status=500))
            write()
            self.assertTrue(driver.mission_ended({'hellforge_run':temp}))
            events.append(dict(path='/Operation/Mission/Start', status=200))
            write()
            self.assertFalse(driver.mission_ended({'hellforge_run':temp}))

    def test_navigation_uses_avatar_position_not_camera_parallax(self):
        controls, inputs = mock.Mock(), mock.Mock()
        controls.call.return_value = {'ready': True, 'position': [0, 0, 0],
            'camera': {'position': [3, -4, 2], 'forward': [0, 1, 0]}}
        self.assertTrue(driver.face_waypoint(controls, inputs, 0, 1))
        inputs.perform.assert_not_called()

    def test_navigation_refuses_movement_after_unfinished_turn(self):
        controls, inputs = mock.Mock(), mock.Mock()
        controls.call.return_value = {'ready': True, 'position': [0, 0, 0],
            'camera': {'position': [3, -4, 2], 'forward': [0, 1, 0]}}
        self.assertFalse(driver.face_waypoint(controls, inputs, 0, -10))
        self.assertEqual(inputs.perform.call_count, 4)
        self.assertTrue(all('keys' not in call.kwargs for call in inputs.perform.call_args_list))

    def test_large_turn_is_reobserved_until_aligned(self):
        heading = 0
        def view(*_):
            return {'ready': True, 'camera': {'position': [0, 0, 0],
                    'forward': [math.sin(math.radians(heading)), math.cos(math.radians(heading)), 0]}}
        moves = []
        def move(**kwargs):
            nonlocal heading
            moves.append(kwargs)
            heading += kwargs['dx']*.042
        controls, inputs = mock.Mock(), mock.Mock()
        controls.call.side_effect = view
        inputs.perform.side_effect = move
        self.assertTrue(driver.aim_at(controls, inputs, [0, -10, 0]))
        self.assertGreater(len(moves), 1)
        self.assertLess(abs(driver.wrapped(180-heading)), 3)
        self.assertTrue(all(abs(move['dx']) <= 1800 for move in moves))

    def test_unresponsive_mouse_never_claims_alignment(self):
        controls, inputs = mock.Mock(), mock.Mock()
        controls.call.return_value = {'ready': True, 'camera': {
            'position': [0, 0, 0], 'forward': [0, 1, 0]}}
        self.assertFalse(driver.aim_at(controls, inputs, [10, 0, 0]))
        self.assertEqual(inputs.perform.call_count, 4)

    def test_respawning_avatar_stops_aim_inputs(self):
        controls, inputs = mock.Mock(), mock.Mock()
        controls.call.return_value = {'ready': False}
        self.assertFalse(driver.aim_at(controls, inputs, [10, 0, 0]))
        inputs.perform.assert_not_called()

    def test_failed_drive_writes_receipt_even_when_snapshot_also_fails(self):
        with tempfile.TemporaryDirectory() as temp, \
             mock.patch.object(driver.qa, 'active', return_value={'run': temp}), \
             mock.patch.object(driver, '_drive', side_effect=RuntimeError('input rejected')), \
             mock.patch.object(driver, '_snapshot_for_session', side_effect=RuntimeError('game exited')):
            with self.assertRaisesRegex(RuntimeError, 'input rejected'):
                driver.drive(1, 2, 3, 'failure')
            receipt = (Path(temp)/'driver-failure.result.json').read_text()
            self.assertIn('input rejected', receipt)
            self.assertIn('game exited', receipt)


if __name__ == '__main__':
    unittest.main()
