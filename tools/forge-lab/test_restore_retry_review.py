"""Offline retry controls: never recopy an already verified original on a full disk."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import holistic_qa as qa


class RestoreRetryReview(unittest.TestCase):
    def fixture(self, root, current=b'original', backup=b'original'):
        mods = root/'forge/mods'; mods.mkdir(parents=True)
        area = root/'qa'; area.mkdir()
        backups = root/'backup'; backups.mkdir()
        target, saved = mods/'file.patch_1', backups/'000.bin'
        target.write_bytes(current); saved.write_bytes(backup)
        import hashlib
        previous = hashlib.sha256(b'original').hexdigest()
        candidate = hashlib.sha256(b'candidate').hexdigest()
        qa.save(area/'active-candidate.json', {'backup':str(backups),'changes':[
            {'target':str(target),'backup':str(saved),'previous':previous,'candidate':candidate}]})
        return target,saved,area

    def test_already_restored_bytes_require_no_copy_capacity(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            target,saved,area = self.fixture(root)
            with patch.multiple(qa,FORGE=root/'forge',AREA=area), patch.object(qa,'idle'), \
                 patch.object(qa,'replace_verified',side_effect=AssertionError('Already restored original must not be copied')):
                qa.restore()
            self.assertEqual(target.read_bytes(),b'original')
            self.assertEqual(saved.read_bytes(),b'original')
            self.assertFalse((area/'active-candidate.json').exists())
            self.assertEqual(json.loads((root/'backup/restoration.json').read_text())['phase'],'restored')

    def test_retry_still_rejects_changed_target_and_corrupt_backup(self):
        for current,backup in ((b'external edit',b'original'),(b'original',b'corrupt backup')):
            with self.subTest(current=current,backup=backup), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                target,_,area = self.fixture(root,current,backup)
                with patch.multiple(qa,FORGE=root/'forge',AREA=area), patch.object(qa,'idle'), \
                     patch.object(qa,'replace_verified',side_effect=AssertionError('Rejected retry copied a file')):
                    with self.assertRaises(ValueError): qa.restore()
                self.assertEqual(target.read_bytes(),current)
                self.assertTrue((area/'active-candidate.json').exists())

    def test_retry_cannot_skip_edit_during_backup_verification(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            target,saved,area = self.fixture(root)
            original_digest = qa.digest
            def digest(path):
                value = original_digest(path)
                if Path(path)==saved: target.write_bytes(b'external edit')
                return value
            with patch.multiple(qa,FORGE=root/'forge',AREA=area), patch.object(qa,'idle'), \
                 patch.object(qa,'digest',side_effect=digest):
                with self.assertRaises(ValueError): qa.restore()
            self.assertEqual(target.read_bytes(),b'external edit')
            self.assertTrue((area/'active-candidate.json').exists())


if __name__=='__main__':
    unittest.main()
