"""Capture scheduling regressions; injected time and adapters only, no runtime."""
import importlib.util
import json
import os
from pathlib import Path
import tempfile
import unittest

from test_manual_qa_step import Fake

SOURCE = Path(os.environ.get('MANUAL_CAPTURE_SOURCE', Path(__file__).with_name('manual_qa_step.py')))
SPEC = importlib.util.spec_from_file_location('capture_subject', SOURCE)
step = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(step)


class CaptureDeadline(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.live = Fake(self.root)
        self.trial = {'pid': 12, 'run': str(self.root), 'landedUtc': self.live.start.isoformat(),
                      'observationBudgetSeconds': 100}
        self.path = self.root/'trial.json'
        self.calls = 0
        original = self.live.tactical

        def tactical():
            self.calls += 1
            self.live.clock += self.read_delay(self.calls)
            self.after_read(self.calls)
            return original()

        self.live.tactical = tactical
        self.read_delay = lambda count: .22
        self.after_read = lambda count: None

    def run_capture(self):
        self.path.write_text(json.dumps(self.trial))
        result = step.execute(self.path, 'capture', seconds=1, live=self.live,
                              utcnow=self.live.utcnow, monotonic=lambda: self.live.clock,
                              sleep=self.live.sleep)
        self.assertFalse(self.live.inputs.sent)
        self.assertEqual(json.loads(Path(result['receipt']).read_text())['status'], result['status'])
        return result

    def test_slow_complete_sample_stops_normally_before_final_overflow(self):
        result = self.run_capture()
        self.assertEqual(result['status'], 'completed', result.get('error'))
        self.assertTrue(result['actionCompleted'])
        self.assertEqual(len(result['samples']), 2)
        self.assertTrue(all('image' in row for row in result['samples']))
        self.assertEqual(result['captureWindowOverrunSeconds'], 0)

    def test_unexpected_slow_telemetry_does_not_start_late_image(self):
        self.read_delay = lambda count: .01 if count == 1 else 1.1
        result = self.run_capture()
        self.assertEqual(result['status'], 'completed', result.get('error'))
        self.assertEqual(self.live.shots, 1)
        self.assertEqual(result['captureStopReason'], 'window-ended-during-telemetry')
        self.assertGreater(result['captureWindowOverrunSeconds'], 0)

    def test_lifecycle_failure_during_late_read_is_not_normal_completion(self):
        for field in ('end', 'crash'):
            with self.subTest(field=field):
                self.setUp()
                self.read_delay = lambda count: .01 if count == 1 else 1.1
                self.after_read = lambda count: setattr(self.live, field, count > 1)
                result = self.run_capture()
                self.assertEqual(result['status'], 'refused')
                self.assertEqual(self.live.shots, 1)

    def test_trial_mutation_during_late_read_is_refused(self):
        self.read_delay = lambda count: .01 if count == 1 else 1.1
        def changed(count):
            if count > 1:
                self.path.write_text(json.dumps({**self.trial, 'stop': True}))
        self.after_read = changed
        self.assertEqual(self.run_capture()['status'], 'refused')
        self.assertEqual(self.live.shots, 1)

    def test_landing_budget_expiry_still_refuses(self):
        self.trial['observationBudgetSeconds'] = .6
        self.assertEqual(self.run_capture()['status'], 'refused')

    def test_blocking_screenshot_overrun_reported_and_no_next_image(self):
        shoot = self.live.shoot
        def slow_shot(*args):
            if self.live.shots:
                self.live.clock += 1
            return shoot(*args)
        self.live.shoot = slow_shot
        result = self.run_capture()
        self.assertEqual(result['status'], 'completed', result.get('error'))
        self.assertEqual(self.live.shots, 2)
        self.assertGreater(result['captureWindowOverrunSeconds'], 0)

    def test_overall_deadline_remains_strict(self):
        self.read_delay = lambda count: .01 if count == 1 else 10
        result = self.run_capture()
        self.assertEqual(result['status'], 'refused')
        self.assertEqual(self.live.shots, 1)

    def test_stop_during_final_sleep_is_checked_before_completion(self):
        for change in ('end', 'trial'):
            with self.subTest(change=change):
                self.setUp()
                def final_sleep(seconds):
                    # An overslept interval exhausts the remaining sample room.
                    self.live.clock += seconds + .6
                    if change == 'end':
                        self.live.end = True
                    else:
                        self.path.write_text(json.dumps({**self.trial, 'stop': True}))
                self.live.sleep = final_sleep
                result = self.run_capture()
                self.assertEqual(result['status'], 'refused')
                self.assertFalse(result['actionCompleted'])
                self.assertEqual(self.live.shots, 1)


if __name__ == '__main__':
    unittest.main()
