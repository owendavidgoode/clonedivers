"""Portable source metadata, codec and migration regressions."""
import importlib
import struct
import unittest

A = importlib.import_module('rebase-player-audio')
B = importlib.import_module('hd2-bank-rebase')


def wem(pcm=False):
    fmt = struct.pack('<HHIIHH', 0xfffe if pcm else 0xffff, 1, 48000, 96000, 2, 16)
    if pcm:
        fmt += struct.pack('<H', 6) + bytes(6)
    body = b'WAVE' + struct.pack('<4sI', b'fmt ', len(fmt)) + fmt + b'data' + struct.pack('<I', 4) + b'abcd'
    return b'RIFF' + struct.pack('<I', len(body)) + body


def serialize(chunks):
    body = b''.join(struct.pack('<4sI', key, len(raw)) + raw for key, raw in chunks.items())
    header = bytearray(16)
    struct.pack_into('<I', header, 4, len(body))
    return bytes(header) + body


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
    for edit in reversed(proof['sourceCodecEdits'] + proof['sourceSizeEdits']):
        hirc[edit['offset']:edit['offset']+4] = bytes.fromhex(edit['beforeHex'])
    return bytes(hirc)


class BankRebaseTests(unittest.TestCase):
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


if __name__ == '__main__':
    unittest.main(verbosity=2)
