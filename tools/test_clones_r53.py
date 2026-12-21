#!/usr/bin/env python3
"""r53 regressions and r54 archive tests. Run the offline builder first."""
from __future__ import annotations

from collections import Counter
import copy
import json
import math
from pathlib import Path
import struct
import sys
import unittest
from unittest import mock

import numpy as np
from PIL import Image
from scipy import signal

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
        pool = {str(i): {"duration": t, "bank": c.EXTRACTION}
                for i, t in enumerate((1.3, 1.4, 1.5, 1.56, 1.6))}
        pool["ineligible"] = {"duration": 1.5, "bank": c.MISSION}
        uses = Counter()
        chosen = [c.select_take(c.EXTRACTION, 1.5, pool, uses) for _ in range(4)]
        self.assertEqual(len(set(chosen)), 4)
        self.assertNotIn("ineligible", chosen)
        self.assertEqual(chosen[0], "2")
        self.assertNotIn("4", chosen)  # Exceeds 5% compression.
        with self.assertRaises(ValueError):
            c.select_take(c.EXTRACTION, 1.5, pool, uses)

    def test_radio_timing_keeps_complete_takes(self) -> None:
        x = np.arange(1000, dtype=float)
        padded = c.fit_take(x, 1700)
        np.testing.assert_array_equal(padded[:1000], x)
        self.assertFalse(padded[1000:].any())
        self.assertEqual(len(c.fit_take(x, 980)), 980)
        with self.assertRaises(ValueError):
            c.fit_take(x, 800)

    def test_true_peak_per_channel_and_intersample(self) -> None:
        stereo = np.tile([.8, -.8], (2048, 1))
        self.assertAlmostEqual(c.true_peak_32x(stereo), .8, places=10)
        # A phase-shifted sinusoid peaks halfway between sample instants.
        tone = np.tile([.6, .6, -.6, -.6], 16384)
        self.assertAlmostEqual(c.true_peak_32x(np.column_stack([tone/4, -tone])),
                               .6*math.sqrt(2), places=9)
        self.assertEqual(c.true_peak_32x(np.empty((0, 2))), 0.)

    def test_actual_bc7_and_bc5_mirror(self) -> None:
        # Use actual approved blocks, with shuffled selectors to exercise both
        # BC7 anchor cases and mixed alpha, without invoking the visual encoder.
        cis = c.V.archive(c.patch(64, "full"))
        rng = np.random.default_rng(53)
        for tid, fmt in ((c.DIFFUSE, 98), (c.NORMAL, 83)):
            header, _, data = c.V.cap(cis[tid, c.TEX].parts(), 32)
            self.assertEqual(c.u(header, 320), fmt)
            blocks = np.frombuffer(data, "u1").reshape(-1, 16).copy()
            rng.shuffle(blocks)
            if fmt == 98:
                blocks[:, 6:] = rng.integers(0, 256, blocks[:, 6:].shape, dtype="u1")
            image = header, b"", blocks.tobytes()
            mirrored = c.mirror_blocks(image)
            for dim in (32, 16, 8):
                before = c.pixels(image, dim)
                after = c.pixels(mirrored, dim)
                self.assertFalse(np.array_equal(before, before[::-1]))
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
        cls.reserved, cls.shared = c.media_namespace(cls.ctx)
        cls.private = c.private_hashes()
        cls.native = c.native_voices(cls.ctx.native, json.loads(c.AUDIT.read_bytes()))
        cls.peaks = {}

    def peak32(self, wem: bytes) -> float:
        key = c.sha(wem)
        if key not in self.peaks:
            self.peaks[key] = c.true_peak_32x(c.B.pcm(wem)[1])
        return self.peaks[key]

    def test_automaton_real_media_and_native_disjunction(self) -> None:
        self.assertFalse(self.shared, "Expected isolated STA-52 media in build 25480438 and r52")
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
            off_bus = c.off_bus_slots(bid, old)
            for oid, j in new.sounds.items():
                raw = new.wem(oid, self.current)
                prior = old.wem(oid, self.previous)
                if old.bus(oid) not in c.VO_BUSES or c.A.same_embedded_recording(prior, stock.wem(oid)):
                    if bid == c.CYBORG and prior != stock.wem(oid):
                        continue  # Checked sample-for-sample by the co-load test.
                    if oid in off_bus:
                        continue  # Checked against the reviewed off-bus list.
                    self.assertEqual(raw, prior)
                    self.assertEqual(old.sounds[oid], j)
                    continue
                assigned.add(oid)
                mid = j["src_id"]
                self.assertEqual((mid, mid >> 24), (j["cache_id"], 0x34))
                self.assertNotIn(mid, self.reserved)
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
                self.assertEqual((len(new.sounds), mechanical, len(speech)), (873, 253, 42))
                rows = self.report["audio"]["cisProvenance"]["banks"][f"{bid:016x}"]
                old_counts = Counter(c.sha(old.wem(o))[:12] for o in assigned)
                new_counts = Counter(row["donor"][:12] for row in rows.values())
                for prefix, count in (("5fcae32c0baf", 43), ("81ff6a507333", 35),
                                      ("281a4d6848c3", 28), ("67ab90ab06c6", 24)):
                    self.assertEqual(old_counts[prefix], count)
                    self.assertLessEqual(new_counts[prefix], 1)
        self.assertEqual(len(relocated), 459)
        self.assertEqual(len(verbal), 57)
        self.assertEqual(self.report["audio"]["cisProvenance"]["uniqueDecodedVerbalTakes"], len(verbal))

    def test_interceptor_repeat_streams_and_preserved_hangar_announcement(self) -> None:
        old = c.Bank(self.previous.get(c.INTERCEPTOR))
        new = c.Bank(self.current.get(c.INTERCEPTOR))
        changed = set()
        for o in old.sounds:
            if old.sounds[o]["stype"] != 2:
                continue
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

    def test_off_bus_spoken_siblings_and_untouched_effects(self) -> None:
        # The reviewed Devastator pools include both "affirmative" takes,
        # two extra "uh-oh" slots, and different recordings of "Roger, Roger".
        expected = {
            c.DEVASTATOR: {41525896, 107430611, 330680904, 382082934, 531977661, 638727062,
                           649268471, 792261511, 805577547, 821522887, 963184785},
            c.INTERCEPTOR: {609042367, 734406211, 755631515},
        }
        interceptor = c.Bank(self.previous.get(c.INTERCEPTOR))
        for oid, line in ((161149716, "Uh-oh"), (734406211, "Uh-oh"), (893678756, "Terminate them")):
            self.assertEqual(c.phrase_key(c.sha(interceptor.wem(oid))), line)
        fab = c.Bank(self.previous.get(c.FABRICATOR))
        expected[c.FABRICATOR] = {o for o in fab.sounds if fab.graph["parent_of"][o] in
                                  (989699849, 22545899, 642810758, 38820601, 409190872)}
        self.assertEqual(len(expected[c.FABRICATOR]), 39)
        for a, b in ((10195108, 380251170), (50208124, 614591562), (100261124, 982870650),
                     (163997612, 820700515), (175257107, 849616126), (194273720, 746509935),
                     (208108702, 619457437), (276781160, 1054685506)):
            self.assertEqual(fab.wem(a), fab.wem(b))
            self.assertIn(b, expected[c.FABRICATOR])
        isolated, emitted = set(), set()
        for bid, spoken in expected.items():
            old, new = c.Bank(self.previous.get(bid)), c.Bank(self.current.get(bid))
            self.assertEqual(old.sounds.keys(), new.sounds.keys())
            self.assertEqual(old.graph["children_of"], new.graph["children_of"])
            records = self.report["audio"]["cisProvenance"]["banks"][f"{bid:016x}"]
            self.assertEqual({int(o) for o, r in records.items() if r["replacedDonor"]}, spoken)
            for o, j in old.sounds.items():
                if old.bus(o) in c.VO_BUSES or j["stype"] == 2:
                    continue
                wem = c.checked_wem(new, o, self.current)
                if o not in spoken:
                    self.assertEqual(wem, old.wem(o))
                    if bid == c.FABRICATOR and old.graph["parent_of"][o] == 462365701:
                        self.assertEqual(new.sounds[o], dict(j, src_id=new.key(o), cache_id=new.key(o)))
                    else:
                        self.assertEqual(new.sounds[o], j)
                    continue
                row = records[str(o)]
                alarm = bid == c.FABRICATOR and old.graph["parent_of"][o] == 409190872
                self.assertEqual(row["kind"], "alarm" if alarm else "servo")
                self.assertEqual(row["replacedDonor"], c.sha(old.wem(o)))
                self.assertEqual(new.key(o), new.sounds[o]["cache_id"])
                self.assertEqual(new.key(o) >> 24, 0x34)
                self.assertNotIn(new.key(o), self.reserved)
                self.assertNotIn(new.key(o), isolated)
                self.assertNotIn(c.sha(wem), emitted)
                isolated.add(new.key(o))
                emitted.add(c.sha(wem))
                rate, x = c.B.pcm(wem)
                self.assertTrue(-17.5 <= c.dbfs(x) <= -14.5)
                if not alarm:
                    self.assertTrue(.14 <= len(x)/rate <= .32)
        self.assertEqual(len(isolated), 53)

    def test_fabricator_spoken_alarm_preserves_stereo_effects(self) -> None:
        before = c.Bank(self.previous.get(c.FABRICATOR))
        native = c.Bank(self.ctx.native.resource(c.FABRICATOR, c.BANK))
        after = c.Bank(self.current.get(c.FABRICATOR))
        oids = {131192444, 147883976, 679939411, 878423023}
        self.assertEqual(set(before.graph["children_of"][409190872]), oids)
        self.assertEqual({c.sha(before.wem(o))[:12] for o in oids}, {"941120a0a3bb"})
        decoded = c.B.decode_many({0: before.wem(131192444), **{o: native.wem(o) for o in oids}}, c.BLOBS)
        for oid in oids:
            self.assertEqual(after.events[oid], {1496578573})
            rate, y = c.B.pcm(after.wem(oid))
            self.assertEqual((rate, y.shape), (48000, (235191, 2)))
            self.assertLessEqual(self.peak32(after.wem(oid)), 10**(-1.5/20))
            # The attack and tail are gain-only. The middle of "take cover"
            # must be exclusively the matching mechanical ramp from vanilla.
            src = decoded[0]
            start, end = round(.42*rate), round(4.2*rate)
            gain = np.sum(y[:start]*src[:start])/np.sum(src[:start]**2)
            for window in (slice(0, start), slice(end, None)):
                np.testing.assert_allclose(y[window], src[window]*gain, rtol=0, atol=1/32768)
            ramp = signal.resample(decoded[oid], end-start, axis=0)
            ramp *= 10**((-15-c.dbfs(decoded[oid]))/20)
            lo, hi = round(1.8*rate), round(3.9*rate)
            np.testing.assert_allclose(y[lo:hi], ramp[lo-start:hi-start]*gain, rtol=0, atol=1/32768)

    def test_duplicate_wording_and_bank_shares(self) -> None:
        provenance = self.report["audio"]["cisProvenance"]["banks"]
        for bid, pairs in ((c.CYBORG, [(719040814, 927566684), (735374637, 958928522)]),
                           (0xEA19E8EDC136D2C3, [(121383857, 431230241), (419616978, 683498955),
                                                 (922089864, 1032166692), (518013542, 1008997802)])):
            records = provenance[f"{bid:016x}"]
            for kept, replaced in pairs:
                first, second = records[str(kept)], records[str(replaced)]
                self.assertEqual((first["kind"], second["kind"]), ("speech", "servo"))
                self.assertNotEqual(first["donor"], second["replacedDonor"])
                self.assertEqual(c.phrase_key(first["donor"]), c.phrase_key(second["replacedDonor"]))
        for bid, count in c.BOT_SLOTS.items():
            new = c.Bank(self.current.get(bid))
            old = c.Bank(self.previous.get(bid))
            records = provenance[f"{bid:016x}"]
            phrases, siblings = Counter(), Counter()
            off_bus = c.off_bus_slots(bid, old)
            for oid in new.sounds:
                if str(oid) in records:
                    row = records[str(oid)]
                    if row["kind"] in ("servo", "alarm"):
                        continue
                    key = row["donor"]
                elif oid in off_bus:
                    wem = new.wem(oid, self.current)
                    if c.A.voice_seconds(wem) < .35:
                        continue
                    key = c.sha(wem)
                else:
                    continue
                phrase = c.phrase_key(key)
                phrases[phrase] += 1
                siblings[new.graph["parent_of"][oid], phrase] += 1
            highest = max(phrases.values(), default=0)
            self.assertLessEqual(max(siblings.values(), default=0), 1)
            self.assertLessEqual(highest, 1)
            self.assertLessEqual(highest/count, .02)
            self.assertLessEqual(highest/len(new.sounds), .02)
            row = self.report["audio"]["automaton"][self.ctx.native.bank_names[bid]]
            self.assertEqual((row["voSlots"], row["verbal"]), (count, phrases.total()))

    def test_native_audit_and_private_disjointness(self) -> None:
        audit = json.loads(c.AUDIT.read_bytes())
        native, private = self.native, self.private
        coverage = self.report["audio"]["coverage"]
        self.assertEqual((coverage["selectors"], coverage["privateHashOverlap"]), (180, 0))
        self.assertEqual(coverage["modeSpecificStreams"], 2450)
        self.assertTrue(all(name.startswith("content/audio/illuminates_") for name in coverage["variableBanks"]))
        self.assertEqual(len(native.raw), 10637)
        self.assertEqual(len(private.raw), 706)
        checked = set()
        for mode in c.MODES:
            src = c.Sources(self.ctx.stack(mode) | self.delta, self.ctx.native)
            census = c.voice_audit(src, audit, native, mode, candidate=True)
            self.assertEqual(len(census), 27)
            self.assertEqual(self.report["audio"]["vanillaAudit"][mode], census)
            self.assertEqual({name: row["vanillaAfter"] for name, row in census.items() if row["vanillaAfter"]},
                             {"content/audio/Mission_Civilian_Exertions": 484, c.US+"cutscenes": 73})
            self.assertEqual(sum(row["vanillaAfter"] == 0 for row in census.values()), 25)
            for name, count in c.VOICE_COUNTS.items():
                row = census[c.voice_path(name)]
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
        self.assertEqual(len(records), 1706)
        self.assertEqual(c.VOICE_COUNTS, {c.ADMIRAL: 43, c.MISSION: 245, c.EXTRACTION: 4, c.SHUTTLE: 4,
                                         "Mission_Civilian_VO": 1414, "vo_speakers": 162})
        self.assertEqual(sum(c.VOICE_COUNTS.values()), 1872)
        self.assertEqual(Counter(k for _, k in self.delta), {c.BANK: 24, c.STREAM: 1711})
        donors = voice["donors"]
        banks = {n: c.Bank(self.previous.get(c.voice_id(n))) for n in {r["bank"] for r in donors.values()}}
        for key, record in donors.items():
            bank = banks[record["bank"]]
            raw = c.checked_wem(bank, record["oid"], self.previous)
            self.assertEqual(c.sha(raw), key)
            self.assertNotIn(raw, self.private)
            self.assertNotIn(raw, self.native)
        for name in c.VOICE_COUNTS:
            if name == c.SPEAKERS:
                continue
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
        self.assertEqual(len({c.sha(w) for w in streams.values()}), 1706)
        self.assertEqual(self.report["audio"]["normalization"]["durationMismatches"], 0)
        self.assertEqual(records["42d3e1d32df31f7b"]["oid"], 134534541)
        self.assertEqual(len({row["donorHashes"][0] for row in records.values()
                              if row["bank"] == c.EXTRACTION}), 4)

    def test_civilian_streams_and_pa_aliases_audible_in_both_modes(self) -> None:
        voices = self.report["audio"]["voices"]
        unique, media = set(), set()
        self.assertFalse(c.A.is_vo_or_exertion_bank("content/audio/vo_speakers", 0x5B15A56781801EAF))
        for bid, count, stype in ((0xFAFB87A4C6FECEEF, 1414, 2), (0x5B15A56781801EAF, 162, 0)):
            before, after = c.Bank(self.previous.get(bid)), c.Bank(self.current.get(bid))
            self.assertEqual(before.sounds.keys(), after.sounds.keys())
            self.assertEqual(len(after.sounds), count)
            self.assertEqual(after.graph["events"], before.graph["events"])
            if not stype:
                self.assertEqual((len(before.media), len(after.media)), (135, 162))
            # These are unconditionally selected, including on the other roster.
            for mode in c.MODES:
                stack = c.Sources(self.ctx.stack(mode) | self.delta, self.ctx.native)
                self.assertEqual(stack.get(bid), after.raw)
                if stype:
                    self.assertTrue(all(stack.files[after.sid(o), c.STREAM].path == c.patch(61)
                                        for o in after.sounds))
            for oid, j in after.sounds.items():
                self.assertEqual((j["stype"], j["plugin"]), (stype, 0x10001))
                prior = before.wem(oid, self.previous)
                self.assertIn(prior, self.native)
                wem = c.checked_wem(after, oid, self.current)
                self.assertNotIn(wem, self.native)
                self.assertNotIn(wem, self.private)
                self.assertFalse(c.A.same_embedded_recording(wem, prior))
                self.assertNotIn(c.sha(wem), unique)
                unique.add(c.sha(wem))
                rate, x = c.B.pcm(wem)
                self.assertEqual((rate, x.ndim, len(x)), (48000, 1, round(48000*c.A.voice_seconds(prior))))
                peak = round(32768*np.max(abs(x)))
                self.assertGreater(peak, 512)
                self.assertFalse(c.B.rebase.is_silent_wem(wem, {c.sha(wem): peak}))
                self.assertFalse(c.A.voice_placeholder(wem, peak, prior))
                self.assertAlmostEqual(c.dsp.lufs(x), -19., delta=.25)
                self.assertLessEqual(self.peak32(wem), 10**(-1.5/20))
                if stype:
                    sid = after.sid(oid)
                    self.assertEqual(sid, before.sid(oid))
                    self.assertIn((sid, c.STREAM), self.delta)
                    row = voices["streams"][f"{sid:016x}"]
                    self.assertEqual(row["oid"], oid)
                else:
                    mid = after.key(oid)
                    self.assertEqual((mid, mid, len(wem)), (j["src_id"], j["cache_id"], j["mem_size"]))
                    self.assertEqual(mid >> 24, 0x34)
                    self.assertNotIn(mid, self.reserved)
                    media.add(mid)
                    row = voices["speakers"][str(oid)]
                    self.assertEqual(row["mediaId"], mid)
                self.assertEqual(row["sha256"], c.sha(wem))
                donors = [voices["donors"][h] for h in row["donorHashes"]]
                if row["kind"] == "radioRelease":
                    self.assertEqual(stype, 0)
                    self.assertLess(len(x)/rate, .31/1.05)
                    self.assertEqual(donors[0]["bank"], c.MISSION)
                    self.assertIn(donors[0]["oid"], c.KEY_OUT_MS)
                else:
                    for donor in donors:
                        self.assertIn(donor["oid"], c.EVAC_CALLS[donor["bank"]])
                    self.assertLessEqual(sum(d["duration"] for d in donors), 1.05*len(x)/rate+.00003)
        self.assertEqual((len(unique), len(media)), (1576, 162))
        self.assertEqual(Counter(r["kind"] for r in voices["speakers"].values()),
                         {"radioRelease": 26, "speech": 136})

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

    def test_audio_is_the_approved_r53_triplet(self) -> None:
        self.assertEqual(self.report["audioReusedFrom"], "2026.12.20-r53")
        expected = ((212432308, "84524f1e2062d6d4a258bce02ddee26520b2bc9268fbe6b96260b1f1396b3ab7"),
                    (328093184, "83cc88200b5c81201dd6b6aba64a07a9211319842d54533a1d6700703bd5c2ea"),
                    (0, c.sha(b"")))
        for path, (size, digest) in zip(c.companions(c.patch(61)), expected, strict=True):
            self.assertEqual(path.stat().st_size, size)
            self.assertEqual(c.digest(path), digest)
            self.assertEqual(c.digest(c.R53 / "patches/audio" / path.name), digest)
        real_digest = c.digest
        with mock.patch.object(c, "digest", side_effect=lambda p: "0"*64 if p.name == c.stem(61)
                               else real_digest(p)), mock.patch.object(c.shutil, "copyfile") as copyfile:
            with self.assertRaisesRegex(ValueError, "Unapproved r53 audio"):
                c.reuse_verified_audio()
            copyfile.assert_not_called()

    def test_vista_lods_and_dielectric_paint_all_mips(self) -> None:
        for tier in c.PROFILES:
            pack = c.V.archive(c.patch(62, tier))
            src = self.ctx.unit(c.VISTA, 34, tier)
            raw, stream, gpu = pack[c.VISTA, c.UNIT].parts()
            self.assertEqual(stream, src[1])
            # Revert only the six material IDs, culling boxes and position triples.
            # All indices, attributes, rig data, LOD transitions and padding must survive.
            before = bytearray(raw.replace(struct.pack("<Q", c.VISTA_MAT), struct.pack("<Q", c.DROP_MAT)))
            boxes = c.culling_offsets(raw)
            self.assertEqual(len(boxes), 8)
            for offset in boxes:
                before[offset:offset+28] = src[0][offset:offset+28]
            self.assertEqual(bytes(before), src[0])
            restored = bytearray(gpu)
            for layout in c.ra.table(raw, 92):
                count, stride = struct.unpack_from("<2I", raw, layout+352)
                start = c.u(raw, layout+416)
                self.assertEqual(c.mesh.attributes(raw, layout)[0, 0], (2, 4))
                dest = np.ndarray((count, stride), "u1", restored, start)
                dest[:, 4:16] = np.ndarray((count, stride), "u1", src[2], start)[:, 4:16]
            self.assertEqual(bytes(restored), src[2])
            for i in range(7):
                original = c.fleet.surface(src, i)
                actual = c.fleet.surface((raw, stream, gpu), i)
                np.testing.assert_allclose(actual.xyz, original.xyz*.5, rtol=0, atol=1e-5)
                for at in (boxes[i], boxes[-1]):
                    c.fleet.in_box(struct.unpack_from("<7f", raw, at), actual.xyz)
            self.assertEqual([m for _, _, m in c.ra.draws(raw)].count(c.VISTA_MAT), 6)
            self.assertNotIn(c.DROP_MAT, c.ra.bindings(raw).values())
            for uid in (c.EXTERIOR, c.FLEET):
                self.assertNotIn((uid, c.UNIT), pack)
                self.assertIn(c.DROP_MAT, c.ra.bindings(self.ctx.full[uid, c.UNIT].parts()[0]).values())
            before, after = [pack[key, c.TEX].parts() for key in (c.DROP_COLOR, c.VISTA_BASE)]
            self.assertEqual(before[0], after[0])
            offset = 0
            for w, h, size in c.V.levels(after[0]):
                source, paint = [np.asarray(c.dds.decode((s or g)[offset:offset+size], w, h, 98))
                                 for _, s, g in (before, after)]
                np.testing.assert_array_equal(source[..., :3], paint[..., :3])
                self.assertTrue(18 <= paint[..., 3].min() <= paint[..., 3].max() <= 19)
                offset += size

    def test_vista_native_material_and_emitter(self) -> None:
        template = self.ctx.native.resource(0x488165054EC0B8AF, c.MAT)
        emitter = (0xE8DAF8E422CF5F8B, 0xA8193123526FAD64)
        old = self.ctx.native.resource(*emitter)
        self.assertEqual(struct.unpack_from("<QIIQ", old, 864),
                         (c.VISTA, 0xBDBD1176, 0, 0x8216F1D57E56DCF3))
        for tier in c.PROFILES:
            drop = c.V.archive(c.patch(62, tier))
            raw, stream, gpu = drop[0x2F19487804AC8629, c.MAT].parts()
            self.assertEqual((stream, gpu), (b"", b""))
            self.assertEqual((len(raw), c.u(raw, 0), c.u(raw, 104), c.u(raw, 120)), (512, 0x120, 13, 56))
            self.assertEqual(struct.unpack_from("<Q", raw, 24)[0], 0xC6042E3403385D40)
            self.assertEqual(struct.unpack_from("<II", raw, 372), (0xC012EFE1, 36))
            self.assertEqual(struct.unpack_from("<II", raw, 352), (0x32C02400, 52))
            self.assertEqual(raw[:152] + raw[184:496] + raw[500:], template[:152] + template[184:496] + template[500:])
            self.assertAlmostEqual(struct.unpack_from("<f", raw, 496)[0], .08)
            self.assertEqual(dict(c.V.textures(raw)), c.VISTA_MAPS)
            self.assertEqual(drop[emitter].parts(), (old[:880] + struct.pack("<Q", c.VISTA_MAT) + old[888:], b"", b""))

    def test_vista_physical_packages_and_all_180_winners(self) -> None:
        providers = self.ctx.native.index[f"{c.VISTA:016x}.{c.UNIT:016x}"]
        packages = {(int(p["archive"], 16), c.sky.PACKAGE_T) for p in providers}
        self.assertEqual(len(packages), 8)
        rows = {h: {r[:2] for r in records} for h, records in self.ctx.rows.items()}
        declarations = {}
        for tier in c.PROFILES:
            drop = c.V.archive(c.patch(62, tier))
            self.assertEqual({k for k in drop if k[1] == c.sky.PACKAGE_T}, packages)
            material = drop[c.VISTA_MAT, c.MAT].parts()[0]
            required = {(c.MAT, c.VISTA_MAT), (c.MAT, 0xC6042E3403385D40)}
            required.update((c.TEX, t) for _, t in c.V.textures(material))
            self.assertEqual(len(required), 6)
            for number in (62, 64):
                path = c.patch(number, tier)
                digest = c.digest(path)
                for key, resource in c.V.archive(path).items():
                    if key not in packages:
                        continue
                    raw, stream, gpu = resource.parts()
                    base = (self.ctx.native.resource(*key) if number == 62
                            else c.r53_visual(64, tier)[key].parts()[0])
                    self.assertEqual((raw[:8], raw[12:16], stream, gpu), (base[:8], base[12:16], b"", b""))
                    self.assertEqual(c.package_entries(raw), sorted(set(c.package_entries(base)) | required))
                    declarations[digest, key] = number
        for e in self.catalog["pack"]["files"]:
            h = e["sha256"]
            if c.P.MAIN.fullmatch(e["name"]) and h not in rows:
                rows[h] = {r[:2] for r in c.A.parse_directory(c.BLOBS / h)}
        checks = 0
        texture_keys = {(tid, c.TEX) for tid in c.VISTA_MAPS.values()}
        always = c.VISTA_ASSETS | {(c.VISTA, c.UNIT), (c.DROP_NORMAL, c.TEX), c.fleet.VISTA_EMITTER}
        for tier, mode, opts in c.A.enumerate_180_selectors(False):
            active = c.A.selection_entries(self.catalog["pack"], tier, mode, opts)
            winners = {}
            for entry in active:
                h = entry["sha256"]
                if h in rows:
                    winners.update(dict.fromkeys(rows[h] & (packages | texture_keys | always), h))
            self.assertTrue(texture_keys <= winners.keys())
            self.assertEqual({winners[k] for k in always}, {c.digest(c.patch(62, tier))})
            for k in packages:
                expected = 64 if k == c.PACKAGE and "droids" in opts else 62
                self.assertEqual(declarations[winners[k], k], expected)
                checks += 1
        self.assertEqual(checks, 1440)
        self.assertEqual(self.report["selectors"]["vistaPackagesChecked"], checks)

    def test_vista_clearance_and_original_crossings(self) -> None:
        for tier, report in self.report["visuals"]["vistaClearance"].items():
            self.assertIn(tier, c.PROFILES)
            self.assertEqual((report["levelsScanned"], report["pairs"], report["lods"]), (1921, 163488, 4))
            self.assertEqual(len(report["levels"]), 6)
            self.assertEqual((report["obbOverlaps"], report["triangleCrossings"]), (0, 0))
            self.assertAlmostEqual(report["contactScale"], .54536491, places=6)
            self.assertGreater(report["minClearanceMetres"], 11.)
            for level in report["levels"].values():
                self.assertEqual(level["triangleLodPairs"], level["triangleCandidates"]*16)
        self.assertEqual(set(self.report["visuals"]["vistaClearance"]), set(c.PROFILES))
        source = self.ctx.unit(c.VISTA, 34, "full")
        current = c.V.archive(c.patch(62, "full"))[c.VISTA, c.UNIT].parts()
        for level, offsets, shift in ((0x8A38749157BB43F0, (368, 3632), 16),
                                      (0xE2B56A0A9F29E6FD, (368, 1040), 16),
                                      (0xFD79E835B48FA133, (2180, 3188), -88)):
            raw = self.ctx.native.resource(level, c.fleet.LEVEL)
            poses = [struct.unpack_from("<10f", raw, off+shift) for off in offsets]
            for lod in (6, 4, 3, 2):
                for parts, crossing in ((source, True), (current, False)):
                    hull = c.fleet.surface(parts, lod)
                    triangles = [((hull.xyz * pose[7:]) @ c.fleet.Rotation.from_quat(pose[3:7]).as_matrix().T
                                  + pose[:3])[hull.faces] for pose in poses]
                    self.assertEqual(c.fleet.hulls_cross(*triangles), crossing, (level, lod))

    def test_zero_ambient_venator_matches_lucrehulk_core_and_keeps_daylight_detail(self) -> None:
        for tier in c.PROFILES:
            with self.subTest(tier=tier):
                prior = self.ctx.full | c.r53_visual(62, tier) | c.r53_visual(64, tier)
                prior[c.VISTA, c.UNIT] = c.P.Generated(self.ctx.unit(c.VISTA, 34, tier))
                current = prior | c.V.archive(c.patch(62, tier)) | c.V.archive(c.patch(64, tier))

                def view(files, uid=c.VISTA, acid=True):
                    pose = (-53, -31) if uid == c.LUCREHULK else ((35, -49) if acid else (125, 45))
                    return c.pbr(files, uid, (264, 182), pose, aa=1, acid=acid)

                # The lit sphere at the center of the ring is the screenshot reference.
                core = c.hull_luma(view(current, c.LUCREHULK).crop((106, 65, 158, 117)))
                hull = view(current)
                dark = c.hull_luma(hull)
                self.assertLess(np.median(c.hull_luma(view(prior))), 6)
                self.assertTrue(52 <= np.median(dark) <= 75)
                self.assertAlmostEqual(np.median(dark), np.median(core), delta=10)
                self.assertGreater(np.std(dark), 9)
                rgba = np.asarray(hull)
                pixels = rgba[rgba[..., 3] >= 254, :3].astype("i2")
                self.assertGreater(np.mean(pixels[:, 0] - pixels[:, 1:].max(axis=1) > 20), .05)
                day = c.hull_luma(view(current, acid=False))
                before = c.hull_luma(view(prior, acid=False))
                self.assertLess(np.percentile(day, 99), 230)
                self.assertLess(abs(np.median(day) - np.median(before)), 18)
                self.assertGreater(np.std(day), 23)

    def test_terminal_and_stencils_from_blank_plates_through_last_mip(self) -> None:
        seal = c.insignia(self.ctx.full)
        reference = c.fleet_command(self.ctx.full | c.r53_visual(62, "full"), seal)
        deck, badge, banner = c.bridge_plates(seal)
        source = {c.SCREEN: reference, c.DECK_MASK: deck.getchannel("A"),
                  c.DECK: deck.convert("RGB"), c.BADGE: badge, c.BANNER: banner}
        for mid, slots in c.BRIDGE_SLOTS.items():
            self.assertLessEqual(slots.items(), dict(c.V.textures(self.ctx.native.resource(mid, c.MAT))).items())
        for tier in c.PROFILES:
            pack = c.V.archive(c.patch(62, tier))
            for tid in c.BRIDGE_MAPS:
                self.assertEqual(pack[tid, c.TEX].parts(),
                                 c.finish.tier(c.V.archive(c.patch(62, "full"))[tid, c.TEX].parts(), tier))
            for tid, target in source.items():
                raw, stream, gpu = pack[tid, c.TEX].parts()
                offset = 0
                for w, h, n in c.V.levels(raw):
                    while target.width > w:
                        dims = (target.width//2, target.height//2)
                        target = c.dds.scale(target, dims, False) if target.mode == "RGBA" else (
                            target.resize(dims, Image.Resampling.LANCZOS))
                    data = (stream or gpu)[offset:offset+n]
                    if tid == c.DECK_MASK:
                        actual = Image.frombytes("L", (w, h), data, "bcn", 4)
                    else:
                        actual = c.dds.decode(data, w, h, 98).convert(target.mode)
                    difference = abs(np.asarray(actual, "i2") - np.asarray(target, "i2"))
                    with self.subTest(tier=tier, texture=f"{tid:016x}", mip=w):
                        self.assertLess(difference.mean(), 2 if w >= 256 else 6)
                        if tid == c.DECK_MASK:
                            self.assertLessEqual(difference.max(), 20)
                    offset += n
            mask = c.deck_preview(pack)
            self.assertGreater(np.asarray(mask).std(), 25)
            relief = np.asarray(c.finish.top(pack[c.DECK_SURFACE, c.TEX].parts()))
            coverage = np.asarray(deck.getchannel("A").resize(mask.size, Image.Resampling.LANCZOS)) > 127
            self.assertGreater(relief[..., 3][coverage].mean(), 185)
            self.assertLess(relief[..., 3][~coverage].std(), 4)

    def test_admiral_rig_and_helmet_draws_in_both_modes(self) -> None:
        reports = self.report["visuals"]
        keys = set(c.CREW) | {c.VISTA, c.ADMIRAL_UNIT, c.OFFICER_BODY}
        body = c.officer_surface(self.ctx.native)
        self.assertLess(body.xyz[:, 2].max(), 1.66)
        self.assertEqual(len(np.unique(body.joints[body.weights > 0])), 57)
        seal = c.insignia(self.ctx.full)
        for tier in c.PROFILES:
            patch = c.V.archive(c.patch(62, tier))
            self.assertEqual(c.check_crew(self.ctx, patch, tier), reports["crew"][tier])
            self.assertEqual(reports["crew"][tier]["uniform"]["maxPalette"], 58)
            # The new breast panel has a clean dark backing and the Republic seal.
            # Verify the old buckle is gone from roughness and normals as well.
            shirt = c.finish.top(patch[c.UNIFORM, c.TEX].parts())
            scale = 2048 // shirt.width
            badge = shirt.crop(tuple(round(i/scale) for i in (337, 1667, 423, 1753)))
            expected = seal.resize(badge.size, Image.Resampling.LANCZOS)
            corr = np.corrcoef(np.asarray(badge.getchannel("G")).ravel(), np.asarray(expected).ravel())
            self.assertGreater(corr[0, 1], .65)
            for tid, target in ((c.UNIFORM_NORMAL, [128, 128]), (c.UNIFORM_MRA, [22, 148])):
                surface = np.asarray(c.finish.top(patch[tid, c.TEX].parts()))
                center = surface[1692//scale:1728//scale, 334//scale:426//scale, :2]
                self.assertLess(np.abs(center.astype("i2") - target).max(), 8)
            for uid, attachment in c.CREW.items():
                original = self.ctx.unit(uid, 34, tier)
                parts = patch[uid, c.UNIT].parts() if uid == c.ARC else original
                self.assertEqual(parts[1:], original[1:])
                self.assertCountEqual([m for _, _, m in c.ra.draws(parts[0])], [c.HELMET, attachment])
                info = c.visual_audit.unit(parts[0], weapon=True)
                self.assertFalse(info["errors"])
                self.assertEqual(max(map(len, info["maps"])), 1)
            stats = reports["deltaChecks"][tier]
            self.assertEqual((stats["units"], stats["textures"]), (13, 35))
            self.assertLessEqual(stats["maxSkin"], 60)
            self.assertEqual((stats["invalidBC7"], stats["magenta"]), (0, 0))
            self.assertGreater(stats["bc7Blocks"], 100000)
        # Resolve last-writer ownership, including the optional roster combinations.
        rows = self.ctx.rows.copy()
        for tier, mode, opts in c.A.enumerate_180_selectors(False):
            active = c.A.selection_entries(self.catalog["pack"], tier, mode, opts)
            winners = {}
            for entry in sorted((e for e in active if c.P.MAIN.fullmatch(e["name"])),
                                key=lambda e: c.slot(e["name"])):
                h = entry["sha256"]
                if h not in rows:
                    rows[h] = c.A.parse_directory(c.BLOBS / h)
                for rid, kind, *_ in rows[h]:
                    if (kind == c.UNIT and rid in keys) or (kind == c.TEX and rid in c.BRIDGE_MAPS):
                        winners[rid] = h
            new = c.digest(c.patch(62, tier))
            self.assertNotIn(c.ADMIRAL_UNIT, winners)
            self.assertNotIn(c.OFFICER_BODY, winners)
            self.assertTrue(all(winners[i] == new for i in c.BRIDGE_MAPS | {c.ARC, c.VISTA}))
            original = next(e for e in self.ctx.files if e["name"] == c.stem(34) and tier in e["textureProfiles"])
            self.assertTrue(all(winners[i] == original["sha256"] for i in set(c.CREW) - {c.ARC}))

    def test_ship_shader_channels_and_r53_private_namespace(self) -> None:
        ids = {i for i, _ in self.ctx.keys} | {int(k[:16], 16) for k in self.ctx.native.index}
        original = self.ctx.full
        for tier in c.PROFILES:
            drop = c.V.archive(c.patch(62, tier))
            cis = c.V.archive(c.patch(64, tier))
            original_drop = c.r53_visual(62, tier)
            self.assertEqual(set(original_drop), {(c.DROP_COLOR, c.TEX), (c.DROP_NORMAL, c.TEX)})
            packages = {(int(row["archive"], 16), c.sky.PACKAGE_T)
                        for row in self.ctx.native.index[f"{c.VISTA:016x}.{c.UNIT:016x}"]}
            self.assertEqual(set(drop), set(original_drop) | c.VISTA_ASSETS | packages |
                             {(c.VISTA, c.UNIT), (c.ARC, c.UNIT), c.fleet.VISTA_EMITTER} |
                             {(k, c.TEX) for k in c.BRIDGE_MAPS})
            for key, item in original_drop.items():
                self.assertEqual(drop[key].parts(), item.parts())
            original_cis = c.r53_visual(64, tier)
            self.assertEqual(cis.keys(), original_cis.keys())
            for key, item in original_cis.items():
                if key != c.PACKAGE:
                    self.assertEqual(cis[key].parts(), item.parts())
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
            before = c.package_entries(original_cis[c.PACKAGE].parts()[0])
            self.assertEqual(set(entries), set(before) | {(t, k) for k, t in c.VISTA_ASSETS})
            self.assertFalse({k for k, _ in c.VISTA_ASSETS} & (ids | private))
            stats = c.check_ships(cells, tier, original)
            self.assertEqual(stats, self.report["visuals"]["tiers"][tier])
            for (tid, kind), item in cells.items():
                if kind != c.TEX:
                    continue
                info = c.V.check(item.parts())
                expected = {c.NORMAL: 83, c.BADGE_NORMAL: 83, c.UNIFORM_NORMAL: 83, c.DECK_MASK: 80}
                self.assertEqual(info["dxgi"], expected.get(tid, 98))
                self.assertEqual(bool(info["streamBytes"]), tier != "full")
                self.assertEqual(info["mips"], info["width"].bit_length())
                self.assertEqual(info["resident"][0], c.finish.PROFILES[tier][1] or info["width"])

    def test_visual_audit_geometry_and_compiled_shaders(self) -> None:
        for tier in c.PROFILES:
            main = c.patch(64, tier)
            units = c.visual_audit.archive(main.read_bytes())
            self.assertEqual(set(units), {f"{c.TURRET:016x}"})
            self.assertEqual(units[f"{c.TURRET:016x}"]["errors"], [])
            files = self.ctx.full | c.V.archive(c.patch(62, tier)) | c.V.archive(c.patch(63, tier)) | c.V.archive(main)

            def material(mid):
                if (mid, c.MAT) in files:
                    cpu, _, gpu = files[mid, c.MAT].parts()
                    return cpu, gpu
                if self.ctx.native.has_resource(mid, c.MAT):
                    return self.ctx.native.resource(mid, c.MAT), self.ctx.native.resource(mid, c.MAT, 2)

            entries = [e for e in self.catalog["pack"]["files"] if c.slot(e["name"]) in (62, 63, 64)
                       and tier in e["textureProfiles"]]
            self.assertEqual(len(entries), 9)
            index = {e["sha256"]: main.parent / e["name"] for e in entries}
            chosen = [dict(entries[i], gpuSha256=entries[i+2]["sha256"]) for i in (0, 3, 6)]
            self.assertEqual(c.visual_audit.verify_geometry(chosen, index, material), [])
            for mat in (c.PROVIDENCE, c.DROP_MAT, c.VISTA_MAT, c.ARMOR, c.WRECK_MAT,
                        *c.LUCRE_MATS.values(), *c.BRIDGE_SLOTS):
                self.assertTrue(c.visual_audit.shader_root(mat, material))

    def test_shared_97_triplets_and_winning_debris(self) -> None:
        manifest = json.loads(c.WRECK_MANIFEST.read_bytes())
        self.assertEqual(self.report["sharedManifestSha256"], c.digest(c.WRECK_MANIFEST))
        self.assertEqual(c.digest(c.WRECK_MANIFEST),
                         "4719c1196de90d7fa8b35d04ea011dd11ca50bcd8188ac9021ffd0ac8d8fabc6")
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
        self.assertEqual(pack["version"], "2026.12.20-r54")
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

    def test_pcm_source_cache_and_coload_owners_across_all_selectors(self) -> None:
        native = {int(k.split(".")[0], 16) for k in self.ctx.native.index if k.endswith(f".{c.BANK:016x}")}
        selectors = c.A.enumerate_180_selectors(False)
        self.assertEqual(Counter(mode for _, mode, _ in selectors), {"clonedivers": 90, "commandos": 90})
        for mode in c.MODES:
            files = self.ctx.stack(mode, audio_only=True) | self.delta
            self.assertEqual(len(native | {bid for bid, kind in files if kind == c.BANK}), 437)
        # Include native owners even when a catalog has no patch for their bank.
        # The one historical collision remains on the exact shared LAS-98 pair.
        self.assertEqual(c.pcm_conflicts(self.ctx, self.delta),
                         {(c.SENTRY, 340517659): {77026389, 147319377}})
        for mode in c.MODES:
            sources = c.Sources(self.ctx.stack(mode, audio_only=True) | self.delta, self.ctx.native)
            for a, b, count in ((c.PUMP_GRENADE, c.ENV_BOTS, 11), (c.CYBORG, c.ENV_BOTS, 873),
                                (c.SENTRY, c.LASER, 5)):
                left, right = c.Bank(sources.get(a)), c.Bank(sources.get(b))
                shared = left.sounds.keys() & right.sounds.keys()
                self.assertEqual(len(shared), count)
                if a == c.SENTRY:
                    self.assertEqual(shared, c.LASER_SHARED)
                    sound = left.sounds[340517659]
                    self.assertEqual((sound["src_id"], sound["cache_id"]), (77026389, 147319377))
                for o in shared:
                    self.assertEqual(left.graph["payloads"][o], right.graph["payloads"][o])
                    self.assertEqual(left.wem(o, sources), right.wem(o, sources))

    def test_only_conflicting_pcm_stream_cache_ids_changed(self) -> None:
        conflicts = {0xFAFB87A4C6FECEEF: {276531557: 1113947449, 660736540: 1113947449},
                     0x271A6BEABE7D9C79: {230218295: 626574547, 787840412: 2681858079}}
        actual = {}
        used = set()
        banks = {bid: c.Bank(self.current.get(bid)) for bid, kind in self.delta if kind == c.BANK}
        for bid, bank in banks.items():
            prior = c.Bank(self.previous.get(bid))
            for o, j in bank.sounds.items():
                if j["stype"] not in (1, 2):
                    continue
                before = prior.sounds[o]
                self.assertEqual(bank.sid(o), prior.sid(o))
                self.assertEqual(j["src_id"], before["src_id"])
                if j["cache_id"] == before["cache_id"]:
                    continue
                mid = j["cache_id"]
                self.assertEqual(j, dict(before, plugin=c.PCM, cache_id=mid))
                self.assertIn((bank.sid(o), c.STREAM), self.delta)
                self.assertEqual(mid >> 24, 0x34)
                self.assertNotIn(mid, self.reserved | used)
                used.add(mid)
                actual.setdefault(bid, {})[o] = before["cache_id"]
        self.assertEqual(actual, conflicts)
        self.assertEqual(self.report["audio"]["streamCacheMoves"],
                         {f"{b:016x}": {str(o): banks[b].sounds[o]["cache_id"] for o in owners}
                          for b, owners in conflicts.items()})
        for bank in banks.values():
            self.assertTrue(used.isdisjoint(bank.media) and used.isdisjoint(bank.graph["kinds"]))
        self.assertEqual(c.digest(c.patch(61).with_suffix(".patch_61.stream")),
                         "83cc88200b5c81201dd6b6aba64a07a9211319842d54533a1d6700703bd5c2ea")
        self.assertEqual(c.bank_media_digest({bid: b.raw for bid, b in banks.items() if bid != c.PUMP_GRENADE}),
                         "e8ecbcca4429b19adfc371de49d3235c97c59372f39e25829be47054afe0ecc1")
        self.assertEqual(c.bank_media_digest({bid: b.raw for bid, b in banks.items()}),
                         self.report["audio"]["bankMediaSha256"])

    def test_zero_new_parameter_node_conflicts_across_all_437_banks(self) -> None:
        rows = c.verify_parameter_nodes(self.ctx, self.delta)
        self.assertEqual(rows, self.report["audio"]["parameterNodes"])
        self.assertCountEqual([(r["mode"], tuple(r["options"])) for r in rows],
                              [(m, opts) for m in ("clonedivers", "commandos") for opts in ((), ("droids",))])
        for row in rows:
            self.assertEqual(row["winningBanks"], 437)
            self.assertEqual(row["newConflictingOids"], [])
            self.assertEqual((row["r52Conflicts"], row["conflicts"]), (1812, 1180))
            self.assertEqual(row["pumpPeerBanks"], 20)

    def test_isolated_sentry_and_private_pump_didx(self) -> None:
        used = set()
        for bid in (c.SENTRY, c.PUMP_GRENADE):
            old = c.Bank(self.previous.get(bid))
            new = c.Bank(self.current.get(bid))
            self.assertTrue(old.graph["kinds"].keys() <= self.reserved)
            if bid == c.SENTRY:
                targets = {o for o, j in old.sounds.items() if j["plugin"] == c.PCM and j["stype"] == 0}
                targets -= c.LASER_SHARED
                self.assertEqual(len(targets), 19)
            else:
                stock = c.Bank(self.ctx.native.resource(bid, c.BANK))
                targets = {o for o in c.A.event_routes(stock.graph, 4024844129)[0] if old.wem(o) != stock.wem(o)}
                self.assertEqual(Counter(new.sounds[o]["plugin"] for o in targets), {0x10001: 19, 0x40001: 4})
                self.assertEqual({str(o): new.key(o) for o in targets}, self.report["audio"]["pump"]["privateMedia"])
                muted = {o: new.wem(o) for o in targets if new.sounds[o]["plugin"] == 0x40001}
                for o, x in c.B.decode_many(muted, c.BLOBS).items():
                    self.assertEqual(len(muted[o]), 368)
                    self.assertLessEqual(np.max(abs(x))*32768, 2)
            self.assertEqual(new.media.keys(), {new.key(o) for o, j in new.sounds.items() if j["stype"] in (0, 1)})
            self.assertEqual(len(new.media)*12, len(new.chunks[b"DIDX"]))
            for o in targets:
                j = new.sounds[o]
                mid = new.key(o)
                self.assertEqual((j["src_id"], j["cache_id"], mid >> 24), (mid, mid, 0x34))
                self.assertNotIn(mid, self.reserved)
                self.assertNotIn(mid, used)
                used.add(mid)
                if bid == c.PUMP_GRENADE or o not in c.BEAMS:
                    self.assertEqual(new.media[mid], old.wem(o))
        self.assertEqual(len(used), 42)
        for bid, kind in self.delta:
            if kind == c.BANK and bid not in (c.SENTRY, c.PUMP_GRENADE):
                bank = c.Bank(self.current.get(bid))
                self.assertTrue(used.isdisjoint(bank.media) and used.isdisjoint(bank.graph["kinds"]))

    def test_pump_native_shared_event_and_private_fire_routes(self) -> None:
        stock = c.Bank(self.ctx.native.resource(c.PUMP_GRENADE, c.BANK))
        old = c.Bank(self.previous.get(c.PUMP_GRENADE))
        new = c.Bank(self.current.get(c.PUMP_GRENADE))
        pistol = c.Bank(self.current.get(0xAA3E3B119F562804))
        env = c.Bank(self.current.get(c.ENV_BOTS))
        self.assertEqual(stock.graph["kinds"], new.graph["kinds"])
        self.assertEqual(len(new.sounds), 273)
        for oid, kind in stock.graph["kinds"].items():
            if kind != 2:
                # Includes all layers, ordered children, playlist weights, actions and events.
                self.assertEqual(stock.graph["payloads"][oid], new.graph["payloads"][oid])
            else:
                self.assertEqual(stock.graph["payloads"][oid][17:], new.graph["payloads"][oid][17:])
                self.assertEqual(c.A.R.bus_route(stock.graph, oid), c.A.R.bus_route(new.graph, oid))
        for event in stock.graph["events"]:
            self.assertEqual(c.A.event_routes(new.graph, event), c.A.event_routes(stock.graph, event))
        changed = {o for o in stock.sounds if old.wem(o) != stock.wem(o)}
        private = changed & c.A.event_routes(stock.graph, 4024844129)[0].keys()
        shared = changed & c.A.event_routes(stock.graph, 3775926642)[0].keys()
        self.assertEqual((len(changed), len(private), len(shared)), (59, 23, 36))
        self.assertEqual(changed, private | shared)
        self.assertEqual(Counter(old.sounds[o]["plugin"] for o in shared), {0x10001: 25, 0x40001: 11})
        self.assertEqual(sorted(shared), self.report["audio"]["pump"]["restoredSharedOids"])
        self.assertEqual({o for o in stock.sounds if new.wem(o) != old.wem(o)}, shared)
        for o in stock.sounds.keys() - private:
            self.assertEqual(new.graph["payloads"][o], stock.graph["payloads"][o])
            self.assertEqual(new.wem(o), stock.wem(o))
        for peer, count in ((pistol, 36), (env, 11)):
            common = shared & peer.sounds.keys()
            self.assertEqual(len(common), count)
            for oid in common | {716227844, 926677282, 994661562}:
                self.assertEqual(new.graph["payloads"][oid], peer.graph["payloads"][oid])
            for oid in common:
                self.assertEqual(new.sounds[oid]["plugin"], 0x40001)
                self.assertEqual(new.wem(oid), peer.wem(oid))

    def test_wwise_preflight_and_laser_cannon(self) -> None:
        report = json.loads((c.OUT / "wwise_verification.json").read_bytes())
        self.assertEqual(report["selectorTierCombinationsChecked"], 180)
        self.assertEqual(len(report["selectionHashes"]), 180)
        self.assertCountEqual((s for stack in report["stackReports"] for s in stack["selectors"]),
                              report["selectionHashes"].keys())
        for stack in report["stackReports"]:
            self.assertTrue(stack["passed"])
            self.assertEqual(stack["counts"], dict.fromkeys(report["aggregateIssueCounts"], 0))
        self.assertEqual(report["catalogSha256"], c.digest(c.CATALOG))
        self.assertTrue(report["passed"])
        self.assertFalse(report["contiguityErrors"] or report["preflightErrors"])
        self.assertEqual(report["aggregateIssueCounts"]["codecOrSizeErrors"], 0)
        self.assertEqual(report["aggregateIssueCounts"]["deadEvents"], 0)
        self.assertEqual(report["aggregateIssueCounts"]["mutedBranches"], 0)
        self.assertEqual(len(report["aggregateIssueCounts"]), 10)
        self.assertEqual(report["uniqueAudioStacksAudited"], 30)
        sanity = json.loads((c.OUT / "p1_3_weapon_audio_sanity.json").read_bytes())
        bank = c.Bank(self.current.get(c.LASER))
        self.assertEqual(len(bank.sounds), 276)
        wems = {o: bank.wem(o, self.current) for o in bank.sounds}
        levels = [c.dbfs(x) for x in c.B.decode_many(wems, c.BLOBS).values()]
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

    def test_sentry_shared_las98_and_vgmstream_sustains(self) -> None:
        old = c.Bank(self.previous.get(0xAAE2D70CFD27DBC8))
        bank = c.Bank(self.current.get(0xAAE2D70CFD27DBC8))
        laser = c.Bank(self.current.get(0x2603D6A9CD4191C9))
        shared = {340517659, 439907410, 767085837, 876988183, 1035135359}
        private = {357197018, 842044450, 652380333, 671198277}
        self.assertEqual(bank.sounds.keys() & laser.sounds.keys(), shared)
        self.assertNotIn((c.LASER, c.BANK), self.delta)
        for oid in shared:
            self.assertEqual(bank.graph["payloads"][oid], laser.graph["payloads"][oid])
            self.assertEqual(bank.wem(oid), laser.wem(oid))
        loops = c.sustain_sounds(bank)
        self.assertEqual(loops, c.sustain_sounds(old))
        self.assertEqual(len(loops), 16)
        beams = private | {439907410, 1035135359}
        self.assertEqual({o for o in loops if old.sounds[o]["plugin"] == c.PCM}, beams)
        report = self.report["audio"]["sentry"]
        isolated = set()
        for oid in beams:
            wem = c.checked_wem(bank, oid, self.current)
            start, end = c.loop_bounds(wem)  # Calls vgmstream-cli -m on the archived WEM.
            self.assertEqual([start, end], report["beamLoopSamples"][str(oid)])
            self.assertTrue(0 < start < end <= round(c.A.voice_seconds(wem)*48000))
            if oid in private:
                mid = bank.key(oid)
                self.assertEqual((mid >> 24, mid), (0x34, bank.sounds[oid]["cache_id"]))
                self.assertNotIn(mid, self.reserved)
                isolated.add(mid)
                self.assertEqual(wem[56:64], b"smpl" + struct.pack("<I", 60))
                self.assertEqual(struct.unpack_from("<II", wem, 108), (start, end-1))
                self.assertAlmostEqual(start/48000, 1., delta=.025)
                self.assertAlmostEqual(end/48000, 5., delta=.025)
                rate, x = c.B.pcm(wem)
                self.assertEqual(rate, 48000)
                np.testing.assert_array_equal(x, c.B.pcm(old.wem(oid))[1])
                self.assertTrue(x[start-1] <= 0 < x[start] and x[end-1] <= 0 < x[end])
                self.assertLessEqual(self.peak32(wem), 10**(-1/20))
        self.assertEqual(len(isolated), 4)
        self.assertNotEqual(bank.key(157770643), bank.key(340517659))
        for oid in bank.sounds.keys() - shared - private:
            self.assertEqual(bank.wem(oid, self.current), old.wem(oid, self.previous))

    def test_cyborg_environment_coload_and_gain_only_repairs(self) -> None:
        cyborg, env = 0x92F1E21432E0F1B3, 0x0119CD5EF35B8CF0
        report = self.report["audio"]["environment"]
        old = c.Bank(self.previous.get(cyborg))
        native = c.Bank(self.ctx.native.resource(cyborg, c.BANK))
        ambient = c.Bank(self.previous.get(env))
        bot, mirror = c.Bank(self.current.get(cyborg)), c.Bank(self.current.get(env))
        self.assertIn((env, c.BANK), self.delta)
        self.assertEqual(bot.sounds.keys(), bot.sounds.keys() & mirror.sounds.keys())
        self.assertEqual(len(bot.sounds), 873)
        self.assertEqual(len(bot.graph["events"].keys() & mirror.graph["events"].keys()), 32)
        for eid in bot.graph["events"].keys() & mirror.graph["events"].keys():
            self.assertEqual(bot.graph["events"][eid], mirror.graph["events"][eid])
        # Orphaned r52 entries never appear in the active-sound audit. Compare
        # their original DIDX payloads with the co-loaded bank independently.
        stale = old.media.keys() - {old.key(o) for o in old.sounds}
        self.assertEqual(len(stale), 337)
        collisions = sorted(stale & ambient.media.keys())
        silent = set()
        for i in range(0, len(collisions), 24):
            group = collisions[i:i+24]
            wems = {(mid, k): bank.media[mid] for mid in group for k, bank in enumerate((old, ambient))}
            samples = c.B.decode_many(wems, c.BLOBS)
            for mid in group:
                self.assertGreater(np.max(abs(samples[mid, 1]))*32768, 2)
                if np.max(abs(samples[mid, 0]))*32768 <= 2:
                    silent.add(mid)
        self.assertEqual(len(silent), 170)
        self.assertFalse(silent & bot.media.keys())
        self.assertEqual(bot.media.keys(), {bot.key(o) for o in bot.sounds})
        self.assertEqual(mirror.media.keys(), {mirror.key(o) for o, j in mirror.sounds.items() if j["stype"] == 0})
        self.assertLessEqual(bot.media.items(), mirror.media.items())
        voice = c.bot_targets(old, native)
        self.assertEqual(len(voice), 295)
        self.assertEqual(len(set().union(*(bot.events[o] for o in voice))), 11)
        for o in bot.sounds:
            self.assertEqual(bot.graph["payloads"][o], mirror.graph["payloads"][o])
            self.assertEqual(bot.wem(o), mirror.wem(o))
        for new, prior in ((bot, old), (mirror, ambient)):
            self.assertEqual(new.graph["children_of"], prior.graph["children_of"])
            self.assertEqual(new.graph["events"], prior.graph["events"])
        restored = {214586429, 443687942, 474487222, 506476756, 560821476, 691774337, 729444133, 867171009}
        self.assertEqual(set(report["restoredOids"]), restored)
        for oid in restored:
            self.assertEqual(bot.wem(oid), ambient.wem(oid))
            pcm = c.B.decode_many({0: old.wem(oid), 1: bot.wem(oid)}, c.BLOBS)
            self.assertLessEqual(np.max(abs(pcm[0]))*32768, 2)
            self.assertGreater(np.max(abs(pcm[1]))*32768, 512)
        for o in mirror.sounds.keys() - bot.sounds.keys():
            self.assertEqual(mirror.graph["payloads"][o], ambient.graph["payloads"][o])
            self.assertEqual(mirror.wem(o, self.current), ambient.wem(o, self.previous))
        effects = {}
        for o in bot.sounds.keys()-voice-restored:
            original, output = old.wem(o), bot.wem(o)
            if original == output:
                continue
            self.assertEqual(bot.sounds[o]["plugin"], c.PCM)
            self.assertIn(c.sha(original), report["gainDBByOriginalSha256"])
            effects[c.sha(original)] = original, output
        self.assertEqual(set(effects), set(report["gainDBByOriginalSha256"]))
        for i in range(0, len(effects), 24):
            batch = {k: effects[k][0] for k in list(effects)[i:i+24]}
            for key, x in c.B.decode_many(batch, c.BLOBS).items():
                gain = 10**(-1.55/20)/c.true_peak_32x(x)
                self.assertLess(gain, 1.)
                rate, y = c.B.pcm(effects[key][1])
                self.assertEqual((rate, y.shape), (48000, x.shape))
                np.testing.assert_array_equal(y, np.rint(x*gain*32768)/32768)

    def test_environment_isolates_muted_owners_without_changing_effects(self) -> None:
        env = c.Bank(self.current.get(c.ENV_BOTS))
        ambient = c.Bank(self.previous.get(c.ENV_BOTS))
        report = self.report["audio"]["environment"]
        prior, _ = c.environment_owners(self.ctx, ambient)
        self.assertEqual({b: len(v) for b, v in prior.items()}, {c.FABRICATOR: 10, c.PUMP_GRENADE: 6})
        self.assertEqual(set.union(*prior.values()), set(report["isolatedMixedIds"]))
        moved = set()
        for bid, parent in ((c.FABRICATOR, 462365701), (c.PUMP_GRENADE, 716227844)):
            old = c.Bank(self.previous.get(bid))
            new = c.Bank(self.current.get(bid))
            targets = old.graph["children_of"][parent]
            self.assertEqual({old.key(o) for o in targets}, prior[bid])
            self.assertTrue(prior[bid] <= env.media.keys())
            for x in c.B.decode_many({o: old.wem(o) for o in targets}, c.BLOBS).values():
                self.assertLessEqual(np.max(abs(x))*32768, 2)
            if bid == c.PUMP_GRENADE:
                self.assertEqual(len(targets), 6)
                self.assertEqual(new.graph["payloads"][parent], env.graph["payloads"][parent])
                self.assertEqual({new.key(o) for o in targets}, prior[bid])
                for o, x in c.B.decode_many({o: new.wem(o) for o in targets}, c.BLOBS).items():
                    self.assertGreater(np.max(abs(x))*32768, 512)
                    self.assertEqual(new.graph["payloads"][o], env.graph["payloads"][o])
                    self.assertEqual(new.wem(o), env.wem(o))
                continue
            moves = report["mutedOwnerMoves"][f"{bid:016x}"]
            self.assertEqual({str(o): new.key(o) for o in targets}, moves)
            self.assertTrue(prior[bid].isdisjoint(new.media))
            for o in targets:
                self.assertEqual(new.wem(o), old.wem(o))
                mid = new.key(o)
                self.assertEqual(mid >> 24, 0x34)
                self.assertNotIn(mid, self.reserved)
                self.assertNotIn(mid, moved)
                self.assertEqual(new.sounds[o], dict(old.sounds[o], src_id=mid, cache_id=mid))
                moved.add(mid)
        self.assertEqual(len(moved), 10)
        self.assertEqual(report["mixedSilenceIds"], 0)
        banks = {rid: self.current.get(rid) for rid, kind in self.delta if kind == c.BANK}
        self.assertFalse(c.environment_owners(self.ctx, env, banks)[0])

    def test_eagle_seven_prefetch_owners_and_linked_stereo_gain(self) -> None:
        banks = {0x0E1E6CD2D363CBEC, 0xF9495E58EE7A4019, 0x5671C78C55884ED6, 0x12ACE8545E648BD5,
                 0x61CB93048FC69E49, 0xE2C84431724FF8F0, 0x305EA229B288ADDF}
        streams = {0xE0F595CECE4DAF68, 0x38E26259C81B2E1F, 0xD78C2486C8C51F07}
        self.assertEqual(c.EAGLE_BANKS, banks)
        self.assertEqual(c.EAGLE_STREAMS, streams)
        originals, renders = set(), set()
        for bid in banks:
            self.assertIn((bid, c.BANK), self.delta)
            old = c.Bank(self.previous.get(bid))
            bank = c.Bank(self.current.get(bid))
            expected = bytearray(old.chunks[b"HIRC"])
            refs = {o for o, j in bank.sounds.items() if j["stype"] == 1 and bank.sid(o) in streams}
            self.assertEqual({bank.sounds[o]["src_id"] for o in refs}, {372539692, 461335485, 980141631})
            self.assertEqual(len(refs), 3)
            for o in refs:
                sid = bank.sid(o)
                self.assertIn((sid, c.STREAM), self.delta)
                self.assertEqual(bank.sounds[o], dict(old.sounds[o], plugin=0x10001))
                struct.pack_into("<I", expected, old.sounds[o]["offset"]+9, 0x10001)
                prior = old.wem(o, self.previous)
                wem = bank.wem(o, self.current)
                originals.add(prior)
                renders.add(wem)
                self.assertEqual(bank.media[bank.key(o)], wem[:bank.sounds[o]["mem_size"]])
            self.assertEqual(bank.chunks[b"HIRC"], bytes(expected))
            self.assertEqual({k for k, w in bank.media.items() if old.media[k] != w},
                             {bank.key(o) for o in refs})
        self.assertEqual((len(originals), len(renders)), (1, 1))
        original, output = originals.pop(), renders.pop()
        self.assertTrue(c.sha(original).startswith("b558ac20432daba9"))
        x = c.B.decode_many({0: original}, c.BLOBS)[0]
        rate, y = c.B.pcm(output)
        self.assertEqual((rate, y.shape), (48000, (646227, 2)))
        peak = c.true_peak_32x(x)
        self.assertAlmostEqual(20*math.log10(peak), .372, delta=.01)
        np.testing.assert_array_equal(y, np.rint(x*(10**(-1.55/20)/peak)*32768)/32768)
        self.assertLessEqual(self.peak32(output), 10**(-1.5/20))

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
        before = c.B.decode_many({o: native.wem(o) for o in routes}, c.BLOBS)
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
        self.assertEqual(c.visual_digest(c.R53), "c22a46e31a3678e03d0f4032a96e1e25cd48f0076f34490a01e2eb721a1adc8c")
        self.assertEqual(c.visual_digest(), c.APPROVED_VISUALS)
        with mock.patch.object(c, "encoder", side_effect=AssertionError("Unexpected encoder call")), \
                mock.patch.object(c, "write_visual", side_effect=AssertionError("Unexpected rewrite")), \
                mock.patch.object(c.shutil, "copyfile", side_effect=AssertionError("Unexpected wreck copy")), \
                mock.patch.object(Image.Image, "save", side_effect=AssertionError("Unexpected render")):
            self.assertEqual(c.build_visuals(self.ctx), self.report["visuals"])
            self.assertEqual(c.proofs(self.ctx), c.APPROVED_PROOFS)
        for name in ("lucrehulk_and_drop_hull_r53.png", "aat_wreck_fix_r53.png", c.VISTA_PROOF, c.TIER_PROOF):
            path = c.OUT / "proofs" / name
            self.assertEqual(c.digest(path), self.report["proofs"][name])
            with Image.open(path) as image:
                self.assertEqual(image.format, "PNG")
                expected = {c.VISTA_PROOF: (1920, 1380), c.TIER_PROOF: (2080, 1648)}.get(name, (1920, 1080))
                self.assertEqual(image.size, expected)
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

    def test_shared_pump_vorbis_preserves_native_audio_and_true_peaks(self) -> None:
        # The engine shares these recordings with untouched banks. Pin the decoded
        # native peaks, including the original overshoots, without applying gain.
        stock = c.Bank(self.ctx.native.resource(c.PUMP_GRENADE, c.BANK))
        old = c.Bank(self.previous.get(c.PUMP_GRENADE))
        new = c.Bank(self.current.get(c.PUMP_GRENADE))
        shared = {o for o in c.A.event_routes(stock.graph, 3775926642)[0] if old.wem(o) != stock.wem(o)}
        self.assertEqual(len(shared), 36)
        native = c.B.decode_many({o: stock.wem(o) for o in shared}, c.BLOBS)
        peaks = []
        for o, pcm in c.B.decode_many({o: new.wem(o) for o in shared}, c.BLOBS).items():
            self.assertEqual(new.wem(o), stock.wem(o))
            self.assertGreater(np.max(abs(pcm))*32768, 512)
            peak = c.true_peak_32x(pcm)
            self.assertEqual(peak, c.true_peak_32x(native[o]))
            peaks.append(20*math.log10(peak))
        self.assertEqual(sum(p > -1.0 for p in peaks), 35)
        self.assertAlmostEqual(max(peaks), .95208, places=4)

    def test_authored_patch61_wems_respect_32x_true_peak_ceiling(self) -> None:
        ceiling = 10**(-1.0/20)
        checked = set()
        vorbis = {}

        def check(wem: bytes, label: str) -> None:
            key = c.sha(wem)
            if key in checked:
                return
            checked.add(key)
            if c.B.rebase.wem_plugin_for_payload(wem) == c.PCM:
                self.assertLessEqual(self.peak32(wem), ceiling, label)
            else:
                # LAS-98 and the environment also supply original Vorbis WEMs.
                vorbis[key] = wem

        for rid, kind in self.delta:
            if kind == c.STREAM:
                check(self.current.get(rid, c.STREAM), f"stream {rid:016x}")
            elif kind == c.BANK:
                # The pump is rebuilt on stock. Its 23 authored layers are the
                # only changes to that baseline. All 36 native restores are metered above.
                old = c.Bank(self.ctx.native.resource(rid, c.BANK) if rid == c.PUMP_GRENADE else self.previous.get(rid))
                new = c.Bank(self.current.get(rid))
                self.assertEqual(old.sounds.keys(), new.sounds.keys())
                for oid, snd in old.sounds.items():
                    if new.sounds[oid]["stype"] == 0 and (snd != new.sounds[oid] or new.wem(oid) != old.wem(oid)):
                        check(new.wem(oid), f"bank {rid:016x} sound {oid}")
        self.assertTrue(vorbis)
        for i in range(0, len(vorbis), 16):
            batch = {k: vorbis[k] for k in list(vorbis)[i:i+16]}
            for key, pcm in c.B.decode_many(batch, c.BLOBS).items():
                self.assertLessEqual(c.true_peak_32x(pcm), ceiling, key)
        self.assertGreaterEqual(len(checked), 2500)


if __name__ == "__main__":
    unittest.main(verbosity=2)
