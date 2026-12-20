"""Negative controls for r70 readback. Real-asset tests use read-only copies in memory."""
from __future__ import annotations

import io
import shutil
import struct
import sys
import unittest
from uuid import uuid4

import numpy as np

import r70_assets as A
from r70_assets import P, V, table, u
import r70_census as census
import r70_evidence as evidence
import r70_mesh as M
import r70_motion as motion
import r70_verify as verify


def texture(fmt, levels, payload):
    header = bytearray(340)
    header[192:196] = b"DDS "
    header[276:280] = b"DX10"
    struct.pack_into("<I", header, 196, 124)
    struct.pack_into("<4I", header, 320, fmt, 3, 0, 1)
    return V.resident(header, 4, 4, levels, fmt, payload)


class Contracts(unittest.TestCase):
    def test_nearest_sample_one_based(self):
        samples = [24, 48, 72, 96]
        self.assertEqual([census.mic_frame(samples, n / 48, 48) for n in (24, 36, 37, 48, 84, 85)],
                         [1, 1, 2, 2, 3, 4])
        for value in (0, 3):
            with self.assertRaisesRegex(ValueError, "outside capture"):
                census.mic_frame(samples, value, 48)

    def test_oct_normal_round_trip(self):
        normals = M.normalize(np.vstack([np.eye(3), -np.eye(3),
                                        np.random.default_rng(25480438).normal(size=(1024, 3))]))
        decoded = M.normals(M.pack_normals(normals))
        self.assertGreater(np.sum(normals * decoded, axis=1).min(), .99999)

    def test_invalid_bc7_mode_or_incomplete_pyramid(self):
        flags = dict(generated=False, albedo=False, profile="full")
        block = b"\x40" + bytes(15)
        ok = texture(98, 3, 3 * block)
        self.assertEqual(verify.texture(ok, **flags)["mips"], 3)
        with self.assertRaisesRegex(ValueError, "BC7 mode"):
            verify.texture(texture(98, 3, 2 * block + bytes(16)), **flags)
        with self.assertRaisesRegex(ValueError, "Incomplete pyramid"):
            verify.texture(texture(98, 2, 2 * block), **flags)
        with self.assertRaisesRegex(ValueError, "chain size"):
            verify.texture((*ok[:2], ok[2][:-1]), **flags)

    def test_opaque_proxy(self):
        flags = dict(generated=False, albedo=True, profile="full")
        payload = bytes(80)
        check = verify.texture(texture(28, 3, b"\xff\x00\xff\x00" + payload), **flags)
        self.assertEqual(check["opaqueMagenta"], 0)
        with self.assertRaisesRegex(ValueError, "#FF00FF"):
            verify.texture(texture(28, 3, b"\xff\x00\xff\xff" + payload), **flags)

    def test_magenta_final_mip(self):
        parts = texture(28, 3, bytes(80) + b"\xff\x00\xff\xff")
        with self.assertRaisesRegex(ValueError, "albedo at mip 2"):
            verify.texture(parts, generated=False, albedo=True, profile="full")

    def test_dx12_shader_inheritance(self):
        child = bytes(24) + struct.pack("<Q", 2), b""
        root = bytearray(24)
        struct.pack_into("<I", root, 0, 0x120)
        struct.pack_into("<I", root, 16, 4)
        resources = {1: child, 2: (root, b"DXBC")}
        self.assertEqual(verify.audit.shader_root(1, resources.get), 2)
        root[0] -= 1
        with self.assertRaisesRegex(ValueError, "stale shader root"):
            verify.audit.shader_root(1, resources.get)
        resources[2] = child
        with self.assertRaisesRegex(ValueError, "parent cycle"):
            verify.audit.shader_root(1, resources.get)
        del resources[2]
        with self.assertRaisesRegex(ValueError, "missing material"):
            verify.audit.shader_root(1, resources.get)


@unittest.skipUnless((A.STAGE / "full" / (verify.PACK + "1072")).is_file() and A.EMPIRE.is_dir(),
                     "Requires materialized r69 and built Full r70")
class Readback(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.delta = verify.read("full")
        cls.helmet = cls.delta[0x748fd144e22d74f4, A.UNIT].parts()

    def test_skin_and_optical_axis(self):
        raw, _, gpu = self.helmet
        _, lenses = M.surfaces(self.helmet, strict=True)
        self.assertLess(abs(verify.O.eye_pitch(lenses)), .01)
        mesh, group, _ = A.draws(raw)[0]
        layout = table(raw, 92)[u(raw, mesh + 60)]
        fields = M.attributes(raw, layout)
        stride, start = u(raw, layout + 356), u(raw, layout + 416)
        count = u(raw, layout + 352)
        for channel, data, reason in [(6, [255] * 4, "index"), (7, [0] * 8, "index"),
                                      (7, list(struct.pack("<4e", .75, 0, 0, 0)), "weights")]:
            with self.subTest(channel=channel, data=data):
                bad = bytearray(gpu)
                offset = start + fields[channel, 0][1]
                np.ndarray((count, len(data)), "u1", bad, offset, (stride, 1))[:] = data
                with self.assertRaisesRegex(ValueError, reason):
                    M.load_group((raw, b"", bad), mesh, group, 0, strict=True)

    def test_index_group_span(self):
        raw, _, gpu = self.helmet
        mesh, group, _ = A.draws(raw)[0]
        layout = table(raw, 92)[u(raw, mesh + 60)]
        width = 2 << u(raw, layout + 396)
        offset = u(raw, layout + 424) + width * u(raw, group + 12)
        bad = bytearray(gpu)
        bad[offset:offset + width] = u(raw, group + 8).to_bytes(width, "little")
        with self.assertRaisesRegex(ValueError, "Index outside"):
            M.load_group((raw, b"", bad), mesh, group, 0, strict=True)

    def test_idle_bank_integrity(self):
        key = motion.IDLE, motion.ANIM
        original = A.Native().parts(key)[0]
        after = self.delta[key].parts()[0]
        self.assertEqual(motion.no_reverse(original), after)
        with self.assertRaisesRegex(ValueError, "nonzero Y"):
            motion.check(original, original)
        bad = bytearray(after)
        bad[-12] ^= 1
        with self.assertRaisesRegex(ValueError, "copies differ"):
            motion.check(original, bad)
        bad = bytearray(after)
        for offset in (0, len(bad) // 2):
            bad[offset] ^= 1
        with self.assertRaisesRegex(ValueError, "Unexpected animation byte change"):
            motion.check(original, bad)

    def test_orbital_pack_distortion(self):
        pack = A.r69()
        kits = A.selectors(pack)
        for body in (0, 1):
            k = verify.O.slots(kits["f34064ac"], body)[20]
            _, damaged = M.surfaces(pack[k, A.UNIT].parts())
            with self.assertRaisesRegex(ValueError, "triangle|garment span"):
                verify.edge_limit(damaged, k)
            fixed = M.surfaces(self.delta[k, A.UNIT].parts(), strict=True)
            tank, = [s for s in fixed if len(s.faces) == 6567]
            self.assertLess(verify.edge_limit(tank, k), .125)
            self.assertLess(abs(tank.uv).max(), 1.)

    def test_shoulder_lod_donor(self):
        pack = A.r69()
        kits = A.selectors(pack)
        for body in (0, 1):
            a, b = (verify.O.slots(kits[k], body)[80] for k in ("9f73133e", "38aa207d"))
            command, medic = V.cpu(pack[a, A.UNIT]), V.cpu(pack[b, A.UNIT])
            changed = self.delta[a, A.UNIT].parts()
            self.assertEqual(M.VC.lod_descriptors(command), [])
            self.assertEqual(M.VC.lod_descriptors(changed[0]), [[3], [2], [1]])
            self.assertTrue(P.unit_safe(changed, command))
            for lod in range(3):
                self.assertEqual(len(M.surfaces(changed, lod, strict=True)), 1)
            bad = bytearray(medic)
            bad[table(medic, 100)[1] + 40] ^= 1
            with self.assertRaisesRegex(ValueError, "shoulder graphs"):
                verify.C.shoulder_lods(command, bad)

    def test_bridge_direction_uses_rotation(self):
        data = bytearray(A.Native().parts((0x8503212F3BB085A7, motion.ANIM))[0])
        hull = motion.track(data, 4)[2]
        path = motion.bridge_path(data, hull)
        self.assertEqual(path["motion"], "bow-first")
        self.assertEqual(path["sternMetres"], 0.)
        # Swap the parent's endpoints without changing its orientation.
        _, (start, end), _ = motion.track(data, 3)
        for bank in (0, len(data) // 2):
            a, b = bank + start.offset, bank + end.offset
            data[a:a + 12], data[b:b + 12] = data[b:b + 12], data[a:a + 12]
        with self.assertRaisesRegex(ValueError, "opposes bow"):
            motion.bridge_path(data, hull)

    def test_bink_index_and_packet_spans(self):
        pack = V.archive(A.EMPIRE / (verify.PACK + "1013"))
        data = pack[0x5263c1fe0615c6ad, evidence.BINK].parts()[1]
        result = evidence.inspect_video(io.BytesIO(data), 0, len(data))
        self.assertEqual(result["frames"], 2)
        with self.assertRaisesRegex(ValueError, "Truncated"):
            evidence.inspect_video(io.BytesIO(data[:-1]), 0, len(data) - 1)
        for at, value, reason in ((64, u(data, 60), "index"), (72, len(data), "video span")):
            bad = bytearray(data)
            struct.pack_into("<I", bad, at, value)
            with self.assertRaisesRegex(ValueError, reason):
                evidence.inspect_video(io.BytesIO(bad), 0, len(bad))

    def test_protected_kit_cannot_leak_through_alias(self):
        edits = P.read(A.STAGE / "armory-edits.json")
        census_rows = P.read(A.STAGE / "armory-playtest-census.json")
        protected = set(edits["protected"])
        self.assertTrue(verify.O.KEEP <= protected)
        for k in protected.intersection(census_rows["kits"]):
            for name in A.units(census_rows["kits"][k]):
                self.assertNotIn((name, A.UNIT), self.delta)

    def test_potato_protected_gpu_recovery(self):
        pins = verify.pins
        with pins.at_tier("potato256") as tier:
            for patch in ("1041", "1044"):
                name = verify.PACK + patch
                main = tier.locate(name)
                gpu = name + ".gpu_resources"
                path = tier.scratch / gpu
                if not path.exists():
                    path = tier.potato_gpu(name, main)
                self.assertEqual(V.digest(path), tier.rows[gpu]["sha256"])
                self.assertNotIn(gpu, tier.missing)
            model = 0x643DD1548BBA9C13, A.UNIT
            source = V.archive(A.EMPIRE / (verify.PACK + "1041"))[model].parts()
            reduced = tier.pack[model].parts()[2]
            self.assertEqual(pins.compact_lego(source, reduced), reduced)
            with self.assertRaisesRegex(ValueError, "Compact LEGO layout"):
                pins.compact_lego(source, reduced[:-1])

    def test_potato_relay_matches_existing_pins(self):
        pins = verify.pins
        source = V.archive(A.EMPIRE / pins.SHELL_ARCHIVE)
        self.assertEqual(source.keys(), pins.R65_LOW_PINS.keys())
        for key, ref in source.items():
            original = ref.parts()
            main, stream, gpu = pins.relay_shell(key, original)
            self.assertEqual(P.sha(main), pins.R65_LOW_PINS[key])
            self.assertEqual((stream, gpu), original[1:])
            damaged = bytes([original[0][0] ^ 1]) + original[0][1:]
            with self.assertRaisesRegex(ValueError, "Relay shell payload"):
                pins.relay_shell(key, (damaged, *original[1:]))


def receipt():
    """Run the offline repository checks in scratch and retain the exact passing test names."""
    import test_empire_port
    import test_imperial_v25
    import test_prepare_droids
    import test_prepare_lighter
    import test_visuals_v25

    root = A.STAGE / ("archive-test-" + uuid4().hex)
    root.mkdir()
    old = V.STAGE, P.ROOT, P.OLD
    try:
        V.STAGE, P.ROOT, P.OLD = A.STAGE, root, A.TOOLS.parent
        helper = "archive-fixture/ship-helper"
        shutil.copytree(A.FORGE / helper, root / helper)
        modules = [sys.modules[__name__], test_visuals_v25, test_prepare_lighter, test_prepare_droids, test_empire_port]
        loader = unittest.defaultTestLoader
        suite = unittest.TestSuite(loader.loadTestsFromModule(m) for m in modules)
        suite.addTest(loader.loadTestsFromTestCase(test_imperial_v25.StreamTests))
        stream = io.StringIO()
        result = unittest.TextTestRunner(stream=stream, verbosity=2).run(suite)
        print(stream.getvalue())
        passed = result.wasSuccessful() and not result.skipped
        A.save(A.STAGE / "verification/tests.json", dict(
            python=sys.version, passed=passed, testsRun=result.testsRun,
            failures=len(result.failures), errors=len(result.errors), skipped=len(result.skipped),
            modules=["test_r70", *(m.__name__ for m in modules[1:]), "test_imperial_v25.StreamTests"],
            fixtures="A scratch copy of the r69 ship helper and the staged .NET 8 EmpireBC build.",
            codecSha256=V.digest(A.STAGE / "bc/bin/EmpireBC/release/EmpireBC.dll"),
            tests=[s.replace("__main__.", "test_r70.") for s in stream.getvalue().splitlines()
                   if s.startswith("test_")]))
        return 0 if passed else 1
    finally:
        V.STAGE, P.ROOT, P.OLD = old
        A.require(root.resolve().parent == A.STAGE, "Unexpected fixture path")
        shutil.rmtree(root)


if __name__ == "__main__":
    if sys.argv[1:] == ["--receipt"]:
        raise SystemExit(receipt())
    unittest.main()
