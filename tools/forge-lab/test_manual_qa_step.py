"""Offline fakes only: no game, mailbox, process or physical input calls."""
from datetime import UTC, datetime, timedelta
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import manual_qa_step as step


class Inputs:
    def __init__(self, live):
        self.live, self.sent = live, []

    def perform(self, **kw):
        self.sent.append(kw)
        self.live.clock += kw['seconds'] + .15

    def _focus(self):
        pass

    def _key(self, key, up=False):
        return key, up

    def _send(self, key):
        self.sent.append(key)


class Fake:
    def __init__(self, root):
        self.manifest = {'pid': 12, 'run': str(root), 'hellforge_run': str(root/'forge')}
        self.clock = 0.0
        self.start = datetime(2026, 11, 30, tzinfo=UTC)
        self.inputs = Inputs(self)
        self.crash, self.end, self.ready, self.state = False, False, True, 4
        self.connected = 0
        self.shots = 0
        self.fail_shot = 0
        self.end_after_shot = False

    def active(self):
        return self.manifest.copy()

    def connect(self, manifest):
        self.connected += 1

    def crashed(self, manifest):
        return self.crash

    def ended(self, manifest):
        return self.end

    def tactical(self):
        return {'ready': self.ready, 'state': self.state, 'position': [0, 0, 0],
                'health': {'current': 100, 'maximum': 100}}

    def shoot(self, manifest, path):
        self.shots += 1
        self.clock += .01
        if self.shots == self.fail_shot:
            raise RuntimeError('camera unavailable')
        if self.end_after_shot:
            self.end = True
        path.write_bytes(b'fake PNG')
        return {'file': str(path)}

    def face(self, controls, inputs, x, y):
        controls.call('tactical')
        inputs.perform(dx=10, seconds=.06)
        return True

    def sleep(self, seconds):
        self.clock += seconds

    def utcnow(self):
        return self.start + timedelta(seconds=self.clock)


class ManualSteps(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.live = Fake(self.root)
        self.trial = {'pid': 12, 'run': str(self.root), 'landedUtc': self.live.start.isoformat(),
                      'observationBudgetSeconds': 100}
        self.path = self.root/'trial.json'

    def run_step(self, command, **kw):
        self.path.write_text(json.dumps(self.trial))
        result = step.execute(self.path, command, live=self.live, utcnow=self.live.utcnow,
                              monotonic=lambda: self.live.clock, sleep=self.live.sleep, **kw)
        self.assertEqual(json.loads(Path(result['receipt']).read_text())['status'], result['status'])
        return result

    def test_observe_and_capture_preserve_health_images_without_input(self):
        first = self.run_step('observe')
        second = self.run_step('capture', seconds=1)
        self.assertEqual(first['status'], 'completed')
        self.assertEqual(second['status'], 'completed')
        self.assertGreater(len(second['samples']), 2)
        self.assertNotEqual(first['receipt'], second['receipt'])
        self.assertTrue(all('image' in row and row['tactical']['health']['current'] == 100
                            for row in second['samples']))
        self.assertFalse(self.live.inputs.sent)

    def test_rejects_bad_requests_before_connect(self):
        cases = [('drive', {'seconds': 10.01}), ('capture', {'seconds': 20.01}),
                 ('input', {'seconds': 3.01, 'keys': ('W',)}),
                 ('input', {'keys': ('J',)}), ('input', {'keys': ('W', 'W')}),
                 ('face', {'x': float('nan')}), ('face', {'y': float('inf')})]
        for command, kwargs in cases:
            with self.subTest(command=command, kwargs=kwargs):
                self.assertEqual(self.run_step(command, **kwargs)['status'], 'refused')
        self.assertEqual(self.live.connected, 0)
        self.assertFalse(self.live.inputs.sent)

    def test_refuses_stale_trial_identity_time_and_terminal_state(self):
        changes = [{'pid': 99}, {'run': str(self.root/'other')},
                   {'landedUtc': (self.live.start+timedelta(seconds=1)).isoformat()},
                   {'landedUtc': self.live.start.replace(tzinfo=None).isoformat()},
                   {'observationBudgetSeconds': 0}, {'observationBudgetSeconds': float('nan')},
                   {'stop': {'clean': True}}, {'returnToShip': {'to_ship_s': 1}}]
        original = self.trial.copy()
        for change in changes:
            with self.subTest(change=change):
                self.trial = {**original, **change}
                self.assertEqual(self.run_step('input', keys=('W',))['status'], 'refused')
        self.assertEqual(self.live.connected, 0)

    def test_crash_and_mission_end_refuse_before_connect(self):
        for field in ('crash', 'end'):
            setattr(self.live, field, True)
            self.assertEqual(self.run_step('observe')['status'], 'refused')
            setattr(self.live, field, False)
        self.assertEqual(self.live.connected, 0)

    def test_live_crash_adapter_reads_only_saved_text_and_retains_early_fault(self):
        folder = self.root/'forge'
        folder.mkdir()
        adapter = step.Live.__new__(step.Live)  # Do not initialize live/game adapters.
        with self.assertRaises(step.Refused):
            adapter.crashed(self.live.manifest)
        log = folder/'modloader.log'
        log.write_text('12:00:00 crash guard: installed\n')
        self.assertFalse(adapter.crashed(self.live.manifest))
        log.write_text('12:00:00 crash: c0000005 on thread 1 at game.dll+0x1234\n'+'normal cleanup\n'*6000)
        self.assertTrue(adapter.crashed(self.live.manifest))

    def test_not_ready_or_nonmission_refuses_input(self):
        self.live.ready = False
        self.assertEqual(self.run_step('input', keys=('W',))['status'], 'refused')
        self.live.ready, self.live.state = True, 3
        self.assertEqual(self.run_step('input', keys=('W',))['status'], 'refused')
        self.assertFalse(self.live.inputs.sent)

    def test_end_after_observation_prevents_input(self):
        self.live.end_after_shot = True
        self.assertEqual(self.run_step('input', keys=('W',))['status'], 'refused')
        self.assertFalse(self.live.inputs.sent)

    def test_crash_after_observation_prevents_input(self):
        shoot = self.live.shoot
        def crash_after_shot(*args):
            image = shoot(*args)
            self.live.crash = True
            return image
        with mock.patch.object(self.live, 'shoot', side_effect=crash_after_shot):
            self.assertEqual(self.run_step('input', keys=('E',))['status'], 'refused')
        self.assertFalse(self.live.inputs.sent)

    def test_session_change_after_observation_prevents_input(self):
        shoot = self.live.shoot
        def change_after_shot(*args):
            image = shoot(*args)
            self.live.manifest['hellforge_run'] = 'another session'
            return image
        with mock.patch.object(self.live, 'shoot', side_effect=change_after_shot):
            self.assertEqual(self.run_step('input', keys=('E',))['status'], 'refused')
        self.assertFalse(self.live.inputs.sent)

    def test_changed_deleted_and_invalid_trial_refuse_input(self):
        for mutation in ('budget', 'delete', 'invalid'):
            with self.subTest(mutation=mutation):
                shoot = self.live.shoot
                def change_after_shot(*args):
                    image = shoot(*args)
                    if mutation == 'delete':
                        self.path.unlink()
                    elif mutation == 'invalid':
                        self.path.write_text('{')
                    else:
                        self.path.write_text(json.dumps({**self.trial, 'observationBudgetSeconds': 999}))
                    return image
                with mock.patch.object(self.live, 'shoot', side_effect=change_after_shot):
                    self.assertEqual(self.run_step('input', keys=('E',))['status'], 'refused')
                self.assertFalse(self.live.inputs.sent)

    def test_slow_tactical_read_rechecks_budget_before_input(self):
        tactical = self.live.tactical
        self.trial['observationBudgetSeconds'] = .1
        def slow_read():
            self.live.clock += .2
            return tactical()
        with mock.patch.object(self.live, 'tactical', side_effect=slow_read):
            self.assertEqual(self.run_step('input', keys=('W',))['status'], 'refused')
        self.assertFalse(self.live.inputs.sent)

    def test_mission_end_during_tactical_read_refuses_input(self):
        tactical = self.live.tactical
        def end_during_read():
            self.live.end = True
            return tactical()
        with mock.patch.object(self.live, 'tactical', side_effect=end_during_read):
            self.assertEqual(self.run_step('input', keys=('W',))['status'], 'refused')
        self.assertFalse(self.live.inputs.sent)

    def test_budget_must_fit_input_and_is_rechecked_during_capture(self):
        self.trial['observationBudgetSeconds'] = .4
        self.assertEqual(self.run_step('input', seconds=.3, keys=('W',))['status'], 'refused')
        self.assertFalse(self.live.inputs.sent)
        self.assertEqual(self.run_step('capture', seconds=1)['status'], 'refused')

    def test_face_and_travel_never_fire_or_exceed_deadline(self):
        self.assertEqual(self.run_step('face', x=10, y=20)['status'], 'completed')
        self.live.clock = 0
        result = self.run_step('drive', x=10, y=20, seconds=1)
        self.assertTrue(result['travel'])
        self.assertLessEqual(self.live.clock, 1.02)  # Initial capture precedes the 1s activity window.
        self.assertTrue(all(isinstance(row, dict) and not row.get('mouse')
                            and 'J' not in row.get('keys', ()) for row in self.live.inputs.sent))

    def test_face_nonconvergence_is_not_reported_as_completed(self):
        with mock.patch.object(self.live, 'face', return_value=False):
            result = self.run_step('face', x=10, y=20)
        self.assertFalse(result['aligned'])
        self.assertEqual(result['status'], 'refused')
        self.assertFalse(self.live.inputs.sent)

    def test_codes_releases_ctrl_after_capture_failure(self):
        self.live.fail_shot = 2
        result = self.run_step('codes')
        self.assertEqual(result['status'], 'partial')
        self.assertTrue(result['inputMayHaveOccurred'])
        self.assertEqual(self.live.inputs.sent, [('CTRL', False), ('CTRL', True)])

    def test_codes_release_attempt_survives_key_down_failure(self):
        send = self.live.inputs._send
        def failing_send(key):
            send(key)
            if key == ('CTRL', False):
                raise RuntimeError('input rejected')
        with mock.patch.object(self.live.inputs, '_send', side_effect=failing_send):
            self.assertEqual(self.run_step('codes')['status'], 'partial')
        self.assertEqual(self.live.inputs.sent[-1], ('CTRL', True))

    def test_face_has_ten_second_total_budget_for_normal_read_overhead(self):
        tactical = self.live.tactical
        def slow_read():
            self.live.clock += .7
            return tactical()
        with mock.patch.object(self.live, 'tactical', side_effect=slow_read):
            result = self.run_step('face', x=10, y=20)
        self.assertGreater(self.live.clock, 3)
        self.assertLessEqual(self.live.clock, 10)
        self.assertEqual(result['status'], 'completed')
        self.assertEqual(result['inputActionsSent'], 1)

    def test_three_second_input_keeps_post_capture_overhead_separate(self):
        tactical = self.live.tactical
        def slow_read():
            self.live.clock += .7
            return tactical()
        with mock.patch.object(self.live, 'tactical', side_effect=slow_read):
            result = self.run_step('input', keys=('W', 'SHIFT'), seconds=3)
        self.assertGreater(self.live.clock, 5)
        self.assertEqual(result['status'], 'completed')
        self.assertTrue(result['actionCompleted'])
        self.assertTrue(result['postObservationComplete'])
        self.assertEqual(result['inputActionsSent'], 1)
        self.assertEqual(self.live.inputs.sent[0]['seconds'], 3)

    def test_failed_post_observation_explicitly_retains_sent_input(self):
        perform = self.live.inputs.perform
        def end_after_action(**kwargs):
            perform(**kwargs)
            self.live.end = True
        with mock.patch.object(self.live.inputs, 'perform', side_effect=end_after_action):
            result = self.run_step('input', keys=('W',), seconds=1)
        self.assertEqual(result['status'], 'partial')
        self.assertTrue(result['actionCompleted'])
        self.assertFalse(result['postObservationComplete'])
        self.assertEqual(result['phase'], 'post_observation')
        self.assertEqual(result['inputActionsSent'], 1)
        self.assertTrue(result['inputMayHaveOccurred'])

    def test_receipt_write_failure_cannot_prevent_ctrl_release(self):
        guard = step.Guard.__new__(step.Guard)
        guard.receipt = {'inputs': []}
        guard.utcnow = self.live.utcnow
        guard.save = mock.Mock(side_effect=OSError('disk full'))
        with self.assertRaises(OSError):
            guard.invoke('key_up', {'key': 'CTRL'},
                         lambda: self.live.inputs._send(('CTRL', True)))
        self.assertEqual(self.live.inputs.sent, [('CTRL', True)])

    def test_pre_send_receipt_write_cannot_outlive_guard_or_ignore_stop(self):
        original_write = Path.write_text
        for command, mutation in (('input', 'expiry'), ('input', 'stop'), ('codes', 'stop')):
            with self.subTest(command=command, mutation=mutation):
                self.live.clock = 0
                self.live.inputs.sent.clear()
                changed = False
                def write_then_change(path, content, *args, **kwargs):
                    nonlocal changed
                    result = original_write(path, content, *args, **kwargs)
                    data = json.loads(content) if path.name == 'receipt.json' else {}
                    if data.get('inputs') and not changed:
                        changed = True
                        if mutation == 'expiry':
                            self.live.clock += 101
                        else:
                            original_write(self.path, json.dumps({**self.trial, 'stop': True}))
                    return result
                with mock.patch.object(Path, 'write_text', new=write_then_change):
                    result = self.run_step(command, **({'keys': ('W',)} if command == 'input' else {}))
                self.assertEqual(result['status'], 'refused')
                self.assertFalse(result['inputMayHaveOccurred'])
                self.assertEqual(result['inputActionsSent'], 0)
                self.assertEqual(self.live.inputs.sent, [('CTRL', True)] if command == 'codes' else [])

    def test_codes_success_records_held_image_and_release(self):
        result = self.run_step('codes')
        self.assertEqual(result['status'], 'completed')
        self.assertEqual(len(result['samples']), 2)
        self.assertEqual(self.live.inputs.sent[-1], ('CTRL', True))


if __name__ == '__main__':
    unittest.main()
