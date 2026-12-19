"""Read back both Lambda rigs. Run after build_lambda_wings.py with the same arguments."""
import argparse
import json
import math
from pathlib import Path
import shutil
import struct
from tempfile import gettempdir
import unittest
from uuid import uuid4

import numpy as np

import build_lambda_r55 as r55
import build_lambda_wings as wings
import empire_port as archive
from verify_candidate import lod_descriptors, material_map, pointers


def scene(unit):
    start = wings.u32(unit, 52)
    n = wings.u32(unit, start)
    local = np.frombuffer(unit, "<f4", 16*n, start + 16).reshape(n, 16)
    world = np.frombuffer(unit, "<f4", 16*n, start + 16 + 64*n).reshape(n, 4, 4)
    parents = np.frombuffer(unit, "<u2", 2*n, start + 16 + 128*n).reshape(n, 2)
    names = np.frombuffer(unit, "<u4", n, start + 16 + 132*n)
    return local, world, parents, names


def rotation(degrees):
    angle = math.radians(degrees)
    c, s = math.cos(angle), math.sin(angle)
    return np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]])


class LambdaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not hasattr(cls, "output"):  # unittest discovery, no explicit fixture directory
            cls.cache = Path(r"D:\Clonedivers-v252-blob-cache")
            if not cls.cache.is_dir():
                raise unittest.SkipTest("Supply the Empire r69 blobs via --cache and a built --output")
            # Python 3.13's private Windows temp ACL can lock out a restricted
            # runner. Inherit the test workspace permissions for these assets.
            temp = Path(gettempdir()).resolve()
            cls.output = temp / f"lambda-wings-{uuid4().hex}"
            cls.output.mkdir()
            if cls.output.resolve().parent != temp:
                raise ValueError("test output escaped its temporary directory")
            cls.addClassCleanup(shutil.rmtree, cls.output)
            wings.build(cls.cache, cls.output)
        cls.pack = json.loads(wings.MANIFEST.read_text(encoding="utf-8-sig"))["pack"]
        cls.inputs = {t: wings.source_files(cls.pack, cls.cache, t) for t in wings.PROFILES}
        cls.receipt = json.loads((cls.output / "lambda.json").read_text(encoding="utf-8"))

    def test_closed_on_wrong_pack_or_layout(self):
        with self.assertRaisesRegex(ValueError, "requires Empire"):
            wings.source_files(dict(self.pack, name="Clonedivers Forge"), self.cache, "full")
        bad = dict(self.pack, files=[dict(f, modes=["commandos"]) for f in self.pack["files"]])
        with self.assertRaisesRegex(ValueError, "Empire-only"):
            wings.source_files(bad, self.cache, "full")
        path = self.inputs["full"][wings.UNITS]
        row = next(r for r in archive.directory(path) if r[:2] == (wings.PERSONNEL, archive.UNIT))
        unit = bytearray(path.read_bytes()[row[2]:row[2] + row[7]])
        struct.pack_into("<I", unit, wings.u32(unit, 52), 136)
        with self.assertRaisesRegex(ValueError, "skin"):
            wings.add_hinges(unit)
        with self.assertRaisesRegex(ValueError, "clip sections"):
            wings.retarget_clip(bytes(128))

    def test_archive_identity_and_companions(self):
        self.assertEqual(self.receipt["mode"], "empire")
        self.assertEqual(self.receipt["base"], "2026.12.20-r69")
        self.assertEqual(self.receipt["flightDegrees"], 123)
        self.assertEqual(set(self.receipt["tiers"]), set(self.inputs))
        for tier, paths in self.inputs.items():
            with self.subTest(tier=tier):
                files = self.receipt["tiers"][tier]["files"]
                self.assertCountEqual([f["name"] for f in files], list(paths))
                self.assertEqual({p.name for p in (self.output / tier).iterdir()}, set(paths))
                for f in files:
                    path = self.output / tier / f["name"]
                    self.assertEqual(paths[f["name"]].name, f["baseSha256"])
                    self.assertEqual(path.stat().st_size, f["bytes"])
                    self.assertEqual(r55.file_sha256(path), f["sha256"])
                for filename, changed in [(wings.UNITS, 1), (wings.ANIMS, 54)]:
                    src, dst = paths[filename], self.output / tier / filename
                    a, b = src.read_bytes(), dst.read_bytes()
                    diffs = 0
                    for r, s in zip(archive.directory(src), archive.directory(dst), strict=True):
                        self.assertEqual(r[:2] + r[3:7] + r[8:], s[:2] + s[3:7] + s[8:])
                        self.assertEqual(s[2] % 16, 0)
                        self.assertLessEqual(s[2] + s[7], len(b))
                        if a[r[2]:r[2]+r[7]] != b[s[2]:s[2]+s[7]]:
                            diffs += 1
                            if filename == wings.UNITS:
                                self.assertEqual(r[:2], (wings.PERSONNEL, archive.UNIT))
                            else:
                                self.assertEqual(r[1], r55.ANIMATION)
                    self.assertEqual(diffs, changed)

    def test_leaves_skin_and_all_lods(self):
        for tier, inputs in self.inputs.items():
            with self.subTest(tier=tier):
                old, new = inputs[wings.UNITS], self.output / tier / wings.UNITS
                key = (wings.PERSONNEL, archive.UNIT)
                row = next(r for r in archive.directory(old) if r[:2] == key)
                before = old.read_bytes()[row[2]:row[2] + row[7]]
                row = next(r for r in archive.directory(new) if r[:2] == key)
                unit = new.read_bytes()[row[2]:row[2] + row[7]]
                gpu = (self.output / tier / wings.GPU).read_bytes()
                self.assertTrue(archive.unit_safe((unit, b"", gpu[row[4]:row[4]+row[9]]), before))
                self.assertEqual(material_map(unit), material_map(before))
                self.assertEqual(lod_descriptors(unit), [[n] for n in range(8, -1, -1)])
                orig = bytearray(unit[:len(before)])
                for p in (52, 88):
                    orig[p:p+4] = before[p:p+4]
                self.assertEqual(orig, before)
                local, world, parents, names = scene(unit)
                for a, b in zip(scene(before), (local, world, parents, names)):
                    np.testing.assert_array_equal(a, b[:-2])
                self.assertEqual(len(names), 139)
                self.assertEqual(names[-2:].tolist(), [0x703BF4F7, 0xAEAEBB0C])
                self.assertEqual(parents[-2:].tolist(), [[1, 13], [1, 13]])
                skin, = pointers(unit, 88)
                self.assertEqual(struct.unpack_from("<4I", unit, skin), (7, 16, 464, 492))
                self.assertEqual(struct.unpack_from("<7I", unit, skin+464), (13, 9, 39, 40, 37, 137, 138))
                self.assertEqual(struct.unpack_from("<13I", unit, skin+492),
                                 (2, 20, 3, 32, 5, 0, 5, 6, 0, 1, 2, 3, 4))
                old_skin, = pointers(before, 88)
                self.assertEqual(unit[skin+16:skin+336], before[old_skin+16:old_skin+336])
                for i in range(2):
                    bind = np.frombuffer(unit, "<f4", 16, skin+336+64*i).reshape(4, 4)
                    np.testing.assert_allclose(bind @ world[137+i], np.eye(4), atol=1e-6)
                    np.testing.assert_allclose(local[137+i, :9].reshape(3, 3), np.eye(3))
                    np.testing.assert_allclose(local[137+i, 9:12] + world[13, 3, :3],
                                               [(-1 if i == 0 else 1)*2.75, 0, .82384497], atol=1e-6)
                    np.testing.assert_array_equal(local[137+i, 12:], [1, 1, 1, 0])
                layout, = pointers(unit, 92)
                vo, _, io, _ = struct.unpack_from("<4I", unit, layout+416)
                for mesh in pointers(unit, 100):
                    draw = mesh + wings.u32(unit, mesh+124)
                    mat, base, n, start, length, palette = struct.unpack_from("<6I", unit, draw)
                    self.assertEqual((mat, base, palette), (0, 0, 0))
                    idx = np.frombuffer(gpu, "<u2", length, row[4]+io+start*2).reshape(-1, 3)
                    pos = np.ndarray((n, 3), "<f4", gpu, row[4]+vo, (28, 4))
                    bones = np.ndarray(n, "u1", gpu, row[4]+vo+24, (28,))
                    np.testing.assert_array_equal(bones, np.where(pos[:, 0] < 0, 1, 2))
                    self.assertEqual(set(bones[idx].ravel()), {1, 2})
                    self.assertTrue(np.all(bones[idx] == bones[idx[:, :1]]))
                counts = self.receipt["tiers"][tier]
                self.assertEqual(counts["portVertices"], np.count_nonzero(bones == 1))
                self.assertEqual(counts["starboardVertices"], np.count_nonzero(bones == 2))
                # Every other byte, including indices, normals, ramp weights and other units, is identical.
                expected = bytearray(inputs[wings.GPU].read_bytes())
                expected[row[4]+vo+24:row[4]+vo+28*n:28] = bones.tobytes()
                self.assertTrue(gpu == expected)
                bounds = np.array([struct.unpack_from("<7f", unit, mesh+8)
                                   for mesh in pointers(unit, 100)])
                for side in (-1, 1):
                    panel = pos[pos[:, 0]*side > 0]
                    pivot = [2.75*side, 0, .82384497]
                    for deg in range(124):
                        moved = (panel - pivot) @ rotation(side*deg) + pivot
                        self.assertTrue(np.isfinite(moved).all())
                        self.assertTrue(np.all(bounds[:, :3] <= moved.min(axis=0)))
                        self.assertTrue(np.all(bounds[:, 3:6] >= moved.max(axis=0)))
                        self.assertLess(np.linalg.norm(moved, axis=1).max(), bounds[:, 6].min())
                        if deg == 0:
                            self.assertGreater(moved[:, 2].min(), 0)
                        if deg == 123:
                            self.assertLess(moved[:, 2].min(), -5)
                            self.assertGreater(np.max(side*moved[:, 0]), 9)
                if tier == "full":
                    self.check_extraction_bind(new, gpu, pos)

    def check_extraction_bind(self, path, gpu, folded):
        row = next(r for r in archive.directory(path) if r[:2] == (wings.EXTRACTION, archive.UNIT))
        unit = path.read_bytes()[row[2]:row[2] + row[7]]
        mesh = pointers(unit, 100)[0]
        layout = pointers(unit, 92)[wings.u32(unit, mesh+60)]
        vo = row[4] + wings.u32(unit, layout+416)
        for i, side in enumerate((-1, 1)):
            draw = mesh + wings.u32(unit, mesh+124) + 24*i
            base, count = struct.unpack_from("<2I", unit, draw+4)
            panel = np.ndarray((count, 3), "<f4", gpu, vo+28*base, (28, 4))
            pivot = scene(unit)[1][223+i, 3, :3]
            # Both variants use the same geometry in different vertex order. Check
            # cruise, midway and touchdown after removing the extraction pad shift.
            for angle in (123, 61.5, 0):
                actual = (panel - pivot) @ rotation(side*(angle-135)) + pivot - [0, 2.68, 0]
                p = [side*2.75, 0, .82384497]
                expected = (folded[side*folded[:, 0] > 0] - p) @ rotation(side*angle) + p
                np.testing.assert_allclose(np.sort(actual, axis=0), np.sort(expected, axis=0), atol=2e-6)

    def test_quaternions_timing_and_native_channels(self):
        for tier, paths in self.inputs.items():
            src, dst = paths[wings.ANIMS], self.output / tier / wings.ANIMS
            old, new = src.read_bytes(), dst.read_bytes()
            animated, additive, static = set(), 0, 0
            for r, s in zip(archive.directory(src), archive.directory(dst), strict=True):
                if r[1] != r55.ANIMATION:
                    continue
                with self.subTest(tier=tier, clip=f"{r[0]:016x}"):
                    a = old[r[2]:r[2]+r[7]]
                    b = new[s[2]:s[2]+s[7]]
                    self.assertEqual(len(a), len(b))
                    half = len(b)//2
                    self.assertEqual(b[16:half], b[half+16:])
                    self.assertEqual(a[half:half+16], b[half:half+16])
                    if bytes.fromhex(r55.ADDITIVE_IDENTITY_HEX) * 2 in a:
                        self.assertEqual(a, b)
                        additive += 1
                        continue
                    duration, = struct.unpack_from("<f", b, 8)
                    if r[0] in r55.EXTRACT_LIFTOFF_CLIPS:
                        t0, t1 = 1.90, 6.20
                    elif r[0] == r55.APPROACH_FLYIN_CLIP:
                        t0, t1 = 11, 16
                    elif r[0] == r55.TUTORIAL_EXTRACT_CLIP:
                        t0, t1 = 34.30, 38.80
                    elif r[0] in (r55.GEAR_DOWN_FOLD_CLIP, r55.GEAR_UP_UNFOLD_CLIP):
                        t0, t1 = 0, duration
                    else:
                        t0 = t1 = None
                        static += 1
                    init = a.index(struct.pack("<3f", -2.75, 2.53834462, -1.790228486))
                    copy = bytearray(b[:half])
                    for i, sign in enumerate((1, -1)):
                        pos = init + 40*i + 12
                        folded = abs(struct.unpack_from("<f", a, pos+4)[0]) > .9
                        self.check_key(b, pos, sign, 135 if folded else 12)
                        copy[pos:pos+16] = a[pos:pos+16]
                    if t0 is not None:
                        animated.add(r[0])
                        k = b.index(struct.pack("<HI", 5, 134), init+80)
                        slots = (half-6-k)//52
                        self.assertGreaterEqual(slots, 70)
                        for i, sign in enumerate((1, -1)):
                            last = -1
                            for j in range(slots):
                                pos = k + (i*slots+j)*26
                                tag, bone, t = struct.unpack_from("<HIf", b, pos)
                                self.assertEqual((tag, bone), (5, 134+i))
                                self.assertGreater(t, last)
                                if j == 0:
                                    self.assertEqual(t, 0)
                                    self.assertEqual(b[pos+10:pos+26], b[init+40*i+12:init+40*i+28])
                                if t0 < t < t1:
                                    self.assertLess(t-max(t0, last), .03334)
                                last = t
                                u = max(0, min(1, (t-t0)/(t1-t0)))
                                fold = (1-math.cos(math.pi*u))*.5
                                if r[0] not in (r55.APPROACH_FLYIN_CLIP, r55.GEAR_DOWN_FOLD_CLIP):
                                    fold = 1-fold
                                self.check_key(b, pos+10, sign, 12+123*fold)
                                copy[pos+10:pos+26] = a[pos+10:pos+26]
                            self.assertEqual(last, duration)
                    self.assertEqual(copy, a[:half])
            self.assertEqual((len(animated), additive, static), (9, 12, 45))

    def check_key(self, clip, pos, sign, angle):
        x, y, z, w = struct.unpack_from("<4f", clip, pos)
        self.assertEqual((x, z), (0, 0))
        self.assertAlmostEqual(y*y + w*w, 1, delta=1e-7)
        self.assertAlmostEqual(math.degrees(2*math.atan2(sign*y, w)), angle, delta=.0001)
        c, s = 1-2*y*y, 2*y*w
        self.assertAlmostEqual(c*c+s*s, 1, delta=4e-7)
        self.assertAlmostEqual(c, math.cos(math.radians(angle)), delta=2e-6)
        self.assertAlmostEqual(s, sign*math.sin(math.radians(angle)), delta=2e-6)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    options, extra = parser.parse_known_args()
    LambdaTests.cache, LambdaTests.output = options.cache, options.output
    unittest.main(argv=[__file__, *extra])
