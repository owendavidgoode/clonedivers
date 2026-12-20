"""Regression checks for r71. Real-asset corruption tests modify only in-memory copies."""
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
import r70_build as build
import r70_census as census
import r70_evidence as evidence
import r70_mesh as M
import r70_motion as motion
import r70_verify as verify
import r71_aat_wreck as aat
import r71_pelican as pelican


def texture(fmt, levels, payload):
    header = bytearray(340)
    header[192:196] = b"DDS "
    header[276:280] = b"DX10"
    struct.pack_into("<I", header, 196, 124)
    struct.pack_into("<4I", header, 320, fmt, 3, 0, 1)
    return V.resident(header, 4, 4, levels, fmt, payload)


class Contracts(unittest.TestCase):
    def test_scene_graph_parent_sentinel_and_bounds(self):
        raw = bytearray(128 + 16 + 2 * 136)
        struct.pack_into("<I", raw, 52, 128)
        struct.pack_into("<I", raw, 128, 2)
        at = 128 + 16 + 2 * 128
        struct.pack_into("<4H", raw, at, 0, 0xFFFF, 1, 0)
        pelican.check_parents(raw)
        for invalid in (0xFFFF, 2, 3):
            with self.subTest(index=invalid), self.assertRaisesRegex(ValueError, "SceneGraph parent"):
                struct.pack_into("<H", raw, at + 6, invalid)
                pelican.check_parents(raw)

    def test_black_final_aat_mip(self):
        payload = b"\x01\x01\x01\xff" * 20 + b"\0\0\0\xff"
        with self.assertRaisesRegex(ValueError, "Pure black AAT albedo at mip 2"):
            verify.texture(texture(28, 3, payload), generated=False, albedo=True, profile="full", wreck=True)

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


class Readback(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.delta = verify.read("full")
        cls.pack = A.r69()
        cls.kits = A.selectors(cls.pack)
        cls.native = A.Native()
        kx = verify.O.slots(cls.kits["d11da85b"], 0)[0]
        cls.helmet = cls.delta[kx, A.UNIT].parts()

    def test_base_stops_before_overlays(self):
        self.assertEqual(max(A.patch_number(ref.path.name) for ref in self.pack.values()), 1066)
        self.assertFalse({(verify.title.LOGO, A.TEX), (verify.title.BACKDROP, A.TEX)} & self.pack.keys())
        for profile in verify.F.PROFILES:
            selected = verify.pins.selected(profile)
            self.assertTrue(all(A.patch_number(n) <= 1066 for n in selected))

    def test_catalog_slots_gates_and_blobs(self):
        catalog = P.read(build.CANDIDATE)["pack"]
        handoff = P.read(build.VISUAL)["files"]["empire"]
        self.assertEqual(catalog["version"], "2026.12.20-r71")
        self.assertEqual(catalog["totalSize"], sum(r["size"] for r in catalog["files"]))
        self.assertEqual(len(handoff), 90)
        self.assertEqual([r for r in catalog["files"] if A.patch_number(r["name"]) <= 1071],
                         [r for r in P.read(A.R70)["pack"]["files"] if A.patch_number(r["name"]) <= 1071])
        audio = P.read(build.AUDIO)["files"]["empire"] if build.AUDIO.is_file() else []
        self.assertEqual([r for r in catalog["files"] if 1076 <= A.patch_number(r["name"]) <= 1080], audio)
        visual = [r for r in catalog["files"] if A.patch_number(r["name"]) in build.SHARDS]
        self.assertEqual(len(visual), len(handoff))
        files = build.shards()
        self.assertEqual(len(files), 75)
        checked = set()
        for info in files:
            path = A.STAGE / info["path"]
            digest = info["sha256"]
            if digest not in checked:
                self.assertEqual(V.digest(A.STAGE / "blobs" / digest), digest)
                checked.add(digest)
            gates = [("droids", "mixed-droids"), ("mixed-droids", None)] if path.name.startswith(
                build.PACK + "1081") else [(None, None)]
            for rows in (handoff, visual):
                entries = [r for r in rows if r["name"] == path.name and r["textureProfiles"] == [path.parent.name]]
                self.assertEqual([(r.get("option"), r.get("unlessOption")) for r in entries], gates)
                for row in entries:
                    self.assertEqual((row["modes"], row["size"], row["sha256"]), (["empire"], info["bytes"], digest))
                    self.assertEqual(row["url"], build.URL + digest if info["bytes"] else "")
        self.assertIn(P.sha(b""), checked)
        self.assertTrue(all("option" not in r for r in visual if A.patch_number(r["name"]) != 1081))

    def test_pelican_crane_skin_and_far_transition(self):
        for profile in verify.F.PROFILES:
            with self.subTest(profile=profile):
                ship = V.archive(build.folder(profile) / (build.PACK + "1074"))
                raw = V.cpu(ship[pelican.PELICAN, A.UNIT])
                check = verify.aircraft_checks(pelican.PELICAN, raw)
                self.assertEqual(check["bones"], [12])
                self.assertEqual(check["craneTriangles"], [0] * 5)
                tie = V.cpu(ship[pelican.TIE, A.UNIT])
                self.assertEqual(verify.aircraft_checks(pelican.TIE, tie)["bones"], [1] * 9)
                broken = bytearray(raw)
                mesh = table(raw, 100)[verify.C.VC.lod_descriptors(raw)[-1][0]]
                struct.pack_into("<I", broken, mesh + u(raw, mesh + 124) + 12 * 24 + 16, 3)
                with self.assertRaisesRegex(ValueError, "crane"):
                    verify.aircraft_checks(pelican.PELICAN, broken)
                broken = bytearray(raw)
                lod, = table(raw, 48)
                struct.pack_into("<f", broken, lod + u(raw, lod + 32) + 4, 0.)
                with self.assertRaisesRegex(ValueError, "unordered LOD"):
                    verify.aircraft_checks(pelican.PELICAN, broken)

    def test_tk_left_arm_canonical_binds(self):
        name = verify.O.slots(self.kits["f7e6f127"], 0)[61]
        self.assertEqual(name, 0xC317592295BB9375)
        world = verify.O.canonical_world(self.pack, self.kits[verify.O.BASE], 0)
        raw = V.cpu(self.delta[name, A.UNIT])
        check = verify.canonical_binds(raw, world)
        self.assertGreater(check["matrices"], 0)
        self.assertLessEqual(check["maxIdentityError"], 1e-5)
        skin = table(raw, 88)[0]
        damaged = bytearray(raw)
        struct.pack_into("<f", damaged, skin + u(raw, skin + 4), 2.)
        with self.assertRaisesRegex(ValueError, "B-01 inverse bind"):
            verify.canonical_binds(damaged, world)

    def test_biker_scout_close_up_lod(self):
        for kit in ("55fd699b", "16e1b9d3"):
            for body in verify.O.BOTH:
                name = verify.O.slots(self.kits[kit], body)[20]
                raw = V.cpu(self.delta[name, A.UNIT])
                ranges = verify.lod_ranges(raw)
                self.assertTrue(all(high >= 100 and low == 0 for high, low in ranges))
                lod = table(raw, 48)[0]
                bad = bytearray(raw)
                struct.pack_into("<f", bad, lod + u(raw, lod + 20), 99.)
                with self.assertRaisesRegex(ValueError, "LOD range"):
                    verify.lod_ranges(bad)

    def test_guard_step_and_cape_clearance(self):
        def get(kit, slot, body):
            key = verify.O.slots(self.kits[kit], body)[slot], A.UNIT
            return M.surfaces(self.delta[key].parts(), strict=True)

        for kit in ("30e54b57", "fde8f657"):
            for body in verify.O.BOTH:
                with self.subTest(kit=kit, body=body):
                    result = verify.fit.guard(get, kit, body)
                    self.assertEqual(result["exposedPixelsThroughCape"], 0)
                    self.assertEqual(len(result["stepPanelTravelMetres"]), 6)

    def test_destroyer_durasteel_ion_and_mesh_emitters(self):
        result = verify.fleet_checks(self.delta, self.pack, self.native)
        self.assertEqual(result["material"], "0a9023450171d391")
        self.assertEqual(result["greenKeysRemaining"], 0)
        self.assertEqual(sum(result["greenKeysRemoved"].values()), 245)
        self.assertEqual(set(result["meshEmitters"]), {"b3bb8df17a584b21", "e8daf8e422cf5f8b"})
        key = int(next(iter(result["greenKeysRemoved"])), 16), verify.fleet.fx.PARTICLES
        with self.assertRaisesRegex(ValueError, "Green ship particle"):
            verify.fleet_checks(self.delta | {key: self.pack[key]}, self.pack, self.native)
        for n in verify.fleet.PODS:
            self.assertFalse(A.draws(V.cpu(self.delta[n, A.UNIT])))

    def test_aat_detached_turret_and_zero_black_mips(self):
        self.assertEqual(aat.WRECK, 0x5721A2904FD3A147)
        key = aat.WRECK, A.UNIT
        parts = self.delta[key].parts()
        self.assertTrue(P.unit_safe(parts, self.native.parts(key)[0]))
        self.assertEqual(verify.lod_ranges(parts[0]), [[100., 0.]])
        self.assertEqual({mid for _, _, mid in A.draws(parts[0])}, {0x171E1EEEB61D2D5B})
        for n in (0x409453F3DD0D353E, 0xA3387E9ECB7BD18B, 0x05D91C15B10F081E):
            data = self.delta[n, A.TEX].parts()
            result = verify.texture(data, generated=True, albedo=True, profile="full", wreck=True)
            self.assertEqual(result["blackTexelsAllMips"], 0)
            self.assertEqual(result["albedoMips"], 13)

    def test_skin_and_optical_axis(self):
        raw, _, gpu = self.helmet
        lenses, = [s for s in M.surfaces(self.helmet, strict=True) if s.material == 0x96E81FC26D6D5E04]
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
        original = self.native.parts(key)[0]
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
        pack, kits = self.pack, self.kits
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
        pack, kits = self.pack, self.kits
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
        data = bytearray(self.native.parts((0x8503212F3BB085A7, motion.ANIM))[0])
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
        protected = set(edits["protected"])
        self.assertEqual(verify.O.protected(self.kits), protected)
        for k in protected:
            for name in A.units(self.kits[k]):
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
        V.STAGE, P.ROOT, P.OLD = root, root, A.TOOLS.parent
        # The existing v25 tests launch the apphost from its original build layout.
        shutil.copytree(build.CODEC.parent, root / "bc/bin/EmpireBC/release")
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
            fixtures="A scratch copy of the ship helper and the staged .NET 8 EmpireBC build.",
            codecSha256=V.digest(build.CODEC),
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
