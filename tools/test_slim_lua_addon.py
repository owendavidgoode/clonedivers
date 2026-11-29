import struct
import unittest

from slim_lua_addon import ROW, TYPE, embed


def rows(raw):
    _, nt, nf = struct.unpack_from('<III', raw)
    return list(ROW.iter_unpack(raw[72 + nt * 32:72 + nt * 32 + nf * 80]))


class AddonArchiveTests(unittest.TestCase):
    def test_preserves_sidecar_offsets_payloads_and_is_idempotent(self):
        original = bytearray(288)
        struct.pack_into('<III', original, 0, 0xF0000011, 1, 1)
        original[72:104] = TYPE.pack(0, 123, 1, 16, 64)
        original[104:184] = ROW.pack(456, 123, 256, 4096, 8192, 9, 10, 32, 100, 200, 16, 64, 0)
        original[256:] = bytes(range(32))
        source = b'-- HD2-Addon: mods/clonedivers/cis_fleet\nreturn true\n'
        result = embed(bytes(original), source)
        old, added = rows(result)
        self.assertEqual(old[3:7], (4096, 8192, 9, 10))
        self.assertEqual(old[8:12], (100, 200, 16, 64))
        self.assertEqual(result[old[2]:old[2]+old[7]], bytes(range(32)))
        self.assertEqual(result[added[2]+8:added[2]+added[7]], source)
        self.assertEqual(embed(result, source), result)
        changed = embed(result, source + b'-- changed\n')
        self.assertEqual(len(rows(changed)), 2)
        second = embed(result, b'-- HD2-Addon: mods/clonedivers/second\nreturn true\n')
        self.assertEqual(len(rows(second)), 3)
        self.assertEqual(rows(second)[1][1], rows(second)[2][1])
        self.assertEqual([r[12] for r in rows(second)], [0, 1, 2])

    def test_rejects_out_of_bounds_original(self):
        raw = bytearray(184)
        struct.pack_into('<III', raw, 0, 0xF0000011, 1, 1)
        raw[104:] = ROW.pack(1, 2, 999, 0, 0, 0, 0, 10, 0, 0, 16, 16, 0)
        with self.assertRaisesRegex(ValueError, 'bounds'):
            embed(bytes(raw), b'-- HD2-Addon: mods/clonedivers/test\n')


if __name__ == '__main__':
    unittest.main()
