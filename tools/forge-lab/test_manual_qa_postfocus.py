"""Post-focus guard regression with simulated sessions and no physical inputs."""
import json
import unittest
from unittest import mock

import test_manual_qa_step as fixtures


class PostFocus(unittest.TestCase):
    def test_focus_delay_end_or_trial_stop_refuses_actual_input(self):
        for scenario in ('deadline', 'end', 'stop', 'healthy'):
            with self.subTest(scenario=scenario):
                case = fixtures.ManualSteps()
                case.setUp()
                try:
                    def focus_then_send(**kwargs):
                        if scenario == 'deadline':
                            case.live.clock += 20
                        elif scenario == 'end':
                            case.live.end = True
                        elif scenario == 'stop':
                            changed = json.loads(case.path.read_text())
                            changed['stop'] = True
                            case.path.write_text(json.dumps(changed))
                        kwargs['before_send'](kwargs['seconds'] + .15)
                        case.live.inputs.sent.append({k: v for k, v in kwargs.items() if k != 'before_send'})
                        case.live.clock += kwargs['seconds'] + .15
                    with mock.patch.object(case.live.inputs, 'perform', side_effect=focus_then_send):
                        result = case.run_step('input', keys=('W',), seconds=.1)
                    if scenario == 'healthy':
                        self.assertEqual(result['status'], 'completed')
                        self.assertEqual(len(case.live.inputs.sent), 1)
                    else:
                        self.assertFalse(case.live.inputs.sent)
                        self.assertNotEqual(result['status'], 'completed')
                finally:
                    case.doCleanups()


if __name__ == '__main__':
    unittest.main()
