"""Acceptance checks for real mission launch evidence."""
import json
from pathlib import Path
import tempfile
import unittest
import zipfile

import holistic_qa as qa


class MissionStartTests(unittest.TestCase):
    def test_observations_preserve_old_and_concurrent_evidence(self):
        from concurrent.futures import ThreadPoolExecutor
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root/'mission.png').write_bytes(b'first mission')
            with ThreadPoolExecutor(4) as pool:
                stems = list(pool.map(lambda _: qa.observation_path(root, 'mission'), range(12)))
            self.assertEqual(len(set(stems)), 12)
            self.assertNotIn(root/'mission', stems)
            self.assertEqual((root/'mission.png').read_bytes(), b'first mission')
            self.assertTrue(all(p.with_suffix('.reserved').exists() for p in stems))

    def test_code_upgrade_replaces_manifest_id_not_filename(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); mods = root/'mods'; mods.mkdir()
            old = mods/'random-old-name.zip'; new = root/'new-0.2.1.zip'
            for path, version in ((old, '0.2.0'), (new, '0.2.1')):
                with zipfile.ZipFile(path, 'w') as z:
                    z.writestr('package/hellforge-mod.json', json.dumps({'id': 'test.mod', 'version': version}))
            self.assertEqual(qa.code_archive_target(mods, new), old)
            self.assertEqual(qa.code_archive_target(mods, new, 'test.mod'), old)
            with self.assertRaisesRegex(ValueError, 'Expected candidate'):
                qa.code_archive_target(mods, new, 'test.other-mod')
            duplicate = mods/'duplicate.zip'; duplicate.write_bytes(old.read_bytes())
            with self.assertRaisesRegex(ValueError, 'Ambiguous'):
                qa.code_archive_target(mods, new)

    def test_mode_switch_preserves_unrelated_preferences_and_input(self):
        original = {'disabled': ['empire', 'optional-user-choice', 'empire-companion'],
                    'order': ['clones', 'empire'], 'packs': {'other': {'off': ['option']}}, 'share': False}
        prepared = {'packId': 'empire', 'overhaulIds': ['clones', 'empire', 'commandos'],
                    'modeCompanions': ['empire-companion', 'clone-companion'],
                    'requiredCompanions': ['empire-companion']}
        actual = qa.mode_settings(original, prepared)
        self.assertEqual(actual['disabled'], ['clone-companion', 'clones', 'commandos', 'optional-user-choice'])
        self.assertEqual(actual['packs'], original['packs'])
        self.assertEqual(actual['order'], original['order'])
        self.assertFalse(actual['share'])
        self.assertEqual(original['disabled'], ['empire', 'optional-user-choice', 'empire-companion'])
        self.assertEqual(qa.mode_settings(actual, prepared), actual)

    def test_invalid_mode_policy_is_rejected(self):
        with self.assertRaises(ValueError):
            qa.mode_settings({}, {'packId': 'unknown', 'overhaulIds': ['clones'],
                                  'modeCompanions': [], 'requiredCompanions': []})

    def test_old_failed_and_incomplete_requests_do_not_accept_launch(self):
        with tempfile.TemporaryDirectory() as folder:
            trace = Path(folder) / 'requests.jsonl'
            event = {'path': '/Operation/Mission/Start', 'status': 200}
            trace.write_text(json.dumps(event) + '\n')
            offset = trace.stat().st_size
            self.assertIsNone(qa.accepted_mission_start(trace, offset))
            with trace.open('a') as stream:
                stream.write(json.dumps({**event, 'status': 500}) + '\n')
                stream.write(json.dumps({'path': '/Operation/Mission/end', 'status': 200}) + '\n')
                stream.write(json.dumps(event))
            self.assertIsNone(qa.accepted_mission_start(trace, offset))
            with trace.open('a') as stream:
                stream.write('\n')
            self.assertEqual(qa.accepted_mission_start(trace, offset), event)


if __name__ == '__main__':
    unittest.main()
