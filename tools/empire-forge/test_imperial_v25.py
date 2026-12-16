"""Exercise the stream writer and reject corrupt native/overlay contracts."""
import struct
import unittest

import build_imperial_v25 as W
import imperial_art as art
import imperial_pack as pack
from imperial_pack import B, VC, u
from ultra_streamed import stream, texture_streamed
import visuals_v25 as V


class StreamTests(unittest.TestCase):
    @staticmethod
    def example(w: int, fmt: int) -> tuple:
        header = bytearray(340)
        header[192:196] = b"DDS "
        struct.pack_into("<I",header,196,124)
        header[276:280] = b"DX10"
        struct.pack_into("<4I",header,320,fmt,3,0,1)
        n = w.bit_length()
        data = b"".join(bytes([j])*V.size(w>>j,w>>j,fmt) for j in range(n))
        return V.resident(header,w,w,n,fmt,data)

    def test_exact_floor(self):
        for fmt in (28,71,77,80,83,98):
            before = self.example(1024,fmt)
            for floor_px in (512, 128, 64):
                after = stream(before, floor_px)
                texture_streamed(before, after, floor_px)
                self.assertEqual(V.check(after)["resident"], (floor_px, floor_px))
                self.assertEqual(before[2], after[1])

    def test_odd_floor_and_no_stream(self):
        before = self.example(1000,98)
        self.assertEqual(V.check(stream(before))["resident"],(500,500))
        small = self.example(512,71)
        self.assertEqual(small,stream(small))

    def test_wrong_tail(self):
        raw,full,tail = stream(self.example(1024,83))
        with self.assertRaisesRegex(ValueError,"resident tail"):
            V.check((raw,full,tail[:-1]+b"x"))

    def test_short_chain(self):
        raw,_,gpu = self.example(1024,77)
        with self.assertRaisesRegex(ValueError,"chain"):
            stream((raw,b"",gpu[:-16]))


class BlasterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        providers = V.P.read(W.INDEX)[W.label((art.PISTOL,V.UNIT))]
        reader = B.N.NativeSlim(V.QA/"game/data")
        cls.stock = reader.resource(providers[0]["archive"],art.PISTOL,V.UNIT)[1]
        cls.ids = {name:int(item["material"],16) for name,item in
                   V.P.read(W.OUT/"weapons.json")["materials"].items()}
        cls.parts = V.archive(W.OUT/W.NAME)[art.PISTOL,V.UNIT].parts()

    def check(self, raw, gpu):
        return W.validate(art.PISTOL,(bytes(raw),b"",bytes(gpu)),self.stock,self.ids,None)

    def test_reproducible_native_build(self):
        actual, _ = pack.compile_unit(art.PISTOL,self.stock,self.ids)
        self.assertEqual(actual,self.parts)
        self.assertGreater(self.check(actual[0],actual[2])["lod0NativeGripFaces"],0)

    def test_native_change(self):
        raw,_,gpu = self.parts
        bad = bytearray(raw)
        bad[u(raw,52)+16] ^= 1
        with self.assertRaisesRegex(ValueError,"unit_safe"):
            self.check(bad,gpu)

    def test_broken_group(self):
        raw,_,gpu = self.parts
        bad = bytearray(raw)
        at = VC.pointers(raw,100)[-1]
        struct.pack_into("<I",bad,at+u(raw,at+124),999)
        with self.assertRaisesRegex(ValueError,"unit_safe"):
            self.check(bad,gpu)

    def test_skin_and_winding(self):
        raw,_,gpu = self.parts
        at = VC.pointers(raw,100)[-1]
        la = VC.pointers(raw,92)[-1]
        _,base,_,first,_,_ = pack.groups(raw,at)[-1]
        off = u(raw,la+424)+2*first
        bad = bytearray(gpu)
        a,b = struct.unpack_from("<HH",gpu,off)
        struct.pack_into("<HH",bad,off,b,a)
        with self.assertRaisesRegex(ValueError,"reversed"):
            self.check(raw,bad)
        bad = bytearray(gpu)
        bad[u(raw,la+416)+(base+a+1)*u(raw,la+356)-4] = 255
        with self.assertRaisesRegex(ValueError,"skin range"):
            self.check(raw,bad)

    def test_missing_dependency(self):
        with self.assertRaisesRegex(ValueError,"Missing supported native dependency"):
            W.D.verify_closure({},[(1,V.TEX)],{})


if __name__ == "__main__":
    unittest.main()
