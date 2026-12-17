"""Portable source metadata, codec, uSourceID remap, and anti-silence rebase tests."""
import importlib
import struct
import tempfile
import unittest
from pathlib import Path

A = importlib.import_module('rebase-player-audio')
B = importlib.import_module('hd2-bank-rebase')
V = importlib.import_module('verify-wwise-audibility')


def wem(pcm=False, payload=b'abcd'):
    fmt = struct.pack('<HHIIHH', 0xfffe if pcm else 0xffff, 1, 48000, 96000, 2, 16)
    if pcm:
        fmt += struct.pack('<H', 6) + bytes(6)
    body = b'WAVE' + struct.pack('<4sI', b'fmt ', len(fmt)) + fmt + b'data' + struct.pack('<I', len(payload)) + payload
    return b'RIFF' + struct.pack('<I', len(body)) + body


def silent_wem(pcm=False, nbytes=32):
    return wem(pcm=pcm, payload=bytes(nbytes))


def serialize(chunks):
    body = b''.join(struct.pack('<4sI', key, len(raw)) + raw for key, raw in chunks.items())
    header = bytearray(16)
    struct.pack_into('<I', header, 4, len(body))
    return bytes(header) + body


def make_node_base_params(parent_id=0, bus_id=0):
    # v154 NodeBaseParams prefix up through DirectParentID + minimal properties
    return (
        b'\x00\x00'  # NodeInitialFxParams: bIsOverrideParentFX=0, uNumFx=0
        + b'\x00\x00'  # NodeInitialMetadataParams: bIsOverrideParentMetadata=0, uNumFx=0
        + struct.pack('<IIB', bus_id, parent_id, 0)  # OverrideBusId, DirectParentID, byBitVector
        + b'\x00\x00'  # cProps=0, cPropsRanged=0
        + b'\x00\x00\x00\x00\x00\x00\x00\x00'  # Positioning/Aux/Adv/State/RTPC zero tail
    )


def make_sound_node(sound_id, media_id, sample_len, *, plugin=0x40001, mode=0, cache_id=None, parent_id=0, bits=0):
    cid = media_id if cache_id is None else cache_id
    src = struct.pack('<IBIIIB', plugin, mode, media_id, cid, sample_len, bits) + make_node_base_params(parent_id=parent_id)
    return (2, sound_id, src)


def make_container_node(kind, node_id, parent_id=0, child_ids=()):
    body = make_node_base_params(parent_id=parent_id) + struct.pack('<I', len(child_ids))
    if child_ids:
        body += struct.pack(f'<{len(child_ids)}I', *child_ids)
    return (kind, node_id, body)


def make_play_action_node(action_id, target_id):
    body = struct.pack('<HIB', 0x0403, target_id, 0) + b'\x00\x00\x00\x00'
    return (3, action_id, body)


def make_event_node(event_id, action_ids):
    assert len(action_ids) < 0x80
    body = struct.pack('<B', len(action_ids)) + (struct.pack(f'<{len(action_ids)}I', *action_ids) if action_ids else b'')
    return (4, event_id, body)


def build_graph_bank(nodes, media_map):
    hirc = struct.pack('<I', len(nodes)) + b''.join(
        struct.pack('<BII', kind, len(raw) + 4, identity) + raw for kind, identity, raw in nodes
    )
    chunks = {b'BKHD': struct.pack('<I', 154 ^ 0x9211bcac), b'HIRC': hirc}
    if media_map:
        didx, data = bytearray(), bytearray()
        for mid, sample in media_map.items():
            data.extend(bytes(-len(data) % 16))
            didx.extend(struct.pack('<III', mid, len(data), len(sample)))
            data.extend(sample)
        chunks[b'DIDX'] = bytes(didx)
        chunks[b'DATA'] = bytes(data)
    return serialize(chunks)


def bank(sample, event, plugin=0x40001, mode=0):
    source = struct.pack('<IBIIIB', plugin, mode, 123, 123, len(sample or b''), 0)
    nodes = [(2, 42, source), (4, event, bytes(4))]
    hirc = struct.pack('<I', len(nodes)) + b''.join(struct.pack('<BII', kind, len(raw)+4, identity)+raw for kind, identity, raw in nodes)
    chunks = {b'BKHD': struct.pack('<I', 154 ^ 0x9211bcac), b'HIRC': hirc}
    if sample:
        chunks.update({b'DIDX': struct.pack('<III', 123, 0, len(sample)), b'DATA': sample})
    return serialize(chunks)


def reversed_metadata(result, proof):
    hirc = bytearray(A.chunks(result)[b'HIRC'])
    edits = proof['sourceCodecEdits'] + proof.get('sourceRemapEdits', []) + proof['sourceSizeEdits']
    for edit in reversed(edits):
        hirc[edit['offset']:edit['offset']+4] = bytes.fromhex(edit['beforeHex'])
    return bytes(hirc)


class AudibilityGateTests(unittest.TestCase):
    def test_disabled_option_compacts_patch_and_companions_without_changing_order(self):
        entries = [{'name': f'9ba626afa44a3aa3.patch_{i}{suffix}', 'sha256': str(i)}
                   for i in (1048, 1043, 1049) for suffix in ('', '.stream', '.gpu_resources')]
        effective = V.effective_entries(entries)
        self.assertEqual([x['name'].split('_', 1)[1] for x in effective],
                         [f'{i}{suffix}' for i in (1, 0, 2) for suffix in ('', '.stream', '.gpu_resources')])
        self.assertEqual([x['sha256'] for x in effective], [x['sha256'] for x in entries])
        self.assertTrue(entries[0]['name'].endswith('_1048'))

    @staticmethod
    def voice(sample, include_event=True):
        nodes = [make_sound_node(17, 9, len(sample), plugin=B.PLUGIN_PCM),
                 make_play_action_node(18, 17)]
        if include_event:
            nodes.append(make_event_node(19, [18]))
        return build_graph_bank(nodes, {9: sample})

    def audit(self, stock, mod):
        class Baseline:
            bank_names = {42: 'content/audio/Mission_SEAF_Exertions'}

            def resource(self, bid, kind, part):
                return stock

        header = struct.pack('<III', 0xf0000011, 1, 1) + bytes(60)
        descriptor = V.P.TYPE.pack(0, 0, V.BANK, 1, 0, 0, 0)
        row = V.ROW.pack(42, V.BANK, 256, 0, 0, 0, 0, len(mod), 0, 0, 0, 0, 0)
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / '9ba626afa44a3aa3.patch_0'
            path.write_bytes((header + descriptor + row).ljust(256, b'\0') + mod)
            return V.verify_staged_folder(path.parent, Baseline(), None)

    def test_long_silent_voice_and_removed_event_fail_the_gate(self):
        stock = self.voice(wem(pcm=True))
        for mod in (self.voice(silent_wem(pcm=True, nbytes=64000)), self.voice(wem(pcm=True), False)):
            result = self.audit(stock, mod)
            self.assertFalse(result['passed'])
            self.assertEqual(result['counts']['silentVoEvents'], 1)
            self.assertEqual(result['counts']['deadEvents'], 1)

    def test_native_silence_is_not_an_introduced_mute(self):
        native = self.voice(silent_wem(pcm=True, nbytes=64000))
        self.assertTrue(self.audit(native, native)['passed'])

    def test_custom_sibling_does_not_hide_a_silent_random_choice(self):
        def make_choices(first, second):
            nodes = [
                make_container_node(5, 50, child_ids=(1, 2)),
                make_sound_node(1, 11, len(first), plugin=B.PLUGIN_PCM, parent_id=50),
                make_sound_node(2, 12, len(second), plugin=B.PLUGIN_PCM, parent_id=50),
                make_play_action_node(60, 50), make_event_node(70, [60]),
            ]
            return build_graph_bank(nodes, {11: first, 12: second})
        native = make_choices(wem(pcm=True), wem(pcm=True))
        mod = make_choices(wem(pcm=True, payload=b'custom'), silent_wem(pcm=True))
        result = self.audit(native, mod)
        self.assertEqual(result['counts']['deadEvents'], 0)
        self.assertEqual(result['counts']['mutedBranches'], 1)
        healed, _, _ = B.rebase_bank(A, mod, native)
        self.assertTrue(self.audit(native, healed)['passed'])


class BankRebaseTests(unittest.TestCase):
    def test_batched_decoder_preserves_peaks_and_caches_by_sha(self):
        import wave
        from unittest.mock import patch
        samples = [wem(payload=struct.pack('<I', i)) for i in range(1, 51)]

        def run(args, cwd, capture_output):
            self.assertEqual(args[1], '-i')
            for name in args[2:]:
                sample = (cwd / name).read_bytes()
                with wave.open(str(cwd / (name + '.wav')), 'wb') as out:
                    out.setparams((1, 2, 48000, 0, 'NONE', ''))
                    out.writeframes(struct.pack('<h', -sample[-4]))
            return B.subprocess.CompletedProcess(args, 0)

        with tempfile.TemporaryDirectory() as root, patch.dict(B._VGMSTREAM_PEAK_CACHE, clear=True), \
                patch.object(B, 'find_vgmstream_cli', return_value=Path('decoder.exe')), \
                patch.object(B.subprocess, 'run', side_effect=run) as decode:
            cache = Path(root) / 'peaks.json'
            expected = {B.sha256_hex(raw): i for i, raw in enumerate(samples, 1)}
            self.assertEqual(B.precompute_wem_peaks(samples, cache_path=cache), expected)
            self.assertEqual(decode.call_count, 2)
            B._VGMSTREAM_PEAK_CACHE.clear()
            self.assertEqual(B.precompute_wem_peaks(samples, cache_path=cache), expected)
            self.assertEqual(decode.call_count, 2)

    def test_pcm_peak_keeps_threshold_and_signed_minimum(self):
        for value in (0, 2, -3, -32768):
            self.assertEqual(B._pcm16_peak(struct.pack('<hh', 0, value)), abs(value))

    def test_bad_event_action_references(self):
        for kind, body in [(3, struct.pack('<HI', 0x0403, 17)), (5, make_container_node(5, 18)[2])]:
            hirc = struct.pack('<IBII', 2, kind, len(body)+4, 18) + body
            hirc += struct.pack('<BIIBI', 4, 9, 19, 1, 18)
            with self.assertRaisesRegex(ValueError, "Truncated action|non-action"):
                B.parse_hirc_v154(hirc)

    def test_regenerated_children_cannot_cycle_or_duplicate_donors(self):
        def group(ids, samples):
            nodes = [make_container_node(5, 50, child_ids=ids)]
            media = {}
            for oid, sample in zip(ids, samples, strict=True):
                nodes.append(make_sound_node(oid, oid+100, len(sample), plugin=B.PLUGIN_PCM, parent_id=50))
                media[oid+100] = sample
            return build_graph_bank(nodes, media)
        good = wem(True)
        native = group([1, 2], [good, good])
        for other in (good, good + bytes(8), silent_wem(True)):
            with self.assertRaisesRegex(ValueError, "insufficient audible donors"):
                B.rebase_bank(A, group([3, 4], [good, other]), native)

    def test_long_mute_is_not_assumed_audible(self):
        mute = silent_wem(pcm=True, nbytes=64000)
        loud = wem(pcm=True, payload=bytes(63998) + b'\xff\x7f')
        peaks = B.precompute_wem_peaks([mute, loud], max_bytes=None)
        self.assertTrue(B.is_silent_wem(mute, peaks))
        self.assertFalse(B.is_silent_wem(loud, peaks))
        self.assertEqual(A.merge_donor_media_maps([{1: loud}, {1: mute}], {}, silent_media_detector=peaks), {1: loud})

    def test_prefetch_follows_winning_stream_even_for_same_codec(self):
        old = wem()
        stream = wem(payload=b'new audio')
        nodes = [make_sound_node(1, 123, len(old), mode=1, cache_id=99, bits=1),
                 make_sound_node(2, 456, len(old))]
        original = build_graph_bank(nodes, {99: old, 456: old})
        def prefix(src, localized, size):
            self.assertEqual((src, localized, size), (123, True, len(old)))
            return stream[:size]
        result, edits = B.sync_stream_prefetches(A, original, prefix)
        self.assertEqual(edits, [99])
        self.assertEqual(result, build_graph_bank(nodes, {99: stream[:len(old)], 456: old}))
        self.assertEqual(B.sync_stream_prefetches(A, result, prefix), (result, []))

    def test_prefetch_rejects_short_wrong_codec_and_conflicting_shared_streams(self):
        sample = wem()
        nodes = [make_sound_node(i, i, len(sample), mode=1, cache_id=99) for i in (1, 2)]
        original = build_graph_bank(nodes, {99: sample})
        for bad in (sample[:-1], wem(pcm=True)[:len(sample)], wem(payload=b'dcba')):
            with self.assertRaises(ValueError):
                B.sync_stream_prefetches(A, original, lambda src, *_: sample if src == 1 else bad)

    def test_stream2_pcm_override_preserved_including_new_duplicate_sounds(self):
        old = bank(None, 10, 0x10001, mode=2)
        native = bank(None, 20, mode=2)
        chunks = A.chunks(native)
        source = A.sounds(chunks[b'HIRC'])[123][1]
        chunks[b'HIRC'] = struct.pack('<I', 3) + chunks[b'HIRC'][4:] + struct.pack('<BII', 2, len(source)+4, 43) + source
        native = serialize(chunks)
        ids = {123}
        result, migrated, proof = B.rebase_bank(A, old, native, stream_pcm_media=ids)
        self.assertEqual(struct.unpack_from('<I', A.sounds(A.chunks(result)[b'HIRC'])[123][1])[0], 0x10001)
        self.assertEqual({e['sound'] for e in proof['sourceCodecEdits']}, {42, 43})
        self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])
        self.assertEqual(proof['sourceSizeEdits'], [])
        self.assertEqual(ids, {123})
        self.assertFalse(migrated)

    def test_stream2_vorbis_unchanged_without_matching_effective_pcm(self):
        old, native = bank(None, 10, 0x10001, mode=2), bank(None, 20, mode=2)
        for ids in (None, set(), {999}):
            result, _, proof = B.rebase_bank(A, old, native, stream_pcm_media=ids)
            self.assertEqual(result, native)
            self.assertEqual(proof['sourceCodecEdits'], [])

    def test_stream2_pcm_override_applies_to_new_native_media(self):
        old_chunks = A.chunks(bank(None, 10))
        old_chunks[b'HIRC'] = struct.pack('<I', 0)
        native = bank(None, 20, mode=2)
        result, _, proof = B.rebase_bank(A, serialize(old_chunks), native, stream_pcm_media={123})
        self.assertEqual(struct.unpack_from('<I', A.sounds(A.chunks(result)[b'HIRC'])[123][1])[0], 0x10001)
        self.assertEqual(len(proof['sourceCodecEdits']), 1)
        self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])

    def test_stream_pcm_set_does_not_change_embedded_prefetch_or_other_plugins(self):
        for mode, plugin in ((0, 0x40001), (1, 0x40001), (2, 0xdead), (2, 0x10001)):
            native = bank(wem() if mode != 2 else None, 20, plugin, mode)
            result, _, proof = B.rebase_bank(A, native, native, stream_pcm_media={123})
            self.assertEqual(result, native)
            self.assertEqual(proof['sourceCodecEdits'], [])

    def test_new_firing_event_native_graph_and_authored_size(self):
        authored = wem() + b'author'
        old, native = bank(authored, 10), bank(wem(), 20)
        result, migrated, proof = B.rebase_bank(A, old, native)
        self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])
        self.assertEqual(A.media(A.chunks(result))[123], authored)
        self.assertEqual(struct.unpack_from('<I', A.sounds(A.chunks(result)[b'HIRC'])[123][1], 13)[0], len(authored))
        self.assertEqual(len(proof['sourceSizeEdits']), 1)
        self.assertTrue(proof['currentHierarchyPreservedExceptDeclaredSourceMetadata'])
        self.assertFalse(proof['currentHierarchyPreservedExceptDeclaredSourceCodec'])
        self.assertFalse(migrated)

    def test_pcm_plugin_override_and_size_declared_separately(self):
        old, native = bank(wem(True), 10, 0x10001), bank(wem(), 20)
        result, _, proof = B.rebase_bank(A, old, native)
        source = A.sounds(A.chunks(result)[b'HIRC'])[123][1]
        self.assertEqual(struct.unpack_from('<I', source)[0], 0x10001)
        self.assertEqual(A.media(A.chunks(result))[123], wem(True))
        self.assertEqual(len(proof['sourceCodecEdits']), 1)
        self.assertEqual(len(proof['sourceSizeEdits']), 1)
        self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])

    def test_embedded_pcm_override_survives_stream_pcm_argument(self):
        old, native = bank(wem(True), 10, 0x10001), bank(wem(), 20)
        baseline = B.rebase_bank(A, old, native)
        self.assertEqual(B.rebase_bank(A, old, native, stream_pcm_media={123, 999}), baseline)

    def test_stream2_migration_and_prefetch_size_are_not_rewritten(self):
        old = bank(wem() + b'longer', 10)
        for native in (bank(None, 20, mode=2), bank(wem(), 20, mode=1)):
            result, migrated, proof = B.rebase_bank(A, old, native)
            self.assertEqual(migrated, {123: wem() + b'longer'})
            self.assertEqual(A.chunks(result)[b'HIRC'], A.chunks(native)[b'HIRC'])
            self.assertEqual(proof['sourceSizeEdits'], [])

    def test_short_prefetch_and_unreviewed_reverse_migration_rejected(self):
        with self.assertRaisesRegex(ValueError, 'prefetch/media length'):
            B.rebase_bank(A, bank(b'x', 10), bank(wem(), 20, mode=1))
        with self.assertRaisesRegex(ValueError, 'Unreviewed source migration'):
            B.rebase_bank(A, bank(None, 10, mode=2), bank(wem(), 20))

    def test_all_duplicate_sound_references_updated(self):
        native = bank(wem(), 20)
        chunks = A.chunks(native)
        source = A.sounds(chunks[b'HIRC'])[123][1]
        chunks[b'HIRC'] = struct.pack('<I', 3) + chunks[b'HIRC'][4:] + struct.pack('<BII', 2, len(source)+4, 43) + source
        result, _, proof = B.rebase_bank(A, bank(wem()+b'author', 10), serialize(chunks))
        self.assertEqual(len(proof['sourceSizeEdits']), 2)
        self.assertEqual({edit['sound'] for edit in proof['sourceSizeEdits']}, {42, 43})
        A.sounds(A.chunks(result)[b'HIRC'])  # Rejects inconsistent duplicate source headers.

    def test_unknown_embedded_codec_change_is_fail_closed(self):
        with self.assertRaisesRegex(ValueError, 'Unreviewed embedded source-size codec'):
            B.rebase_bank(A, bank(wem()+b'author', 10, 0xdead), bank(wem(), 20, 0xdead))

    def test_native_passthrough_is_exact_and_legacy_proof_truthful(self):
        native = bank(wem(), 20)
        result, migrated, proof = B.rebase_bank(A, native, native)
        self.assertEqual(result, native)
        self.assertEqual(proof['sourceSizeEdits'], [])
        self.assertTrue(proof['currentHierarchyPreservedExceptDeclaredSourceCodec'])
        self.assertFalse(migrated)

    def test_cache_id_alias_and_precedence_when_both_ids_embedded(self):
        def alias_bank(cache_sample, direct_sample=None):
            chunks = A.chunks(bank(cache_sample, 20))
            source = struct.pack('<IBIIIB', 0x40001, 0, 456, 123, len(cache_sample), 0)
            chunks[b'HIRC'] = struct.pack('<I', 2) + struct.pack('<BII', 2, len(source)+4, 42) + source + struct.pack('<BII', 4, 8, 20) + bytes(4)
            if direct_sample is not None:
                offset = (len(cache_sample)+15)//16*16
                chunks[b'DIDX'] = struct.pack('<III', 123, 0, len(cache_sample)) + struct.pack('<III', 456, offset, len(direct_sample))
                chunks[b'DATA'] = cache_sample + bytes(offset-len(cache_sample)) + direct_sample
            return serialize(chunks)
        for direct in (None, wem()+b'unrelated-direct-media'):
            old = alias_bank(wem()+b'authored-cache-growth', direct)
            native = alias_bank(wem(), direct)
            result, _, proof = B.rebase_bank(A, old, native)
            source = A.sounds(A.chunks(result)[b'HIRC'])[456][1]
            self.assertEqual(struct.unpack_from('<I', source, 13)[0], len(wem()+b'authored-cache-growth'))
            self.assertEqual(len(proof['sourceSizeEdits']), 1)
            edit = proof['sourceSizeEdits'][0]
            self.assertEqual((edit['sound'], edit['media'], edit['cacheId'], edit['embeddedKey']), (42, 456, 123, 123))
            self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])

    def test_media_id_fallback_when_cache_id_not_embedded(self):
        def missing_cache(sample):
            chunks = A.chunks(bank(sample, 20))
            hirc = bytearray(chunks[b'HIRC'])
            struct.pack_into('<I', hirc, 4+18, 999)
            chunks[b'HIRC'] = bytes(hirc)
            return serialize(chunks)
        result, _, proof = B.rebase_bank(A, missing_cache(wem()+b'author'), missing_cache(wem()))
        edit = proof['sourceSizeEdits'][0]
        self.assertEqual((edit['media'], edit['cacheId'], edit['embeddedKey']), (123, 999, 123))
        self.assertEqual(A.media(A.chunks(result))[123], wem()+b'author')

    def test_stream1_pcm_prefetch_preserves_full_aligned_length_when_stream_is_pcm(self):
        authored_pcm = wem(True) + b'\x00' * 128
        native_vorbis = wem(False) + b'x'  # odd-length Vorbis packet boundary
        old = bank(authored_pcm, 10, 0x10001, mode=1)
        native = bank(native_vorbis, 20, 0x40001, mode=1)
        result, _, proof = B.rebase_bank(A, old, native, stream_pcm_media={123})
        source = A.sounds(A.chunks(result)[b'HIRC'])[123][1]
        self.assertEqual(struct.unpack_from('<I', source)[0], 0x10001)
        self.assertEqual(struct.unpack_from('<I', source, 13)[0], len(authored_pcm))
        self.assertEqual(A.media(A.chunks(result))[123], authored_pcm)
        self.assertEqual(len(proof['sourceCodecEdits']), 1)
        self.assertEqual(len(proof['sourceSizeEdits']), 1)
        self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])

    def test_stream1_pcm_prefetch_reverts_to_stock_vorbis_when_stream_is_not_pcm(self):
        authored_pcm = wem(True) + b'\x00' * 128
        native_vorbis = wem(False) + b'x'
        old = bank(authored_pcm, 10, 0x10001, mode=1)
        native = bank(native_vorbis, 20, 0x40001, mode=1)
        result, _, proof = B.rebase_bank(A, old, native, stream_pcm_media=set())
        source = A.sounds(A.chunks(result)[b'HIRC'])[123][1]
        self.assertEqual(struct.unpack_from('<I', source)[0], 0x40001)
        self.assertEqual(struct.unpack_from('<I', source, 13)[0], len(native_vorbis))
        self.assertEqual(A.media(A.chunks(result))[123], native_vorbis)
        self.assertEqual(proof['sourceCodecEdits'], [])
        self.assertEqual(proof['sourceSizeEdits'], [])

    def test_usourceid_remap_preserved_by_sound_id_with_custom_didx_media(self):
        custom_blaster = wem(pcm=True, payload=b'\x10\x20\x30\x40\x50\x60')
        stock_shot = wem(pcm=False, payload=b'stockshot')
        old = build_graph_bank(
            [
                make_sound_node(500, 999001, len(custom_blaster), plugin=0x10001),
                make_play_action_node(600, 500),
                make_event_node(700, [600]),
            ],
            {999001: custom_blaster},
        )
        native = build_graph_bank(
            [
                make_sound_node(500, 1001, len(stock_shot), plugin=0x40001),
                make_play_action_node(600, 500),
                make_event_node(700, [600]),
            ],
            {1001: stock_shot},
        )
        result, _, proof = B.rebase_bank(A, old, native)
        res_chunks = A.chunks(result)
        res_media = A.media(res_chunks)
        self.assertEqual(res_media[999001], custom_blaster)
        self.assertEqual(res_media[1001], stock_shot)
        parsed = B.parse_hirc_v154(res_chunks[b'HIRC'])['sounds_by_oid'][500]
        self.assertEqual((parsed['plugin'], parsed['src_id'], parsed['cache_id'], parsed['mem_size']),
                         (0x10001, 999001, 999001, len(custom_blaster)))
        self.assertEqual(proof['remappedSoundsRestored'], 1)
        self.assertEqual(proof['audibleDonorRemapsVerified'], 1)
        self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])

    def test_unmute_collateral_heals_dead_and_partial_muted_events_and_isolates_shared_mute(self):
        blaster = wem(payload=b'LAAT_BLASTER_LOUD')
        stock_mech = wem(payload=b'STOCK_MECH_LAYER')
        stock_reload = wem(payload=b'STOCK_RELOAD_SFX')
        mute = silent_wem(pcm=False, nbytes=32)

        # Event 1000 (custom fire): plays sound 101 (custom blaster) AND sound 102 (parallel mech layer, muted via shared media 202).
        # Event 2000 (non-custom secondary): plays sound 103 (uses shared media 202!) and sound 104 (stock 203).
        # Event 3000 (100% DEAD non-custom): plays sound 105 (muted via media 204).
        old = build_graph_bank(
            [
                make_sound_node(101, 201, len(blaster)),
                make_sound_node(102, 202, len(mute)),
                make_sound_node(103, 202, len(mute)),
                make_sound_node(104, 203, len(stock_reload)),
                make_sound_node(105, 204, len(mute)),
                make_play_action_node(301, 101),
                make_play_action_node(302, 102),
                make_event_node(1000, [301, 302]),
                make_play_action_node(303, 103),
                make_play_action_node(304, 104),
                make_event_node(2000, [303, 304]),
                make_play_action_node(305, 105),
                make_event_node(3000, [305]),
            ],
            {201: blaster, 202: mute, 203: stock_reload, 204: mute},
        )
        native = build_graph_bank(
            [
                make_sound_node(101, 201, len(stock_mech)),
                make_sound_node(102, 202, len(stock_mech)),
                make_sound_node(103, 202, len(stock_mech)),
                make_sound_node(104, 203, len(stock_reload)),
                make_sound_node(105, 204, len(stock_reload)),
                make_play_action_node(301, 101),
                make_play_action_node(302, 102),
                make_event_node(1000, [301, 302]),
                make_play_action_node(303, 103),
                make_play_action_node(304, 104),
                make_event_node(2000, [303, 304]),
                make_play_action_node(305, 105),
                make_event_node(3000, [305]),
            ],
            {201: stock_mech, 202: stock_mech, 203: stock_reload, 204: stock_reload},
        )

        result, _, proof = B.rebase_bank(A, old, native)
        res_chunks = A.chunks(result)
        A.sounds(res_chunks[b'HIRC'])  # Must pass 18-byte shared-media consistency!
        res_media = A.media(res_chunks)
        snds = B.parse_hirc_v154(res_chunks[b'HIRC'])['sounds_by_oid']

        # Sound 101 keeps custom blaster
        self.assertEqual(res_media[snds[101]['src_id']], blaster)
        # Sound 102 (intentional parallel mute under custom Event 1000) stays muted via a private mute media ID!
        self.assertNotEqual(snds[102]['src_id'], 202)
        self.assertEqual(res_media[snds[102]['src_id']], mute)
        # Sound 103 (PARTIAL_MUTED_VAN Event 2000) and Sound 105 (DEAD Event 3000) are restored to stock!
        self.assertEqual(snds[103]['src_id'], 202)
        self.assertEqual(res_media[202], stock_mech)
        self.assertEqual(res_media[snds[105]['src_id']], stock_reload)
        self.assertEqual(proof['collateralMutedSoundsHealed'], 2)
        self.assertEqual(proof['privateMuteMediaAllocated'], 1)
        self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])

    def test_mixed_ranseq_fills_muted_siblings_and_unmutes_dead_switch_branch(self):
        droid_blaster = wem(payload=b'CIS_WALKER_BLASTER')
        stock_a = wem(payload=b'STOCK_BRANCH_A')
        stock_b = wem(payload=b'STOCK_BRANCH_B')
        mute = silent_wem(pcm=False, nbytes=32)

        # SwitchCntr 50 has two RanSeqCntr branches:
        #   RanSeqCntr 60: sound 11 (remapped to custom 9001) + sound 12 (muted 202) -> sound 12 should fill to 9001!
        #   RanSeqCntr 61: sound 13 (muted 203) -> 0 custom in branch 61, so sound 13 should unmute to stock_b!
        old = build_graph_bank(
            [
                make_container_node(6, 50, parent_id=0, child_ids=[60, 61]),
                make_container_node(5, 60, parent_id=50, child_ids=[11, 12]),
                make_container_node(5, 61, parent_id=50, child_ids=[13]),
                make_sound_node(11, 9001, len(droid_blaster), parent_id=60),
                make_sound_node(12, 202, len(mute), parent_id=60),
                make_sound_node(13, 203, len(mute), parent_id=61),
                make_play_action_node(70, 50),
                make_event_node(80, [70]),
            ],
            {9001: droid_blaster, 202: mute, 203: mute},
        )
        native = build_graph_bank(
            [
                make_container_node(6, 50, parent_id=0, child_ids=[60, 61]),
                make_container_node(5, 60, parent_id=50, child_ids=[11, 12]),
                make_container_node(5, 61, parent_id=50, child_ids=[13]),
                make_sound_node(11, 201, len(stock_a), parent_id=60),
                make_sound_node(12, 202, len(stock_a), parent_id=60),
                make_sound_node(13, 203, len(stock_b), parent_id=61),
                make_play_action_node(70, 50),
                make_event_node(80, [70]),
            ],
            {201: stock_a, 202: stock_a, 203: stock_b},
        )
        result, _, proof = B.rebase_bank(A, old, native)
        res_chunks = A.chunks(result)
        A.sounds(res_chunks[b'HIRC'])
        res_media = A.media(res_chunks)
        snds = B.parse_hirc_v154(res_chunks[b'HIRC'])['sounds_by_oid']

        self.assertEqual(snds[11]['src_id'], 9001)
        self.assertEqual(snds[12]['src_id'], 9001)
        self.assertEqual(res_media[9001], droid_blaster)
        self.assertEqual(snds[13]['src_id'], 203)
        self.assertEqual(res_media[203], stock_b)
        self.assertEqual(proof['mixedRanSeqSiblingsFilled'], 1)
        self.assertEqual(proof['collateralMutedSoundsHealed'], 1)
        self.assertEqual(reversed_metadata(result, proof), A.chunks(native)[b'HIRC'])

    def test_cross_bank_donor_and_yoda_death_appended_subgraph_preserved(self):
        donor_blaster = wem(payload=b'MOVED_FROM_SUPEREARTH')
        yoda_scream = wem(pcm=True, payload=b'\x40\x20\x60\x10')
        stock_w = wem(payload=b'STOCK_BOT_SHOT')

        donor_bank = build_graph_bank(
            [make_sound_node(777, 88801, len(donor_blaster))],
            {88801: donor_blaster},
        )
        old_bank = build_graph_bank(
            [
                make_sound_node(10, 100, len(stock_w)),
                make_container_node(7, 901, parent_id=0, child_ids=[902]),
                make_sound_node(902, 90200, len(yoda_scream), plugin=0x10001, parent_id=901),
                make_play_action_node(903, 902),
                make_event_node(B.YODA_DEATH_EVENT_ID, [903]),
            ],
            {100: stock_w, 90200: yoda_scream},
        )
        native_bank = build_graph_bank(
            [
                make_sound_node(10, 100, len(stock_w)),
                make_sound_node(777, 200, len(stock_w)),
                make_play_action_node(20, 777),
                make_event_node(30, [20]),
            ],
            {100: stock_w, 200: stock_w},
        )
        result, _, proof = B.rebase_bank(A, old_bank, native_bank, extra_old_banks=[donor_bank])
        res_chunks = A.chunks(result)
        res_media = A.media(res_chunks)
        graph = B.parse_hirc_v154(res_chunks[b'HIRC'])

        self.assertEqual(graph['sounds_by_oid'][777]['src_id'], 88801)
        self.assertEqual(res_media[88801], donor_blaster)
        self.assertIn(B.YODA_DEATH_EVENT_ID, graph['events'])
        self.assertEqual(res_media[90200], yoda_scream)
        self.assertEqual(len(proof['appendedCustomObjects']), 4)

    def test_shared_donor_cache_cannot_be_overwritten_by_muted_sound(self):
        loud, mute = wem(payload=b'audible'), silent_wem()
        native = build_graph_bank([make_sound_node(1, 10, len(loud)), make_sound_node(2, 20, len(loud))],
                                  {10: wem(), 20: wem()})
        donor = build_graph_bank([make_sound_node(1, 31, len(mute), cache_id=90),
                                  make_sound_node(2, 32, len(mute), cache_id=90)], {90: mute})
        second = build_graph_bank([make_sound_node(1, 31, len(loud), cache_id=90)], {90: loud})
        composite = A.synthesize_composite_donor_bank([donor, second], native)
        chunks = A.chunks(composite)
        self.assertEqual(A.media(chunks)[90], loud)
        sounds = B.parse_hirc_v154(chunks[b'HIRC'])['sounds_by_oid']
        self.assertEqual([sounds[i]['src_id'] for i in (1, 2)], [31, 32])
        self.assertTrue(all(s['cache_id'] == 90 and s['mem_size'] == len(loud) for s in sounds.values()))

    def test_multi_donor_precedence_forbids_silent_mutes_overwriting_audible_custom_wems(self):
        stock_a = wem(payload=b'STOCK_SHOT_A')
        stock_b = wem(payload=b'STOCK_SHOT_B')
        blaster_a = wem(payload=b'IMPERIAL_E11_BLASTER_A')
        blaster_b = wem(payload=b'IMPERIAL_E11_BLASTER_B')
        mute = silent_wem(pcm=False, nbytes=32)

        native = build_graph_bank(
            [
                make_sound_node(11, 101, len(stock_a)),
                make_sound_node(12, 102, len(stock_b)),
                make_play_action_node(21, 11),
                make_play_action_node(22, 12),
                make_event_node(31, [21, 22]),
            ],
            {101: stock_a, 102: stock_b},
        )
        # Earlier donor has both audible blasters; later donor accidentally replaced 102 with a silent mute!
        earlier_donor = build_graph_bank(
            [
                make_sound_node(11, 101, len(blaster_a)),
                make_sound_node(12, 102, len(blaster_b)),
                make_play_action_node(21, 11),
                make_play_action_node(22, 12),
                make_event_node(31, [21, 22]),
            ],
            {101: blaster_a, 102: blaster_b},
        )
        later_muted_donor = build_graph_bank(
            [
                make_sound_node(11, 101, len(blaster_a)),
                make_sound_node(12, 102, len(mute)),
                make_play_action_node(21, 11),
                make_play_action_node(22, 12),
                make_event_node(31, [21, 22]),
            ],
            {101: blaster_a, 102: mute},
        )
        for donors in ([earlier_donor, later_muted_donor], [later_muted_donor, earlier_donor]):
            rebased, _, _ = A.rebase_multi_donor_bank(donors, native, prefer_later_audible=True)
            res_media = A.media(A.chunks(rebased))
            self.assertEqual(res_media[101], blaster_a)
            self.assertEqual(res_media[102], blaster_b)


if __name__ == '__main__':
    unittest.main(verbosity=2)
