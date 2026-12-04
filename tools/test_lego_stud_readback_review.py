"""Independent tiny asset-readback corruption checks; no build/game/executable access."""
import hashlib
import importlib.util
from pathlib import Path
import struct
import unittest


ROOT = Path(__file__).resolve().parents[1]
QA = Path('D:/ClaudeWork/qa/v230-holistic')
spec = importlib.util.spec_from_file_location('stud_readback_review', ROOT/'tools/validate-lego-stud-blaster-candidate.py')
check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check)


class PackedCandidateReview(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        archive = QA/'lego-stud-blaster-candidate-v1/9ba626afa44a3aa3.patch_1100'
        source = QA/'lego-stud-blaster-source'
        if not archive.is_file() or not (source/'redeemer-native.main').is_file():
            raise unittest.SkipTest('Pinned small QA asset fixtures unavailable')
        resources = {row[:2]: check.P.Resource(archive, row, tuple(archive.with_name(archive.name+s)
                     for s in check.P.SUFFIXES)).parts() for row in check.P.directory(archive)}
        cls.raw, _, cls.gpu = resources[check.UNIT, check.P.UNIT]
        cls.stock = (source/'redeemer-native.main').read_bytes()
        cls.materials = {key[0]: parts for key, parts in resources.items() if key[1] == check.V.MATERIAL}
        cls.shader = ((source/'70cd11d0bb7dbd9e.material').read_bytes(), b'', next(iter(cls.materials.values()))[2])
        pins = ((cls.stock, '33dd97e509e0351ca74789efb932e94bff0af74ec4c1cab9a7094f5e93f4abd3'),
                (cls.shader[0], '7a9a6bc62c1c67b2b129c88c85f6ad4015d5526064e0941502c79c4860ae0ead'),
                (cls.shader[2], '708b1d6de20d8e94996741b4e8cebd957b9f6469df2ca39825a0df73c162307c'))
        for blob, expected in pins:
            if hashlib.sha256(blob).hexdigest() != expected:
                raise ValueError('Pinned cached asset fixture differs')

    def inspect(self, raw):
        return check.inspect(bytes(raw), self.gpu, self.stock, self.materials, self.shader)

    def test_untouched_packed_candidate_stays_valid(self):
        report, _ = self.inspect(self.raw)
        self.assertFalse(report['runtimeAccepted'])
        self.assertEqual({row['triangles'] for row in report['meshes']}, {872})

    def test_empty_visible_lod_draw_is_rejected(self):
        raw = bytearray(self.raw)
        mesh = check.V.pointers(raw, 100)[4]
        groups, offset = struct.unpack_from('<2I', raw, mesh+120)
        for group in range(groups):
            struct.pack_into('<I', raw, mesh+offset+24*group+16, 0)
        with self.assertRaises(ValueError):
            self.inspect(raw)

    def test_collapsed_lod_culling_bounds_are_rejected(self):
        raw = bytearray(self.raw)
        lod = check.V.pointers(raw, 48)[0]
        footers, levels = struct.unpack_from('<2I', raw, lod+12)
        self.assertGreater(footers, 0)
        footer = lod + check.u32(raw, lod+20+4*levels)
        struct.pack_into('<7f', raw, footer, *([0.0]*7))
        with self.assertRaises(ValueError):
            self.inspect(raw)

    def test_draw_gap_and_overlap_are_rejected(self):
        for corruption in ('gap', 'overlap'):
            with self.subTest(corruption=corruption):
                raw = bytearray(self.raw)
                mesh = check.V.pointers(raw, 100)[4]
                offset = check.u32(raw, mesh+124)
                if corruption == 'gap':
                    length = check.u32(raw, mesh+offset+16)
                    struct.pack_into('<I', raw, mesh+offset+16, length-3)
                else:
                    start = check.u32(raw, mesh+offset+24+12)
                    struct.pack_into('<I', raw, mesh+offset+24+12, start-3)
                with self.assertRaises(ValueError):
                    self.inspect(raw)

    def test_lod_triangle_topology_change_is_rejected(self):
        gpu = bytearray(self.gpu)
        layout = check.V.pointers(self.raw, 92)[0]
        offset = check.u32(self.raw, layout+424)
        first, second = struct.unpack_from('<2H', gpu, offset)
        struct.pack_into('<2H', gpu, offset, second, first)
        with self.assertRaises(ValueError):
            check.inspect(self.raw, bytes(gpu), self.stock, self.materials, self.shader)

    def test_original_four_corruption_controls_still_refuse(self):
        for corruption in ('controller', 'bad_index', 'material', 'bone'):
            with self.subTest(corruption=corruption):
                raw, gpu, materials = bytearray(self.raw), bytearray(self.gpu), dict(self.materials)
                layout = check.V.pointers(raw, 92)[0]
                if corruption == 'controller': raw[32] ^= 1
                if corruption == 'bad_index': struct.pack_into('<H', gpu, check.u32(raw, layout+424), 65535)
                if corruption == 'material': materials.pop(next(iter(materials)))
                if corruption == 'bone': gpu[check.u32(raw, layout+416)+32] = 1
                with self.assertRaises(ValueError):
                    check.inspect(bytes(raw), bytes(gpu), self.stock, materials, self.shader)


if __name__ == '__main__':
    unittest.main()
