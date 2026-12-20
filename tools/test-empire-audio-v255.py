"""Offline tests for v154 source identity, acoustics and the r71 delta contract."""
from __future__ import annotations

import importlib
from pathlib import Path
import struct
import tempfile
from types import SimpleNamespace
import unittest

import numpy as np
from scipy import signal

import empire_audio_dsp as dsp
from empire_audio_bank import Bank, pcm, rebase, sha, stem

build = importlib.import_module("build-empire-audio-v255")
verify = importlib.import_module("verify-empire-audio-v255")
fixtures = importlib.import_module("test-hd2-bank-rebase")


def tone(hz=330, frames=24000):
    return .21*np.sin(2*np.pi*hz*np.arange(frames)/dsp.RATE)


def speech(seed=71):
    """An irregular series of voiced harmonics and broad-band fricatives."""
    rng = np.random.default_rng(seed)
    segments = []
    for _ in range(12):
        t = np.arange(rng.integers(3300, 13100))/dsp.RATE
        f = rng.uniform(110, 270)
        z = sum(.05*np.sin(2*np.pi*(h*f*t + rng.uniform(-270., 530.)*t*t))
                for h in rng.choice(np.arange(2, 14), size=7, replace=False))
        z += rng.uniform(.001, .046)*rng.normal(size=len(z))
        segments.extend([z*np.sin(np.linspace(0., np.pi, len(z)))**2,
                         np.zeros(rng.integers(90, 2800))])
    return np.concatenate(segments)


def sound(oid, mid, raw, **kw):
    return fixtures.make_sound_node(oid, mid, len(raw), plugin=rebase.PLUGIN_PCM, **kw)


class LinkTests(unittest.TestCase):
    def setUp(self):
        self.a, self.b = dsp.encode(tone()), dsp.encode(tone(540, 12800))
        self.bank = Bank(fixtures.build_graph_bank([sound(31, 5, self.a, cache_id=89),
                                                    sound(32, 5, self.a)], {5: self.a, 7: self.a}))

    def test_global_allocator_includes_shadowed_and_cache_ids(self):
        def reserve():
            ns = build.Namespace()
            ns.observe(self.bank.raw, "test")
            self.assertTrue({5, 7, 31, 32, 89} <= ns.ids)
            return ns
        first = reserve().allocate(17, 5)
        ns = reserve()
        ns.ids.add(first)
        self.assertNotEqual(first, ns.allocate(17, 5))
        self.assertNotEqual(first, ns.allocate(18, 5))
        self.assertEqual(len(ns.created), 2)
        self.assertFalse(ns.receipt()["intersection"])
        self.assertEqual(first, reserve().allocate(17, 5))

    def test_alias_group_moves_atomically(self):
        changes = {31: self.b, 32: self.b}
        moved = Bank(self.bank.rebuild(changes, relocate={31: 97, 32: 97}, drop_orphans={7}))
        self.assertEqual(moved.media, {97: self.b})
        self.assertEqual(verify.check_fresh(self.bank, moved, build.Namespace(), 42), {31: 97, 32: 97})
        verify.structure(self.bank, moved)
        for oid in changes:
            verify.check_link(moved, oid, self.b)
        with self.assertRaisesRegex(ValueError, "shared media relocation"):
            self.bank.rebuild(changes, relocate={31: 97})
        with self.assertRaisesRegex(ValueError, "referenced"):
            self.bank.rebuild({}, drop_orphans={5})
        with self.assertRaisesRegex(ValueError, "destination"):
            self.bank.rebuild(changes, relocate={31: 89, 32: 89})

    def test_split_has_distinct_id_size_and_payload(self):
        moved = Bank(self.bank.rebuild({31: self.a, 32: self.a}, relocate={31: 88, 32: 88},
                                       split={32: (99, self.b)}))
        self.assertEqual(moved.key(31), 88)
        self.assertEqual(moved.key(32), 99)
        self.assertEqual(moved.wem(32), self.b)
        self.assertEqual(moved.sounds[32]["mem_size"], len(self.b))
        with self.assertRaisesRegex(ValueError, "destination"):
            self.bank.rebuild({31: self.a, 32: self.a}, relocate={31: 88, 32: 88},
                              split={32: (88, self.b)})
        with self.assertRaisesRegex(ValueError, "Split"):
            self.bank.rebuild({31: self.a, 32: self.a}, relocate={31: 88, 32: 88},
                              split={31: (91, self.b), 32: (92, self.b)})

    def test_namespace_proof_rejects_foreign_ownership(self):
        edited = Bank(self.bank.rebuild({31: self.b, 32: self.b}, relocate={31: 88, 32: 88}))
        reg = build.Namespace()
        reg.ids.add(88)
        with self.assertRaisesRegex(ValueError, "reused"):
            verify.check_fresh(self.bank, edited, reg, 33)
        edited.sounds[31]["cache_id"] = 0
        with self.assertRaisesRegex(ValueError, "Source/cache"):
            verify.check_fresh(self.bank, edited, build.Namespace(), 33)

    def test_wrong_codec_length_and_truncated_riff_are_blocked(self):
        bad = Bank(fixtures.build_graph_bank([fixtures.make_sound_node(1, 3, len(self.a))], {3: self.a}))
        with self.assertRaisesRegex(ValueError, "Codec"):
            verify.check_link(bad, 1, self.a)
        with self.assertRaisesRegex(ValueError, "extent"):
            verify.check_link(self.bank, 31, self.b)
        with self.assertRaisesRegex(ValueError, "RIFF"):
            verify.check_link(self.bank, 31, self.a[:-2])

    def test_stream_plugin_and_prefetch(self):
        for mode in (1, 2):
            with self.subTest(mode=mode):
                prefix = self.a[:640]
                node = fixtures.make_sound_node(1, 44, 640, mode=mode, cache_id=8, bits=1)
                bank = Bank(fixtures.build_graph_bank([node], {8: prefix} if mode == 1 else {}))
                output = Bank(bank.rebuild({}, {bank.sid(1): self.b}))
                self.assertEqual(output.sid(1), bank.sid(1))
                verify.check_link(output, 1, self.b)
                self.assertEqual(output.media, {8: self.b[:640]} if mode == 1 else {})
                if mode == 1:
                    with self.assertRaisesRegex(ValueError, "prefetch"):
                        verify.check_link(output, 1, self.a)

    def test_hierarchy_proof_rejects_changed_parent(self):
        nodes = [sound(31, 5, self.a, parent_id=1), sound(32, 5, self.a)]
        changed = Bank(fixtures.build_graph_bank(nodes, self.bank.media))
        with self.assertRaisesRegex(ValueError, "routing"):
            verify.structure(self.bank, changed)

    def test_loop_property_precedes_advanced_settings(self):
        kind, oid, data = sound(31, 5, self.a)
        bundle = bytes([2, 6, 74]) + struct.pack("<II", 0x3f800000, 0)
        node = kind, oid, data[:31] + bundle + data[32:]
        bank = Bank(fixtures.build_graph_bank([node], {5: self.a}))
        self.assertEqual(bank.properties(31), {6: 0x3f800000, 74: 0})

    def test_rtpc_table_requires_valid_points_and_an_exact_boundary(self):
        data = bytes(17) + struct.pack("<HIBBBIBH", 1, 3218930162, 0, 2, 1, 888, 0, 2)
        data += struct.pack("<ffIffI", 0., 0., 4, 1., 600., 4)
        curve, = verify.rtpc_tail(data, len(data))
        self.assertEqual((curve["id"], curve["parameter"]), (3218930162, 1))
        self.assertEqual(curve["points"][-1], (1., 600., 4))
        with self.assertRaisesRegex(ValueError, "Malformed"):
            verify.rtpc_table(data[:-4] + struct.pack("<I", 23), 17)
        with self.assertRaisesRegex(ValueError, "boundary"):
            verify.rtpc_tail(data + b"x", len(data)+1)

    def test_fixed_foley_provider_participates_in_the_namespace(self):
        ns = build.Namespace()
        ns.observe(self.bank.raw, "player", winning=True, fixed=True)
        shorter = Bank(fixtures.build_graph_bank([sound(123, 5, self.b)], {5: self.b}))
        ns.observe(shorter.raw, "weapon", winning=True)
        self.assertIn(5, ns.conflicts)
        self.assertNotEqual(ns.fixed[5], sha(shorter.media[5]))
        self.assertNotIn(ns.allocate(99, 5), ns.ids)

    def test_control_is_not_audible_and_live_sibling_cannot_hide_mute(self):
        nodes = [sound(11, 5, self.a), sound(12, 7, self.b), fixtures.make_play_action_node(21, 11),
                 fixtures.make_play_action_node(22, 12), fixtures.make_event_node(44, [21, 22]),
                 fixtures.make_event_node(45, [])]
        bank = Bank(fixtures.build_graph_bank(nodes, {5: self.a, 7: self.b}))
        levels = {k: build.metrics(pcm(w)[1], peak=True) for k, w in bank.media.items()}
        rows = verify.event_rows(bank, bank, {11: 5, 12: 7}, levels)
        self.assertEqual(rows[45]["kind"], "control")
        self.assertEqual(rows[44]["sounds"], [11, 12])
        levels[7]["silent"] = True
        with self.assertRaisesRegex(ValueError, "Silent event branch"):
            verify.event_rows(bank, bank, {11: 5, 12: 7}, levels)


class AudioTests(unittest.TestCase):
    def test_both_silence_limits(self):
        self.assertTrue(build.metrics(np.zeros(1024))["silent"])
        self.assertTrue(build.metrics(np.full(1024, 2/32768))["silent"])
        self.assertTrue(build.metrics(.001*tone())["silent"])
        self.assertFalse(build.metrics(.02*tone())["silent"])
        for data in (np.zeros(30000), np.full(30000, np.nan)):
            with self.assertRaises(ValueError):
                dsp.limited(data, -8.)

    def test_loop_metadata_channels_and_periodic_phase(self):
        for ch in (1, 2):
            raw = dsp.beam_loop("beam", ch, 203)
            self.assertEqual(raw, dsp.beam_loop("beam", ch, 203))
            rate, x = pcm(raw)
            first, end = build.loop_points(raw)
            self.assertEqual((first, end-first, rate), (15360, 192000, 48000))
            self.assertEqual(struct.unpack_from("<I", raw, 40)[0], {1: 0x4101, 2: 0x3102}[ch])
            self.assertLess(np.max(abs(x[first] - x[end])), .002)
            self.assertGreater(dsp.rms_db(x[first:end]), -22.)
            self.assertLessEqual(dsp.true_peak(x), verify.PEAK)
        for a, b in [(-1, 10), (300, 200), (0, 24001)]:
            with self.assertRaisesRegex(ValueError, "Loop outside"):
                dsp.with_loop(dsp.encode(tone()), a, b)

    def test_loudness_and_true_peak_after_integer_quantization(self):
        x = np.stack([speech(), tone(1480, len(speech()))], axis=1)
        x[1600:1608] *= 21.
        for target in (-7.1, -8.2, -19.):
            raw = dsp.encode(dsp.limited(x, target))
            y = pcm(raw)[1]
            self.assertLess(abs(dsp.lufs(y)-target), .06)
            self.assertLessEqual(dsp.true_peak(y), verify.PEAK)
            self.assertLessEqual(dsp.peak_envelope(y).max(), verify.PEAK)

    def test_high_resolution_meter_is_seamless_at_block_edges(self):
        rng = np.random.default_rng(814)
        x = .22*rng.normal(size=(67431, 2))
        x[32767:32770] = np.array([.76, -.81])
        reference = abs(signal.resample_poly(x, 16, 1, axis=0)).reshape(len(x), -1).max(axis=1)
        np.testing.assert_allclose(dsp.peak_envelope(x), reference, atol=1.e-14)
        self.assertTrue(np.any(reference > dsp.peak_envelope(x, 4)+.01))

    def test_walker_gain_and_repaired_mute(self):
        x = dsp.limited(speech(), -13.1)
        for role in ("near", "stride", "burst"):
            y = pcm(dsp.walker(x, role, build.walker_level(role, x), 344))[1]
            self.assertTrue(5. <= dsp.lufs(y) - dsp.lufs(x) <= 6.)
            self.assertLessEqual(dsp.true_peak(y), verify.PEAK)
        for shape in [(38000,), (4300, 2)]:
            w = dsp.repair_layer(np.zeros(shape), 32, energy=True, mechanical=False)
            rate, y = pcm(w)
            self.assertEqual((rate, y.shape), (48000, shape))
            self.assertGreater(dsp.rms_db(y), -22.)
            self.assertLessEqual(dsp.true_peak(y), verify.PEAK)

    def test_droid_variety_is_not_header_variation(self):
        clips = [dsp.droid_cue(n, 1.2, 1, n % 6) for n in range(52)]
        self.assertEqual(len({build.decoded_sha(pcm(w)[1]) for w in clips}), 52)
        for w in clips:
            level = 20*np.log10(dsp.true_peak(pcm(w)[1]))
            self.assertTrue(-18 <= level <= -14)
        slots = {i: str(i) for i in range(100)}
        levels = {str(i): dict(recording=None, decoded=str(i)) for i in range(100)}
        levels["1"]["decoded"] = "0"
        self.assertFalse(build.repeated(slots, levels))
        levels["2"]["decoded"] = "0"
        self.assertEqual(build.repeated(slots, levels), {"0", "1", "2"})
        self.assertEqual(verify.concentration(slots, levels)["decoded"]["maxRepeatedShare"], .03)

    def test_warning_tones_survive_the_damage_layer(self):
        rng = np.random.default_rng(31)
        noise = rng.normal(size=(96000, 2))*.08
        w = dsp.walker(noise, "critical", -12.4, 93)
        pulses = verify.klaxon_test(w)
        self.assertEqual(len(pulses), 4)
        self.assertGreater(pulses[0]["hz"] - pulses[1]["hz"], 155)
        with self.assertRaisesRegex(ValueError, "Masked"):
            verify.klaxon_test(dsp.encode(noise))


class VoiceTests(unittest.TestCase):
    def test_untrimmed_radio_detection_and_unrelated_control(self):
        x = np.pad(speech(71), (2880, 7680))
        ref = verify.timeline(x)
        bandpass = signal.butter(3, (300, 3400), btype="bandpass", fs=48000, output="sos")
        y = signal.sosfilt(bandpass, x)
        self.assertTrue(verify.aligned(ref, pcm(dsp.encode(.77*x))[1])["match"])
        self.assertTrue(verify.aligned(ref, np.tanh(6*y))["match"])
        self.assertFalse(verify.aligned(ref, speech(19))["match"])
        self.assertFalse(verify.aligned(ref, np.zeros(len(x)))["match"])
        with self.assertRaisesRegex(ValueError, "Short anchored"):
            verify.timeline(x[:50])

    def test_exact_normalized_decoded_and_filtered(self):
        raw = dsp.encode(speech())
        samples = pcm(raw)[1]
        ref = build.voice_features(raw, samples)
        idx = build.VoiceIndex({sha(raw): ref})
        self.assertEqual(idx.compare(sha(raw), ref)["match"], "raw")
        self.assertEqual(idx.compare("repack", ref)["match"], "recording")
        rewrap = build.VoiceFeatures(ref.frames, None, ref.decoded, ref.envelope, ref.spectrum)
        self.assertEqual(idx.compare("rewrap", rewrap)["match"], "decoded")
        compressed = dsp.encode(dsp.comms(samples))
        f = build.voice_features(compressed, pcm(compressed)[1])
        self.assertEqual(idx.compare(sha(compressed), f)["match"], "radio")
        other = dsp.encode(dsp.comms(speech(19)))
        self.assertIsNone(idx.compare(sha(other), build.voice_features(other, pcm(other)[1]))["match"])

    def test_good_spectral_match_not_hidden_by_unrelated_top_score(self):
        def features(env, spec, seed):
            def unit(x):
                return np.array([x, np.sqrt(1.-x*x)])
            return build.VoiceFeatures(10000, seed, seed, unit(env), unit(spec))
        index = build.VoiceIndex({"real": features(.78, .61, "a"), "other": features(.57, .98, "b")})
        result = index.compare("filtered", features(1., 1., "c"))
        self.assertEqual((result["match"], result["native"]), ("radio", "real"))

    def test_local_overlay_rejects_orphans_and_shared_decodes(self):
        row = {"sha256": "local", "decoded": "decoded", "recording": "recording", "match": None}
        w = dsp.encode(tone())
        raw = fixtures.build_graph_bank([sound(123, 41, w, mode=2, bits=1)], {})
        sid = Bank(raw).sid(123)
        routes = {f"s{sid:016x}": row}
        public = dict(row, sha256="other", recording="other")
        sample = dict(empire={"ship": {"s000": public}}, local={"local": routes})
        source = SimpleNamespace(ids=lambda _: [], local=SimpleNamespace(rows={(sid, build.STREAM): None}))
        with self.assertRaisesRegex(ValueError, "orphaned"):
            build.check_local(source, None, sample)
        source.ids = lambda _: [1]
        provider = SimpleNamespace(get=lambda _: raw)
        with self.assertRaisesRegex(ValueError, "Local-only"):
            build.check_local(source, provider, sample)
        public["decoded"] = "other"
        row["match"] = "radio"
        with self.assertRaisesRegex(ValueError, "isolated repairs"):
            build.check_local(source, provider, sample)

    def test_nonverbal_speaker_replacement_duration_and_level(self):
        y = dsp.transceiver(6720, 1437)
        self.assertEqual(len(y), 6720)
        self.assertLess(abs(dsp.lufs(y)+19.), .05)
        self.assertLessEqual(dsp.true_peak(y), verify.PEAK)

    def test_reel_bed_determinism(self):
        x = dsp.bridge_bed(150000, 97541)
        self.assertEqual(x.shape, (150000, 2))
        np.testing.assert_array_equal(x, dsp.bridge_bed(150000, 97541))
        self.assertGreater(np.std(x[:, 0]-x[:, 1]), .001)


class PackagingTests(unittest.TestCase):
    def test_selection_modes_and_180_per_faction(self):
        for empire in [False, True]:
            self.assertEqual(len(list(build.audit.enumerate_180_selectors(empire))), 180)
        for roles, mode in [("empire", "off"), ("droids,empire", "full"),
                            ("droids,empire,mixed-droids", "mixed")]:
            self.assertEqual(verify.choice("full/empire/"+roles, "droids"), mode)

    def test_manifest_roundtrip_and_renumbering(self):
        with tempfile.TemporaryDirectory() as folder:
            def emit(label, slot):
                args = build.options(["--out", str(Path(folder)/label), "--empire-start", str(slot)])
                args.out.mkdir()
                writer = build.Publisher(args)
                for i, kind in enumerate(verify.ROLES):
                    writer.emit(kind, {}, {i+11: dsp.encode(tone(200+i*30, 6200))})
                writer.finish()
                verify.verify_catalog(args)
                return args, writer.entries

            one, initial = emit("A", 1076)
            _, second = emit("B", 1094)
            self.assertEqual([x["sha256"] for x in initial], [x["sha256"] for x in second])
            self.assertEqual(sum(not r["url"] for r in initial), 5)
            path = one.out / "public-patches/empire" / (stem(1076)+".stream")
            path.write_bytes(path.read_bytes()[:-4])
            with self.assertRaisesRegex(ValueError, "extent|truncated|Invalid|Missing"):
                verify.verify_catalog(one)

    def test_duplicate_resource_fails_before_new_slot(self):
        with tempfile.TemporaryDirectory() as folder:
            writer = build.Publisher(build.options(["--out", folder]))
            stream = {1122: dsp.encode(tone())}
            writer.emit("voices", {}, stream)
            with self.assertRaisesRegex(ValueError, "Duplicate"):
                writer.emit("cutscenes", {}, stream)
            self.assertFalse((Path(folder)/"public-patches/empire"/stem(1077)).exists())

    def test_protected_scream_has_no_mutable_gain(self):
        before, after = {31: "scream"}, {31: "new"}
        levels = {"scream": dict(silent=False)}
        for name in ("stratagems_eagle_airstrike", "stratagems_orbital_laser"):
            with self.assertRaisesRegex(ValueError, "Changed active"):
                verify.signature_protection(name, before, after, levels)
            self.assertEqual(verify.signature_protection(name, before, before, levels), 1)


if __name__ == "__main__":
    unittest.main()
