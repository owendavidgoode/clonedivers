"""Focused authored-LUT and packed v2 preservation checks; no runtime access."""
import importlib.util
import math
from pathlib import Path
import struct
import unittest

spec=importlib.util.spec_from_file_location('stud_v2_test',Path(__file__).with_name('build-lego-stud-blaster-v2.py'))
v=importlib.util.module_from_spec(spec)
spec.loader.exec_module(v)


class NativeMaterialCandidate(unittest.TestCase):
    def setUp(self):
        self.parts=tuple((v.SOURCE/f'd1c943c12a564150{s}').read_bytes() for s in ('.main','.stream','.gpu'))

    def test_all_authored_rows_and_mips_are_finite_and_colors_match(self):
        for name,(color,roughness) in v.STYLE.items():
            with self.subTest(style=name):
                output,edits=v.recolor_lut(*self.parts,color,roughness)
                self.assertEqual(len(output),1928)
                self.assertTrue(all(math.isfinite(x[0]) for x in struct.iter_unpack('<e',output)))
                for y in range(8):
                    for c in (1,3,6,7,13,17,18,19,20):
                        actual=struct.unpack_from('<4e',output,(y*23+c-1)*8)
                        for a,b in zip(actual[:3],color): self.assertAlmostEqual(a,b,delta=.0003)
                    self.assertAlmostEqual(struct.unpack_from('<e',output,(y*23+10)*8)[0],roughness,delta=.0003)
                    self.assertEqual(struct.unpack_from('<4e',output,(y*23+7)*8),(0.,0.,0.,0.))
                touched={(e['row'],e['column'],c) for e in edits for c in e['channels']}
                for y in range(8):
                    for x in range(23):
                        for c in range(4):
                            if (y,x+1,c) not in touched:
                                off=(y*23+x)*8+c*2
                                self.assertEqual(output[off:off+2],self.parts[2][off:off+2])

    def test_rejects_wrong_format_size_stream_and_nonfinite_color(self):
        bad=bytearray(self.parts[0]);struct.pack_into('<I',bad,320,28)
        cases=((bytes(bad),b'',self.parts[2],(.1,.1,.1),.3),
               (self.parts[0],b'x',self.parts[2],(.1,.1,.1),.3),
               (self.parts[0],b'',self.parts[2][:-8],(.1,.1,.1),.3),
               (*self.parts,(float('nan'),.1,.1),.3))
        for case in cases:
            with self.subTest(case=case[-2:]),self.assertRaises(ValueError):v.recolor_lut(*case)

    def test_actual_v2_changes_only_material_bindings_and_lut_payloads(self):
        def read(path):
            companions=tuple(path.with_name(path.name+s) for s in v.B.P.SUFFIXES)
            return {r[:2]:v.B.P.Resource(path,r,companions).parts() for r in v.B.P.directory(path)}
        before=read(v.QA/'lego-stud-blaster-native-material-diagnostic-v1/9ba626afa44a3aa3.patch_1101')
        after=read(v.QA/'lego-stud-blaster-candidate-v2/9ba626afa44a3aa3.patch_1102')
        self.assertEqual(len(after),5)
        old=before[v.B.UNIT,v.B.P.UNIT];new=after[v.B.UNIT,v.B.P.UNIT]
        self.assertEqual(old[1:],new[1:])
        changed={i for i,(a,b) in enumerate(zip(old[0],new[0],strict=True)) if a!=b}
        at=v.B.u32(old[0],112);count=v.B.u32(old[0],at);keys=list(v.B.V.material_map(old[0]))
        allowed={i for k in v.DRAW_KEYS for i in range(at+4+4*count+8*keys.index(k),at+4+4*count+8*keys.index(k)+8)}
        self.assertLessEqual(changed,allowed)
        native=(v.SOURCE/'ddaa95e612f4468f.main').read_bytes()
        lut_at=v.texture_bindings(native)[v.B.H.murmur64('material_lut')>>32][1]
        for name,(color,roughness) in v.STYLE.items():
            mat_id=v.B.H.murmur64(f'clonedivers/lego_stud_blaster/v2/{name}/material')
            tex_id=v.B.H.murmur64(f'clonedivers/lego_stud_blaster/v2/{name}/material_lut')
            material=after[mat_id,v.B.V.MATERIAL]
            restored=bytearray(material[0]);restored[lut_at:lut_at+8]=native[lut_at:lut_at+8]
            self.assertEqual(bytes(restored),native);self.assertEqual(material[1:],(b'',b''))
            texture=after[tex_id,v.TEXTURE]
            self.assertEqual(texture[:2],self.parts[:2])
            self.assertEqual(texture[2],v.recolor_lut(*self.parts,color,roughness)[0])


if __name__=='__main__':unittest.main()
