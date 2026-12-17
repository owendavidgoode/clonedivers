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
    def test_exact_caps_and_constant_armor(self):
        codec = V.STAGE/"bc/bin/EmpireBC/release/EmpireBC.exe"
        with subprocess.Popen([codec], stdin=-1, stdout=-1) as proc:
            try:
                for fmt in (83, 98, 28):
                    source = B.encode_chain(fixture()[0], Image.new("RGBA", (19, 11), (154, 70, 90, 0)), fmt, proc)
                    for limit in (8, 4, 2):
                        result = B.exact_cap(source, limit, proc)
                        self.assertEqual(result, B.exact_cap(source, limit, proc))
                        self.assertEqual(V.check(result)["width"], limit)
                        self.assertEqual(V.check(result)["mips"], limit.bit_length())
                        self.assertEqual(V.check(result)["dxgi"], fmt)
                    self.assertEqual(B.exact_cap(source, 9, proc), V.cap(source, 9))
                flat = V.resident(fixture()[0], 4, 4, 3, 71, bytes(24))
                self.assertEqual(B.improve(flat, 1039, {V.DIFFUSE}, proc, armor_bc7=True), (flat, "resident"))
                varied = (*flat[:2], bytes.fromhex("ffff000004000000")+bytes(16))
                self.assertEqual(B.improve(varied, 1039, {V.DIFFUSE}, proc)[0], varied)
                result, action = B.improve(varied, 1039, {V.DIFFUSE}, proc, armor_bc7=True)
                self.assertEqual((action, V.check(result)["dxgi"]), ("armor_bc7", 98))
            finally:
                proc.stdin.write(bytes(4))
                proc.stdin.close()
                self.assertEqual(proc.wait(), 0)

    def test_normal_filter_and_independent_mask(self):
        image = Image.new("RGBA", (2, 1))
        image.putdata([(255, 128, 90, 0), (128, 128, 90, 255)])
        x, y, blue, alpha = B.scale(image, (1, 1), True).getpixel((0, 0))
        self.assertAlmostEqual(x, 218, delta=2)
        self.assertAlmostEqual(y, 128, delta=1)
        self.assertEqual((blue, alpha), (90, 128))
        self.assertEqual(B.scale(image, (1, 1), False).getpixel((0, 0)), (192, 128, 90, 128))

    def test_bc3_blocks_cannot_be_relabelled_bc7(self):
        verify = importlib.import_module("verify-empire-textures-v25")
        source = V.resident(fixture()[0], 8, 8, 4, 77, bytes(112))
        raw, stream, gpu = B.stream_chain(B.exact_cap(source, 4, None), 2)
        verify.verify_streamed_cap(source, (raw, stream, gpu), 4, 2, None)
        for offset, value in ((320, 98), (212, 16)):
            bad = bytearray(raw)
            struct.pack_into("<I", bad, offset, value)
            with self.assertRaisesRegex(ValueError, "DXGI"):
                verify.verify_streamed_cap(source, (bad, stream, gpu), 4, 2, None)

    def test_streamed_overlay_readback(self):
        verify = importlib.import_module("verify-empire-textures-v25")
        original = B.encode_chain(fixture()[0], Image.new("RGBA", (19, 19), (0, 3, 9, 4)), 28, None)
        parts = B.stream_chain(B.exact_cap(original, 8, None), 2)
        self.assertEqual(verify.verify_streamed_cap(original, parts, 8, 2, None)["resident"], (2, 2))
        bad = (parts[0], b"x"+parts[1][1:], parts[2])
        with self.assertRaisesRegex(ValueError, "mip bytes"):
            verify.verify_streamed_cap(original, bad, 8, 2, None)
        with self.assertRaisesRegex(ValueError, "resident floor"):
            verify.verify_streamed_cap(original, parts, 8, 4, None)
        with self.assertRaisesRegex(ValueError, "single surface"):
            B.stream_chain(fixture(2), 2)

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
                    channels = 2 if fmt==83 else 4
                    for width in (1,4,7,16):
                        for color in ((255,0,0,255),(26,132,247,0),(127,127,255,255)):
                            image = Image.new("RGBA",(width,5),color)
                            data = B.encode(proc,image,fmt)
                            self.assertEqual(data,B.encode(proc,image,fmt))
                            pixels = np.array(B.decode(data,width,5,fmt),dtype=int)
                            self.assertLessEqual(np.abs(pixels[:,:,:channels]-color[:channels]).max(),1)
                    # Non-flat collinear RGBA/RG blocks (both ramp directions + interior pixel-0 near the far endpoint)
                    # exercise Mode 6 4-bit weights, anchor swap (pixel 0 <= 7), and endpoint order.
                    for weights in (np.linspace(0.0, 1.0, 16),
                                    np.array([0.78, 0.0, 1.0, 0.07, 0.14, 0.21, 0.29, 0.36,
                                              0.43, 0.50, 0.57, 0.64, 0.71, 0.85, 0.93, 1.0])):
                        for start, end in (((12, 240, 40, 255), (236, 28, 220, 15)),
                                           ((236, 28, 220, 240), (12, 240, 40, 0))):
                            t = weights.reshape(4, 4, 1)
                            a = np.array(start, dtype=float).reshape(1, 1, 4)
                            b = np.array(end, dtype=float).reshape(1, 1, 4)
                            grad = np.rint(a + (b - a) * t).astype(np.uint8)
                            image = Image.fromarray(grad, "RGBA")
                            data = B.encode(proc, image, fmt)
                            if fmt == 98:
                                self.assertEqual(data[0] & 0x7F, 0x40)
                            decoded = np.array(B.decode(data, 4, 4, fmt), dtype=int)
                            err = np.abs(decoded[:, :, :channels] - grad.astype(int)[:, :, :channels]).max()
                            # BC7 Mode 6 has 16 steps across 240 (half-step 8 + shared P-bit 1 = 9); BC5 has 8 steps (half-step = 16).
                            self.assertLessEqual(err, 9 if fmt == 98 else 17)
            finally:
                proc.stdin.write(bytes(4))
                proc.stdin.close()
                self.assertEqual(proc.wait(),0)


if __name__=="__main__":
    unittest.main()
