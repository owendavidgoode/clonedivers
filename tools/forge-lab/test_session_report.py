"""Saved text evidence must retain native failures without launching the game."""
import json
from pathlib import Path
import tempfile
import unittest

import session_report


class FailureEvidence(unittest.TestCase):
    crash = '11:20:59.076 crash: c0000005 on thread 276304 at helldivers2.exe+0xd3e4ac (0x1234), reading 0x5678'

    def test_root_crash_survives_zero_exit_and_cleanup_messages(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root/'result.json').write_text(json.dumps({'exitCode': 0, 'status': 'observed'}))
            (root/'modloader.log').write_text(self.crash+'\n11:20:59.560 crash: fail-fast about to end the game\n')
            report = session_report.summarize(root, None)
            self.assertEqual(report['nativeCrashes'], [{
                'source': str(root/'modloader.log'), 'line': self.crash,
                'exceptionCode': 'c0000005', 'thread': 276304,
                'location': 'helldivers2.exe+0xd3e4ac',
            }])

    def test_bounded_legacy_log_and_duplicate_copy(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root/'game').mkdir()
            text = 'x'*70000+'\n'+self.crash+'\n'
            (root/'game/modloader.log').write_text(text)
            (root/'modloader.log').write_text(text)
            crashes = session_report.summarize(root, None)['nativeCrashes']
            self.assertEqual(len(crashes), 1)
            self.assertEqual(crashes[0]['line'], self.crash)

    def test_guard_startup_and_missing_logs_do_not_invent_a_crash(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self.assertEqual(session_report.summarize(root, None)['nativeCrashes'], [])
            (root/'modloader.log').write_text('11:00:00.000 crash guard: installed\n')
            self.assertEqual(session_report.summarize(root, None)['nativeCrashes'], [])

    def test_early_fault_survives_more_than_64k_of_later_normal_text(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root/'modloader.log').write_text(self.crash+'\n'+'normal cleanup message\n'*6000)
            crashes = session_report.native_crashes(root)
            self.assertEqual(len(crashes), 1)
            self.assertEqual(crashes[0]['line'], self.crash)


if __name__ == '__main__':
    unittest.main()
