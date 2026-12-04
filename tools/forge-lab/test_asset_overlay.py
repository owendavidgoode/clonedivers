"""Small synthetic fixtures; never stage or launch the real game."""
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import asset_overlay as overlay
import holistic_qa as qa


class OverlayTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.source = self.root/'source'; self.source.mkdir()
        self.mods = self.root/'forge/mods'; self.mods.mkdir(parents=True)
        self.target = self.mods/qa.MODE_FOLDERS['clonedivers']; self.target.mkdir()
        self.main = '9ba626afa44a3aa3.patch_1100'
        raw = bytearray(72 + 32 + 80)
        struct.pack_into('<III', raw, 0, 0xF0000011, 1, 1)
        struct.pack_into('<QQ', raw, 104, 1, 2)
        for suffix, blob in zip(overlay.SUFFIXES, (bytes(raw), b'', b'gpu')):
            (self.source/(self.main+suffix)).write_bytes(blob)
        self.doc = {'format': 1, 'mode': 'clonedivers', 'gameBuild': '25480438',
                    'baseManifestSha256': 'base', 'main': self.main,
                    'allowedResources': [{'id': '0000000000000001', 'type': '0000000000000002'}],
                    'files': {self.main+s: {'size': (self.source/(self.main+s)).stat().st_size,
                              'sha256': overlay.digest(self.source/(self.main+s)),
                              'previousSha256': None} for s in overlay.SUFFIXES}}
        self.prepared = {'selection': {'Mode': 'clonedivers', 'GameBuild': '25480438',
                         'ManifestSha256': 'base', 'Files': [{'Name': '9ba626afa44a3aa3.patch_10'}]}}
        self.manifest = self.root/'overlay.json'

    def plan(self, occupied=()):
        self.manifest.write_text(json.dumps(self.doc))
        return overlay.plan(self.source, self.manifest, overlay.digest(self.manifest),
                            self.prepared, self.target, self.mods, list(occupied))

    def test_positive_and_target_preimage_recheck(self):
        rows, report = self.plan()
        self.assertEqual(len(rows), 3)
        (self.target/self.main).write_bytes(b'unexpected')
        with self.assertRaisesRegex(ValueError, 'preimage'):
            overlay.verify_row(*rows[0], report['pins'][str(rows[0][1])])

    def test_pins_mode_allowlist_and_complete_triplet(self):
        original = json.dumps(self.doc)
        mutations = [('mode', 'empire'), ('main', '../escape'), ('allowedResources', [])]
        for key, value in mutations:
            with self.subTest(key=key):
                self.doc = json.loads(original); self.doc[key] = value
                with self.assertRaises(ValueError): self.plan()
        self.doc = json.loads(original); self.doc['files'].pop(self.main+'.stream')
        with self.assertRaises(ValueError): self.plan()
        self.doc = json.loads(original); (self.source/self.main).write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'source pin'): self.plan()

    def test_collisions_order_and_duplicate_destination(self):
        with self.assertRaisesRegex(ValueError, 'duplicates'): self.plan([self.target/self.main])
        later = self.target/'9ba626afa44a3aa3.patch_1101'; later.write_bytes(b'other')
        with self.assertRaisesRegex(ValueError, 'later'): self.plan()
        later.unlink(); other = self.mods/'other'; other.mkdir(); (other/self.main).write_bytes(b'other')
        with self.assertRaisesRegex(ValueError, 'collides'): self.plan()
        (other/self.main).unlink()
        self.prepared['selection']['Files'] = [{'Name': self.main}]
        with self.assertRaisesRegex(ValueError, 'follow'): self.plan()

    def test_wrong_manifest_pin_rejected(self):
        self.plan()
        with self.assertRaisesRegex(ValueError, 'manifest pin'):
            overlay.plan(self.source, self.manifest, '0'*64, self.prepared, self.target, self.mods, [])

    def test_stage_records_before_copy_and_restores_existing_and_absent(self):
        old = self.target/(self.main+'.gpu_resources'); old.write_bytes(b'old gpu')
        self.doc['files'][old.name]['previousSha256'] = overlay.digest(old)
        self.plan()
        base = self.source/'9ba626afa44a3aa3.patch_10'; base.write_bytes(b'base')
        self.prepared['output'] = str(self.source)
        self.prepared['selection']['Files'][0].update(Size=4, Sha256=overlay.digest(base))
        for name in ('manifest.json', 'clonedivers-export.json'): (self.source/name).write_text('{}')
        prepared = self.root/'prepared.json'; prepared.write_text(json.dumps(self.prepared))
        for name, version in [('chaos-invasions','0.5.2'), ('empire-lego-yoda','0.2.3'), ('starwars-localization','0.2.1')]:
            p = self.root/f'forge-mods/{name}/dist/{name}-{version}.zip'; p.parent.mkdir(parents=True); p.write_bytes(b'code')
        area = self.root/'qa'; area.mkdir()
        copy = qa.shutil.copy2
        receipts = []
        def checked_copy(src, dst, *args, **kwargs):
            if Path(src).parent == self.source and Path(src).name.startswith(self.main):
                state = json.loads((area/'active-candidate.json').read_text())
                installed = self.target/Path(src).name
                row = next(r for r in state['changes'] if r['target'] == str(installed))
                self.assertEqual(row['candidate'], overlay.digest(Path(src)))
                if row['backup']: self.assertEqual(overlay.digest(Path(row['backup'])), row['previous'])
                receipts.append(str(installed))
            return copy(src, dst, *args, **kwargs)
        with patch.multiple(qa, REPO=self.root, FORGE=self.mods.parent, AREA=area,
                            BACKUP_ROOT=self.root/'backups'), patch.object(qa, 'idle'), \
                patch.object(qa, 'code_archive_target', side_effect=lambda mods,p,*args: mods/p.name), \
                patch.object(qa.shutil, 'copy2', side_effect=checked_copy):
            state = qa.stage(prepared, 'inherited', asset_overlay_directory=self.source,
                             asset_overlay_manifest=self.manifest,
                             asset_overlay_sha256=overlay.digest(self.manifest))
            self.assertEqual(len(receipts), 3)
            self.assertIsNotNone(state['assetOverlay'])
            qa.restore()
        self.assertEqual(old.read_bytes(), b'old gpu')
        self.assertFalse((self.target/self.main).exists())
        self.assertFalse((self.target/(self.main+'.stream')).exists())


if __name__ == '__main__':
    unittest.main()
