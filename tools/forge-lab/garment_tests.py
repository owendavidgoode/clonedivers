"""Offline C06 regressions. No cache, game files or additional assets required."""
import struct
import unittest

from garment_audit import (ENTRY, EMISSION, LENS_TEXTURE, OPTIC, PARENT, UNIT, archive,
                           choose, optics, pins, rest_error, skin, validate_selectors)


def skin_fixture():
    blob = bytearray(104)
    struct.pack_into('<4I',blob,0,1,16,80,84)
    struct.pack_into('<16f',blob,16,1,0,0,0,0,1,0,0,0,0,1,0,-1.25,0,0,1)
    struct.pack_into('<5I',blob,80,17,1,12,1,0)
    return blob


def eye_fixture():
    blob = bytearray(244)
    struct.pack_into('<Q',blob,24,PARENT)
    for at,val in [(64,1),(104,4),(120,16),(136,0xc985395a)]:
        struct.pack_into('<I',blob,at,val)
    struct.pack_into('<Q',blob,140,LENS_TEXTURE)
    for i,key in enumerate(EMISSION):
        struct.pack_into('<5I',blob,148+20*i,0,0,key,4*i,0)
        struct.pack_into('<f',blob,228+4*i,1)
    return blob


class TestGarments(unittest.TestCase):
    def test_named_helmet_menu_routes_and_alias(self):
        from garment_audit import MENU_HELMETS, menu_routes
        routes = {k:[v[0]] for k,v in MENU_HELMETS.items()}
        routes['7fa29b61'] = routes['5aaf5d66']
        menu_routes(routes)
        for key in routes:
            with self.subTest(key=key), self.assertRaisesRegex(ValueError,'helmet route|alternate selector'):
                menu_routes({**routes,key:['c96cb2e72d7a0525']})

    def test_menu_gpu_material_bind_and_dp11_exception(self):
        from garment_geometry import MENU_HELMETS, check_menu
        items, records = {}, {}
        for uid,donor,copy in MENU_HELMETS.values():
            items[uid] = dict(gpu=donor if copy else uid,helmetRig=donor)
            items[donor] = dict(gpu=donor,helmetRig=donor)
            records[uid] = records[donor] = dict(references=[donor+'.cd4238c6a0c69e32'])
        check_menu(items,records)
        for uid,donor,copy in MENU_HELMETS.values():
            altered = {**items,uid:dict(items[uid],gpu=uid if copy else donor)}
            with self.subTest(uid=uid), self.assertRaises(ValueError):
                check_menu(altered,records)
            if copy:
                with self.assertRaisesRegex(ValueError,'menu helmet'):
                    check_menu({**items,uid:dict(items[uid],helmetRig=uid)},records)
                with self.assertRaisesRegex(ValueError,'menu helmet'):
                    check_menu(items,{**records,uid:dict(references=[])})

    def test_all_baked_and_dynamic_rest_closure(self):
        rows = pins()
        self.assertEqual(len(rows),79)
        self.assertEqual(sum(len(r['meshes']) for r in rows.values()),316)
        self.assertLess(rest_error(rows),1e-6)

    def test_wrong_source_alias_with_same_valid_mesh_nodes(self):
        rows = pins()
        aliases = rows['2bb094edbc756963']['aliases']
        aliases[0]['source'],aliases[1]['source'] = aliases[1]['source'],aliases[0]['source']
        with self.assertRaisesRegex(ValueError,'rest closure'):
            rest_error(rows)

    def test_runtime_bind_layout(self):
        actual = skin(skin_fixture(),0)
        self.assertEqual(actual['map'],[17])
        self.assertEqual(actual['palette'],[[0]])
        self.assertEqual(struct.unpack('<12f',struct.pack('<12I',*actual['bind_bits'])),
                         (1,0,0,-1.25,0,1,0,0,0,0,1,0))

    def test_invalid_weight_mapping_and_nan_bind(self):
        for pos,val in ((96,1),(16,0x7fc00000),(76,0)):
            blob = skin_fixture()
            struct.pack_into('<I',blob,pos,val)
            with self.assertRaises(ValueError):
                skin(blob,0)

    def test_duplicate_archive_record(self):
        head = struct.pack('<3I',0xf0000011,0,2)+bytes(60)
        row = ENTRY.pack(1,UNIT,0,*([0]*10))
        with self.assertRaisesRegex(ValueError,'duplicate'):
            archive(head+row+row,set())

    def test_eye_shader(self):
        self.assertEqual(set(optics(eye_fixture(),OPTIC)),set(EMISSION.values()))

    def test_eye_rejects_chest_binding_or_zero_power(self):
        for at,fmt,value in [(140,'Q',0xfc6b5d1edcf6db47),(24,'Q',0),(228,'f',0),(228,'f',float('nan'))]:
            b = eye_fixture()
            struct.pack_into('<'+fmt,b,at,value)
            with self.assertRaises(ValueError):
                optics(b,OPTIC)

    def test_mixed_selection_and_override(self):
        def entry(i,**extra):
            return dict(name=f'x.patch_{i}', modes=['clonedivers','commandos'],**extra)
        files = [entry(12,option='commandos'),entry(2,unlessOption='droids'),
                 entry(3,option='mixed-droids'),entry(4,option='droids',unlessOption='mixed-droids'),
                 entry(9,textureProfiles=['lighter'])]
        for state,patch in [('mixed',3),('replacement',4),('stock',2)]:
            selected = choose(files,'commandos','full',state,'stock')
            self.assertEqual([x['name'] for x in selected],[f'x.patch_{patch}','x.patch_12'])
            self.assertEqual(len(choose(files,'clonedivers','full',state,'mixed')),1)
        with self.assertRaisesRegex(ValueError,'conflict'):
            choose(files+files,'clonedivers','full','mixed','mixed')

    def test_empty_secondary_helmet_requires_visible_primary(self):
        entries = {'item':dict(kind=1,pieces=[dict(unit=k,slot=0,body_type=3) for k in ('a','b')])}
        items = {'a':dict(nonEmptyDraws=4),'b':dict(nonEmptyDraws=0)}
        validate_selectors(items,entries)
        items['a']['nonEmptyDraws'] = 0
        with self.assertRaisesRegex(ValueError,'empty helmet'):
            validate_selectors(items,entries)

    def test_missing_lean_torso(self):
        pieces = [dict(slot=i,unit=str(i),body_type=3) for i in range(2,8)]
        pieces[0]['body_type'] = 0
        with self.assertRaisesRegex(ValueError,'empty armor item body 1'):
            validate_selectors({str(i):dict(nonEmptyDraws=4) for i in range(2,8)},
                               {'item':dict(kind=0,pieces=pieces)})

    def test_lens_region_and_texels(self):
        import numpy as np
        from garment_geometry import lenses
        eyes = np.array([[-.055,.14,1.70],[.055,.14,1.70]])
        uv = np.array([[0.,0.],[.5,.5]])
        pixels = np.full((2,2,4),255)
        self.assertEqual(lenses(eyes,uv,pixels)['left'],[255,255,255])
        pixels[1,1] = 0
        with self.assertRaisesRegex(ValueError,'dark'):
            lenses(eyes,uv,pixels)
        with self.assertRaisesRegex(ValueError,'bilateral'):
            lenses(abs(eyes),uv,pixels)


if __name__=='__main__':
    unittest.main()
