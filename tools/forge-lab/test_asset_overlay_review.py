"""Independent preflight race fixtures, never real game files."""
import json
import unittest
from pathlib import Path
from unittest.mock import patch

import asset_overlay as overlay
import holistic_qa as qa
import test_asset_overlay as fixtures


class OverlayReview(unittest.TestCase):
    def test_manifest_hash_applies_to_parsed_bytes(self):
        fixture = fixtures.OverlayTests()
        fixture.setUp()
        self.addCleanup(fixture.doCleanups)
        fixture.plan()
        expected = overlay.digest(fixture.manifest)
        original_digest = overlay.digest
        changed = dict(fixture.doc, reviewLabel='unapproved replacement')
        def changing_digest(path):
            result = original_digest(path)
            if path == fixture.manifest:
                fixture.manifest.write_text(json.dumps(changed))
            return result
        with patch.object(overlay, 'digest', side_effect=changing_digest):
            try:
                _, report = overlay.plan(fixture.source, fixture.manifest, expected,
                                         fixture.prepared, fixture.target, fixture.mods, [])
            except ValueError:
                return
        # A one-read implementation never invokes changing_digest(manifest), so
        # the original pinned manifest stays unchanged. Two-read acceptance fails.
        self.assertEqual(original_digest(fixture.manifest), report['manifestSha256'])

    def test_overlay_edit_after_receipt_refused_before_copy(self):
        for changed in ('source', 'preimage'):
            with self.subTest(changed=changed):
                fixture = fixtures.OverlayTests()
                fixture.setUp()
                try:
                    old = fixture.target/(fixture.main+'.gpu_resources')
                    old.write_bytes(b'original GPU')
                    fixture.doc['files'][old.name]['previousSha256'] = overlay.digest(old)
                    fixture.plan()
                    base = fixture.source/'9ba626afa44a3aa3.patch_10'
                    base.write_bytes(b'base')
                    fixture.prepared['output'] = str(fixture.source)
                    fixture.prepared['selection']['Files'][0].update(Size=4,Sha256=overlay.digest(base))
                    for name in ('manifest.json','clonedivers-export.json'):
                        (fixture.source/name).write_text('{}')
                    prepared = fixture.root/'prepared.json'
                    prepared.write_text(json.dumps(fixture.prepared))
                    for name,version in [('chaos-invasions','0.5.2'),('empire-lego-yoda','0.2.3'),('starwars-localization','0.2.1')]:
                        p = fixture.root/f'forge-mods/{name}/dist/{name}-{version}.zip'
                        p.parent.mkdir(parents=True)
                        p.write_bytes(b'code')
                    area = fixture.root/'qa'; area.mkdir()
                    altered = []
                    def concurrent_edit():
                        active = area/'active-candidate.json'
                        if not active.exists() or altered:
                            return
                        receipt = json.loads(active.read_text())
                        if receipt['changes'][-1]['target'] == str(old):
                            target = fixture.source/old.name if changed == 'source' else old
                            target.write_bytes(b'concurrent edit')
                            altered.append(str(target))
                    with patch.multiple(qa, REPO=fixture.root,FORGE=fixture.mods.parent,AREA=area,
                                        BACKUP_ROOT=fixture.root/'backups'), \
                         patch.object(qa,'idle',side_effect=concurrent_edit), \
                         patch.object(qa,'code_archive_target',side_effect=lambda mods,p,*args: mods/p.name):
                        with self.assertRaisesRegex(ValueError,'pin mismatch|preimage changed'):
                            qa.stage(prepared,'inherited',asset_overlay_directory=fixture.source,
                                     asset_overlay_manifest=fixture.manifest,
                                     asset_overlay_sha256=overlay.digest(fixture.manifest))
                    self.assertTrue(altered)
                    self.assertEqual(old.read_bytes(), b'original GPU' if changed == 'source' else b'concurrent edit')
                finally:
                    fixture.doCleanups()


if __name__ == '__main__':
    unittest.main()
