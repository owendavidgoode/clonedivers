"""Independent guard review, using only simulated sessions and input adapters."""
import json
import unittest
from unittest import mock

import test_manual_qa_step as fixtures


class TrialRefreshReview(unittest.TestCase):
    def test_new_terminal_trial_markers_refuse_input_after_initial_capture(self):
        for marker in ('stop', 'returnToShip', 'restorationVerified'):
            with self.subTest(marker=marker):
                helper = fixtures.ManualSteps()
                helper.setUp()
                try:
                    shoot = helper.live.shoot
                    def stop_after_capture(*args):
                        image = shoot(*args)
                        changed = json.loads(helper.path.read_text())
                        changed[marker] = True
                        helper.path.write_text(json.dumps(changed))
                        return image
                    with mock.patch.object(helper.live, 'shoot', side_effect=stop_after_capture):
                        result = helper.run_step('input', keys=('W',), seconds=.1)
                    self.assertEqual(result['status'], 'refused')
                    self.assertFalse(helper.live.inputs.sent)
                finally:
                    helper.doCleanups()


if __name__ == '__main__':
    unittest.main()
