"""Texture and UV contracts for the separately staged material correction."""
import math
import struct
import unittest

from tools.clonewars_v23.hull_surfaces import mip_chain, panel_rgba, rgba_main, surface_uv


class HullSurfacesTest(unittest.TestCase):
    def test_real_panel_detail_and_full_mip_chain(self) -> None:
        pixels = panel_rgba((166, 176, 190, 255), .38)
        chain, count = mip_chain(pixels, 256, 256)
        self.assertEqual(count, 9)
        self.assertEqual(len(chain), 4 * sum((256 >> i) ** 2 for i in range(9)))
        self.assertGreater(len(set(pixels[0::4])), 20)
        self.assertEqual(set(pixels[3::4]), {97})

    def test_exact_sdk_dds_envelope(self) -> None:
        main = rgba_main(123, 256, 256, 9)
        self.assertEqual(len(main), 340)
        self.assertEqual(struct.unpack_from('<3I', main), (123, 0, 0xFFFFFFFF))
        self.assertEqual(main[192:196], b'DDS ')
        self.assertEqual(struct.unpack_from('<2I', main, 204), (256, 256))
        self.assertEqual(struct.unpack_from('<I', main, 220)[0], 9)
        self.assertEqual(struct.unpack_from('<5I', main, 320), (28, 3, 0, 1, 0))

    def test_surface_uv_varies_and_sphere_poles_stay_finite(self) -> None:
        self.assertNotEqual(surface_uv((0, 0, 0), (0, 0, 1), 'deck'),
                            surface_uv((48, 48, 0), (0, 0, 1), 'deck'))
        for z in (-130, 0, 130):
            self.assertTrue(all(math.isfinite(v) for v in surface_uv((0, -15, z), (0, 0, 1), 'central_core_sphere')))


if __name__ == '__main__':
    unittest.main()
