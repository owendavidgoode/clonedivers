"""Regression checks for the November 28 player-reported failures."""
import ast
import importlib.util
import json
from pathlib import Path
import re
import struct
import sys
import unittest

import build_clones_r26 as B
from test_clones_r26 import _make_synthetic_stock_unit

ROOT = Path(__file__).resolve().parent


def load(name, filename):
    spec = importlib.util.spec_from_file_location(name, ROOT / filename)
    result = importlib.util.module_from_spec(spec)
    sys.modules[name] = result
    spec.loader.exec_module(result)
    return result


W = load('weapon_bounds_recovery', 'restore-weapon-preview-bounds.py')
I = load('venator_recovery', 'restore-venator-intro.py')


class LiveFeedbackTests(unittest.TestCase):
    def test_registered_difficulty_matches_official_name_hash_contract(self):
        self.assertEqual(B.murmur64a('skyeshade/hell_forge/hell_forge#item') >> 32, 3369641098)
        header = (ROOT.parent / 'forge-mods/chaos-invasions/src/d12_native_slot.h').read_text()
        item_id = int(re.search(r'#define D12_UNLOCK_ITEM_ID\s+0x([0-9A-F]+)u', header)[1], 16)
        definitions = re.findall(r'static const char kD12EntryJson\[\] =\s*(.*?);', header, re.S)
        self.assertEqual(len(definitions), 2)
        for definition in definitions:
            entry = json.loads(''.join(ast.literal_eval(s) for s in re.findall(r'"(?:\\.|[^"\\])*"', definition)))
            self.assertEqual(entry['mixId'], B.murmur64a(entry['name'] + '#item') >> 32)
            self.assertEqual(entry['mixId'], item_id)
            self.assertEqual((entry['copyOf'], entry['level']), (2695783738, 12))

    def test_weapon_repair_changes_only_bounds(self):
        old = _make_synthetic_stock_unit()
        expanded = B.patch_unit_bounds_and_matmap(old, old, (-1.5,-1.5,-2.2,1.5,1.5,2.5), 3.2)
        repaired = W.restore_bounds(expanded, old)
        allowed = set()
        for field in (48,100):
            for target, source in zip(B.VC.pointers(repaired,field), B.VC.pointers(old,field), strict=True):
                if field == 100:
                    offsets = [(target+8,source+8)]
                else:
                    count, levels = struct.unpack_from('<II',old,source+12)
                    offsets = [(target+struct.unpack_from('<I',repaired,target+20+4*levels+4*i)[0],
                                source+struct.unpack_from('<I',old,source+20+4*levels+4*i)[0]) for i in range(count)]
                for target, source in offsets:
                    self.assertEqual(repaired[target:target+28],old[source:source+28])
                    allowed.update(range(target,target+28))
        self.assertEqual(len(repaired),len(expanded))
        self.assertTrue(all(a==b or i in allowed for i,(a,b) in enumerate(zip(repaired,expanded,strict=True))))
        self.assertIn(0x968211C0033DCE64,B.PREVIEW_WEAPON_UNITS)
        # A correctly bounded rifle still renders tiny when its attached muzzle,
        # magazine or optic retains the generic wearable bounds.
        for attachment in (0x756E3FDACA41CFCA, 0xA4FA3EF43A8CECAF, 0xF9F37DCCE764FAD6,
                           0x129E5FB1B13C2018, 0x2457B559AA341CC1, 0xCC4CD9593ABB87BE,
                           0xBD4245DCFD4B832F, 0x8F6F7C8C1E4B9B6D):
            self.assertIn(attachment, B.PREVIEW_WEAPON_UNITS)
        self.assertNotIn(0x7DCB6F44AF36ADA1,B.PREVIEW_WEAPON_UNITS)

    def test_intro_keeps_unrelated_events_and_resources(self):
        for codec in (0x40001,0x10001):
            record = struct.pack('<BIIIBI',2,13,I.A.SOUND_ID,codec,2,I.A.SOURCE_ID)
            hirc = struct.pack('<I',1)+record
            bank = bytes(16)+struct.pack('<4sI',b'HIRC',len(hirc))+hirc
            def resource(payload):
                return I.V.Resource([0]*13,(payload,b'',b''),'fixture')
            video = I.I.INTRO,I.I.BINK
            audio = I.A.STREAM_ID,I.A.STREAM_TYPE
            bank_key = I.A.BANK_ID,I.A.BANK_TYPE
            original = {video:resource(b'old-video'),audio:resource(b'old-audio'),bank_key:resource(bank),(12,34):resource(b'other')}
            replacement = {video:resource(b'venator'),audio:resource(b'soundtrack')}
            changed = I.restore(original,replacement)
            self.assertEqual(changed[video].payloads,replacement[video].payloads)
            self.assertEqual(changed[audio].payloads,replacement[audio].payloads)
            self.assertEqual(changed[12,34].payloads,original[12,34].payloads)
            self.assertEqual(sum(a!=b for a,b in zip(bank,changed[bank_key].payloads[0],strict=True)),int(codec!=0x10001))


if __name__ == '__main__':
    unittest.main()
