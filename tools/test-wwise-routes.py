"""Portable negative controls for effective Wwise selection and launcher verification."""
import gzip
import importlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

V = importlib.import_module("verify-wwise-audibility")
T = importlib.import_module("test-hd2-bank-rebase")
R = V.R


class RecordingIdentity(unittest.TestCase):
    """Use real archive and routing checks with small in-memory PCM sources."""

    @staticmethod
    def wrap(sample, *extras):
        fmt_end = 20 + struct.unpack_from("<I", sample, 16)[0]
        body = sample[8:fmt_end] + b"".join(extras) + sample[fmt_end:]
        return b"RIFF" + struct.pack("<I", len(body)) + body

    def setUp(self):
        self.audio = T.wem(pcm=True, payload=b"abcd" * 160)
        self.marker = struct.pack("<4sI16s", b"hash", 16, bytes(range(16)))
        self.pad = struct.pack("<4sIH", b"junk", 2, 0)
        self.gain = struct.pack("<4sIf", b"akd ", 4, 1.0)
        self.original = self.wrap(self.audio, self.marker, self.pad, self.gain)
        self.rewrapped = self.wrap(self.audio, self.pad.upper(), self.gain)
        self.changed = self.rewrapped[:-1] + b"Z"

    def test_vorbis_hash_removal_and_padding_case(self):
        fmt = struct.pack("<HHI", 0xFFFF, 2, 48000) + bytes(58)
        body = b"WAVEfmt " + struct.pack("<I", 66) + fmt + b"data" + struct.pack("<I", 4) + b"WEM!"
        audio = b"RIFF" + struct.pack("<I", len(body)) + body
        native = self.wrap(audio, self.marker, self.pad, self.gain)
        mod = self.wrap(audio, self.pad.upper(), self.gain)
        self.assertEqual(len(native) - len(mod), 24)
        self.assertNotEqual(V.sha256_bytes(native), V.sha256_bytes(mod))
        self.assertTrue(V.same_embedded_recording(native, mod))
        self.assertTrue(V.same_embedded_recording(mod, native))

    def test_odd_chunk_requires_zero_alignment_byte(self):
        chunk = b"JUNK" + struct.pack("<I", 3) + bytes(3)
        padded = self.wrap(self.audio, chunk + b"\x00")
        self.assertTrue(V.same_embedded_recording(padded, self.audio))
        for body in (chunk, chunk + b"\x80"):
            with self.subTest(body=body):
                candidate = self.wrap(self.audio, body)
                self.assertIsNone(V.recording_sha256(candidate))
                self.assertFalse(V.same_embedded_recording(candidate, self.audio))

    def test_incomplete_wems_and_meaningful_changes(self):
        for invalid in (self.original[:256], self.rewrapped[:256], self.original[:-1],
                        self.wrap(self.audio, self.gain, self.gain), self.wrap(self.audio, b"data" + bytes(4)),
                        self.wrap(self.audio, b"JUNK" + struct.pack("<I", 1024)), T.wem(pcm=True, payload=b"")):
            with self.subTest(length=len(invalid)):
                self.assertIsNone(V.recording_sha256(invalid))
        self.assertFalse(V.same_embedded_recording(self.original[:256], self.rewrapped[:256]))
        self.assertEqual(self.changed[:256], self.rewrapped[:256])
        rate = self.rewrapped.replace(struct.pack("<I", 48000), struct.pack("<I", 44100), 1)
        gain = self.wrap(self.audio, struct.pack("<4sIf", b"akd ", 4, 0.75))
        for variant in (self.changed, rate, gain, self.wrap(self.audio, self.gain, b"cue " + bytes(4)),
                        self.wrap(self.audio, self.gain, b"JUNK" + struct.pack("<I", 2) + b"xx"),
                        self.wrap(self.audio, self.gain, b"hash" + struct.pack("<I", 4) + bytes(4))):
            self.assertFalse(V.same_embedded_recording(self.original, variant))

    def examine(self, current, *, external=False, competing=False, mode=0, wrong_prefix=False, standard=False):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        bid = V.HELLDIVER_STANDARD_VO_ID if standard else 42
        sid = V.murmur64("content/audio/9")

        def archive(slot, rid, kind, main, stream=b""):
            path = root / f"9ba626afa44a3aa3.patch_{slot}"
            header = struct.pack("<III", 0xF0000011, 1, 1) + bytes(60)
            descriptor = V.P.TYPE.pack(0, 0, kind, 1, 0, 0, 0)
            row = V.ROW.pack(rid, kind, 256, 0, 0, 0, 0, len(main), len(stream), 0, 0, 0, 0)
            path.write_bytes((header + descriptor + row).ljust(256, b"\0") + main.ljust(16, b"\0"))
            if stream:
                path.with_name(path.name + ".stream").write_bytes(stream)

        def bank(wem, bad=False):
            prefix = wem[:128] if mode == 1 else b"" if mode == 2 or external else wem
            if bad:
                prefix = prefix[:-1] + b"!"
            return T.build_graph_bank([
                T.make_sound_node(17, 9, len(prefix), plugin=T.B.PLUGIN_PCM, mode=mode),
                T.make_play_action_node(18, 17), T.make_event_node(19, [18])], {9: prefix} if prefix else {})

        original = self.original
        owners = {43: original}
        if competing:
            owners[44] = original

        class Baseline:
            bank_names = {bid: "content/audio/mock", 43: "content/audio/provider"}
            external_media = {9: owners}

            def external_owners(self, ids):
                if ids != {9}:
                    raise AssertionError(ids)

            def has_resource(self, rid, kind):
                return (rid, kind) == (sid, V.STREAM)

            def resource(self, rid, kind, part):
                if (rid, kind, part) == (sid, V.STREAM, 1):
                    return original
                if (rid, kind, part) == (bid, V.BANK, 0):
                    return bank(original)
                if (rid, kind, part) == (43, V.BANK, 0):
                    return T.build_graph_bank([], {9: original})
                raise AssertionError((rid, kind, part))

        archive(0, bid, V.BANK, bank(current, wrong_prefix))
        if external:
            archive(1, 43, V.BANK, T.build_graph_bank([], {9: current}))
        if mode:
            wrapper = struct.pack("<III", min(V.VALID_STREAM_WRAPPER_MAGICS), 0, len(current))
            archive(1, sid, V.STREAM, wrapper, current)
        report = V.verify_staged_folder(root, Baseline(), None, root / "routes")
        with gzip.open(report["routing"]["file"], "rt", encoding="utf-8") as fp:
            row = json.load(fp)["banks"][f"{bid:016x}"]["sounds"]["17"]
        return report, row

    def test_main_external_and_stream_ownership(self):
        for options in ({}, {"external": True}, {"mode": 1}, {"mode": 2}):
            with self.subTest(options=options):
                routes = []
                for sample, state in ((self.original, "VAN_AUD"), (self.rewrapped, "VAN_AUD"),
                                      (self.changed, "CUST_AUD")):
                    report, row = self.examine(sample, **options)
                    self.assertTrue(report["passed"], report["samples"])
                    self.assertEqual(row["state"], state)
                    self.assertEqual(row["sha256"], V.sha256_bytes(sample))
                    routes.append(report["routing"]["sha256"])
                self.assertEqual(len(set(routes)), 3)

    def test_no_relaxation_of_external_prefetch_or_voice_guards(self):
        report, _ = self.examine(self.rewrapped, external=True, competing=True)
        self.assertFalse(report["passed"])
        self.assertIn("competing", report["samples"]["codecOrSizeErrors"][0]["issue"])
        report, _ = self.examine(self.rewrapped, mode=1, wrong_prefix=True)
        self.assertFalse(report["passed"])
        self.assertIn("prefetch", report["samples"]["codecOrSizeErrors"][0]["issue"])
        report, row = self.examine(self.rewrapped, standard=True)
        self.assertFalse(report["passed"])
        self.assertEqual(row["state"], "VAN_AUD")
        self.assertEqual(report["counts"]["helldiverStandardVoNonCustom"], 1)


class RoutingCases(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))

    def test_global_node_index_includes_every_container_and_the_complete_sound(self):
        audio = T.wem(pcm=True)

        def bank(kind, leaf=17, mid=5, wem=audio):
            nodes = [T.make_container_node(kind, 13, child_ids=(leaf,)),
                     T.make_sound_node(leaf, mid, len(wem), plugin=T.B.PLUGIN_PCM, parent_id=13)]
            chunks = T.A.chunks(T.build_graph_bank(nodes, {mid: wem}))
            return "main", chunks, T.A.media(chunks), T.B.parse_hirc_v154(chunks[b"HIRC"])

        for kind in (5, 6, 7, 9):
            with self.subTest(kind=kind):
                original = bank(kind)
                fork = {1: original, 2: bank(kind, leaf=18)}
                self.assertFalse(R.competing_sounds(fork))
                self.assertEqual(R.competing_nodes(fork), {13: [1, 2]})
                self.assertEqual(R.competing_nodes({1: original, 2: bank(kind, mid=8)}), {17: [1, 2]})
                changed = bank(kind, wem=audio[:-1]+b"Z")
                self.assertEqual(R.competing_nodes({1: original, 2: changed}), {17: [1, 2]})
                self.assertFalse(R.competing_nodes({1: bank(kind, mid=88), 2: bank(kind, mid=88)}))
        self.assertEqual(R.competing_nodes({1: bank(5), 2: bank(9)}), {13: [1, 2]})

    def test_node_conflicts_compare_complete_streams_not_prefixes(self):
        node = T.make_sound_node(12, 98, 8, plugin=T.B.PLUGIN_PCM, mode=1, cache_id=9)
        chunks = T.A.chunks(T.build_graph_bank([node], {9: b"prefetch"}))
        graph = T.B.parse_hirc_v154(chunks[b"HIRC"])
        banks = {1: ("A", {}, {9: b"prefetch"}, graph), 2: ("B", {}, {9: b"another!"}, graph)}
        self.assertFalse(R.competing_nodes(banks, streams={(98, False): "full"}))
        with self.assertRaises(KeyError):
            R.competing_nodes(banks, streams={})

    def test_sound_definition_is_global_and_separate_from_action_gate(self):
        def bank(wem, *, mid=5, cache=5, plugin=T.B.PLUGIN_PCM, parent=0, mode=0):
            node = T.make_sound_node(17, mid, len(wem), cache_id=cache, plugin=plugin,
                                     mode=mode, parent_id=parent)
            data = T.build_graph_bank([node], {mid: wem})
            chunks = T.A.chunks(data)
            return "main", chunks, T.A.media(chunks), T.B.parse_hirc_v154(chunks[b"HIRC"])

        raw = T.wem(pcm=True)
        a = bank(raw)
        self.assertEqual(R.competing_sounds({1: a, 2: bank(raw)}), {})
        for b in (bank(raw[:-1]+b"!"), bank(raw, mid=6), bank(raw, cache=7),
                  bank(raw, parent=9), bank(raw, plugin=0x40001), bank(raw, mode=1),
                  bank(T.wem(pcm=True, payload=b"longer"))):
            self.assertEqual(R.competing_sounds({1: a, 2: b}), {17: [1, 2]})
            self.assertEqual(R.competing_hirc({1: a, 2: b}), [])

    def test_sound_digest_uses_cache_and_resolves_external_owners(self):
        raw = T.wem(pcm=True)
        node = T.make_sound_node(17, 5, len(raw), cache_id=7, plugin=T.B.PLUGIN_PCM)
        graph = T.B.parse_hirc_v154(T.A.chunks(T.build_graph_bank([node], {}))[b"HIRC"])
        a = ("A", {}, {5: raw}, graph)
        b = ("B", {}, {}, graph)
        self.assertFalse(R.competing_sounds({1: a, 2: b}))
        b[2][7] = raw[:-1]+b"Z"
        self.assertIn(17, R.competing_sounds({1: a, 2: b}))

    def test_new_silent_leaf_cannot_hide_under_empty_native_event(self):
        stock = T.build_graph_bank([T.make_event_node(19, [])], {})
        silent = T.AudibilityGateTests.voice(T.silent_wem(pcm=True))
        result = T.AudibilityGateTests().audit(stock, silent)
        self.assertFalse(result["passed"])
        self.assertEqual(result["counts"]["silentVoEvents"], 1)

    def test_stock_silence_is_event_specific(self):
        sample = T.silent_wem(pcm=True)
        nodes = [T.make_sound_node(17, 9, len(sample), plugin=T.B.PLUGIN_PCM)]
        stock = T.build_graph_bank(nodes + [T.make_event_node(19, [])], {9: sample})
        routed = T.AudibilityGateTests.voice(sample)
        audit = T.AudibilityGateTests().audit
        self.assertTrue(audit(routed, routed)["passed"])
        result = audit(stock, routed)
        self.assertFalse(result["passed"])
        self.assertEqual(result["counts"]["silentVoEvents"], 1)
        self.assertEqual(result["counts"]["deadEvents"], 1)

    def test_stock_silent_action_cannot_become_a_random_choice(self):
        media = {98: T.wem(pcm=True), 99: T.silent_wem(pcm=True)}

        def bank(moved, keep_direct=False):
            nodes = [
                T.make_container_node(5, 11, child_ids=(12, 13) if moved else (12,)),
                T.make_sound_node(12, 98, len(media[98]), plugin=T.B.PLUGIN_PCM, parent_id=11),
                T.make_sound_node(13, 99, len(media[99]), plugin=T.B.PLUGIN_PCM,
                                  parent_id=11 if moved else 0),
                T.make_play_action_node(20, 11),
            ]
            actions = [20]
            if not moved or keep_direct:
                nodes.append(T.make_play_action_node(21, 13))
                actions.append(21)
            return T.build_graph_bank(nodes + [T.make_event_node(30, actions)], media)

        audit = T.AudibilityGateTests().audit
        stock = bank(False)
        self.assertTrue(audit(stock, stock)["passed"])
        for keep_direct in (False, True):
            with self.subTest(keep_direct=keep_direct):
                moved = bank(True, keep_direct)
                self.assertTrue(audit(moved, moved)["passed"])
                result = audit(stock, moved)
                self.assertFalse(result["passed"])
                self.assertEqual(result["counts"]["mutedBranches"], 1)
                self.assertEqual(result["samples"]["mutedBranches"][0]["child"], 13)
                self.assertEqual(result["counts"]["silentVoEvents"], 1)

    def test_stock_silence_tracks_intermediate_switch_branch(self):
        media = {98: T.wem(pcm=True), 99: T.silent_wem(pcm=True)}

        def bank(branch):
            return T.build_graph_bank([
                T.make_container_node(6, 11, child_ids=(12, branch)),
                T.make_sound_node(12, 98, len(media[98]), plugin=T.B.PLUGIN_PCM, parent_id=11),
                T.make_container_node(7, branch, parent_id=11, child_ids=(14,)),
                T.make_container_node(7, 14, parent_id=branch, child_ids=(13,)),
                T.make_sound_node(13, 99, len(media[99]), plugin=T.B.PLUGIN_PCM, parent_id=14),
                T.make_play_action_node(20, 11), T.make_event_node(30, [20]),
                T.make_play_action_node(21, 14), T.make_event_node(31, [21])], media)

        # Only event 30 crosses the changed branch. Event 31 still plays 14 directly.
        result = T.AudibilityGateTests().audit(bank(15), bank(16))
        self.assertFalse(result["passed"])
        self.assertEqual(result["counts"]["mutedBranches"], 1)
        self.assertEqual(result["samples"]["mutedBranches"][0]["child"], 16)
        self.assertEqual(result["counts"]["silentVoEvents"], 1)
        self.assertEqual(result["samples"]["silentVoEvents"][0]["event"], "0x0000001e")

    def test_random_vo_redirect_to_silent_native_stream(self):
        audible = T.wem(pcm=True, payload=struct.pack("<h", 4096) * 16)
        silent = T.silent_wem(pcm=True)
        streams = {V.murmur64("content/audio/98"): audible,
                   V.murmur64("content/audio/99"): silent,
                   V.murmur64("content/audio/us/99"): audible}

        def bank(source, bits=0):
            return T.build_graph_bank([
                T.make_container_node(5, 11, child_ids=(12, 13)),
                T.make_sound_node(12, 98, 0, plugin=T.B.PLUGIN_PCM, mode=2, parent_id=11),
                T.make_sound_node(13, source, 0, plugin=T.B.PLUGIN_PCM, mode=2, parent_id=11, bits=bits),
                T.make_play_action_node(20, 11), T.make_event_node(30, [20])], {})

        class Baseline:
            bank_names = {42: "content/audio/Mission_SEAF_Exertions"}

            def has_resource(self, rid, kind):
                return kind == V.STREAM and rid in streams

            def resource(self, rid, kind, part):
                if (rid, kind, part) == (42, V.BANK, 0):
                    return self.stock
                return streams[rid]

        mod = bank(99)
        header = struct.pack("<III", 0xf0000011, 1, 1) + bytes(60)
        descriptor = V.P.TYPE.pack(0, 0, V.BANK, 1, 0, 0, 0)
        row = V.ROW.pack(42, V.BANK, 256, 0, 0, 0, 0, len(mod), 0, 0, 0, 0, 0)
        (self.root / "9ba626afa44a3aa3.patch_0").write_bytes((header + descriptor + row).ljust(256, b"\0") + mod)
        baseline = Baseline()
        baseline.stock = mod
        self.assertTrue(V.verify_staged_folder(self.root, baseline, None)["passed"])
        for source, bits in ((98, 0), (99, 1)):
            with self.subTest(source=source, bits=bits):
                baseline.stock = bank(source, bits)
                result = V.verify_staged_folder(self.root, baseline, None)
                self.assertFalse(result["passed"])
                self.assertEqual(result["counts"]["mutedBranches"], 1)
                self.assertEqual(result["samples"]["mutedBranches"][0]["child"], 13)
                self.assertEqual(result["counts"]["silentVoEvents"], 1)

    def test_embedded_cache_redirect_cannot_claim_native_silence(self):
        media = {98: T.wem(pcm=True), 99: T.silent_wem(pcm=True)}

        def bank(cache):
            return T.build_graph_bank([
                T.make_sound_node(13, 98, len(media[cache]), plugin=T.B.PLUGIN_PCM, cache_id=cache),
                T.make_play_action_node(20, 13), T.make_event_node(30, [20])], media)

        audit = T.AudibilityGateTests().audit
        self.assertTrue(audit(bank(99), bank(99))["passed"])
        result = audit(bank(98), bank(99))
        self.assertFalse(result["passed"])
        self.assertEqual(result["counts"]["silentVoEvents"], 1)

    def test_invalid_event_actions_fail_audit(self):
        stock = T.build_graph_bank([T.make_event_node(19, [])], {})
        for action in [(3, 18, struct.pack('<HI', 0x0403, 17)), T.make_container_node(5, 18)]:
            mod = T.build_graph_bank([action, T.make_event_node(19, [18])], {})
            with self.assertRaisesRegex(ValueError, "Truncated action|non-action"):
                T.AudibilityGateTests().audit(stock, mod)

    def test_opaque_music_play_requires_native_identity(self):
        def music(target, event=True):
            nodes = [T.make_container_node(12, target), T.make_play_action_node(4, target)]
            return T.build_graph_bank(nodes + ([T.make_event_node(5, [4])] if event else []), {})
        audit = T.AudibilityGateTests().audit
        native = music(6)
        same = audit(native, native)
        self.assertTrue(same["passed"])
        self.assertEqual(len(same["nativeOpaquePlays"]), 1)
        for altered in (music(7), music(6, False)):
            result = audit(native, altered)
            self.assertFalse(result["passed"])
            self.assertEqual(result["counts"]["unresolvedPlays"], 1)

    def test_deep_route_traversal_scales_linearly_and_collects_unresolved(self):
        import time

        def make_deep_graph(depth):
            kinds = {1: 4, 2: 3, 3: 3}
            payloads = {1: b"ev", 2: b"play_media", 3: b"play_opaque", 999999: b"music"}
            children_of = {}
            for i in range(10, 10 + depth):
                kinds[i] = 7
                children_of[i] = [i + 1]
            leaf = 10 + depth
            kinds[leaf] = 2
            kinds[999999] = 12
            return {
                "events": {1: [2, 3]},
                "play_actions": {2: 10, 3: 999999},
                "kinds": kinds,
                "payloads": payloads,
                "sounds_by_oid": {leaf: {"plugin": 1}},
                "children_of": children_of,
            }

        g4 = make_deep_graph(4000)
        g16 = make_deep_graph(16000)
        t0 = time.perf_counter()
        paths4, unres4 = V.event_routes(g4, 1)
        dt4 = (time.perf_counter() - t0) * 1000.0
        t1 = time.perf_counter()
        paths16, unres16 = V.event_routes(g16, 1)
        dt16 = (time.perf_counter() - t1) * 1000.0
        self.assertEqual(set(paths4.keys()), {4010})
        self.assertEqual(len(next(iter(paths4[4010]))[1]), 4001)
        self.assertEqual(set(unres4.keys()), {3})
        self.assertEqual(set(paths16.keys()), {16010})
        self.assertEqual(len(next(iter(paths16[16010]))[1]), 16001)
        self.assertEqual(set(unres16.keys()), {3})
        self.assertLess(dt16, 50.0, f"16k chain took {dt16:.2f}ms (4k={dt4:.2f}ms)")

    def test_residual_vorbis_click_does_not_count_as_dialogue(self):
        def vorbis(frames, rate=44100):
            raw = bytearray(96)
            struct.pack_into("<4sI8sIHHI", raw, 0, b"RIFF", 88, b"WAVEfmt ", 66, 65535, 2, rate)
            struct.pack_into("<I", raw, 44, frames)
            return bytes(raw)
        click, speech = vorbis(229), vorbis(180000, 48000)
        self.assertTrue(V.voice_placeholder(click, 115, speech))
        self.assertFalse(V.voice_placeholder(speech, 115, speech))
        self.assertFalse(V.voice_placeholder(click, 115, click))
        self.assertFalse(V.voice_placeholder(click, 3300, speech))
        self.assertFalse(V.voice_placeholder(click, 115, None))
        self.assertIsNone(V.voice_seconds(vorbis(229, 0)))
        pcm = bytearray(72)
        struct.pack_into("<4sI8sIHHIIHH", pcm, 0, b"RIFF", 96064, b"WAVEfmt ", 24, 65534, 1, 48000, 96000, 2, 16)
        struct.pack_into("<4sI4x4sI", pcm, 44, b"hash", 4, b"data", 96000)
        self.assertEqual(V.voice_seconds(pcm), 1.0)
        self.assertTrue(V.voice_placeholder(click, 115, pcm))

    def test_directory_only_repair_preserves_siblings_and_rejects_wrong_source(self):
        repair = importlib.import_module("repair-extraction-voices")
        main = bytearray(560)
        struct.pack_into("<III", main, 0, 0xF0000011, 1, 3)
        struct.pack_into("<QQQII", main, 72, 0, V.STREAM, 3, 16, 64)
        for i in range(3):
            repair.PRE.ROW.pack_into(main, 104+i*80, 70+i, V.STREAM, 512+i*16, i*822,
                                     0, 0, 0, 12, 822, 0, 16, 64, i)
        main[512:] = bytes(range(48))
        click = bytearray(822)
        struct.pack_into("<4sI8sIHHI", click, 0, b"RIFF", 814, b"WAVEfmt ", 66, 65535, 2, 44100)
        struct.pack_into("<I", click, 44, 229)
        original = bytearray(click)
        struct.pack_into("<I", original, 44, 180000)
        stream = self.root / "voice.stream"
        stream.write_bytes(b"a"*822 + click + b"b"*822)
        with self.assertRaises(ValueError):
            repair.remove_override(main, stream, 71, original)
        with patch.object(repair, "CLICK", repair.sha(click)):
            updated = repair.remove_override(main, stream, 71, original)
            self.assertEqual(main[344:], updated[344:])
            self.assertEqual(len(main), len(updated))
            remaining = list(repair.PRE.ROW.iter_unpack(updated[104:264]))
            self.assertEqual([(r[0], r[2], r[3], r[-1]) for r in remaining], [(70,512,0,0), (72,544,1644,1)])
            self.assertEqual(stream.read_bytes(), b"a"*822 + click + b"b"*822)
            with self.assertRaises(ValueError):
                repair.remove_override(updated, stream, 71, original)
            with self.assertRaises(ValueError):
                repair.remove_override(main, stream, 71, click)

    def test_introduced_silent_branch_cannot_hide_behind_stock_silence(self):
        def layer(first, second):
            return T.build_graph_bank([
                T.make_container_node(9, 11, child_ids=(12, 13)),
                T.make_sound_node(12, 2, len(first), parent_id=11, plugin=T.B.PLUGIN_PCM),
                T.make_sound_node(13, 3, len(second), parent_id=11, plugin=T.B.PLUGIN_PCM),
                T.make_play_action_node(20, 11), T.make_event_node(30, [20])], {2: first, 3: second})
        silent = T.silent_wem(pcm=True)
        native = layer(T.wem(pcm=True), silent)
        broken = layer(silent, silent)
        result = T.AudibilityGateTests().audit(native, broken)
        self.assertFalse(result["passed"])
        self.assertEqual(result["counts"]["deadEvents"], 1)

    def test_missing_or_muted_event_cannot_pass(self):
        sample = T.wem(pcm=True)
        native = T.AudibilityGateTests.voice(sample)
        for corrupt in (T.AudibilityGateTests.voice(sample, False),
                        T.AudibilityGateTests.voice(T.silent_wem(pcm=True))):
            result = T.AudibilityGateTests().audit(native, corrupt)
            self.assertFalse(result["passed"])
            self.assertGreater(result["counts"]["deadEvents"], 0)

    def test_substituted_audible_media_fails_frozen_expectation(self):
        original = T.AudibilityGateTests.voice(T.wem(pcm=True))
        changed = T.AudibilityGateTests.voice(T.wem(pcm=True, payload=b"ABCD"))
        fixture = T.AudibilityGateTests()
        before = fixture.audit(original, original)
        after = fixture.audit(original, changed)
        self.assertTrue(after["passed"])  # Static audibility alone misses the wrong sample.
        self.assertTrue(R.compare_routes({"selector": before["routing"]["sha256"]},
                                         {"selector": after["routing"]["sha256"]}))

    def test_conflicting_or_reordered_providers_do_not_pass(self):
        def signature(order):
            routes = R.Routing()
            for owner in order:
                routes.owner("bank", 42, owner, owner.encode())
            return routes.report(None)["sha256"]
        reference = signature(["patch_0", "patch_1"])
        for order in (["patch_1", "patch_0"], ["patch_0"], ["patch_0", "patch_1", "patch_2"]):
            self.assertTrue(R.compare_routes({"full": reference}, {"full": signature(order)}))
        self.assertTrue(R.compare_routes({"full": reference}, {}))
        with self.assertRaisesRegex(ValueError, "Two providers"):
            signature(["patch_1", "patch_1"])

    def test_inherited_bus_external_owner_and_parent_cycle(self):
        graph = dict(payloads={1: b"", 2: b""}, parent_of={1: 2}, buses={1: 0, 2: 17})
        self.assertEqual(R.bus_route(graph, 1), {"override": 17, "owner": 2})
        graph["buses"][2] = 0
        graph["parent_of"][2] = 123
        self.assertEqual(R.bus_route(graph, 1), {"externalParent": 123})
        graph["parent_of"][2] = 1
        with self.assertRaisesRegex(ValueError, "Cyclic"):
            R.bus_route(graph, 1)

    def test_overlapping_empty_or_missing_didx_extent_rejected(self):
        for row in ((2, 1, 2), (2, 2, 0), (2, 3, 2), (1, 2, 2)):
            with self.assertRaises(ValueError):
                R.check_media_ranges({b"DIDX": struct.pack("<6I", 1, 0, 2, *row), b"DATA": b"ABCD"})

    def test_no_longer_assume_empire_compacts_slots(self):
        files = [{"name": f"9ba626afa44a3aa3.patch_{num}{suffix}", "modes": ["empire", "commandos"]}
                 for num in (1000, 1048) for suffix in ("", ".stream", ".gpu_resources")]
        self.assertEqual(V.selection_entries({"files": files}, "full", "empire", set()), files)
        commandos = V.selection_entries({"files": files}, "full", "commandos", {"commandos"})
        self.assertTrue(commandos[-1]["name"].endswith("patch_1.gpu_resources"))

    def test_attached_stream_and_catalog_pin_verified(self):
        routes = R.Routing()
        for patch in ("A", "B"):
            routes.owner("bank", 1, patch, b"payload")
        with self.assertRaisesRegex(ValueError, "Two providers"):
            routes.owner("bank", 1, "A", b"replacement")
        cat, folder = self.root / "catalog.json", self.root / "pack"
        folder.mkdir()
        entries = []
        for suffix in ("", ".gpu_resources", ".stream"):
            name = "9ba626afa44a3aa3.patch_1000" + suffix
            (folder/name).write_bytes(b"candidate")
            entries.append(dict(name=name, size=9, modes=["empire"], sha256=V.sha256_bytes(b"candidate")))
        cat.write_text(json.dumps({"pack": {"version": "test", "files": entries}}))
        selection = dict(Version="test", Mode="empire", Texture="full", GameBuild="25480438",
                         ManifestSha256=V.sha256_bytes(cat.read_bytes()), Options={"empire": True},
                         Files=[{"Name": e["name"], "Size": e["size"], "Sha256": e["sha256"]} for e in entries])
        (folder/"clonedivers-export.json").write_text(json.dumps({"Format": 1, "Selection": selection}))
        verify = lambda: R.verify_launcher_export(cat, folder, V.selection_entries)
        self.assertEqual(verify()["files"], 3)
        receipt = folder/"clonedivers-export.json"
        initial = receipt.read_text()
        for change in ({"Mode": "unknown", "Options": {}}, {"Texture": "wrong"},
                       *({"Options": {"empire": True, k: v}} for k, v in
                         [("unknown", False), ("droids", 1), ("mixed-droids", True),
                          ("mixed-covenant", True), ("commandos", True)])):
            with self.subTest(change=change):
                receipt.write_text(json.dumps({"Format": 1, "Selection": selection | change}))
                with self.assertRaisesRegex(ValueError, "option"):
                    verify()
        for bad in ('"Format": true', '"Format": 2, "Format": 1'):
            receipt.write_text(initial.replace('"Format": 1', bad))
            with self.assertRaises(ValueError):
                verify()
        receipt.write_text(initial)
        stream = folder / entries[-1]["name"]
        stream.write_bytes(b"wrong-wem")
        with self.assertRaisesRegex(ValueError, "hash"):
            verify()
        stream.unlink()
        with self.assertRaisesRegex(ValueError, "attached"):
            verify()
        cat.write_text(cat.read_text()+"\n")
        with self.assertRaisesRegex(ValueError, "catalog"):
            verify()


class WrappedRoutePins(unittest.TestCase):
    tools = Path(__file__).resolve().parent

    @classmethod
    def setUpClass(cls):
        cls.raw = (cls.tools / "wwise-routing-wrapped-native-v1.json").read_bytes()
        cls.groups = json.loads(cls.raw)
        cls.a, cls.b, cls.r41 = cls.groups["clones"]
        cls.empire, cls.r64 = cls.groups["empire"]

    @staticmethod
    def profile(group):
        return {s: row["sha256"] for row in group["routes"] for s in row["selectors"]}

    def compare(self, *groups, raw=None, actual=None):
        reports = [{"catalogSha256": digest} for digest in groups]
        if actual is None:
            actual = {**self.profile(self.a), **self.profile(self.empire)}
        return V.compare_allowlist(self.raw if raw is None else raw, reports, actual)

    def test_reviewed_selection_fingerprints_and_all_twenty_four_routes(self):
        # Separate constants from the reviewed effective-stack receipts.
        previous = {**self.groups, "clones": [self.a, self.b], "empire": [self.empire]}
        self.assertEqual(R.fingerprint(self.groups), "b979e1253cec790b9e149852f8a27576b1df893e6198311c3fb30aaf9d7cd5f6")
        self.assertEqual(R.fingerprint(previous), "25e6f425684b9c80638610d2682a0f42c3dceb5357873cd8e8bd89347612f622")
        digests = set()
        for group, reviewed in (
            (self.a, "956e76f289470eae1dffce6c0a8d620b860e3870e42dbb76bcbfec3f706e3768"),
            (self.b, "86abe6922d503531adb9d25a837c7deb7a0a8f2c915fabd7c0b70b5645c26e4c"),
            (self.empire, "f90ed310f289717f59e331db3a458df47c2d69f8dd6009280552ca880a3607e4"),
            (self.r41, "91bfe91e8d94aeee8967e382773df2c3185013999ebb42594135ea373f82c87c"),
            (self.r64, "c856c7fb5127df6e8954ed7b07f6e0edff12e0853806d7d65324e16f81514745"),
        ):
            profile = self.profile(group)
            self.assertEqual(len(profile), 180)
            self.assertEqual(R.fingerprint(profile), reviewed)
            digests.update(profile.values())
        self.assertEqual(len(digests), 24)
        for group in (self.a, self.b):
            actual = {**self.profile(group), **self.profile(self.empire)}
            for digest in group["catalogs"]:
                pair = self.empire["catalogs"][0], digest
                self.assertEqual(self.compare(*pair, actual=actual), [])
                for key in {h: k for k, h in actual.items()}.values():
                    changed = dict(actual)
                    changed[key] = "0" * 64
                    self.assertEqual([r["selector"] for r in self.compare(*pair, actual=changed)], [key])

    def test_current_packs_require_their_own_audio_stacks(self):
        prior, r42, r44, r45, r46, clones = self.r41["catalogs"]
        r64, empire = self.r64["catalogs"]
        actual = {**self.profile(self.r41), **self.profile(self.r64)}
        self.assertEqual(self.compare(clones, r64, actual=actual), [])
        self.assertEqual(self.compare(prior, empire, actual=actual), [])
        self.assertEqual(self.compare(r42, empire, actual=actual), [])
        self.assertEqual(self.compare(r44, empire, actual=actual), [])
        self.assertEqual(self.compare(r45, empire, actual=actual), [])
        self.assertEqual(self.compare(r46, empire, actual=actual), [])
        self.assertEqual(self.compare(clones, empire, actual=actual), [])
        self.assertEqual(len(self.compare(clones, empire)), 360)
        self.assertEqual(len(self.compare(clones, self.empire["catalogs"][0], actual=actual)), 180)
        self.assertEqual(len(self.compare(self.a["catalogs"][0], empire, actual=actual)), 180)
        for key in {v: k for k, v in actual.items()}.values():
            changed = {**actual, key: "0" * 64}
            self.assertEqual([x["selector"] for x in self.compare(clones, empire, actual=changed)], [key])

    def test_wrong_variant_missing_extra_and_unreviewed(self):
        a, = self.a["catalogs"]
        b, c = self.b["catalogs"]
        e, = self.empire["catalogs"]
        for pair in [(a,), (a, a), (a, b), (b, c), (c, "0" * 64), (a, e, c)]:
            with self.assertRaises(ValueError):
                self.compare(*pair)
        self.assertEqual(len(self.compare(b, e)), 180)
        self.assertEqual(len(self.compare(c, e)), 180)
        actual = {**self.profile(self.a), **self.profile(self.empire)}
        actual["unexpected"] = actual.pop(next(iter(actual)))
        self.assertEqual(len(self.compare(a, e, actual=actual)), 2)

    def test_reject_malformed_or_ambiguous_evidence_even_in_an_inactive_group(self):
        a, = self.a["catalogs"]
        e, = self.empire["catalogs"]
        with self.assertRaises(ValueError):
            self.compare(a, e, raw=b'{"format":2,' + self.raw.strip()[1:])
        for mutation in (
            lambda d: d.update(classifier="raw"),
            lambda d: d.update(gameBuild="other"),
            lambda d: d.update(format=2.0),
            lambda d: d.update(routes=[]),
            lambda d: d["clones"][1]["catalogs"].append(a),
            lambda d: d["clones"][1]["routes"][0].update(sha256="not-a-digest"),
            lambda d: d["clones"][1]["routes"][0]["selectors"].pop(),
            lambda d: d["clones"][1]["routes"][0]["selectors"].append("full/clonedivers/"),
        ):
            doc = json.loads(self.raw)
            mutation(doc)
            with self.assertRaises(ValueError):
                self.compare(a, e, raw=json.dumps(doc))

    def test_archived_pins_remain_comparable_but_do_not_qualify(self):
        for version, digest in (
            ("r30-r59", "8ce770b8b7ac621d0f31d43a6d5bb1f4ae8f19e9aee96451205163aa3e786487"),
            ("r31-r60", "b21b3ceb94a05ab5bec823099eaa288373e4072afe8182710c4260004261af7a"),
        ):
            raw = (self.tools / f"wwise-routing-{version}.json").read_bytes()
            old = json.loads(raw)
            self.assertEqual(R.fingerprint(old), digest)
            legacy = self.profile(old)
            self.assertEqual(len(legacy), 360)
            self.assertEqual(len(R.compare_routes(legacy, {**self.profile(self.a), **self.profile(self.empire)})), 360)
            with self.assertRaises(ValueError):
                self.compare(self.a["catalogs"][0], self.empire["catalogs"][0], raw=raw)


if __name__ == "__main__":
    unittest.main()
