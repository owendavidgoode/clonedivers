"""Regression checks for r72. Real-asset corruption tests modify only in-memory copies."""
from __future__ import annotations

from collections import Counter
import io
import re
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
import r70_fleet as fleet
import r70_labels as labels
import r70_mesh as M
import r70_motion as motion
import r70_verify as verify
import r71_aat_wreck as aat
import r71_pelican as pelican
import r72_bridge as bridge
import r72_officer as officer
import r72_proof as proof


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
        struct.pack_into("<4H", raw, at, 0, 0, 1, 0)
        pelican.check_parents(raw)
        for kind, invalid in ((0, 0xFFFF), (0, 2), (1, 0xFFFF), (1, 2), (1, 3)):
            with self.subTest(kind=kind, index=invalid), self.assertRaisesRegex(ValueError, "SceneGraph parent"):
                struct.pack_into("<2H", raw, at + 4, kind, invalid)
                pelican.check_parents(raw)

    def test_triangle_and_between_key_crossings(self):
        flat = np.array([[[0., 0., 0.], [2., 0., 0.], [0., 2., 0.]]])
        blade = np.array([[[.5, .5, -1.], [.5, .5, 1.], [2., 2., 0.]]])
        self.assertTrue(fleet.hulls_cross(flat, blade))
        self.assertFalse(fleet.hulls_cross(flat, blade + 5.))
        # The endpoint boxes are disjoint. Their swept volumes cross at t = .5.
        def flight(direction):
            path = np.array([[0., -4. * direction, 0., 0.], [1., 4. * direction, 0., 0.]])
            return motion.Flight(0, 0, 1., {0., 1.}, path, np.zeros((1, 4)),
                                 np.array([[0., 1., 1., 1.]]), np.eye(3), np.eye(3), False)

        intervals, gap, _ = motion.sweep(flight(1), flight(-1), np.zeros(3), np.ones(3))
        self.assertEqual(intervals, 1)
        self.assertLess(gap, 0)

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

    def test_transparent_magenta_generated_non_albedo(self):
        parts = texture(28, 3, bytes(80) + b"\xff\x00\xff\x00")
        with self.assertRaisesRegex(ValueError, "#FF00FF texel at mip 2"):
            verify.texture(parts, generated=True, albedo=False, profile="full")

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

    def test_gcw_skybox_fleet_resources_and_vista_packages(self):
        base_1074 = V.archive(build.folder("full") / (build.PACK + "1074"))
        changes, report = fleet.gcw_skybox_resources(self.native, base_1074, kits=self.kits)
        self.assertEqual(len(changes), 49)
        self.assertEqual(len(report["vistaPackagesExtended"]), 8)
        self.assertEqual(report["luaAddonKey"], "9283799d76d06123.a14e8dfa2cd117e2")
        self.assertEqual(set(report["units"]), {
            "arquitens", "mc80", "nebulon", "cr90",
            "tie_ln", "xwing", "bolt_green", "bolt_red", "hull_flash",
        })

    def test_catalog_slots_gates_and_blobs(self):
        catalog = P.read(build.CANDIDATE)["pack"]
        base = P.read(A.R71)["pack"]["files"]
        handoff = P.read(build.VISUAL)["files"]["empire"]
        self.assertEqual(catalog["version"], "2026.12.20-r72")
        self.assertEqual(catalog["gameBuild"], "25480438")
        self.assertEqual({A.patch_number(r["name"]) for r in catalog["files"]}, set(range(1000, 1087)))

        inherited = {r["sha256"]: r["url"] for r in P.read(A.R70)["pack"]["files"]}

        def retarget(r):
            return dict(r, url=inherited.get(r["sha256"], build.URL + r["sha256"]))

        self.assertTrue(all(r == retarget(r) for r in catalog["files"]))
        self.assertIn("0.2.26", catalog["notes"])
        delta = P.read(A.STAGE / "delta-blobs.json")
        self.assertEqual(delta["sha256"], V.digest(build.CANDIDATE))
        self.assertEqual({r["sha256"]: r["size"] for r in delta["blobs"]},
                         {r["sha256"]: r["size"] for r in catalog["files"] if r["sha256"] not in inherited})
        self.assertIn("2.5.5", catalog["statusNotes"])
        self.assertEqual(catalog["totalSize"], sum(r["size"] for r in catalog["files"]))
        self.assertEqual(len(handoff), 153)
        self.assertEqual([r for r in catalog["files"] if A.patch_number(r["name"]) not in (1074, 1075)],
                         [retarget(r) for r in base if A.patch_number(r["name"]) not in (1074, 1075)])
        audio_rows = [r for r in catalog["files"] if A.patch_number(r["name"]) in build.AUDIO_SLOTS]
        self.assertEqual(len(audio_rows), 24)
        self.assertEqual({A.patch_number(r["name"]) for r in audio_rows}, build.AUDIO_SLOTS)
        for row in audio_rows:
            if row["size"]:
                P.verify_source(build.AUDIO / row["sha256"], row)
                if row["sha256"] not in inherited:
                    P.verify_source(A.STAGE / "blobs" / row["sha256"], row)
        visual = [r for r in catalog["files"] if A.patch_number(r["name"]) in build.SHARDS]
        self.assertEqual(visual, [{k: v for k, v in row.items() if v is not None} for row in handoff])
        self.assertEqual([r for r in handoff if A.patch_number(r["name"]) == 1081],
                         [retarget(r) for r in P.read(aat.OUT / "files-empire.json")])
        files = build.shards()
        self.assertEqual(len(files), 105)
        checked = set()
        for row in visual:
            digest = row["sha256"]
            self.assertEqual(row["modes"], ["empire"])
            self.assertEqual(row["url"], inherited.get(digest, build.URL + digest))
            blob = A.STAGE / "blobs" / digest
            self.assertEqual(blob.stat().st_size, row["size"])
            if digest not in checked:
                self.assertEqual(V.digest(blob), digest)
                checked.add(digest)
        self.assertIn(P.sha(b""), checked)
        for info in files:
            path = A.STAGE / info["path"]
            number = A.patch_number(path.name)
            ref = {1081: 1046, 1082: 1043, 1083: 1046}.get(number)
            def gates(rows, name):
                return Counter((r.get("option"), r.get("unlessOption")) for r in rows if r["name"] == name
                               and path.parent.name in r.get("textureProfiles", verify.F.PROFILES))
            expected = gates(base, build.PACK + str(ref)) if ref else Counter([(None, None)])
            self.assertEqual(gates(visual, path.name), expected)
            primary = [r for r in visual if r["name"] == path.name and r.get("textureProfiles") == [path.parent.name]
                       and (number not in pelican.OPTIONS or r.get("option") == pelican.OPTIONS[number][0])]
            self.assertEqual(len(primary), 2 if number == 1081 else 1)
            for row in primary:
                self.assertEqual((row["size"], row["sha256"]), (info["bytes"], info["sha256"]))
        self.assertTrue(all("option" not in r and "unlessOption" not in r
                            for r in visual if A.patch_number(r["name"]) <= 1075))

    def test_option_rigs_use_matching_gpu_and_bindings(self):
        for profile in verify.F.PROFILES:
            with self.subTest(profile=profile):
                checked = verify.option_checks(profile, verify.read(profile))
                self.assertEqual({k: len(v) for k, v in checked.items()},
                                 {"covenant": 4, "mixed-covenant": 1, "droids": 7, "mixed-droids": 7})
                self.assertEqual(set(checked["mixed-covenant"]), {"da40bb347c7447f2"})
                self.assertTrue({"846bc06c6b213a06", "b16493b009eec762"} <= checked["droids"].keys())
                self.assertTrue(all(0 < item["palette"] <= 64 and item["unitSafe"] and item["identicalMappedBinds"]
                                    for option in checked.values() for item in option.values()))
                # The two source variants differ in dormant bindings, even though
                # the set of materials used by their live draws is identical.
                receipts = P.read(A.STAGE / "option-skin-audit.json")[profile]
                self.assertNotEqual(receipts["droids"]["3d9c95bd03c0c7cf"]["mainSha256"],
                                    receipts["mixed-droids"]["3d9c95bd03c0c7cf"]["mainSha256"])

    def test_winning_armory_bank_all_tiers(self):
        mapping = labels.updates(self.pack, self.kits)
        before = V.cpu(self.pack[labels.BANK])
        for profile in verify.F.PROFILES:
            with self.subTest(profile=profile):
                ref = V.archive(build.folder(profile, True) / (build.PACK + "1075"))[labels.BANK]
                raw = V.cpu(ref)
                result = labels.verify_bank(before, raw, mapping)
                self.assertEqual((result["strings"], result["matched"], result["changed"]), (3246, 26, 10))
                self.assertEqual(result["stripped"], 178)
                self.assertNotIn(b"(Replaces", raw)
                self.assertNotIn(b"[Vanilla:", raw)
                self.assertNotIn(b"(Replaces", ref.companions[0].read_bytes())
                after, fields = labels.parse_strings(raw)
                self.assertFalse(any("(Replaces" in s or "[Vanilla:" in s for s in after.values()))
                for kit, name in (("16e1b9d3", "IMPERIAL BIKER SCOUT"), ("9f3f8a17", "IMPERIAL BIKER SCOUT"),
                                  ("fde8f657", "IMPERIAL SHADOW GUARD"), ("a8bf0ccb", "IMPERIAL SHADOW GUARD"),
                                  ("d2c578e1", "KX-SERIES SECURITY DROID"), ("d11da85b", "KX-SERIES SECURITY DROID")):
                    self.assertEqual(after[self.kits[kit]["name_upper"]], name)
                bad = bytearray(raw)
                at = fields[self.kits["16e1b9d3"]["name_upper"]]
                bad[at:at + 4] = before[at:at + 4]
                with self.assertRaisesRegex(ValueError, "Armory TEXT mismatch"):
                    labels.verify_bank(before, bytes(bad), mapping)
        # Verify post-merge compatibility with kSwClonesCuratedOverrides in the same header.
        scratch = A.STAGE / ("loc-header-test-" + uuid4().hex)
        scratch.mkdir()
        try:
            emp_lines = [f'{{ {hk}u, "{row["new"]}" }},' for hk, row in mapping["updates"].items()]
            clo_lines = ['{ 0x31472F0Eu, "Clones Phase II override that must not collide with Empire." },']
            (scratch / "sw_curated_overrides.h").write_text(
                "static const SwOverride kSwEmpireCuratedOverrides[] = {\n" + "\n".join(emp_lines)
                + "\n};\nstatic const SwOverride kSwClonesCuratedOverrides[] = {\n" + "\n".join(clo_lines) + "\n};\n",
                encoding="utf-8")
            merged_map = labels.updates(self.pack, self.kits, overrides=scratch)
            self.assertTrue(all("runtimeOverride" not in r for r in merged_map["updates"].values()))
            target = scratch / "sw_curated_overrides.h"
            original = labels.empire_headers(A.TOOLS.parent / "forge-mods/starwars-localization/src")
            stripped = re.sub(r' \(Replaces [^"\n]+\)(?=")', "", original)
            expected = labels.resource(self.pack, mapping).parts()
            description = labels.CHANGES["01c2a674"][1]
            old = description + " (Replaces " + self.kits["01c2a674"]["name"] + ")"
            fixture = stripped.replace(description, old)
            self.assertIn(old, fixture)
            for text in (fixture, stripped):
                target.write_text(text, encoding="utf8")
                reconciled = labels.updates(self.pack, self.kits, overrides=scratch)
                self.assertEqual(labels.resource(self.pack, reconciled).parts(), expected)
            previous = "\n".join(f'{{ {key}u, "{row["old"]}" }},' for key, row in mapping["updates"].items()
                                 if row["id"] in labels.PREVIOUS_OVERRIDES)
            for text in (previous, re.sub(r' \(Replaces [^"\n]+\)(?=")', "", previous)):
                target.write_text(text, encoding="utf8")
                stale = labels.updates(self.pack, self.kits, overrides=scratch)
                self.assertEqual({r["id"] for r in stale["updates"].values() if "runtimeOverride" in r},
                                 labels.PREVIOUS_OVERRIDES.keys())
                self.assertEqual(labels.resource(self.pack, stale).parts(), expected)
            for wrong in (description + " (Replaces Wrong kit)", "Unrelated description"):
                target.write_text(fixture.replace(old, wrong), encoding="utf8")
                with self.assertRaisesRegex(ValueError, "Unexpected runtime text"):
                    labels.updates(self.pack, self.kits, overrides=scratch)
        finally:
            shutil.rmtree(scratch)

    def test_aircraft_endpoints_and_lambda_wings(self):
        base = P.read(A.R71)["pack"]["files"]
        pins = verify.pins
        pinned = {r[0] for r in pins.parse_tie_pins(pins.TIE / "repaired_streamed_assets.h")}
        self.assertFalse(pelican.AIRCRAFT.intersection(pinned | {n for n, _ in pins.eweb_pins()}))
        for profile in verify.F.PROFILES:
            source = pelican.tier_units(base, A.BLOBS, profile, 1038)
            shard = V.archive(build.folder(profile) / (build.PACK + "1074"))
            for n in pelican.AIRCRAFT:
                with self.subTest(profile=profile, unit=f"{n:016x}"):
                    key = n, A.UNIT
                    parts = shard[key].parts()
                    original = source[key].parts()
                    self.assertTrue(P.unit_safe(parts, original[0]))
                    self.assertEqual(parts[1:], original[1:])
                    check = verify.aircraft_checks(n, parts[0])
                    self.assertTrue(all(hi >= 100 and lo == 0 for hi, lo in check["lodRanges"]))
                    if n == pelican.LAMBDA:
                        self.assertTrue(P.unit_safe(parts, self.native.parts(key)[0]))
                        self.assertEqual((check["nodes"], check["wingNodes"]), (139, [137, 138]))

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
        self.assertEqual(result["nativeParticles"], 3010)
        self.assertEqual(sum(result["greenKeysRemoved"].values()), 669)
        self.assertEqual(result["greenKeysRemoved"]["ae7c17987ba50d4e"], 68)
        self.assertEqual(result["meshEmitters"], {
            "b3bb8df17a584b21": [880], "e8daf8e422cf5f8b": [864], "ae7c17987ba50d4e": [2168, 4464],
            "345c4ec28b5f6087": [1612, 3908], "aae14e63e3cc4c41": [880]})
        bank = fleet.particle_bank(self.native, self.pack | self.delta)
        original = fleet.particle_bank(self.native, self.pack)
        stock = self.native.mains(fleet.fx.PARTICLES)
        for name in result["greenKeysRemoved"].keys() | result["meshEmitters"].keys():
            key = int(name, 16), fleet.fx.PARTICLES
            providers = {p["archive"] for p in self.native.providers(key)}
            if not providers.difference(fleet.SHIP_ARCHIVES) and name not in result["meshEmitters"]:
                continue
            # Reversing only the known RGB and link bytes must recover the source.
            restored = bytearray(bank[key])
            offsets = fleet.green_offsets(original[key], stock[key])
            for at in offsets:
                restored[at:at+12] = original[key][at:at+12]
            for at in result["meshEmitters"].get(name, []):
                restored[at+16:at+24] = original[key][at+16:at+24]
            self.assertEqual(bytes(restored), original[key], name)
        key = 0xAE7C17987BA50D4E, fleet.fx.PARTICLES
        broken = bytearray(bank[key])
        for offset in (2804, 5100):
            keys = np.frombuffer(broken, "<f4", 30, offset).reshape(10, 3)
            self.assertTrue(np.allclose(keys, np.array(fleet.ION) * 255.))
        struct.pack_into("<3f", broken, 2804, 33.48, 255., 49.90)
        with self.assertRaisesRegex(ValueError, "Green ship particle"):
            verify.check_particles(bank | {key: bytes(broken)}, self.native)
        for n in (0x345C4EC28B5F6087, 0xAAE14E63E3CC4C41):
            source = n, fleet.fx.PARTICLES
            with self.assertRaisesRegex(ValueError, "Legacy ship material"):
                verify.check_particles(bank | {source: self.native.parts(source)[0]}, self.native)
        for n in fleet.PODS:
            self.assertFalse(A.draws(V.cpu(self.delta[n, A.UNIT])))

    def test_vista_zero_ambient_panel_contrast_and_daylight(self):
        full = V.archive(A.PREVIOUS / "full" / (build.PACK + "1074"))
        previous = full[fleet.VISTA, A.UNIT].parts()
        self.assertNotIn(verify.F.EMISSIVE, dict(V.textures(V.cpu(full[fleet.ISD_HULL, A.MAT]))))
        self.assertEqual((fleet.VISTA_SCALE, fleet.FLEET_SCALE), (.46, .32))
        expected = fleet.vista_packages(self.native, self.pack)
        for profile in verify.F.PROFILES:
            with self.subTest(profile=profile):
                stage = verify.read(profile)
                old = V.archive(A.PREVIOUS / profile / (build.PACK + "1074"))
                for uid in (fleet.FLEET, fleet.EXTERIOR, fleet.FTL):
                    self.assertEqual(stage[uid, A.UNIT].parts(), old[uid, A.UNIT].parts())
                parts = stage[fleet.VISTA, A.UNIT].parts()
                self.assertEqual(parts[1:], previous[1:])
                self.assertEqual(parts[0].replace(struct.pack("<Q", fleet.ISD_VISTA_HULL),
                                                  struct.pack("<Q", fleet.ISD_HULL)), previous[0])
                for key, row in expected.items():
                    self.assertEqual(stage[key].parts(), row.parts())
                for level in fleet.LEVELS:
                    stats = proof.vista(stage, (392, 245), level)[0]
                    low, median, high = stats["nightP10_50_90"]
                    self.assertTrue(60 <= median <= 74)
                    self.assertGreater(high - low, 15)
                    self.assertLessEqual(stats["maxMetallic"], .08)
                    self.assertLess(stats["daylightMax"], 230)
                    self.assertEqual(stats["clipped"], 0)
        key = fleet.ISD_VISTA_HULL, A.MAT
        raw, stream, gpu = self.delta[key].parts()
        broken = P.Generated((raw[:496] + bytes(4) + raw[500:], stream, gpu))
        with self.assertRaisesRegex(ValueError, "emission remap"):
            proof.vista(self.delta | {key: broken})

    def test_native_vista_child_preserves_reflection_and_terrain_flag(self):
        template, _, _ = self.native.parts((0x488165054EC0B8AF, A.MAT))
        for profile in verify.F.PROFILES:
            stage = V.archive(build.folder(profile) / (build.PACK + "1074"))
            raw, stream, gpu = stage[0x50EB59194A90BEFE, A.MAT].parts()
            self.assertEqual((len(raw), u(raw, 0), u(raw, 104), u(raw, 120)), (512, 0x120, 13, 56))
            self.assertEqual((stream, gpu), (b"", b""))
            self.assertEqual(struct.unpack_from("<Q", raw, 24)[0], 0xC6042E3403385D40)
            self.assertEqual(struct.unpack_from("<II", raw, 372), (0xC012EFE1, 36))
            self.assertEqual(struct.unpack_from("<II", raw, 352), (0x32C02400, 52))
            # Only the four sampler values and reflected gain may differ from the native child.
            self.assertEqual(raw[:152] + raw[184:496] + raw[500:], template[:152] + template[184:496] + template[500:])
            self.assertAlmostEqual(struct.unpack_from("<f", raw, 496)[0], .086)
        with self.assertRaisesRegex(ValueError, "parameter layout"):
            verify.F.vista_gain_offset(raw[:372] + bytes(4) + raw[376:])

    def test_holotable_uv_coverage_mirrors_and_six_spokes(self):
        profiles = {p: V.archive(build.folder(p) / (build.PACK + "1074")) for p in verify.F.PROFILES}
        report = proof.table_readback(self.native, profiles)
        self.assertEqual(report["sharedBounds"], [36, 746, 511, 967])
        self.assertEqual(report["footprintTexels"], 103216)
        self.assertEqual(report["sharedTexels"], 73280)
        self.assertEqual(report["center"], [208, 884])
        self.assertEqual(report["source"]["probeRGB"], [1, 8, 14])
        self.assertEqual(set(report["tiers"]), profiles.keys())
        cx, cy = report["center"]
        w, h = bridge.TABLE_SIZE
        angle = np.linspace(0., 2*np.pi, 720, endpoint=False)
        circle = np.column_stack((np.cos(angle), np.sin(angle)))
        for profile, lods in report["tiers"].items():
            coverage = report["coverage"][profile]
            self.assertEqual(coverage["clippedTexels"], 0)
            self.assertGreaterEqual(coverage["margin1024"], 10)
            self.assertLessEqual(coverage["maxDarkError"], 1)
            np.testing.assert_allclose(coverage["probeRGB"], [1, 8, 14], atol=1)
            self.assertEqual([r["route"] for r in lods], [[7, 2], [6, 2], [5, 3], [4, 3]])
            self.assertEqual([r["triangles"] for r in lods], [30468, 18405, 9807, 6919])
            self.assertEqual([r["mesh"] for r in lods], ["1efcb1e1"]*2 + ["898b9493"]*2)
            # The shared far display mesh has different neighbours in LOD 2 and 3.
            self.assertEqual(lods[2]["housing"], "af2dd203")
            np.testing.assert_allclose([p["probeDepthMm"] for p in lods[2]["panels"][:2]],
                                       [3.178, 5.085], atol=.001)
            self.assertTrue(all(p["probeDepthMm"] == 0 for p in lods[3]["panels"]))
            for r in lods:
                panels = r["panels"]
                far = r["lod"] >= 2
                self.assertEqual(len(panels), 10 if far else 5)
                self.assertEqual(sum(p["mirrored"] for p in panels), 5 if far else 0)
                self.assertTrue(all(p["contrast"] > 150 and p["meanError"] < 2 for p in panels))
            image = proof.tex(profiles[profile], bridge.TABLE)
            bright = proof.sample(image, (report["center"] + 18*circle) / 1024)[:, 1] > 142
            self.assertEqual(np.count_nonzero(bright & ~np.roll(bright, 1)), 6)
            # Check the encoded image on both sides of the axis, including the range markers.
            y, x = np.indices((h, w//2))
            right = np.column_stack((cx + .5 + x.ravel(), cy - h//2 + .5 + y.ravel())) / 1024
            left = right.copy()
            left[:, 0] = 2*cx/1024 - right[:, 0]
            self.assertLess(np.abs(proof.sample(image, right) - proof.sample(image, left)).mean(), 1.5)

    def test_holotable_rejects_one_lit_texel_under_housing_or_outside_panels(self):
        level = proof.table_panels(self.native)[2]
        _, footprint, hidden = proof.table_view(level.panels[0], level.triangles, (169, 138))
        self.assertTrue(footprint[780, 274] and hidden[780, 274])
        self.assertFalse(footprint[850, 900])
        clearance = proof.distance_transform_cdt(footprint & ~hidden, metric="chessboard")
        for profile in verify.F.PROFILES:
            archive = V.archive(build.folder(profile) / (build.PACK + "1074"))
            image = proof.tex(archive, bridge.TABLE).convert("RGB")
            scale = 1024 // image.width
            proof.table_coverage(image, clearance, profile)
            for x, y, rgb in ((274, 780, (103, 219, 251)), (274, 780, (1, 8, 25)), (900, 850, (17, 17, 17))):
                with self.subTest(profile=profile, x=x, y=y, rgb=rgb):
                    damaged = image.copy()
                    damaged.putpixel((x//scale, y//scale), rgb)
                    with self.assertRaisesRegex(ValueError, "lit texels outside the visible aperture = 1$"):
                        proof.table_coverage(damaged, clearance, profile)

    def test_bridge_display_stencils_and_companion_mips(self):
        profiles = {profile: verify.read(profile) for profile in verify.F.PROFILES}
        bridge.check_bindings(self.native, self.pack | self.delta)
        report = proof.bridge_mips(self.native, profiles)
        self.assertEqual(len(report), 11)
        for profile, archive in profiles.items():
            with self.subTest(profile=profile):
                opacity = report["1330af4fac1a36e6"]["tiers"][profile]
                self.assertEqual((opacity["dxgi"], opacity["mips"]), (80, opacity["width"].bit_length()))
                wall = np.asarray(verify.F.top(archive[bridge.SCREEN, A.TEX].parts()))
                size = wall.shape[0]
                # Bright emblem and both lines of the heading survive BC7 in both states.
                for band in (0, size//3):
                    for a, b in ((70, 392), (425, 513), (545, 601)):
                        area = wall[band+a*size//2048:band+b*size//2048, 3*size//8:5*size//8, 1]
                        self.assertGreater(float((area > 130).mean()), .23)
                        self.assertGreater(int(np.ptp(area)), 140)
                alpha = np.asarray(verify.F.top(archive[bridge.ALPHA, A.TEX].parts()))[:, :, 0]
                scale = 1024 // len(alpha)
                self.assertLess(alpha[:306//scale].max(), 10)
                for a, b in ((320, 448), (832, 960)):
                    mask = alpha[a//scale:b//scale] > 128
                    self.assertTrue(.20 < mask.mean() < .45)
                self.assertNotIn((bridge.TERMINAL, A.UNIT), archive)

    def test_bridge_officer_embedded_rig_and_face_coverage(self):
        key = officer.ADMIRAL, A.UNIT
        stock = self.native.parts(key)[0]
        parts = self.delta[key].parts()
        stats = officer.check(parts, stock)
        self.assertEqual((stats["maxSkin"], stats["invalidParents"]), (3, 0))
        self.assertLess(stats["bindError"], 1e-5)
        crew = officer.check_crew(self.native, self.pack | self.delta, parts)
        self.assertEqual((crew["maleVariants"], crew["exposedVertices"]), (15, 0))
        self.assertEqual(len(crew["poses"]), 9)
        for pose in crew["poses"]:
            self.assertEqual(len(pose["minDepthMetres"]), 8)
            self.assertGreater(min(pose["minDepthMetres"].values()), .0015)
        for profile in verify.F.PROFILES:
            current = verify.read(profile)
            self.assertEqual(current[key].parts(), parts)
            self.assertEqual(current[key].path.name, build.PACK + "1074")
            self.assertNotIn(officer.HUB, current)
            self.assertNotIn(officer.GROUP, current)
            peer = current[officer.FIRE_SUPPORT, A.UNIT]
            self.assertEqual({s.material for s in officer.surfaces(parts)},
                             {s.material for s in M.surfaces(peer.parts())})
        for bad in (84, 0xffff):
            raw = bytearray(parts[0])
            struct.pack_into("<H", raw, u(raw, 52) + 16 + 128*84 + 4*75 + 2, bad)
            with self.assertRaises(ValueError):
                officer.check((bytes(raw), *parts[1:]), stock)
        raw = bytearray(parts[0])
        struct.pack_into("<f", raw, table(raw, 88)[0] + 16, 12.)
        with self.assertRaisesRegex(ValueError, "inverse bind"):
            officer.check((bytes(raw), *parts[1:]), stock)

    def test_native_orbital_placements_and_synchronized_bridge_clips(self):
        report = verify.formation_checks(self.pack | self.delta, self.native)
        vista, bridge = report["vista"], report["fleet"]
        self.assertEqual((vista["levelsScanned"], vista["pairs"], vista["lods"]), (1921, 163488, 4))
        self.assertEqual({k: v["ships"] for k, v in vista["levels"].items()},
                         {"e2b56a0a9f29e6fd": 36, "8a38749157bb43f0": 36, "fc083d27b560f525": 560,
                          "605f209f7f43c8cb": 98, "c3c5e6f4f96b32d8": 26, "fd79e835b48fa133": 36})
        self.assertEqual((vista["obbOverlaps"], vista["triangleCrossings"]), (0, 0))
        self.assertLess(vista["scale"], vista["contactScale"])
        self.assertAlmostEqual(vista["contactScale"], .52147735, places=6)
        self.assertGreater(vista["minClearanceMetres"], 10.)
        self.assertEqual((bridge["groups"], bridge["pairs"], bridge["intervals"]), (28, 163, 7759))
        self.assertEqual(bridge["hullCrossings"], 0)
        self.assertEqual(bridge["jumpPair"]["clips"], ["1afc2458103347ee", "d59d6a5b63e6262f"])
        self.assertGreater(bridge["closest"]["minClearanceMetres"], 2.)
        # Recheck the verifier's original E2 placement pair at both scales.
        raw = self.native.parts((0xE2B56A0A9F29E6FD, fleet.LEVEL))[0]
        poses = [struct.unpack_from("<10f", raw, at + 16) for at in (1808, 3824)]
        hull = fleet.surface(self.delta[fleet.VISTA, A.UNIT].parts(), 6)
        for scale, crossed in ((1.17, True), (fleet.VISTA_SCALE, False)):
            points = hull.xyz.astype(float) * (scale / fleet.VISTA_SCALE)
            meshes = [((points * pose[7:]) @ fleet.Rotation.from_quat(pose[3:7]).as_matrix().T
                       + pose[:3])[hull.faces] for pose in poses]
            self.assertEqual(fleet.hulls_cross(*meshes), crossed)

        # Recreate the oversized bridge envelope in joint space. Independently
        # test the reported triangle hit at 3.219 s against both animation tracks.
        payload = self.delta[fleet.FLEET, A.UNIT].parts()
        frames = M.graph(payload[0])[1]
        hulls = [fleet.surface(payload, i) for i in range(5, 10)]
        full = hulls[-1]
        center = (full.xyz.min(0) + full.xyz.max(0)) / 2

        def local(xyz, scale):
            world = (xyz.astype(float) - center) * (scale / fleet.FLEET_SCALE) + center
            return (world - frames[11, 3, :3]) @ frames[11, :3, :3].T

        jump = bridge["jumpPair"]
        clips = [int(name, 16) for name in jump["clips"]]
        flights = [motion.Flight.decode(self.native.parts((clip, motion.ANIM))[0], clip, off)
                   for clip, off in zip(clips, jump["offsets"], strict=True)]
        for scale, crossed in ((.65, True), (fleet.FLEET_SCALE, False)):
            meshes = []
            for flight in flights:
                pos, size = flight.boxes(np.array([3.219]), np.zeros(3), np.ones(3))
                meshes.append(((local(full.xyz, scale) * size[0]) @ flight.axes + pos[0])[full.faces])
            self.assertEqual(fleet.hulls_cross(*meshes), crossed)
        with self.assertRaisesRegex(ValueError, "Fleet intersection 1afc2458103347ee d59d6a5b63e6262f"):
            motion.fleet_clearance(self.native, self.pack, local(np.concatenate([h.xyz for h in hulls]), .65))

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
        pack = A.pooled_archive(verify.PACK + "1013", A.base_rows("full"))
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
            source = A.pooled_archive(verify.PACK + "1041", A.base_rows("full"))[model].parts()
            reduced = tier.pack[model].parts()[2]
            self.assertEqual(pins.compact_lego(source, reduced), reduced)
            with self.assertRaisesRegex(ValueError, "Compact LEGO layout"):
                pins.compact_lego(source, reduced[:-1])

    def test_potato_relay_matches_existing_pins(self):
        pins = verify.pins
        source = A.pooled_archive(pins.SHELL_ARCHIVE, A.base_rows("full"))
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
    import os
    import test_empire_port
    import test_imperial_v25
    import test_prepare_droids
    import test_prepare_lighter
    import test_visuals_v25

    os.environ.setdefault("DOTNET_ROOT", str(build.DOTNET.parent))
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
