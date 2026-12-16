"""Negative controls for texture geometry, array boundaries and E-Web winding."""
import importlib
from pathlib import Path
import struct
import subprocess
import sys
import unittest

import numpy as np
from PIL import Image

import visual_checks_v25 as C
import visuals_v25 as V

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
B = importlib.import_module("build-empire-visuals-v25")


def fixture(layers: int = 1) -> tuple:
    raw = bytearray(340)
    raw[192:196] = b"DDS "
    struct.pack_into("<I",raw,196,124)
    raw[276:280] = b"DX10"
    struct.pack_into("<4I",raw,320,98,3,0,layers)
    return V.resident(raw,8,8,4,98,bytes(range(112*layers)))


class TextureTests(unittest.TestCase):
    def test_array_tail_is_layer_local(self):
        raw,stream,gpu = V.cap(fixture(2),4)
        self.assertEqual(gpu,bytes(range(64,112))+bytes(range(176,224)))
        self.assertEqual(V.check((raw,stream,gpu))["layers"],2)

    def test_truncation_and_overrun(self):
        head,_,data = fixture()
        for bad in (data[:-1],data+b"x"):
            with self.assertRaisesRegex(ValueError,"chain size"):
                V.check((head,b"",bad))

    def test_odd_blocks(self):
        self.assertEqual(V.size(7,9,71),48)
        self.assertEqual(V.size(1,1,83),16)

    def test_duplicate_tail_and_table(self):
        head,_,data = fixture()
        head = bytearray(head)
        struct.pack_into("<II",head,4,1,1)
        for i,values in enumerate([(112,8,8,64),(48,4,4,80),(32,2,2,96),(16,1,1,0)]):
            struct.pack_into("<IHHI",head,16+12*i,*values)
        self.assertEqual(V.check((head,data,data[64:]))["resident"],(4,4))
        with self.assertRaisesRegex(ValueError,"resident tail"):
            V.check((head,data,data[:48]))
        head[24] ^= 1
        with self.assertRaisesRegex(ValueError,"mip table"):
            V.check((head,data,data[64:]))

    def test_winding(self):
        tetra = np.array([[0,0,0],[1,0,0],[0,1,0],[0,0,1]],float)[
            [[0,2,1],[0,1,3],[0,3,2],[1,2,3]]]
        C.closed_surface(tetra)
        with self.assertRaisesRegex(ValueError,"negative"):
            C.closed_surface(tetra[:,::-1])
        tetra[0] = tetra[0,::-1]
        with self.assertRaisesRegex(ValueError,"inconsistent"):
            C.closed_surface(tetra)

    def test_codec_readback(self):
        codec = V.STAGE/"bc/bin/EmpireBC/release/EmpireBC.exe"
        with subprocess.Popen([codec],stdin=-1,stdout=-1) as proc:
            try:
                for fmt in (83,98):
                    for width in (1,4,7,16):
                        for color in ((255,0,0,255),(26,132,247,0),(127,127,255,255)):
                            image = Image.new("RGBA",(width,5),color)
                            data = B.encode(proc,image,fmt)
                            self.assertEqual(data,B.encode(proc,image,fmt))
                            pixels = np.array(B.decode(data,width,5,fmt),dtype=int)
                            channels = 2 if fmt==83 else 4
                            self.assertLessEqual(np.abs(pixels[:,:,:channels]-color[:channels]).max(),1)
            finally:
                proc.stdin.write(bytes(4))
                proc.stdin.close()
                self.assertEqual(proc.wait(),0)


if __name__=="__main__":
    unittest.main()
