"""Synthetic FRV manifests only; no installed assets or actual staging."""
from contextlib import ExitStack
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import holistic_qa as qa


class FrvStagingReview(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(); self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.source = self.root/'source'; self.source.mkdir()
        self.frv = self.root/'frv'; (self.frv/'bundle').mkdir(parents=True)
        self.forge = self.root/'forge'
        self.target = self.forge/'mods'/qa.MODE_FOLDERS['clonedivers']; self.target.mkdir(parents=True)
        for name in ('manifest.json', 'clonedivers-export.json'): (self.source/name).write_text('{}')
        self.report = []
        for suffix in ('', '.stream', '.gpu_resources'):
            name = '9ba626afa44a3aa3.patch_1048'+suffix
            path = self.frv/'bundle'/name; path.write_bytes(b'candidate'+suffix.encode())
            self.report.append({'name': name, 'size': path.stat().st_size, 'sha256': qa.digest(path)})
        self.prepared = self.root/'prepared.json'
        qa.save(self.prepared, {'output':str(self.source), 'selection':{
            'Mode':'clonedivers', 'GameBuild':'25480438', 'Files':[]}})
        for name, version in [('chaos-invasions','0.5.2'), ('empire-lego-yoda','0.2.3'),
                              ('starwars-localization','0.2.1')]:
            archive=self.root/f'forge-mods/{name}/dist/{name}-{version}.zip'
            archive.parent.mkdir(parents=True); archive.write_bytes(b'code')
        stack = ExitStack(); self.addCleanup(stack.close)
        stack.enter_context(patch.multiple(qa, REPO=self.root, FORGE=self.forge,
                                           AREA=self.root/'qa', BACKUP_ROOT=self.root/'backups'))
        stack.enter_context(patch.object(qa, 'idle'))

    def test_incomplete_empty_and_duplicate_triplets_refuse_before_backups(self):
        for rows in ([], self.report[:1], self.report+self.report[:1]):
            with self.subTest(count=len(rows)):
                qa.save(self.frv/'bundle-report.json', rows)
                with patch.object(qa, 'code_archive_target', side_effect=lambda mods,p,*args:mods/p.name), \
                     patch.object(qa, 'BackupIndex', side_effect=AssertionError('Invalid FRV reached backup preparation')):
                    with self.assertRaisesRegex(ValueError, 'triplet'):
                        qa.stage(self.prepared, 'inherited', frv_hover=self.frv)
                self.assertFalse((self.root/'backups').exists())

    def test_source_changed_after_preflight_is_not_adopted_as_new_candidate(self):
        qa.save(self.frv/'bundle-report.json', self.report)
        changed = []
        file = self.frv/'bundle'/self.report[0]['name']
        def mutate_after_frv_preflight(mods, candidate, *args):
            if not changed:
                file.write_bytes(b'unreviewed replacement'); changed.append(True)
            return mods/candidate.name
        with patch.object(qa, 'code_archive_target', side_effect=mutate_after_frv_preflight):
            with self.assertRaisesRegex(ValueError, 'hash mismatch'):
                qa.stage(self.prepared, 'inherited', frv_hover=self.frv)
            self.assertTrue(changed)
            self.assertFalse((self.target/file.name).exists())
            qa.restore()


if __name__ == '__main__':
    unittest.main()
