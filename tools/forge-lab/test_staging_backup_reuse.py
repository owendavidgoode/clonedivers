"""Rollback reuse fixtures only: no actual installation or harness calls."""
from contextlib import ExitStack
import json
import os
from pathlib import Path
import tempfile
import types
import unittest
from unittest import mock
import zipfile

import holistic_qa as qa


class BackupReuse(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.backups = self.root/'rollback'
        self.backups.mkdir()
        self.installed = self.root/'installed.bin'
        self.installed.write_bytes(b'original bytes')
        self.expected = qa.digest(self.installed)
        self.new = self.backups/'new'
        self.new.mkdir()
        self.saved = self.new/'000.bin'

    def history(self, content=b'original bytes', target=None):
        old = self.backups/'old'; old.mkdir()
        binary = old/'000.bin'; binary.write_bytes(content)
        qa.save(old/'restoration.json', {'phase': 'restored', 'changes': [
            {'backup': str(binary), 'previous': self.expected, 'target': str(target or self.installed)}]})
        return binary

    def test_first_original_is_independent_verified_and_flushed(self):
        with mock.patch.object(qa.os, 'fsync', wraps=os.fsync) as sync:
            result = qa.BackupIndex(self.backups).preserve(self.installed, self.saved, self.expected)
        self.assertEqual(result['method'], 'copy')
        self.assertEqual(qa.digest(self.saved), self.expected)
        self.assertFalse(self.saved.samefile(self.installed))
        self.assertGreater(sync.call_count, 0)

    def test_verified_history_is_linked_without_copy_or_free_space_requirement(self):
        old = self.history()
        index = qa.BackupIndex(self.backups)
        with (mock.patch.object(qa.shutil, 'copyfileobj', side_effect=AssertionError('must reuse')),
              mock.patch.object(qa.shutil, 'disk_usage', side_effect=AssertionError('link needs no full copy reserve'))):
            result = index.preserve(self.installed, self.saved, self.expected)
        self.assertEqual(result['method'], 'hardlink')
        self.assertTrue(self.saved.samefile(old))
        self.assertFalse(self.saved.samefile(self.installed))
        self.installed.write_bytes(b'candidate bytes')
        self.assertEqual(qa.digest(old), self.expected)

    def test_corrupt_claimed_history_refuses_without_copying_or_mutating_original(self):
        self.history(b'corrupted byte')
        with self.assertRaisesRegex(ValueError, 'hash mismatch'):
            qa.BackupIndex(self.backups).preserve(self.installed, self.saved, self.expected)
        self.assertFalse(self.saved.exists())
        self.assertEqual(qa.digest(self.installed), self.expected)

    def test_historical_alias_of_an_installed_file_is_refused(self):
        historical_target = self.root/'other-installed.bin'; historical_target.write_bytes(b'original bytes')
        old = self.history(target=historical_target)
        old.unlink(); os.link(historical_target, old)
        with self.assertRaisesRegex(ValueError, 'aliases the installed'):
            qa.BackupIndex(self.backups).preserve(self.installed, self.saved, self.expected)
        self.assertFalse(self.saved.exists())

    def test_history_changed_during_hash_is_refused(self):
        old = self.history()
        index = qa.BackupIndex(self.backups)
        digest = qa.digest
        def changed_hash(path):
            result = digest(path)
            if path == old:
                stamp = old.stat()
                old.write_bytes(b'corrupted byte')
                os.utime(old, ns=(stamp.st_atime_ns, stamp.st_mtime_ns + 1_000_000_000))
            return result
        with mock.patch.object(qa, 'digest', side_effect=changed_hash):
            with self.assertRaisesRegex(ValueError, 'during verification'):
                index.preserve(self.installed, self.saved, self.expected)
        self.assertFalse(self.saved.exists())
        self.assertEqual(qa.digest(self.installed), self.expected)

    def test_history_changed_between_hash_and_link_is_refused(self):
        old = self.history()
        index = qa.BackupIndex(self.backups)
        link = os.link
        def changed_link(source, destination):
            stamp = old.stat()
            old.write_bytes(b'corrupted byte')
            os.utime(old, ns=(stamp.st_atime_ns, stamp.st_mtime_ns + 1_000_000_000))
            link(source, destination)
        with mock.patch.object(qa.os, 'link', side_effect=changed_link):
            with self.assertRaisesRegex(ValueError, 'during preparation'):
                index.preserve(self.installed, self.saved, self.expected)
        self.assertFalse(self.saved.exists())
        self.assertEqual(qa.digest(self.installed), self.expected)

    def test_low_space_preflight_does_not_create_partial_backup(self):
        with mock.patch.object(qa.shutil, 'disk_usage', return_value=types.SimpleNamespace(free=0)):
            with self.assertRaisesRegex(OSError, 'Not enough rollback space'):
                qa.BackupIndex(self.backups).preserve(self.installed, self.saved, self.expected)
        self.assertFalse(self.saved.exists())

    def test_unsupported_link_falls_back_to_independent_copy(self):
        old = self.history()
        with mock.patch.object(qa.os, 'link', side_effect=OSError('unsupported filesystem')):
            result = qa.BackupIndex(self.backups).preserve(self.installed, self.saved, self.expected)
        self.assertEqual(result['method'], 'copy')
        self.assertFalse(self.saved.samefile(old))
        self.assertEqual(qa.digest(self.saved), self.expected)

    def test_copy_failure_removes_only_its_partial_backup(self):
        def fail_copy(source, target, **kw):
            target.write(b'partial')
            raise OSError('fixture interrupted copy')
        with mock.patch.object(qa.shutil, 'copyfileobj', side_effect=fail_copy):
            with self.assertRaisesRegex(OSError, 'interrupted copy'):
                qa.BackupIndex(self.backups).preserve(self.installed, self.saved, self.expected)
        self.assertFalse(self.saved.exists())
        self.assertEqual(qa.digest(self.installed), self.expected)

    def test_existing_backup_is_never_overwritten(self):
        self.saved.write_bytes(b'evidence')
        with self.assertRaises(FileExistsError):
            qa.BackupIndex(self.backups).preserve(self.installed, self.saved, self.expected)
        self.assertEqual(self.saved.read_bytes(), b'evidence')

    def test_metadata_outside_its_run_is_rejected(self):
        old = self.history()
        path = old.parent/'restoration.json'
        state = json.loads(path.read_text()); state['changes'][0]['backup'] = str(self.installed)
        qa.save(path, state)
        with self.assertRaisesRegex(ValueError, 'escaped'):
            qa.BackupIndex(self.backups)

    def test_stage_indexes_once_records_backup_before_write_and_restores(self):
        forge = self.root/'Forge'; mods = forge/'mods'; mods.mkdir(parents=True)
        target = mods/qa.MODE_FOLDERS['clonedivers']; target.mkdir()
        installed = target/'example.patch_0'; installed.write_bytes(b'original bytes')
        old = self.history(target=installed)
        source = self.root/'export'; source.mkdir()
        (source/'example.patch_0').write_bytes(b'new candidate')
        for name in ('manifest.json', 'clonedivers-export.json'):
            (source/name).write_text('{}'); (target/name).write_text('{}')
        repo = self.root/'repo'
        for name, version in (('chaos-invasions', '0.5.2'), ('empire-lego-yoda', '0.2.3'), ('starwars-localization', '0.2.1')):
            archive = repo/f'forge-mods/{name}/dist/{name}-{version}.zip'; archive.parent.mkdir(parents=True)
            with zipfile.ZipFile(archive, 'w') as package:
                package.writestr('hellforge-mod.json', json.dumps({'id': 'clonedivers.'+name}))
            (mods/archive.name).write_bytes(archive.read_bytes())
        prepared = self.root/'prepared.json'
        qa.save(prepared, {'output': str(source), 'selection': {'Mode': 'clonedivers', 'GameBuild': '25480438',
            'Files': [{'Name': 'example.patch_0', 'Size': 13, 'Sha256': qa.digest(source/'example.patch_0')}]}})
        area = self.root/'qa'; copy = qa.shutil.copy2
        def guarded_copy(candidate, destination, *args, **kwargs):
            if candidate == source/'example.patch_0':
                recorded = json.loads((area/'active-candidate.json').read_text())['changes'][0]
                self.assertEqual(qa.digest(Path(recorded['backup'])), self.expected)
                self.assertEqual(recorded['preservation']['method'], 'hardlink')
            return copy(candidate, destination, *args, **kwargs)
        with ExitStack() as stack:
            for name, value in (('FORGE', forge), ('AREA', area), ('REPO', repo), ('BACKUP_ROOT', self.backups)):
                stack.enter_context(mock.patch.object(qa, name, value))
            stack.enter_context(mock.patch.object(qa, 'idle'))
            stack.enter_context(mock.patch.object(qa.shutil, 'copy2', side_effect=guarded_copy))
            index = stack.enter_context(mock.patch.object(qa, 'BackupIndex', wraps=qa.BackupIndex))
            state = qa.stage(prepared, host_options='inherited')
            self.assertEqual(index.call_count, 1)
            self.assertEqual(len(state['changes']), 1)
            self.assertEqual(installed.read_bytes(), b'new candidate')
            self.assertTrue(Path(state['changes'][0]['backup']).samefile(old))
            qa.restore()
        self.assertEqual(qa.digest(installed), self.expected)
        self.assertEqual(qa.digest(old), self.expected)


if __name__ == '__main__':
    unittest.main()
