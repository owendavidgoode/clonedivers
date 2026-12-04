"""Synthetic companion swap/rollback controls; no installed game access."""
from contextlib import ExitStack
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import holistic_qa as qa


class MeleeCandidateStaging(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.forge = self.root/'forge'
        self.mods = self.forge/'mods'
        self.target = self.mods/qa.MODE_FOLDERS['clonedivers']
        self.target.mkdir(parents=True)
        self.source = self.root/'export'
        self.source.mkdir()
        self.repo = self.root/'repo'
        self.area = self.root/'qa'
        self.backups = self.root/'backups'
        for name in ('manifest.json', 'clonedivers-export.json'):
            (self.source/name).write_text('{}')
            (self.target/name).write_text('{}')
        for name, version in (('chaos-invasions', '0.5.2'), ('empire-lego-yoda', '0.2.3'),
                              ('starwars-localization', '0.2.1')):
            archive = self.repo/f'forge-mods/{name}/dist/{name}-{version}.zip'
            self.archive(archive, 'clonedivers.'+name, version)
            (self.mods/archive.name).write_bytes(archive.read_bytes())
        self.prepared = self.root/'prepared.json'
        qa.save(self.prepared, {'output': str(self.source), 'selection': {
            'Mode': 'clonedivers', 'GameBuild': '25480438', 'Files': []}})
        self.candidate = self.root/'dedicated-melee-slot-new.zip'
        self.archive(self.candidate, 'vibeslacker.dedicated-melee-slot', 'candidate')
        self.installed = self.mods/'retained-old-filename.zip'
        self.archive(self.installed, 'vibeslacker.dedicated-melee-slot', 'original')
        self.original = self.installed.read_bytes()
        stack = self.enterContext(ExitStack())
        for name, value in (('FORGE', self.forge), ('REPO', self.repo), ('AREA', self.area),
                            ('BACKUP_ROOT', self.backups)):
            stack.enter_context(patch.object(qa, name, value))
        stack.enter_context(patch.object(qa, 'idle'))

    @staticmethod
    def archive(path: Path, mod_id: str, version: str):
        path.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(path, 'w') as archive:
            archive.writestr('hellforge-mod.json', json.dumps({'id': mod_id, 'version': version}))
            archive.writestr('picker.lua', version)

    def stage(self):
        return qa.stage(self.prepared, host_options='inherited', melee_candidate=self.candidate)

    def test_existing_identity_reuses_filename_and_durable_backup_then_restores(self):
        copy = qa.replace_verified
        def guarded(source, target, expected, previous):
            if target == self.installed:
                journal = json.loads((self.area/'active-candidate.json').read_text())
                row = next(r for r in journal['changes'] if r['target'] == str(target))
                self.assertEqual(Path(row['backup']).read_bytes(), self.original)
            return copy(source, target, expected, previous)
        with patch.object(qa, 'replace_verified', side_effect=guarded):
            state = self.stage()
        self.assertEqual(state['meleeCandidate'], str(self.candidate))
        self.assertEqual(len(state['changes']), 1)
        self.assertEqual(self.installed.read_bytes(), self.candidate.read_bytes())
        self.assertFalse((self.mods/self.candidate.name).exists())
        qa.restore()
        self.assertEqual(self.installed.read_bytes(), self.original)

    def test_absent_companion_is_removed_on_restore(self):
        self.installed.unlink()
        state = self.stage()
        self.assertIsNone(state['changes'][0]['previous'])
        self.assertEqual((self.mods/self.candidate.name).read_bytes(), self.candidate.read_bytes())
        qa.restore()
        self.assertFalse((self.mods/self.candidate.name).exists())

    def test_wrong_identity_refused_before_journal_or_installed_write(self):
        self.archive(self.candidate, 'unrelated.mod', 'candidate')
        with self.assertRaisesRegex(ValueError, 'Expected candidate'):
            self.stage()
        self.assertFalse((self.area/'active-candidate.json').exists())
        self.assertEqual(self.installed.read_bytes(), self.original)

    def test_ambiguous_installed_identity_refused_before_write(self):
        (self.mods/'duplicate.zip').write_bytes(self.original)
        with self.assertRaisesRegex(ValueError, 'Ambiguous'):
            self.stage()
        self.assertEqual(self.installed.read_bytes(), self.original)
        self.assertFalse((self.area/'active-candidate.json').exists())

    def test_default_stage_leaves_companion_untouched(self):
        state = qa.stage(self.prepared, host_options='inherited')
        self.assertIsNone(state['meleeCandidate'])
        self.assertEqual(state['changes'], [])
        self.assertEqual(self.installed.read_bytes(), self.original)
        qa.restore()


if __name__ == '__main__':
    unittest.main()
