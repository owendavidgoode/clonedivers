"""Regression checks for the capital-art faults reproduced in the sharp live frame."""
import unittest
from tools.clonewars_v23.skybox_meshes import (
    make_acclamator_mesh, make_lucrehulk_mesh, make_bolt_mesh,
    make_hull_flash_mesh, validate_skybox_mesh,
)


class CapitalArtTest(unittest.TestCase):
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


if __name__ == '__main__':
    unittest.main()
