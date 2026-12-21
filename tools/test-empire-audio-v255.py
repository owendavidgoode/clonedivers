"""Offline tests for v154 source identity, acoustics and the r71 delta contract."""
from __future__ import annotations

import importlib
from pathlib import Path
import struct
import tempfile
from types import SimpleNamespace
import unittest
import unittest.mock

import numpy as np
from scipy import signal

import empire_audio_dsp as dsp
from empire_audio_bank import Bank, mapped_payload, pcm, rebase, sha, stem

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

    def test_cross_bank_planning_is_order_independent_without_leaf_forks(self):
        raw = fixtures.build_graph_bank([fixtures.make_container_node(9, 31, child_ids=(41,)),
                                         sound(41, 8, self.a, parent_id=31)], {8: self.a})
        src = SimpleNamespace(emp=None, names={1: "sentry", build.LAS: "wep_laser_cannon"})
        sources = []
        for order in ([1, build.LAS], [build.LAS, 1]):
            ns = build.Namespace()
            plans = {}
            for bid in order:
                ns.observe(raw, "winning", winning=True, bid=bid)
                plans[bid] = build.SfxPlan(Bank(raw), {41: self.b if bid == build.LAS else self.a})
            self.assertFalse(build.assign_sound_ids(src, ns, plans))
            output = {k: Bank(p.render(src, k)[0]) for k, p in plans.items()}
            self.assertFalse(build.audit.R.competing_nodes(
                {k: ("W5", b.chunks, b.media, b.graph) for k, b in output.items()}))
            for k, bank in output.items():
                verify.structure(plans[k].bank, bank)
                self.assertEqual(bank.key(41), ns.allocate_shared(41, sha(self.b)))
                self.assertEqual(bank.wem(41), self.b)
                self.assertEqual(bank.graph["children_of"][31], [41])
                sources.append(bank.key(41))
            self.assertEqual(len(ns.created), 1)
            self.assertTrue(ns.ids.isdisjoint(ns.created))
        self.assertEqual(len(set(sources)), 1)

    def test_fixed_owner_wins_with_its_original_cache_word_and_no_new_id(self):
        def bank(w):
            return fixtures.build_graph_bank([sound(41, 8, w, cache_id=77)], {8: w})
        ns = build.Namespace()
        ns.observe(bank(self.a), "fixed", winning=True, bid=build.FRV)
        src = SimpleNamespace(emp={build.FRV: bank(self.a)}, names={1: "walker", build.FRV: "vehicle_frv"})
        plan = build.SfxPlan(Bank(bank(self.b)), {41: self.b})
        self.assertFalse(build.assign_sound_ids(src, ns, {1: plan}))
        updated = Bank(plan.render(src, 1)[0])
        self.assertEqual(updated.media, {8: self.a})
        self.assertEqual(updated.sounds[41]["cache_id"], 77)
        self.assertEqual(plan.roles[41], "shared-frv")
        self.assertFalse(ns.created)
        with self.assertRaisesRegex(ValueError, "In-place"):
            verify.check_fresh(plan.bank, updated, ns, 1)
        self.assertFalse(verify.check_fresh(plan.bank, updated, ns, 1, {41: Bank(bank(self.a))}))

    def test_sync_stops_at_shared_oid_and_retains_external_and_unedited_aliases(self):
        def raw(oids):
            return fixtures.build_graph_bank([sound(o, 8, self.a) for o in oids], {8: self.a})
        ns = build.Namespace()
        records = {1: raw([41]), 2: raw([41, 42]), 3: raw([42]), 4: raw([41])}
        for bid, row in records.items():
            ns.observe(row, "winning", winning=True, bid=bid)
        ns.external.add(8)
        src = SimpleNamespace(emp=records, names={1: "wep_test", 2: "foley_player", 3: "tutorial", 4: "obj"})
        plans = {1: build.SfxPlan(Bank(records[1]), {41: self.b}, {41: "restore"})}
        self.assertEqual(build.assign_sound_ids(src, ns, plans), [2, 4])
        self.assertNotIn(3, plans)
        for bid, plan in plans.items():
            after = Bank(plan.render(src, bid)[0])
            self.assertEqual(after.wem(41), self.b)
            self.assertEqual(after.key(41), plans[1].sources[41])
            self.assertEqual(after.media[8], self.a)
            if bid == 2:
                self.assertEqual(after.graph["payloads"][42], plan.bank.graph["payloads"][42])

    def test_incompatible_node_parameters_stop_canonicalization(self):
        src = SimpleNamespace(names={1: "a", 2: "b"})
        plans = {b: build.SfxPlan(Bank(fixtures.build_graph_bank(
            [sound(41, 8, self.a, parent_id=b)], {8: self.a}))) for b in src.names}
        with self.assertRaisesRegex(ValueError, "Incompatible"):
            build.assign_sound_ids(src, build.Namespace(), plans)

    def test_preexisting_node_conflict_cannot_change_or_touch_sfx(self):
        for kind in (2, 3, 4, 5, 6, 7, 9):
            with self.subTest(kind=kind):
                before = {(kind, 17): {1: b"A", 2: b"B"}}
                proof = verify.compare_conflicts(before, before, set(), set())
                self.assertEqual(proof["newOrChanged"], 0)
                self.assertEqual(verify.compare_conflicts(before, {}, {1}, {1})["resolved"][kind], 1)
                for prior in ({}, {(kind, 17): {1: b"A", 2: b"C"}}):
                    with self.assertRaisesRegex(ValueError, "New or changed"):
                        verify.compare_conflicts(prior, before, set(), set())
                if kind in (2, 5, 6, 9):
                    with self.assertRaisesRegex(ValueError, "Competing SFX"):
                        verify.compare_conflicts(before, before, {1}, set())

    def test_partial_layer_requires_native_bytes_and_one_playable_definition(self):
        def layer(child, played):
            nodes = [fixtures.make_container_node(9, 10, child_ids=(child,)),
                     sound(child, 5, self.a, parent_id=10)]
            if played:
                nodes.extend((fixtures.make_play_action_node(21, 10), fixtures.make_event_node(22, [21])))
            return Bank(fixtures.build_graph_bank(nodes, {5: self.a}))

        banks = {1: layer(31, True), 2: layer(32, False)}
        src = SimpleNamespace(stock={b: bank.raw for b, bank in banks.items()})
        def parsed():
            return {b: ("test", None, bank.media, bank.graph) for b, bank in banks.items()}

        conflicts = verify.hirc_conflicts(parsed(), {})
        native = verify.native_dependencies(src, parsed(), conflicts, {1}, {2})
        proof = verify.compare_conflicts(conflicts, conflicts, {1}, {2}, native)
        self.assertEqual(proof["rawSfxConflicts"][9], 1)
        self.assertEqual(proof["nativePartialContainers"][10]["playedVersions"], 1)
        banks[2] = layer(32, True)
        with self.assertRaisesRegex(ValueError, "Competing playable"):
            verify.native_dependencies(src, parsed(), conflicts, {1}, {2})
        banks[2] = layer(33, False)
        changed = verify.hirc_conflicts(parsed(), {})
        with self.assertRaisesRegex(ValueError, "Non-native"):
            verify.native_dependencies(src, parsed(), changed, {1}, {2})
        with self.assertRaisesRegex(ValueError, "Invalid native partial"):
            verify.compare_conflicts(changed, changed, {1}, {2}, native)

    def test_unrelated_sounds_cannot_share_a_new_source(self):
        owners = {"a": {(4, b"node")}, "b": {(4, b"node")}}
        verify.shared_media(17, {"a": "same", "b": "same"}, owners)
        with self.assertRaisesRegex(ValueError, "Noncanonical"):
            verify.shared_media(17, {"a": "a", "b": "b"}, owners)
        for wrong in ((5, b"node"), (4, b"edited")):
            with self.assertRaisesRegex(ValueError, "Noncanonical"):
                verify.shared_media(17, {"a": "same", "b": "same"}, {**owners, "b": {wrong}})

    def test_typed_leaf_remap_preserves_ordered_and_indexed_references(self):
        # Include 31 in weights, package keys, layer curves and action bytes
        # where a blanket 32-bit search and replace would corrupt the bank.
        for kind in (5, 6, 7, 9):
            with self.subTest(kind=kind):
                base = fixtures.make_node_base_params(bus_id=31)
                if kind == 6:
                    base += struct.pack("<BIIB", 0, 991, 31, 0)
                def payload(a, b, renamed):
                    children = struct.pack("<III", 2, a, b)
                    if kind == 5:
                        tail = struct.pack("<HIIII", 2, renamed, 31, 32, 98)
                    elif kind == 6:
                        tail = struct.pack("<6I", 1, 31, 2, a, b, 2)
                        tail += b"".join(struct.pack("<I9s", key, b"A" if key == renamed else b"B")
                                         for key in (a, b))
                    elif kind == 9:
                        tail = struct.pack("<IIHIBI", 1, 31, 0, 310, 0, 2)
                        tail += struct.pack("<IIffIIIB", renamed, 1, 31., .2, 4, 32, 0, 0)
                    else:
                        tail = b""
                    return base + children + tail
                nodes = [(kind, 18, payload(31, 32, 31)), sound(31, 5, self.a, parent_id=18),
                         sound(32, 6, self.b, parent_id=18), fixtures.make_play_action_node(44, 31),
                         (3, 46, struct.pack("<HIBI", 0x0103, 31, 0, 31)),
                         fixtures.make_play_action_node(47, 18), fixtures.make_event_node(45, [44, 47])]
                bank = Bank(fixtures.build_graph_bank(nodes, {5: self.a, 6: self.b}))
                mapped = {31: 0xf0010203}
                edited = Bank(bank.rebuild({31: self.b}, relocate={31: 67}, oid_map=mapped))
                verify.structure(bank, edited, mapped)
                g = edited.graph
                self.assertEqual(g["payloads"][18], payload(32, mapped[31], mapped[31]))
                self.assertEqual(g["play_actions"][44], mapped[31])
                self.assertEqual(g["payloads"][46], struct.pack("<HIBI", 0x0103, mapped[31], 0, 31))
                self.assertEqual(edited.bus(mapped[31]), 31)
                self.assertEqual(edited.events[mapped[31]], {45})
                self.assertNotIn(31, edited.sounds)
                with self.assertRaises(ValueError):
                    verify.structure(bank, edited, {})
                bad = bytearray(g["payloads"][18])
                struct.pack_into("<II", bad, len(base)+4, mapped[31], 32)
                g["payloads"][18] = bytes(bad)
                with self.assertRaisesRegex(ValueError, "Unsorted"):
                    mapped_payload(g, 18, {mapped[31]: 31})

    def test_declared_children_and_leaf_only_bijection(self):
        nodes = [sound(31, 5, self.a), sound(32, 6, self.b, parent_id=31)]
        bank = Bank(fixtures.build_graph_bank(nodes, {5: self.a, 6: self.b}))
        with self.assertRaisesRegex(ValueError, "leaf"):
            bank.rebuild({31: self.b}, relocate={31: 67}, oid_map={31: 99})
        with self.assertRaisesRegex(ValueError, "disjoint"):
            bank.rebuild({31: self.b}, relocate={31: 67}, oid_map={31: 67})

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

    def test_cache_collision_rekeys_both_streams_and_moves_the_actual_prefetch(self):
        for mode, prefix_key in ((1, 99), (1, 42), (2, None)):
            with self.subTest(mode=mode, prefix_key=prefix_key):
                nodes = [sound(10, 42, self.a[:640], mode=mode, cache_id=99, bits=1),
                         sound(11, 43, self.a[:120], mode=2, cache_id=99)]
                base = Bank(fixtures.build_graph_bank(nodes, {prefix_key: self.a[:640]} if prefix_key else {}))
                ns = build.Namespace()
                ns.observe(base.raw, "base", winning=True, bid=77)
                src = SimpleNamespace(names={77: "Helldiver_Standard_VO"})
                replacements = {base.sid(10): self.b, base.sid(11): self.a}
                moves = build.isolate_caches(src, ns, replacements)[77]
                self.assertEqual(set(moves), {10, 11})
                self.assertEqual(len(ns.created), 2)
                self.assertTrue(ns.created.isdisjoint(ns.ids))
                after = Bank(base.rebuild({}, replacements, cache_ids=moves))
                self.assertEqual(after.media, {moves[10]: self.b[:640]} if mode == 1 else {})
                for o, mid in moves.items():
                    self.assertEqual(after.sid(o), base.sid(o))
                    self.assertEqual(after.sounds[o]["cache_id"], mid)
                    original = base.graph["payloads"][o]
                    self.assertEqual(after.graph["payloads"][o], original[:9]+struct.pack("<I", mid)+original[13:])
                    verify.check_link(after, o, replacements[after.sid(o)])
                readback = build.Namespace()
                readback.observe(base.raw, "base", winning=True, bid=77)
                verify.check_fresh(base, after, readback, 77)
                self.assertEqual(ns.receipt(), readback.receipt())
                def stack(b):
                    return {77: ("patch", b.chunks, b.media, b.graph)}
                streams = {(42, True): sha(self.b), (43, False): sha(self.a)}
                proof = verify.cache_proof(stack(base), stack(after), streams, readback)
                self.assertEqual(proof["isolated"], 2)
                with self.assertRaisesRegex(ValueError, "Conflicting"):
                    verify.cache_proof(stack(base), stack(base), streams, readback)
                with self.assertRaisesRegex(ValueError, "cache destination"):
                    base.rebuild({}, cache_ids={10: 42})
                with self.assertRaisesRegex(ValueError, "cache destination"):
                    base.rebuild({}, cache_ids={10: 55, 11: 55})

    def test_cache_groups_span_banks_and_compare_type_plugin_and_full_stream(self):
        def isolate(mode, plugin, w):
            ns = build.Namespace()
            names, media = {1: "us/one", 2: "us/two"}, {}
            for bid, stype, plg in [(1, 2, rebase.PLUGIN_PCM), (2, mode, plugin)]:
                node = fixtures.make_sound_node(bid, bid+100, 24, mode=stype, cache_id=88, plugin=plg)
                raw = fixtures.build_graph_bank([node], {})
                ns.observe(raw, "base", winning=True, bid=bid)
                media[Bank(raw).sid(bid)] = w if bid == 2 else self.a
            emp = SimpleNamespace(get=lambda sid, kind: media[sid])
            return build.isolate_caches(SimpleNamespace(names=names, emp=emp), ns, {})
        self.assertFalse(isolate(2, rebase.PLUGIN_PCM, self.a))
        for item in ((1, rebase.PLUGIN_PCM, self.a), (2, 0x40001, self.a),
                     (2, rebase.PLUGIN_PCM, self.a[:-1] + bytes([self.a[-1] ^ 1]))):
            self.assertEqual(isolate(*item).keys(), {1, 2})

    def test_shared_prefetch_keeps_unmoved_alias_and_never_changes_stream_source(self):
        nodes = [sound(o, o+100, self.a[:640], mode=1, cache_id=70) for o in (1, 2)]
        base = Bank(fixtures.build_graph_bank(nodes, {70: self.a[:640]}))
        after = Bank(base.rebuild({}, {base.sid(1): self.b, base.sid(2): self.a}, cache_ids={1: 71}))
        self.assertEqual(after.media, {70: self.a[:640], 71: self.b[:640]})
        after.sounds[1]["src_id"] = 72
        with self.assertRaisesRegex(ValueError, "stream source"):
            verify.check_fresh(base, after, build.Namespace(), 77)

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
        taps = signal.firwin(2049, 1/16, window=("kaiser", 8.))
        reference = abs(signal.resample_poly(x, 16, 1, axis=0, window=taps)).reshape(len(x), -1).max(axis=1)
        np.testing.assert_allclose(dsp.peak_envelope(x), reference, rtol=0., atol=1.e-13)
        self.assertTrue(np.any(reference > dsp.peak_envelope(x, 4)+.01))

    def test_short_filter_misses_near_nyquist_pcm_transient(self):
        t = np.arange(4800)/48000.
        x = .56*np.sin(2*np.pi*22700*t+.2) + .39*np.sin(2*np.pi*4000*t+.2)
        x *= np.hanning(len(x))
        x = dsp.quantized(x * (.875/max(abs(signal.resample_poly(x, 16, 1)))))
        self.assertLess(max(abs(signal.resample_poly(x, 16, 1))), verify.PEAK)
        self.assertGreater(dsp.true_peak(x), verify.PEAK)
        self.assertGreater(dsp.fft_true_peak(x), verify.PEAK)
        spectrum = np.fft.rfft(x)
        spectrum[-1] *= .5
        expected = max(abs(32*np.fft.irfft(spectrum, n=32*len(x))))
        self.assertAlmostEqual(dsp.fft_true_peak(x), expected, places=12)
        with self.assertRaisesRegex(ValueError, "True peak"):
            verify.measure_wem(dsp.voices.pcm(x), x, changed=True)
        for wav in (dsp.encode(x), dsp.encode(dsp.limited(x, -12.))):
            measured = verify.measure_wem(wav, pcm(wav)[1], changed=True)
            self.assertEqual(measured["truePeak"], max(measured[f] for f in
                             ("truePeak4x", "truePeak16x", "truePeak32xFft")))
            self.assertLessEqual(measured["truePeak"], .888)

    def test_short_filter_can_also_overread_a_transient(self):
        x = np.pad(np.random.default_rng(239).normal(size=24), (52, 52))
        x = dsp.quantized(x * (.875/max(dsp.true_peak(x), dsp.fft_true_peak(x))))
        self.assertLess(max(dsp.true_peak(x), dsp.fft_true_peak(x)), verify.PEAK)
        reference = max(abs(signal.resample_poly(x, k, 1)).max() for k in (4, 16))
        self.assertGreater(reference, verify.PEAK)
        self.assertAlmostEqual(reference, dsp.short_envelope(x).max(), places=13)
        with self.assertRaisesRegex(ValueError, "True peak"):
            verify.measure_wem(dsp.voices.pcm(x), x, changed=True)
        w = dsp.encode(x)
        row = verify.measure_wem(w, pcm(w)[1], changed=True)
        self.assertLessEqual(max(row["truePeak"], row["rev1ShortPeak"]), .888)

    def test_32x_long_signal_uses_128_crossings(self):
        x = np.zeros(262145)
        x[32766:32771] = [.25, -.72, -.58, .53, -.21]
        taps = signal.firwin(8193, 1/32, window=("kaiser", 8.))
        reference = max(abs(signal.resample_poly(x[32000:34000], 32, 1, window=taps)))
        self.assertAlmostEqual(dsp.fft_true_peak(x), reference, places=12)

    def test_infinite_pcm_must_have_a_phase_clean_sustain(self):
        x = tone(427, 144000)
        w = dsp.encode(x)
        k, o, data = sound(31, 5, w)
        node = k, o, data[:31] + struct.pack("<BBI", 1, 74, 0) + data[32:]
        bank = Bank(fixtures.build_graph_bank([node], {5: w}))
        self.assertEqual(bank.properties(o)[0x4A], 0)
        with tempfile.TemporaryDirectory() as folder:
            with self.assertRaisesRegex(ValueError, "lacks smpl"):
                verify.loop_test(bank.wem(31), Path(folder))
            raw = dsp.sustain(x, -14.)
            proof = verify.loop_test(raw, Path(folder))
            self.assertTrue(proof["vgmstreamLoop"])
            self.assertGreaterEqual(proof["loopSeconds"], 1.5)
            self.assertEqual(proof["wrapDelta"], 0)
            self.assertGreater(proof["minimum100msRmsDb"], -26)
            self.assertLessEqual(dsp.fft_true_peak(pcm(raw)[1]), .888)
            with self.assertRaisesRegex(ValueError, "splice"):
                verify.loop_test(dsp.with_loop(w, 12100, 94080), Path(folder))
            self.assertFalse(list(Path(folder).iterdir()))

    def test_missile_cannot_regress_even_if_peak_is_safe(self):
        x = dsp.limited(speech(), -7.78)
        old_level = dsp.lufs(x)
        w = dsp.walker(x, "missile", build.walker_level("missile", x), 325068008)
        new = verify.measure_wem(w, pcm(w)[1])
        self.assertGreaterEqual(verify.missile_gain(old_level, new), 0.)
        for bad in (dict(new, lufs=old_level-.01), dict(new, truePeak=.892)):
            with self.assertRaisesRegex(ValueError, "Missile"):
                verify.missile_gain(old_level, bad)

    def test_local_reuse_in_direct_single_leaf_and_event_pools(self):
        w = dsp.encode(tone())
        bus = min(build.OLD.VO_BUSES)
        for kind in (5, 6, 7):
            node = fixtures.make_container_node(kind, 15, child_ids=(31, 16))
            base = fixtures.make_node_base_params(bus_id=bus)
            nodes = [(kind, 15, base + node[2][len(base):]),
                     fixtures.make_container_node(7, 16, parent_id=15, child_ids=(32,)),
                     sound(31, 5, w, parent_id=15), sound(32, 6, w, parent_id=16),
                     fixtures.make_play_action_node(21, 15), fixtures.make_event_node(22, [21])]
            b = Bank(fixtures.build_graph_bank(nodes, {5: w, 6: w}))
            slots = {31: "a", 32: "b"}
            levels = {"a": dict(recording="A", decoded="same"), "b": dict(recording="B", decoded="same")}
            with self.assertRaisesRegex(ValueError, "in 22" if kind == 7 else "in 15"):
                verify.bot_diversity(b, slots, levels)
            levels["b"]["decoded"] = "different"
            self.assertEqual(verify.bot_diversity(b, slots, levels)["duplicateSiblings"], 0)
            levels["b"]["recording"] = "A"
            self.assertEqual(build.bot_duplicates([31, 32], slots, levels), {31, 32})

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

    def test_oversized_weapons_shards_across_four_slots(self):
        with tempfile.TemporaryDirectory() as folder:
            args = build.options(["--out", folder, "--empire-start", "1076"])
            writer = build.Publisher(args, max_patch_bytes=512)
            banks = {100 + i: bytes([i + 1]) * (320 + i * 16) for i in range(8)}
            for i, kind in enumerate(verify.ROLES):
                if kind == "weapons":
                    writer.emit(kind, banks, {})
                else:
                    writer.emit(kind, {}, {i + 21: dsp.encode(tone(220 + i * 25, 6200))})
            writer.finish()
            overlay, _ = verify.verify_catalog(args)
            self.assertEqual(writer.roles, verify.SHARDED_ROLES)
            self.assertEqual(
                [r["name"] for r in writer.entries if build.port.MAIN.fullmatch(r["name"])],
                [stem(s) for s in (1076, 1077, 1078, 1079, 1080, 1084, 1085, 1086)],
            )
            self.assertEqual({bid: overlay.get(bid, build.BANK) for bid in banks}, banks)

    def test_serialized_main_ceiling_enforced_at_exact_and_one_byte_over(self):
        with tempfile.TemporaryDirectory() as folder:
            args = build.options(["--out", folder, "--empire-start", "1076"])
            probe = build.Publisher(args)
            probe.emit("voices", {501: b"\x11" * 64}, {})
            exact_main_bytes = (Path(folder) / "public-patches/empire" / stem(1076)).stat().st_size

        with tempfile.TemporaryDirectory() as folder_ok:
            with unittest.mock.patch.object(build, "MAX_PATCH_BYTES", exact_main_bytes):
                ok_writer = build.Publisher(build.options(["--out", folder_ok, "--empire-start", "1076"]))
                ok_writer.emit("voices", {501: b"\x11" * 64}, {})
                self.assertEqual((Path(folder_ok) / "public-patches/empire" / stem(1076)).stat().st_size, exact_main_bytes)

        with tempfile.TemporaryDirectory() as folder_over:
            with unittest.mock.patch.object(build, "MAX_PATCH_BYTES", exact_main_bytes - 1):
                over_writer = build.Publisher(build.options(["--out", folder_over, "--empire-start", "1076"]))
                with self.assertRaisesRegex(ValueError, r"Serialized slot 1076 \(voices\) MAIN .* exceeds"):
                    over_writer.emit("voices", {501: b"\x11" * 64}, {})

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
            self.assertEqual(verify.signature_protection(name, before, after, levels, custom=set()), 0)
            with self.assertRaisesRegex(ValueError, "Changed active"):
                verify.signature_protection(name, before, after, levels, custom={31})


if __name__ == "__main__":
    unittest.main()
