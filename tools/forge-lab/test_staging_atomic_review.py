"""Temporary files only: interrupted staging must leave installed bytes restorable."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import asset_overlay as overlay
import holistic_qa as qa
import test_asset_overlay as fixtures


class AtomicStagingReview(unittest.TestCase):
    def test_overlay_resolved_target_alias_cannot_change_approved_filename(self):
        fixture = fixtures.OverlayTests(); fixture.setUp()
        self.addCleanup(fixture.doCleanups)
        approved = fixture.target/fixture.main
        unrelated = fixture.target/'unrelated-file.bin'
        original_resolve = Path.resolve
        def alias(path, *args, **kwargs):
            # Model the documented resolve result of a same-directory symlink;
            # no Windows symlink privilege or real installation is involved.
            if path == approved: return unrelated
            return original_resolve(path, *args, **kwargs)
        with patch.object(Path, 'resolve', new=alias):
            with self.assertRaisesRegex(ValueError, 'alias|escapes'):
                fixture.plan()

    def test_temporary_hash_preimage_and_replace_failures_preserve_target(self):
        for failure in ('hash', 'preimage', 'replace'):
            with self.subTest(failure=failure), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                source, target = root/'source', root/'installed'
                source.write_bytes(b'candidate'); target.write_bytes(b'original')
                expected, previous = qa.digest(source), qa.digest(target)
                original_copy, original_replace = qa.shutil.copy2, Path.replace
                def copy(src, dst, *args, **kwargs):
                    result = original_copy(src, dst, *args, **kwargs)
                    if failure == 'hash': Path(dst).write_bytes(b'partial')
                    if failure == 'preimage': target.write_bytes(b'external edit')
                    return result
                def replace(path, destination):
                    if failure == 'replace': raise OSError('simulated replace failure')
                    return original_replace(path, destination)
                with patch.object(qa, 'idle'), patch.object(qa.shutil, 'copy2', side_effect=copy), \
                     patch.object(Path, 'replace', new=replace):
                    with self.assertRaises((ValueError, OSError)):
                        qa.replace_verified(source, target, expected, previous)
                self.assertEqual(target.read_bytes(), b'external edit' if failure == 'preimage' else b'original')
                self.assertFalse(list(root.glob('.*.stage-*')))

    def test_restore_keeps_original_preimage_across_slow_backup_verification(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            mods = root/'forge/mods'; mods.mkdir(parents=True)
            area = root/'qa'; area.mkdir()
            backup = root/'backup'; backup.mkdir()
            target, saved = mods/'candidate.patch_1', backup/'000.bin'
            target.write_bytes(b'candidate'); saved.write_bytes(b'original')
            old, new = qa.digest(saved), qa.digest(target)
            qa.save(area/'active-candidate.json', {'backup': str(backup), 'changes': [
                {'target': str(target), 'backup': str(saved), 'previous': old, 'candidate': new}]})
            original_digest = qa.digest
            changed = []
            def digest(path):
                result = original_digest(path)
                if Path(path) == saved and not changed:
                    target.write_bytes(b'external edit'); changed.append(True)
                return result
            with patch.multiple(qa, FORGE=mods.parent, AREA=area), patch.object(qa, 'idle'), \
                 patch.object(qa, 'digest', side_effect=digest):
                with self.assertRaisesRegex(ValueError, 'preimage changed'):
                    qa.restore()
            self.assertEqual(target.read_bytes(), b'external edit')
            self.assertTrue((area/'active-candidate.json').exists())

    def test_interrupted_candidate_copy_preserves_existing_or_absent_target(self):
        for existing in (True, False):
            with self.subTest(existing=existing):
                fixture = fixtures.OverlayTests()
                fixture.setUp()
                try:
                    failed_name = fixture.main + ('.gpu_resources' if existing else '')
                    target = fixture.target/failed_name
                    if existing:
                        target.write_bytes(b'original GPU')
                        fixture.doc['files'][failed_name]['previousSha256'] = overlay.digest(target)
                    fixture.plan()
                    base = fixture.source/'9ba626afa44a3aa3.patch_10'
                    base.write_bytes(b'base')
                    fixture.prepared['output'] = str(fixture.source)
                    fixture.prepared['selection']['Files'][0].update(Size=4, Sha256=overlay.digest(base))
                    for name in ('manifest.json', 'clonedivers-export.json'):
                        (fixture.source/name).write_text('{}')
                    prepared = fixture.root/'prepared.json'
                    prepared.write_text(json.dumps(fixture.prepared))
                    for name, version in [('chaos-invasions','0.5.2'), ('empire-lego-yoda','0.2.3'),
                                          ('starwars-localization','0.2.1')]:
                        archive = fixture.root/f'forge-mods/{name}/dist/{name}-{version}.zip'
                        archive.parent.mkdir(parents=True)
                        archive.write_bytes(b'code')
                    area = fixture.root/'qa'; area.mkdir()
                    original_copy = qa.shutil.copy2
                    def interrupted(src, dst, *args, **kwargs):
                        if Path(src) == fixture.source/failed_name:
                            Path(dst).write_bytes(b'partial copied bytes')
                            raise OSError('simulated disk full during candidate copy')
                        return original_copy(src, dst, *args, **kwargs)
                    with patch.multiple(qa, REPO=fixture.root, FORGE=fixture.mods.parent, AREA=area,
                                        BACKUP_ROOT=fixture.root/'backups'), patch.object(qa, 'idle'), \
                         patch.object(qa, 'code_archive_target', side_effect=lambda mods,p,*args: mods/p.name):
                        with patch.object(qa.shutil, 'copy2', side_effect=interrupted):
                            with self.assertRaisesRegex(OSError, 'simulated disk full'):
                                qa.stage(prepared, 'inherited', asset_overlay_directory=fixture.source,
                                         asset_overlay_manifest=fixture.manifest,
                                         asset_overlay_sha256=overlay.digest(fixture.manifest))
                        if existing:
                            self.assertEqual(target.read_bytes(), b'original GPU')
                        else:
                            self.assertFalse(target.exists(), 'Partial candidate became installed')
                        qa.restore()
                        self.assertFalse((area/'active-candidate.json').exists())
                        self.assertFalse(list(fixture.target.glob('.*.stage-*')))
                finally:
                    fixture.doCleanups()


if __name__ == '__main__':
    unittest.main()
