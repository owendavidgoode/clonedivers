"""Regression checks for the capital-art faults reproduced in the sharp live frame."""
import struct
import unittest
from tools.clonewars_v23 import build_skybox_units as sky
from tools.clonewars_v23.skybox_meshes import (
    make_acclamator_mesh, make_arquitens_mesh, make_cr90_mesh, make_lucrehulk_mesh,
    make_mc80_mesh, make_nebulon_mesh, make_tie_ln_mesh, make_xwing_mesh,
    make_bolt_mesh, make_hull_flash_mesh, validate_skybox_mesh,
)


class CapitalArtTest(unittest.TestCase):
    def test_emissive_materials_keep_opaque_black_illuminate_data(self):
        template = bytearray(1408)
        struct.pack_into('<Q', template, 24, 0xEF9B3FC2FC1BA61E)
        struct.pack_into('<I', template, 64, 3)
        opaque_black = 0xCA1E54F3C95C7FA3
        struct.pack_into('<3I3Q', template, 136, 0x90B84A53, 0xE67AC0C7, 0x4C567810,
                         opaque_black, 0xEC1F3E75FCE06E31, 0xC10BB68A979BD6A6)
        ids, resources, deps = sky.build_private_materials_and_textures(
            bytes(template), sky.rgba_main(0, 1, 1, 1), {}, set())
        self.assertIn((opaque_black, sky.TEX_T), deps)
        for style in ('rep_bridge_glow', 'flash_gold', 'cis_hangar_glow'):
            with self.subTest(style=style):
                material = resources[ids[style], sky.MAT_T].parts()[0]
                keys = struct.unpack_from('<3I', material, 136)
                bindings = dict(zip(keys, struct.unpack_from('<3Q', material, 148)))
                self.assertEqual(bindings, {
                    0x4C567810: 0x8D5B7465B94BCDCF,
                    0x90B84A53: opaque_black,
                    0xE67AC0C7: sky.murmur64a(f'clonedivers/skybox/v1/tex/{style}_albedo'),
                })

    def test_carrier_has_low_command_cap_and_dark_docking_mouths(self):
        mesh = make_lucrehulk_mesh()
        report = validate_skybox_mesh(mesh, 'lucrehulk')
        self.assertLessEqual(report['boundsMaxM'][2], 134.)
        self.assertNotIn('core_command_citadel', report['components'])
        self.assertIn('docking_mouth_roof_-1.0', report['components'])
        self.assertTrue(all(f['material'] != 'cis_hangar_glow' for f in mesh.faces
                            if f['component'].startswith('forward_mandible_')))
        # The native-scale sphere should remain; removing the core would hide the fault.
        core = [f for f in mesh.faces if f['component'] == 'central_core_sphere']
        self.assertGreater(len(core), 2500)
        self.assertLess(sum(f['material'] == 'cis_blue_stripe' for f in core) / len(core), .03)

    def test_combat_streak_and_flash_no_longer_capital_sized(self):
        bolt = validate_skybox_mesh(make_bolt_mesh('vfx_bolt_red'), 'bolt')
        self.assertAlmostEqual(bolt['boundsMaxM'][1] - bolt['boundsMinM'][1], 32.)
        self.assertLessEqual(bolt['boundsMaxM'][0] - bolt['boundsMinM'][0], 1.44)
        flash = validate_skybox_mesh(make_hull_flash_mesh(), 'flash')
        self.assertEqual(flash['boundsMaxM'], [5.5, 5.5, 5.5])

    def test_assault_ship_keeps_wedge_and_restrained_windows(self):
        mesh = make_acclamator_mesh()
        report = validate_skybox_mesh(mesh, 'acclamator')
        self.assertEqual(report['boundsMaxM'][:2], [138., 256.])
        self.assertTrue(any(f['component'].startswith('flank_machinery_') for f in mesh.faces))
        window_indices = {i for f in mesh.faces if f['component'] == 'bridge_window_7' for i in f['indices']}
        points = [mesh.positions[i] for i in window_indices]
        self.assertLess(max(p[2] for p in points) - min(p[2] for p in points), .6)

    def test_gcw_capital_and_fighter_meshes_geometry_and_materials(self):
        specs = (
            ('arquitens', make_arquitens_mesh(), 150.0, 420.0),
            ('mc80', make_mc80_mesh(), 450.0, 950.0),
            ('nebulon', make_nebulon_mesh(), 220.0, 480.0),
            ('cr90', make_cr90_mesh(), 110.0, 260.0),
            ('tie_ln', make_tie_ln_mesh(), 5.0, 24.0),
            ('xwing', make_xwing_mesh(), 8.0, 28.0),
            ('bolt_green', make_bolt_mesh('vfx_bolt_green'), 30.0, 34.0),
        )
        for label, mesh, min_len, max_len in specs:
            with self.subTest(label=label):
                rep = validate_skybox_mesh(mesh, label)
                length_y = rep['boundsMaxM'][1] - rep['boundsMinM'][1]
                self.assertGreaterEqual(length_y, min_len)
                self.assertLessEqual(length_y, max_len)
                used = {f['material'] for f in mesh.faces}
                self.assertTrue(used.issubset(set(sky.GCW_MATERIAL_STYLES)), used)

    def test_gcw_native_skybox_assets_compile_unit_safe_and_dx12_clean(self):
        import empire_port as P
        import r70_assets as A
        import r70_verify as RV
        import verify_candidate as VC

        if not (A.FORGE / 'clones/verification/native-index-25480438.json').exists():
            self.skipTest('Native Build 25480438 data not mounted')

        native = A.Native()
        stk_m, _, stk_g = native.parts((0x0F3F333C23700D53, sky.UNIT_T))
        vista_mat = native.parts((sky.NATIVE_VISTA_TEMPLATE_MAT, sky.MAT_T))[0]
        emis_mat = native.parts((sky.NATIVE_EMIS_CHILD_MAT, sky.MAT_T))[0]
        native_index = native.index

        resources, retained_deps, report = sky.build_gcw_skybox_assets(
            stk_m, stk_g, vista_mat, emis_mat, native_index, set()
        )
        self.assertEqual(set(report['units']), {
            'arquitens', 'mc80', 'nebulon', 'cr90',
            'tie_ln', 'xwing', 'bolt_green', 'bolt_red', 'hull_flash',
        })
        self.assertIn((sky.NATIVE_VISTA_SHADER_MAT, sky.MAT_T), retained_deps)
        self.assertIn((sky.NATIVE_EMIS_ROOT_MAT, sky.MAT_T), retained_deps)

        scan = VC.geometry_provider_scan(resources, native_index)
        self.assertEqual(scan['unitsScanned'], 9)
        self.assertEqual(scan['findings'], [])

        for (rid, rtype), gen in resources.items():
            m, s, g = gen.parts()
            if rtype == sky.UNIT_T:
                self.assertTrue(P.unit_safe((m, s, g), stk_m))
                self.assertEqual(VC.lod_descriptors(m), [[1]])
            elif rtype == sky.MAT_T:
                self.assertEqual(struct.unpack_from('<I', m, 0)[0], 0x120)
                parent = struct.unpack_from('<Q', m, 24)[0]
                self.assertIn(parent, (sky.NATIVE_VISTA_SHADER_MAT, sky.NATIVE_EMIS_ROOT_MAT))
            elif rtype == sky.TEX_T:
                for profile in ('full', 'lighter', 'reduced1024', 'reduced512', 'potato256'):
                    RV.texture((m, s, g), generated=True, albedo=(len(g) > 4), profile=profile)


if __name__ == '__main__':
    unittest.main()
