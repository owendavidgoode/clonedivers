#!/usr/bin/env python3
"""Unit and archive tests for the offline r53 stage. Run the builder before the archive tests."""
from __future__ import annotations

from collections import Counter
import copy
import json
import math
from pathlib import Path
import struct
import sys
import unittest

import numpy as np
from PIL import Image

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_clones_r53 as c


class Algorithms(unittest.TestCase):
    def test_collision_resolution_and_repeatability(self) -> None:
        inputs = set()
        a = c.claim_id(inputs, 71, 501)
        b = c.claim_id(inputs, 71, 501)
        self.assertEqual(a, c.claim_id(set(), 71, 501))
        self.assertNotEqual(a, b)
        self.assertEqual([a >> 24, b >> 24], [0x34, 0x34])
        self.assertEqual(inputs, {a, b})

    def test_servo_varies_by_sound_and_rejects_silence(self) -> None:
        t = np.arange(9400) / c.RATE
        motor = np.exp(-t*16)*np.sin(2*np.pi*(500*t+1900*t**2))
        a = c.servo(motor, 31, 22)
        self.assertEqual(a, c.servo(motor, 31, 22))
        self.assertNotEqual(a, c.servo(motor, 31, 23))
        self.assertNotEqual(a, c.servo(motor, 30, 22))
        with self.assertRaises(ValueError):
            c.servo(np.zeros_like(motor), 31, 22)

    def test_donor_boundaries_and_pilot_reuse(self) -> None:
        pool = {str(i): {"duration": 1.3+i/10, "bank": c.EXTRACTION} for i in range(4)}
        pool["ineligible"] = {"duration": 1.5, "bank": c.MISSION}
        uses = Counter()
        chosen = [c.select_take(c.EXTRACTION, 1.5, pool, uses) for _ in range(4)]
        self.assertEqual(len(set(chosen)), 4)
        self.assertNotIn("ineligible", chosen)
        self.assertEqual(chosen[0], "2")

    def test_radio_timing_keeps_complete_takes(self) -> None:
        x = np.arange(1000, dtype=float)
        padded = c.fit_take(x, 1700)
        np.testing.assert_array_equal(padded[:1000], x)
        self.assertFalse(padded[1000:].any())
        self.assertEqual(len(c.fit_take(x, 980)), 980)
        with self.assertRaises(ValueError):
            c.fit_take(x, 800)

    def test_actual_bc7_and_bc5_mirror(self) -> None:
        # Include mixed alpha and anchor indices on both sides of the shortened BC7 index.
        rgba = np.random.default_rng(53).integers(0, 256, (32, 32, 4), dtype=np.uint8)
        header = bytearray(340)
        header[192:196] = b"DDS "
        header[276:280] = b"DX10"
        struct.pack_into("<I", header, 196, 124)
        struct.pack_into("<III", header, 324, 3, 0, 1)
        with c.encoder() as proc:
            for fmt in (98, 83):
                image = c.texture(bytes(header), rgba, proc, fmt).parts()
                mirrored = c.mirror_blocks(image)
                for dim in (32, 16, 8):
                    before = c.pixels(image, dim)
                    after = c.pixels(mirrored, dim)
                    np.testing.assert_array_equal(before[:dim//2], after[:dim//2])
                    np.testing.assert_array_equal(after, after[::-1])

    def test_proof_caption_rejects_missing_glyphs(self) -> None:
        sheet = Image.new("RGB", (200, 40))
        for bad in ("4K ? BC7", "4K \u00b7 BC7"):
            with self.assertRaises(ValueError):
                c.label(sheet, (0, 0), bad)
        c.label(sheet, (0, 0), "4K / BC7")


class ArchiveTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.ctx = c.Inputs()
        cls.catalog = json.loads(c.CATALOG.read_bytes())
        cls.report = json.loads((c.OUT / "build_report.json").read_bytes())
        cls.delta = c.V.archive(c.patch(61))
        cls.previous = c.Sources(cls.ctx.full, cls.ctx.native)
        cls.current = c.Sources(cls.ctx.full | cls.delta, cls.ctx.native)

    def test_automaton_real_media_and_native_disjunction(self) -> None:
        reserved, shared = c.media_namespace(self.ctx)
        self.assertFalse(shared, "Expected isolated STA-52 media in build 25480438 and r52")
        relocated = set()
        donors = {}
        verbal = set()
        for bid in c.BOTS:
            bank = c.Bank(self.previous.get(bid))
            stock = c.Bank(self.ctx.native.resource(bid, c.BANK))
            for oid in c.bot_targets(bank, stock):
                raw = bank.wem(oid)
                donors[c.sha(raw)] = raw
        for bid, expected in c.BOTS.items():
            old = c.Bank(self.previous.get(bid))
            stock = c.Bank(self.ctx.native.resource(bid, c.BANK))
            new = c.Bank(self.current.get(bid))
            self.assertEqual(old.sounds.keys(), new.sounds.keys())
            self.assertEqual(old.graph["children_of"], new.graph["children_of"])
            mechanical = 0
            speech = Counter()
            assigned = set()
            raw_hashes = set()
            for oid, j in new.sounds.items():
                raw = new.wem(oid, self.current)
                prior = old.wem(oid, self.previous)
                if old.bus(oid) not in c.VO_BUSES or c.A.same_embedded_recording(prior, stock.wem(oid)):
                    self.assertEqual(raw, prior)
                    self.assertEqual(old.sounds[oid], j)
                    continue
                assigned.add(oid)
                mid = j["src_id"]
                self.assertEqual((mid, mid >> 24), (j["cache_id"], 0x34))
                self.assertNotIn(mid, reserved)
                self.assertNotIn(mid, relocated)
                relocated.add(mid)
                self.assertEqual((j["stype"], j["plugin"], j["mem_size"]), (0, 0x10001, len(raw)))
                self.assertNotIn(c.sha(raw), raw_hashes)
                raw_hashes.add(c.sha(raw))
                rate, x = c.B.pcm(raw)
                self.assertEqual((rate, x.ndim), (48000, 1))
                peak = round(np.max(np.abs(x))*32768)
                self.assertGreaterEqual(peak, 1800)
                self.assertFalse(c.B.rebase.is_silent_wem(raw))
                self.assertFalse(c.A.voice_placeholder(raw, peak, stock.wem(oid)))
                seconds = len(x) / rate
                provenance = self.report["audio"]["cisProvenance"]["banks"][f"{bid:016x}"][str(oid)]
                donor = provenance["donor"]
                self.assertFalse(donor.startswith(c.ROGER))
                source = donors[donor]
                self.assertEqual((provenance["sha256"], provenance["mediaId"]), (c.sha(raw), mid))
                if seconds <= .32:
                    self.assertTrue(.06 <= c.A.voice_seconds(source) < .45)
                    self.assertEqual(provenance["kind"], "servo")
                    self.assertGreaterEqual(seconds, .14)
                    self.assertTrue(-17.5 <= 10*math.log10(np.mean(x*x)) <= -14.5)
                    mechanical += 1
                else:
                    self.assertEqual(provenance["kind"], "speech")
                    self.assertTrue(.45 <= c.A.voice_seconds(source) <= 4.2)
                    self.assertTrue(.45 <= seconds <= 4.21)
                    self.assertTrue(-21 <= c.dsp.lufs(x) <= -19)
                    recording = c.A.recording_sha256(source) or donor
                    self.assertNotIn(recording, verbal)
                    verbal.add(recording)
                    speech[recording] += 1
            self.assertEqual(len(assigned), expected)
            self.assertGreaterEqual(mechanical/expected, .84)
            self.assertLessEqual(max(speech.values(), default=0), 1)
            self.assertLessEqual(max(speech.values(), default=0)/expected, .02)
            if bid == 0x92F1E21432E0F1B3:
                self.assertEqual((len(new.sounds), mechanical, len(speech)), (873, 251, 44))
                rows = self.report["audio"]["cisProvenance"]["banks"][f"{bid:016x}"]
                old_counts = Counter(c.sha(old.wem(o))[:12] for o in assigned)
                new_counts = Counter(row["donor"][:12] for row in rows.values())
                for prefix, count in (("5fcae32c0baf", 43), ("81ff6a507333", 35),
                                      ("281a4d6848c3", 28), ("67ab90ab06c6", 24)):
                    self.assertEqual(old_counts[prefix], count)
                    self.assertLessEqual(new_counts[prefix], 1)
        self.assertEqual(len(relocated), 459)
        self.assertEqual(len(verbal), 63)
        self.assertEqual(self.report["audio"]["cisProvenance"]["uniqueDecodedVerbalTakes"], len(verbal))

    def test_interceptor_only_exact_repeat_streams(self) -> None:
        old = c.Bank(self.previous.get(c.INTERCEPTOR))
        new = c.Bank(self.current.get(c.INTERCEPTOR))
        changed = set()
        for o in old.sounds:
            a, b = old.wem(o, self.previous), new.wem(o, self.current)
            if c.sha(a).startswith(c.ROGER):
                self.assertEqual(old.sid(o), new.sid(o))
                self.assertEqual(new.sounds[o]["plugin"], c.PCM)
                self.assertTrue(.14 <= c.A.voice_seconds(b) <= .32)
                changed.add(o)
            else:
                self.assertEqual(a, b)
        self.assertEqual(changed, {838175541, 915294490})
        self.assertNotIn((0x2F052F3AD5A1D42B, c.BANK), self.delta)

    def test_native_audit_and_private_disjointness(self) -> None:
        audit = json.loads(c.AUDIT.read_bytes())
        native = c.native_voices(self.ctx.native, audit)
        private = c.private_hashes()
        coverage = self.report["audio"]["coverage"]
        self.assertEqual((coverage["selectors"], coverage["privateHashOverlap"]), (180, 0))
        self.assertEqual(coverage["modeSpecificStreams"], 2450)
        self.assertTrue(all(name.startswith("content/audio/illuminates_") for name in coverage["variableBanks"]))
        self.assertEqual(len(native.raw), 10637)
        self.assertTrue(private.raw)
        checked = set()
        for mode in c.MODES:
            src = c.Sources(self.ctx.stack(mode) | self.delta, self.ctx.native)
            census = c.voice_audit(src, audit, native, mode, candidate=True)
            self.assertEqual(len(census), 27)
            self.assertEqual(self.report["audio"]["vanillaAudit"][mode], census)
            self.assertEqual({name: row["vanillaAfter"] for name, row in census.items() if row["vanillaAfter"]},
                             {"content/audio/Mission_Civilian_Exertions": 484, c.US+"Mission_Civilian_VO": 1414,
                              "content/audio/vo_speakers": 162, c.US+"cutscenes": 73})
            for name, count in c.VOICE_COUNTS.items():
                row = census[c.US + name]
                self.assertEqual((row["vanillaBefore"], row["vanillaAfter"]), (count, 0))
            for (_, kind), item in src.files.items():
                if kind not in (c.BANK, c.STREAM):
                    continue
                key = (item.path, item.row[:5], item.companions)
                if key in checked:
                    continue
                checked.add(key)
                if kind == c.STREAM:
                    self.assertNotIn(item.parts()[1], private)
                else:
                    media = c.B.audio.media(c.B.audio.chunks(item.parts()[0]))
                    for w in media.values():
                        self.assertNotIn(w, private)

    def test_republic_loudness_and_shared_stream_owners(self) -> None:
        streams = {}
        voice = self.report["audio"]["voices"]
        records = voice["streams"]
        self.assertEqual(len(records), 292)
        self.assertEqual(c.VOICE_COUNTS, {c.ADMIRAL: 43, c.MISSION: 245, c.EXTRACTION: 4, c.SHUTTLE: 4})
        self.assertEqual(sum(c.VOICE_COUNTS.values()), 296)
        self.assertEqual(sum(k == c.STREAM for _, k in self.delta), 294)
        donors = voice["donors"]
        for key, record in donors.items():
            bank = c.Bank(self.previous.get(c.voice_id(record["bank"])))
            self.assertEqual(c.sha(bank.wem(record["oid"], self.previous)), key)
        for name in c.VOICE_COUNTS:
            bid = c.voice_id(name)
            old, new = c.Bank(self.previous.get(bid)), c.Bank(self.current.get(bid))
            changed = set()
            for oid, j in new.sounds.items():
                wem = new.wem(oid, self.current)
                if wem == old.wem(oid, self.previous):
                    self.assertEqual(old.sounds[oid], j)
                    continue
                self.assertEqual((j["plugin"], j["stype"]), (0x10001, 2))
                sid = new.sid(oid)
                changed.add(j["src_id"])
                self.assertEqual(old.sid(oid), sid)
                if sid in streams:
                    self.assertEqual(name, c.SHUTTLE)
                    self.assertEqual(wem, streams[sid])
                    continue
                streams[sid] = wem
                record = records[f"{sid:016x}"]
                self.assertEqual(c.sha(wem), record["sha256"])
                self.assertTrue(record["donorHashes"])
                for key in record["donorHashes"]:
                    self.assertIn(donors[key]["bank"], c.DONORS[name])
                rate, x = c.dsp.voices.wem(wem, c.PCM)
                self.assertEqual((rate, x.ndim), (48000, 1))
                self.assertEqual(len(x), round(c.A.voice_seconds(old.wem(oid, self.previous))*rate))
                self.assertAlmostEqual(c.dsp.lufs(x), -19., delta=.25)
                self.assertLessEqual(c.dsp.true_peak(x), 10**(-1.5/20))
            self.assertEqual(len(changed), c.VOICE_COUNTS[name])
            if name in (c.SHUTTLE, c.EXTRACTION):
                self.assertEqual(changed, c.SHARED_PILOTS)
        self.assertEqual(len({c.sha(w) for w in streams.values()}), 292)
        self.assertEqual(self.report["audio"]["normalization"]["durationMismatches"], 0)
        self.assertEqual(records["42d3e1d32df31f7b"]["oid"], 134534541)
        self.assertEqual(len({row["donorHashes"][0] for row in records.values()
                              if row["bank"] == c.EXTRACTION}), 4)

    def test_winning_intro_bank_and_every_cutscene_stream_are_pinned(self) -> None:
        expected = "1121100ad0ee7c49ce4bbb3f8e5dcba916d96bc54d76ae8770d7007b5512abf8"
        for key in (c.film.MOVIE, c.film.INTRO_AUDIO, c.film.INTRO_BANK, c.film.CAPTIONS,
                    (c.A.murmur64("content/audio/cutscenes_sfx"), c.BANK)):
            self.assertNotIn(key, self.delta)
        intro = self.report["audio"]["intro"]
        self.assertTrue(intro["legacyWholeBankPinMatches"])
        self.assertEqual(intro["candidateBankSha256"], expected)
        self.assertEqual(intro["preservedStreams"], 74)
        for mode in c.MODES:
            previous = c.Sources(self.ctx.stack(mode), self.ctx.native)
            current = c.Sources(previous.files | self.delta, self.ctx.native)
            assets = {key: current.files[key].parts()[int(key in (c.film.MOVIE, c.film.INTRO_AUDIO))]
                      for key in (c.film.MOVIE, c.film.INTRO_AUDIO, c.film.INTRO_BANK, c.film.CAPTIONS)}
            self.assertEqual(c.sha(assets[c.film.INTRO_BANK]), expected)
            info = c.film.intro_summary(assets, False)
            self.assertEqual(info["filmPair"], c.film.FILM[False])
            self.assertEqual(info["mediaId"], 193288922)
            tv = c.Bank(assets[c.film.INTRO_BANK])
            self.assertEqual(tv.raw, previous.get(*c.film.INTRO_BANK))
            self.assertIn(628788775, c.A.event_routes(tv.graph, 212772244)[0])
            self.assertEqual(Counter(j["plugin"] for j in tv.sounds.values()), {0x40001: 73, 0x10001: 1})
            for oid in tv.sounds:
                self.assertNotIn((tv.sid(oid), c.STREAM), self.delta)
                self.assertEqual(tv.wem(oid, current), tv.wem(oid, previous))
            self.assertEqual(tv.sid(1022151709), 0x050C8E431C280187)

    def test_all_turret_draws_and_inverse_binds(self) -> None:
        native = self.ctx.native.resource(c.TURRET, c.UNIT)
        providers = self.ctx.native.index[f"{c.TURRET:016x}.{c.UNIT:016x}"]
        self.assertEqual(len(providers), 29)
        for entry in providers:
            row = entry["row"]
            self.assertEqual(self.ctx.native.native.read(entry["archive"], row[2], row[7]), native)
        original = self.ctx.full[c.TURRET, c.UNIT].parts()
        self.assertEqual(len(c.mesh.graph(original[0])[0]), 34)
        expected, _ = c.mesh.graph(native)
        self.assertEqual((len(expected), expected[10]), (35, 0xE3193C0F))
        for tier in c.PROFILES:
            original = c.turret_source(self.ctx, tier)
            shared = c.V.archive(c.patch(63, tier))[c.TURRET, c.UNIT].parts()[0]
            current = c.V.archive(c.patch(64, tier))[c.TURRET, c.UNIT].parts()
            report = c.check_turret(current, original, native)
            self.assertEqual((report["lodHigh"], report["lodLow"]), (100., 0.))
            self.assertGreater(report["cullingBounds"][4], 6.65)
            self.assertGreater(report["cullingBounds"][6], 8.51)
            self.assertEqual(len(c.culling_offsets(current[0])), 11)
            for src, dest in zip(c.culling_offsets(shared), c.culling_offsets(current[0]), strict=True):
                self.assertEqual(shared[src:src+28], current[0][dest:dest+28])
            for group in c.ra.table(current[0], 48):
                levels = c.u(current[0], group+16)
                steps = [group+c.u(current[0], group+20+4*i) for i in range(levels)]
                self.assertEqual(struct.unpack_from("<f", current[0], steps[0])[0], 100.)
                self.assertEqual(struct.unpack_from("<f", current[0], steps[-1]+4)[0], 0.)
            self.assertTrue(c.P.unit_safe(current, native))
            self.assertEqual(current[2], original[2])
            self.assertEqual(len(current[2]), 1489900 if tier == "potato256" else 2286744)
            self.assertEqual(report, self.report["visuals"]["turrets"][tier])
            self.assertEqual(report["errors"], [])
            self.assertEqual(report["draws"], 9)
            self.assertEqual(report["skins"], 9)
            self.assertLess(report["maxInverseBindError"], 3e-5)
            self.assertEqual(c.visual_audit.unit(current[0], weapon=True)["errors"], [])
            np.testing.assert_array_equal(c.mesh.graph(current[0])[0], expected)
        broken = bytearray(current[0])
        skin = c.ra.table(broken, 88)[0]
        struct.pack_into("<f", broken, skin+c.u(broken, skin+4), 4.)
        with self.assertRaises(ValueError):
            c.check_turret((bytes(broken), *current[1:]), original, native)
        broken = bytearray(current[0])
        high, _ = next(c.lod_endpoints(broken))
        struct.pack_into("<f", broken, high, 1.)
        with self.assertRaises(ValueError):
            c.check_turret((bytes(broken), *current[1:]), original, native)

    def test_aat_orm_and_all_mip_borders(self) -> None:
        for tier in c.PROFILES:
            cis = c.V.archive(c.patch(64, tier))
            self.assertTrue(c.AAT_KEYS <= cis.keys())
            self.assertEqual(c.check_aat_maps(cis), self.report["visuals"]["aatMaps"][tier])
            for tid, fmt in ((c.DIFFUSE, 98), (c.ORM, 98), (c.NORMAL, 83)):
                parts = cis[tid, c.TEX].parts()
                info = c.V.check(parts)
                expected = c.finish.PROFILES[tier][0] or 4096
                self.assertEqual((info["width"], info["height"], info["dxgi"]), (expected, expected, fmt))
                self.assertEqual(info["mips"], expected.bit_length())
                pix = np.asarray(c.finish.top(parts))
                np.testing.assert_array_equal(pix[:expected//2], pix[:expected//2-1:-1])
                if tier == "full":
                    offset = 0
                    for w, h, size in c.V.levels(parts[0]):
                        level = np.asarray(c.dds.decode(parts[2][offset:offset+size], w, h, fmt))
                        self.assertTrue(np.array_equal(level, level[::-1]), f"Mirror {tid:x} at {w}")
                        if tid == c.DIFFUSE:
                            self.assertGreater(level[..., :3].min(), 0)
                        offset += size
                    self.assertEqual(offset, len(parts[2]))
                if tid == c.DIFFUSE:
                    self.assertGreater(pix[expected//2-1:, :, :3].min(), 0)
                if tid == c.ORM:
                    r, g, b = pix[..., 0], pix[..., 1], pix[..., 2]
                    self.assertTrue(18 <= r.min() <= 30 and 155 <= r.max() <= 205)
                    self.assertTrue(96 <= g.min() <= 126 and 144 <= g.max() <= 196)
                    self.assertTrue(75 <= b.min() < 190 and 220 <= b.max() <= 246)
                    self.assertGreater(np.median(g[r <= 30]), np.median(g[r >= 155]))

    def test_ship_shader_channels_and_r53_private_namespace(self) -> None:
        ids = {i for i, _ in self.ctx.keys} | {int(k[:16], 16) for k in self.ctx.native.index}
        original = self.ctx.full
        for tier in c.PROFILES:
            drop = c.V.archive(c.patch(62, tier))
            cis = c.V.archive(c.patch(64, tier))
            self.assertEqual(set(drop), {(c.DROP_COLOR, c.TEX), (c.DROP_NORMAL, c.TEX)})
            cells = drop | cis
            private = set()
            for name, mid in c.LUCRE_MATS.items():
                self.assertIn(mid, c.ra.bindings(original[c.LUCREHULK, c.UNIT].parts()[0]).values())
                raw = cis[mid, c.MAT].parts()[0]
                slots = dict(c.V.textures(raw))
                if name == c.HANGAR:
                    self.assertEqual(struct.unpack_from("<f", raw, 1372)[0], 6.5)
                    changed = [c.GLOW, c.GLOW_NORMAL]
                else:
                    self.assertEqual(slots[c.OPACITY], 0xE3D8E8A7257C83FB)
                    changed = [c.BASE_METAL, c.XY_AO_ROUGH, c.EMISSIVE]
                for channel in changed:
                    tid = slots[channel]
                    self.assertNotIn(tid, ids)
                    self.assertNotIn(tid, private)
                    self.assertIn((tid, c.TEX), cis)
                    private.add(tid)
            self.assertEqual(len(private), 11)
            self.assertEqual(len(cis), 23)
            raw = cis[c.PACKAGE].parts()[0]
            entries = list(struct.iter_unpack("<QQ", raw[16:]))
            self.assertEqual(len(entries), c.u(raw, 8))
            self.assertEqual(entries, sorted(set(entries)))
            self.assertTrue({(c.TEX, tid) for tid in private} <= set(entries))
            stats = c.check_ships(cells, tier, original)
            self.assertEqual(stats, self.report["visuals"]["tiers"][tier])
            for (tid, kind), item in cells.items():
                if kind != c.TEX:
                    continue
                info = c.V.check(item.parts())
                self.assertEqual(info["dxgi"], 83 if tid == c.NORMAL else 98)
                self.assertEqual(bool(info["streamBytes"]), tier != "full")
                self.assertEqual(info["mips"], info["width"].bit_length())
                self.assertEqual(info["resident"][0], c.finish.PROFILES[tier][1] or info["width"])

    def test_visual_audit_geometry_and_compiled_shaders(self) -> None:
        for tier in c.PROFILES:
            main = c.patch(64, tier)
            units = c.visual_audit.archive(main.read_bytes())
            self.assertEqual(set(units), {f"{c.TURRET:016x}"})
            self.assertEqual(units[f"{c.TURRET:016x}"]["errors"], [])
            files = self.ctx.full | c.V.archive(c.patch(63, tier)) | c.V.archive(main)

            def material(mid):
                if (mid, c.MAT) in files:
                    cpu, _, gpu = files[mid, c.MAT].parts()
                    return cpu, gpu
                if self.ctx.native.has_resource(mid, c.MAT):
                    return self.ctx.native.resource(mid, c.MAT), self.ctx.native.resource(mid, c.MAT, 2)

            entries = [e for e in self.catalog["pack"]["files"] if c.slot(e["name"]) in (63, 64)
                       and tier in e["textureProfiles"]]
            self.assertEqual(len(entries), 6)
            index = {e["sha256"]: main.parent / e["name"] for e in entries}
            chosen = [dict(entries[i], gpuSha256=entries[i+2]["sha256"]) for i in (0, 3)]
            self.assertEqual(c.visual_audit.verify_geometry(chosen, index, material), [])
            for mat in (c.PROVIDENCE, c.DROP_MAT, c.ARMOR, c.WRECK_MAT, *c.LUCRE_MATS.values()):
                self.assertTrue(c.visual_audit.shader_root(mat, material))

    def test_shared_97_triplets_and_winning_debris(self) -> None:
        manifest = json.loads(c.WRECK_MANIFEST.read_bytes())
        self.assertRegex(self.report["sharedManifestSha256"], r"^[0-9a-f]{64}$")
        self.assertEqual(set(manifest["profiles"]), set(c.PROFILES))
        keys = {(int(rid, 16), kind) for label, kind in (("UNIT", c.UNIT), ("MAT", c.MAT), ("TEX", c.TEX))
                for rid in manifest["resources"][label]}
        self.assertEqual(len(keys), 14)
        hashes = set()
        for tier, refs in manifest["profiles"].items():
            main = c.patch(63, tier)
            for part, path in zip(("main", "stream", "gpu_resources"), c.companions(main), strict=True):
                ref = refs[part]
                source = c.SHARED / ref["path"]
                sha = ref["sha256"]
                self.assertEqual(path.stat().st_size, ref["size"])
                self.assertEqual(c.digest(source), sha)
                self.assertEqual(c.digest(path), sha)
                self.assertEqual(c.digest(c.OUT / "blobs" / sha), sha)
                hashes.add(sha)
            wrecks, polish = c.V.archive(main), c.V.archive(c.patch(64, tier))
            self.assertEqual(set(wrecks), keys)
            self.assertEqual(wrecks.keys() & polish.keys(), {(c.TURRET, c.UNIT), (c.DIFFUSE, c.TEX)})
            effective = wrecks | polish
            for key in keys:
                self.assertEqual(effective[key].path, c.patch(64, tier) if key in polish else main)
            self.assertEqual(c.V.check(effective[c.DIFFUSE, c.TEX].parts())["dxgi"], 98)
            for tid in (c.WRECK_COLOR, c.SHREDDER_COLOR):
                top = np.asarray(c.finish.top(effective[tid, c.TEX].parts()))
                self.assertGreater(top[..., :3].max(axis=2).min(), 0)
            for uid, nodes in ((c.DETACHED, 24), (c.DESTROYED, 30), (0xA8E00EC2C637C631, 24)):
                raw = effective[uid, c.UNIT].parts()[0]
                self.assertEqual(len(c.mesh.graph(raw)[0]), nodes)
                for high, low in c.lod_endpoints(raw):
                    self.assertEqual(struct.unpack_from("<f", raw, high)[0], 100.)
                    self.assertEqual(struct.unpack_from("<f", raw, low)[0], 0.)
            fragments = sum(len(c.ra.draws(effective[uid, c.UNIT].parts()[0]))
                            for uid in (0x9653A9A329999C90, 0x13366314B782BB4F))
            self.assertEqual(fragments, 9)
            slots = dict(c.V.textures(effective[c.WRECK_MAT, c.MAT].parts()[0]))
            self.assertEqual(slots, {c.V.DIFFUSE: c.WRECK_COLOR, c.V.MASK: c.ORM, c.V.NORMAL: c.NORMAL})
        self.assertEqual(len(hashes), 14)

    def test_all_180_selections_and_delta_blobs(self) -> None:
        pack = self.catalog["pack"]
        original = c.base_catalog()["pack"]
        self.assertEqual(self.report["catalog"]["sha256"], c.digest(c.CATALOG))
        self.assertEqual(pack["version"], "2026.12.20-r53")
        self.assertEqual(pack["gameBuild"], "25480438")
        self.assertEqual(pack["files"][:len(original["files"])], original["files"])
        self.assertEqual({c.slot(e["name"]) for e in pack["files"]}, set(range(65)))
        self.assertEqual(len(pack["files"]), len(original["files"])+48)
        self.assertEqual(sum(e["size"] for e in pack["files"]), pack["totalSize"])
        expected_blobs = set()
        for entry in pack["files"][len(original["files"]):]:
            n = c.slot(entry["name"])
            self.assertEqual(entry["modes"], ["clonedivers", "commandos"])
            self.assertNotIn("unlessOption", entry)
            self.assertEqual(entry.get("option"), "droids" if n in (63, 64) else None)
            if n == 61:
                self.assertNotIn("textureProfiles", entry)
                folder = "audio"
            else:
                self.assertEqual(len(entry["textureProfiles"]), 1)
                folder = entry["textureProfiles"][0]
            path = c.OUT / "patches" / folder / entry["name"]
            self.assertEqual(path.stat().st_size, entry["size"])
            self.assertEqual(c.digest(path), entry["sha256"])
            if entry["size"]:
                self.assertEqual(entry["url"], c.URL + entry["sha256"])
                self.assertEqual(c.digest(c.OUT / "blobs" / entry["sha256"]), entry["sha256"])
                expected_blobs.add(entry["sha256"])
            else:
                self.assertEqual(entry["url"], "")
                if n == 63:
                    expected_blobs.add(entry["sha256"])
        self.assertEqual(expected_blobs, {p.name for p in (c.OUT / "blobs").iterdir()})
        selectors = c.A.enumerate_180_selectors(False)
        self.assertEqual(len(selectors), 180)
        cases = Counter()
        for profile, mode, opts in selectors:
            cases[profile, mode, "droids" in opts, "mixed-droids" in opts] += 1
            chosen = c.A.selection_entries(pack, profile, mode, opts)
            prior = c.A.selection_entries(original, profile, mode, opts)
            self.assertEqual(chosen[:len(prior)], prior)
            self.assertEqual(len(chosen) - len(prior), 12 if "droids" in opts else 6)
            names = [c.stem(i)+s for i in range(len(chosen)//3) for s in c.P.SUFFIXES]
            self.assertCountEqual([r["name"] for r in chosen], names)
            expected = [e["sha256"] for e in pack["files"][len(original["files"]):]
                        if profile in e.get("textureProfiles", c.PROFILES) and
                        (c.slot(e["name"]) <= 62 or "droids" in opts)]
            self.assertEqual([e["sha256"] for e in chosen[len(prior):]], expected)
        self.assertEqual(cases, {(tier, mode, enabled, mixed): 6
                                 for tier in c.PROFILES for mode in c.MODES
                                 for enabled, mixed in ((False, False), (True, False), (True, True))})
        broken = copy.deepcopy(self.catalog)
        broken["pack"]["files"][-1].pop("option")
        with self.assertRaises(ValueError):
            c.check_catalog(broken)

    def test_wwise_preflight_and_laser_cannon(self) -> None:
        report = json.loads((c.OUT / "wwise_verification.json").read_bytes())
        self.assertEqual(report["selectorTierCombinationsChecked"], 180)
        self.assertEqual(report["catalogSha256"], c.digest(c.CATALOG))
        self.assertTrue(report["passed"])
        self.assertFalse(report["contiguityErrors"] or report["preflightErrors"])
        self.assertEqual(report["aggregateIssueCounts"]["codecOrSizeErrors"], 0)
        self.assertEqual(report["aggregateIssueCounts"]["deadEvents"], 0)
        self.assertEqual(report["aggregateIssueCounts"]["mutedBranches"], 0)
        gas = c.Bank(self.current.get(c.GAS))
        self.assertEqual(gas.chunks[b"HIRC"], c.Bank(self.previous.get(c.GAS)).chunks[b"HIRC"])
        for oid, j in gas.sounds.items():
            if j["stype"] == 1:
                self.assertTrue(gas.wem(oid, self.current).startswith(gas.media[gas.key(oid)]))
        sanity = json.loads((c.OUT / "p1_3_weapon_audio_sanity.json").read_bytes())
        bank = c.Bank(self.current.get(c.LASER))
        self.assertEqual(len(bank.sounds), 276)
        wems = {o: bank.wem(o, self.current) for o in bank.sounds}
        levels = [c.dbfs(x) for x in c.B.decode_many(wems, c.CACHE).values()]
        self.assertEqual(round(min(levels), 2), -41.07)
        self.assertEqual(sanity["laserCannon"]["silentSounds"], 0)
        self.assertEqual(sanity["selectorsWithIdenticalWeaponMedia"], 180)
        self.assertEqual((sanity["bankCount"], sanity["sounds"], sanity["playableEvents"]), (207, 45146, 2851))
        self.assertEqual((sanity["eventsComparedToNative"], sanity["unchangedOpaqueActions"]), (3318, 1081))
        self.assertEqual(sanity["threshold_dBFS"], -55)
        self.assertEqual(sanity["brokenMappings"], 0)
        self.assertEqual(sanity["newSilentEvents"], 0)
        self.assertEqual(sanity["silentPlayableEvents"], 0)
        self.assertEqual(sanity["fullClipExceptions"], [])
        self.assertTrue(sanity["passed"])
        self.assertTrue(self.report["passed"])
        self.assertEqual(self.report["status"], "PASSED")
        self.assertEqual(self.report["weaponReportSha256"], c.digest(c.OUT / "p1_3_weapon_audio_sanity.json"))
        self.assertFalse(any(report["aggregateIssueCounts"].values()))

    def test_sta52_only_three_gain_changes_and_no_other_edits(self) -> None:
        bid, event = 0xDA07E3C6EA011336, 1415111537
        native = c.Bank(self.ctx.native.resource(bid, c.BANK))
        prior = c.Bank(self.previous.get(bid))
        current = c.Bank(self.current.get(bid))
        routes, unresolved = c.A.event_routes(current.graph, event)
        self.assertFalse(unresolved)
        self.assertSetEqual(set(routes), {621999299, 625020832, 881127886})
        self.assertEqual(set(current.media), set(prior.media))
        self.assertEqual(current.graph["events"], prior.graph["events"])
        self.assertEqual(current.sounds.keys(), prior.sounds.keys())
        self.assertEqual({k for k in current.media if current.media[k] != prior.media[k]},
                         {prior.key(o) for o in routes})
        for oid in current.sounds.keys() - routes.keys():
            self.assertEqual(current.sounds[oid], prior.sounds[oid])
            self.assertEqual(current.wem(oid, self.current), prior.wem(oid, self.previous))
        before = c.B.decode_many({o: native.wem(o) for o in routes}, c.CACHE)
        stats = self.report["audio"]["weapons"]["sta52"]
        self.assertEqual(stats["event"], event)
        for oid, x in before.items():
            self.assertEqual(prior.wem(oid), native.wem(oid))
            self.assertEqual(current.events[oid], {event})
            self.assertEqual(current.key(oid), prior.key(oid))
            self.assertEqual(current.sounds[oid]["plugin"], c.PCM)
            self.assertLess(c.dbfs(x), -55)
            rate, y = c.B.pcm(current.wem(oid))
            self.assertEqual((rate, y.shape), (48000, x.shape))
            expected = x * (10**(-48/20) / np.sqrt(np.mean(x**2)))
            np.testing.assert_array_equal(y, np.rint(expected * 32768) / 32768)
            self.assertAlmostEqual(c.dbfs(y), -48., delta=.01)
            self.assertLessEqual(c.dsp.true_peak(y), 10**(-3/20))
            row = stats["sounds"][str(oid)]
            self.assertAlmostEqual(c.dbfs(y), row["afterDBFS"], delta=.00001)
            self.assertFalse(row["relocated"])
            self.assertEqual(c.sha(current.wem(oid)), row["sha256"])

    def test_sta52_shared_media_gets_a_fresh_id(self) -> None:
        # Exercise a cross-bank collision without changing the staged bank.
        original = c.Bank(self.previous.get(c.STA52))
        oid = 621999299
        used = set(original.media)
        occupied = used.copy()
        raw, report = c.lift_sta52(self.previous, occupied, {original.key(oid)})
        moved = c.Bank(raw)
        self.assertNotIn(moved.key(oid), used)
        self.assertEqual(moved.key(oid), moved.sounds[oid]["cache_id"])
        self.assertTrue(report["sounds"][str(oid)]["relocated"])
        for other in c.STA52_SOUNDS - {oid}:
            self.assertEqual(moved.key(other), original.key(other))

    def test_compiled_proof_sheets(self) -> None:
        for name in ("lucrehulk_and_drop_hull_r53.png", "aat_wreck_fix_r53.png"):
            path = c.OUT / "proofs" / name
            self.assertEqual(c.digest(path), self.report["proofs"][name])
            with Image.open(path) as image:
                self.assertEqual(image.format, "PNG")
                self.assertEqual(image.size, (1920, 1080))
                self.assertGreater(np.asarray(image).std(), 20.)

    def test_proof_contains_compiled_wrecks(self) -> None:
        stack = self.ctx.full | c.V.archive(c.patch(63, "full")) | c.V.archive(c.patch(64, "full"))
        with Image.open(c.OUT / "proofs" / "aat_wreck_fix_r53.png") as proof:
            for x, uid, pose in ((44, 0x5721A2904FD3A147, (64, 29)), (660, 0x1127B5B2E2E60F62, (135, 28))):
                self.assertEqual(stack[uid, c.UNIT].path, c.patch(63, "full"))
                expected = Image.new("RGB", (600, 294))
                c.panel(expected, (0, 0, 600, 294), stack, uid, pose)
                actual = proof.crop((x, 727, x+600, 1021))
                self.assertGreater(np.asarray(actual).std(), 25.)
                np.testing.assert_array_equal(np.asarray(actual), np.asarray(expected))

    def test_all_emitted_patch61_wems_respect_32x_true_peak_ceiling(self) -> None:
        ceiling = 10**(-1.0/20)
        checked = set()
        for rid, kind in self.delta:
            if kind == c.STREAM:
                wem = self.current.get(rid, c.STREAM)
                key = c.sha(wem)
                if key not in checked:
                    checked.add(key)
                    _, pcm = c.B.pcm(wem)
                    self.assertLessEqual(c.true_peak_32x(pcm), ceiling, f"stream {rid:016x}")
            elif kind == c.BANK:
                old_bank = c.Bank(self.previous.get(rid))
                new_bank = c.Bank(self.current.get(rid))
                for oid, snd in new_bank.sounds.items():
                    if snd["stype"] != 0:
                        continue
                    wem = new_bank.media[new_bank.key(oid)]
                    old_snd = old_bank.sounds.get(oid)
                    old_wem = old_bank.media.get(old_bank.key(oid)) if (old_snd and old_snd["stype"] == 0) else None
                    if snd == old_snd and wem == old_wem:
                        continue
                    key = c.sha(wem)
                    if key not in checked:
                        checked.add(key)
                        _, pcm = c.B.pcm(wem)
                        self.assertLessEqual(c.true_peak_32x(pcm), ceiling, f"bank {rid:016x} sound {oid}")
        self.assertGreaterEqual(len(checked), 750)


if __name__ == "__main__":
    unittest.main(verbosity=2)
