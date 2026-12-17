import struct
import unittest

from visual_asset_audit import ENTRY, archive, shader_issues, check_draws, check_lod_steps, shader_root


def patch(version: int, size: int = 24) -> bytes:
    header = struct.pack('<III', 0xf0000011, 1, 1).ljust(104, b'\0')
    row = ENTRY.pack(0xa27d943b47749d46, 0xeac0b497876adedf, 184, 0, 0, 0, 0,
                     size, 0, 510848, 0, 0, 0)
    return header + row + struct.pack('<6I', version, 1, 24, 136, 510848, 0)


class ShaderAuditTests(unittest.TestCase):
    def test_build_header(self):
        self.assertEqual(archive(patch(0x120)), {})
        for version in (0x11f, 0x121):
            with self.assertRaisesRegex(ValueError, 'DX12 shader a27d943b47749d46.*expected 0x0120'):
                archive(patch(version))

    def test_reference_without_gpu_payload_is_not_a_root(self):
        reference = bytearray(patch(0x108))
        struct.pack_into('<I', reference, 104+64, 0)
        with self.assertRaisesRegex(ValueError, 'inconsistent DX12 shader GPU size'):
            archive(reference)
        struct.pack_into('<I', reference, 184+16, 0)
        self.assertEqual(archive(reference), {})

    def test_invalid_extent(self):
        for size in (0, 23, 25):
            with self.assertRaisesRegex(ValueError, 'truncated DX12'):
                archive(patch(0x120, size))

    def test_only_matching_higher_patch_repairs_stale_shader(self):
        headers = {'old': {}, 'repair': {}}
        archive(patch(0x11f), headers['old'])
        archive(patch(0x120), headers['repair'])
        old = dict(name='9ba626afa44a3aa3.patch_6', modes=['clonedivers', 'commandos'], sha256='old')
        repair = dict(old, name='9ba626afa44a3aa3.patch_52', sha256='repair')
        self.assertEqual(shader_issues([repair, old], headers), [])
        self.assertEqual(len(shader_issues([old], headers)), 2)
        for change in (dict(option='droids'), dict(name='9ba626afa44a3aa3.patch_5'),
                       dict(name='aaaaaaaaaaaaaaaa.patch_52')):
            self.assertEqual(len(shader_issues([old, repair | change], headers)), 2)
        issues = shader_issues([old, repair | dict(modes=['clonedivers'])], headers)
        self.assertEqual(len(issues), 1)
        self.assertEqual(issues[0][:2], ['commandos', old['name']])
        self.assertIn('0x011f', issues[0][-1])


class WeaponTests(unittest.TestCase):
    @staticmethod
    def weapon(offset, value, active=True):
        data = bytearray(416)
        struct.pack_into('<II', data, 48, 336, 112)
        struct.pack_into('<I', data, 112, 1)
        struct.pack_into('<16f', data, 128, 1,0,0,0,1,0,0,0,1,0,0,0,1,1,1,0)
        struct.pack_into('<16f', data, 192, 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1)
        struct.pack_into('<I', data, 100, 264)
        struct.pack_into('<II', data, 264, 1, 8)
        struct.pack_into('<I', data, 272+36, int(active))
        struct.pack_into('<II', data, 336, 1, 8)
        struct.pack_into('<III', data, 356, 1, 0, 24)
        for at in (280, 368):
            struct.pack_into('<7f', data, at, 0, 0, 0, 0, 0, 0.001, 0.002)
        struct.pack_into('<f', data, 400, 1)
        struct.pack_into('<f', data, offset, value)
        header = struct.pack('<III', 0xf0000011, 1, 1).ljust(104, b'\0')
        row = ENTRY.pack(0x968211c0033dce64, 0xe0a48d0be9a7453f, 184, 0, 0, 0, 0, len(data), 0, 0, 0, 0, 0)
        return archive(header+row+data)['968211c0033dce64']['errors']

    def test_helper_scale_only_ignored_when_inactive(self):
        self.assertEqual(self.weapon(176, 1e-12, False), [])
        self.assertIn('scale', self.weapon(176, 1e-12)[0])

    def test_disabled_bounds_must_be_finite(self):
        for value in (float('nan'), float('inf')):
            self.assertIn('bounds', self.weapon(280, value, False)[0])

    def test_disabled_parent_and_palette_scales(self):
        from visual_asset_audit import unit
        for dependency in ('child', 'palette'):
            data = bytearray(640)
            struct.pack_into('<I', data, 52, 112)
            struct.pack_into('<I', data, 112, 2)
            struct.pack_into('<I', data, 100, 400)
            struct.pack_into('<II', data, 400, 1, 8)
            if dependency == 'palette':
                struct.pack_into('<H', data, 390, 1)
                struct.pack_into('<I', data, 88, 480)
                struct.pack_into('<7I', data, 480, 1, 8, 1, 0, 16, 0, 0)
            self.assertIn('node 0 invalid weapon transform scale', unit(data, weapon=True)['errors'])

    def test_transition_cannot_alias_footer(self):
        from visual_asset_audit import unit
        data = bytearray(256)
        struct.pack_into('<I', data, 48, 128)
        struct.pack_into('<II', data, 128, 1, 8)
        struct.pack_into('<4I', data, 148, 1, 1, 28, 28)
        with self.assertRaisesRegex(ValueError, 'overlapping weapon LOD'):
            unit(data, weapon=True)

    def test_unordered_transitions(self):
        blob = bytearray(200)
        struct.pack_into('<I', blob, 48, 100)
        struct.pack_into('<II', blob, 100, 1, 8)
        struct.pack_into('<4I', blob, 120, 0, 2, 28, 40)
        struct.pack_into('<ffIffI', blob, 136, 1, .5, 0, .5, 0, 0)
        check_lod_steps(blob, [])
        struct.pack_into('<f', blob, 148, .75)
        with self.assertRaisesRegex(ValueError, 'unordered'):
            check_lod_steps(blob, [])

    def test_draw_index_and_binding(self):
        b = bytearray(1000)
        struct.pack_into('<3I', b, 92, 128, 0, 600)
        struct.pack_into('<II', b, 128, 1, 8)
        struct.pack_into('<II', b, 600, 1, 8)
        struct.pack_into('<II', b, 136+352, 3, 12)
        struct.pack_into('<II', b, 136+392, 3, 0)
        struct.pack_into('<4I', b, 136+416, 0, 36, 36, 6)
        struct.pack_into('<I', b, 608+36, 1)
        struct.pack_into('<II', b, 608+104, 1, 128)
        struct.pack_into('<III', b, 608+120, 1, 132, 7)
        struct.pack_into('<6I', b, 608+132, 0, 0, 3, 0, 3, 0)
        struct.pack_into('<I', b, 112, 800)
        struct.pack_into('<IIQ', b, 800, 1, 7, 123)
        self.assertEqual(check_draws(b, bytes(36)+struct.pack('<3H', 0, 1, 2)), {123})
        with self.assertRaisesRegex(ValueError, 'index outside'):
            check_draws(b, bytes(36)+struct.pack('<3H', 0, 1, 3))

    def test_recursive_shader_parent(self):
        ref = lambda parent: (bytes(24)+struct.pack('<Q', parent), b'')
        materials = {1: ref(2), 2: ref(3), 3: (struct.pack('<6I', 0x120,0,0,0,1,0), b'x')}
        self.assertEqual(shader_root(1, materials.get), 3)
        for bad in (None, ref(1), (struct.pack('<6I', 0x11f,0,0,0,1,0), b'x')):
            materials[3] = bad
            with self.assertRaises(ValueError):
                shader_root(1, materials.get)

    def test_small_flat_part(self):
        self.assertEqual(self.weapon(400, 1), [])

    def test_bad_mesh_and_lod_bounds(self):
        for at, value in [(280, float('nan')), (292, -1), (300, 0), (304, 0), (392, float('inf'))]:
            with self.subTest(at=at):
                self.assertIn('bounds', self.weapon(at, value)[0])

    def test_equipped_scale_collapses_an_otherwise_valid_preview(self):
        self.assertIn('collapsed transformed weapon bounds', self.weapon(232, 0.0001)[0])

    def test_degenerate_local_world_and_lod_scales(self):
        for at, value in [(176, 0), (192, 1e-12), (400, 0), (400, float('nan'))]:
            with self.subTest(at=at):
                self.assertIn('scale', self.weapon(at, value)[0])

    def test_rejects_duplicate_or_overlapping_lod_and_bone_tables(self):
        from visual_asset_audit import unit
        # Duplicate LOD table entries referencing the same footer
        dup_lod = bytearray(460)
        struct.pack_into('<II', dup_lod, 48, 336, 112)
        struct.pack_into('<I', dup_lod, 112, 1)
        struct.pack_into('<16f', dup_lod, 128, 1,0,0,0,1,0,0,0,1,0,0,0,1,1,1,0)
        struct.pack_into('<16f', dup_lod, 192, 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1)
        struct.pack_into('<III', dup_lod, 336, 2, 12, 12)
        with self.assertRaisesRegex(ValueError, 'duplicate'):
            unit(bytes(dup_lod), weapon=True)

        # Two distinct LOD table entries whose footers overlap at offset 416
        overlap_lod = bytearray(460)
        struct.pack_into('<II', overlap_lod, 48, 336, 112)
        struct.pack_into('<I', overlap_lod, 112, 1)
        struct.pack_into('<16f', overlap_lod, 128, 1,0,0,0,1,0,0,0,1,0,0,0,1,1,1,0)
        struct.pack_into('<16f', overlap_lod, 192, 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1)
        struct.pack_into('<III', overlap_lod, 336, 2, 12, 36)
        struct.pack_into('<III', overlap_lod, 348 + 12, 1, 0, 68)
        struct.pack_into('<III', overlap_lod, 372 + 12, 1, 0, 44)
        struct.pack_into('<7ff', overlap_lod, 416, 0, 0, 0, 1, 1, 1, 1, 1)
        with self.assertRaisesRegex(ValueError, 'overlapping weapon LOD'):
            unit(bytes(overlap_lod), weapon=True)

        # Overlapping bone maps
        overlap_bone = bytearray(360)
        struct.pack_into('<I', overlap_bone, 52, 112)
        struct.pack_into('<I', overlap_bone, 112, 1)
        struct.pack_into('<I', overlap_bone, 88, 264)
        struct.pack_into('<III', overlap_bone, 264, 2, 12, 28)
        struct.pack_into('<4I', overlap_bone, 276, 4, 0, 32, 0)
        struct.pack_into('<4I', overlap_bone, 292, 4, 0, 16, 0)
        with self.assertRaisesRegex(ValueError, 'overlapping bone map|bad bone count'):
            unit(bytes(overlap_bone), weapon=False)

        # Two distinct UNIT entries exceeding aggregate payload budget
        unit_payload = bytearray(256)
        struct.pack_into('<I', unit_payload, 52, 112)
        struct.pack_into('<I', unit_payload, 112, 1)
        hdr = struct.pack('<III', 0xf0000011, 1, 2).ljust(104, b'\0')
        start0 = 104 + 160
        row0 = ENTRY.pack(0x1111111111111111, 0xe0a48d0be9a7453f, start0, 0, 0, 0, 0, len(unit_payload), 0, 0, 0, 0, 0)
        row1 = ENTRY.pack(0x2222222222222222, 0xe0a48d0be9a7453f, start0 + 16, 0, 0, 0, 0, len(unit_payload) - 16, 0, 0, 0, 0, 0)
        with self.assertRaisesRegex(ValueError, 'truncated UNIT'):
            archive(hdr + row0 + row1 + unit_payload)
        # Padded archive so aggregate size passes and check_disjoint catches the overlap
        with self.assertRaisesRegex(ValueError, 'overlapping UNIT payload'):
            archive(hdr + row0 + row1 + unit_payload + bytes(len(unit_payload)))


if __name__ == '__main__':
    unittest.main()
