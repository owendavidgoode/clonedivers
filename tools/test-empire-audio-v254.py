"""Offline regression tests for the v254 audio overlay writer and verifier."""
import importlib
from pathlib import Path
import struct
import tempfile
import unittest

import numpy as np

import empire_audio_dsp as dsp
from empire_audio_bank import Bank, pcm, rebase, stem, write_patch

build = importlib.import_module("build-empire-audio-v254")
verify = importlib.import_module("verify-empire-audio-v254")
fixtures = importlib.import_module("test-hd2-bank-rebase")


def tone(hz=920, length=24000):
    return .28 * np.sin(2 * np.pi * hz * np.arange(length) / dsp.RATE)


def sound(oid, source, w, **kwargs):
    return fixtures.make_sound_node(oid, source, len(w), plugin=rebase.PLUGIN_PCM, **kwargs)


class BankTests(unittest.TestCase):
    def test_alias_and_orphan_guards(self):
        w = dsp.encode(tone())
        replacement = dsp.encode(tone(450, 12000))
        raw = fixtures.build_graph_bank([sound(1, 8, w), sound(2, 8, w)], {8: w, 9: w})
        base = Bank(raw)
        with self.assertRaisesRegex(ValueError, "shared media"):
            base.rebuild({1: replacement})
        with self.assertRaisesRegex(ValueError, "referenced"):
            base.rebuild({}, orphan_media={8: replacement})
        edited = Bank(base.rebuild({1: replacement, 2: replacement}))
        self.assertEqual(edited.wem(1), replacement)
        self.assertEqual(edited.sounds[2]["mem_size"], len(replacement))
        self.assertEqual(edited.media[9], w)
        restored = Bank(base.rebuild({}, orphan_media={9: replacement}))
        self.assertEqual(restored.chunks[b"HIRC"], base.chunks[b"HIRC"])
        self.assertEqual(restored.media[9], replacement)

    def test_localized_stream_refreshes_exact_cache(self):
        w, new = dsp.encode(tone()), dsp.encode(tone(660))
        cut = 640
        node = sound(1, 42, w[:cut], mode=1, cache_id=14, bits=1)
        bank = Bank(fixtures.build_graph_bank([node], {14: w[:cut]}))
        with self.assertRaisesRegex(ValueError, "prefix"):
            bank.rebuild({}, {bank.sid(1): new[:100]})
        edited = Bank(bank.rebuild({}, {bank.sid(1): new}))
        self.assertEqual(edited.media, {14: new[:cut]})
        self.assertEqual(edited.chunks[b"HIRC"], bank.chunks[b"HIRC"])

    def test_stream_gaps_and_truncation_fail_closed(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / stem(1068)
            w = dsp.encode(tone(660, 2700))
            write_patch(path, {}, {77: w, 99: w})
            self.assertEqual(len(verify.check_archive(path)), 2)
            stream = Path(str(path) + ".stream")
            raw = stream.read_bytes()
            self.assertTrue(len(w) % 256)
            stream.write_bytes(raw[:len(w)] + b"\x01" + raw[len(w)+1:])
            with self.assertRaisesRegex(ValueError, "padding"):
                verify.check_archive(path)
            stream.write_bytes(raw[:-1])
            with self.assertRaises(ValueError):
                verify.check_archive(path)

    def test_pcm_header_and_duration(self):
        x = np.stack((tone(), tone(630)), axis=1)
        w = dsp.encode(x)
        rate, y = pcm(w)
        self.assertEqual((rate, y.shape), (48000, x.shape))
        self.assertEqual(struct.unpack_from("<I", w, 40)[0], 0x3102)
        np.testing.assert_allclose(x, y, atol=.5/32768)
        with self.assertRaises(ValueError):
            pcm(w[:-2])
        for invalid in (np.zeros(300), np.full(300, np.nan), np.ones(300)):
            with self.assertRaises(ValueError):
                dsp.encode(invalid)

    def test_donor_selection_skips_existing_custom_and_non_media(self):
        def bank(states):
            return {"01": {"name": "weapon", "sounds": {
                str(i): dict(state=state, sha256=state) for i, state in enumerate(states)}}}
        left = bank(["CUST_AUD", "NON_MEDIA", "VAN_AUD", "SILENT_MUTE"])
        right = bank(["CUST_AUD"] * 5)
        self.assertEqual(build.compare(left, right)["01"]["port"], [2, 3, 4])


class RenderTests(unittest.TestCase):
    def test_helmet_level_duration_and_repeatability(self):
        x = tone() + .3 * tone(2100) + .6 * tone(8100)
        x[-1300:] = 0
        y, frames = dsp.helmet(x, 53)
        self.assertEqual(len(x), len(y))
        self.assertTrue(576 <= frames <= 1056)
        self.assertLess(abs(dsp.lufs(y) - dsp.lufs(x)), .1)
        self.assertLess(dsp.true_peak(y), .95)
        self.assertEqual(dsp.encode(y), dsp.encode(dsp.helmet(x, 53)[0]))
        self.assertGreater(np.max(abs(y[-1200:])), .001)
        with self.assertRaises(ValueError):
            dsp.helmet(np.zeros_like(x), 53)

    def test_shield_quota_and_shared_sounds(self):
        groups = {9: list(range(10)), 3: [31, 31, 32, 33, 34, 35, 36, 37, 38, 39]}
        chosen = build.click_slots(groups)
        self.assertEqual(sum(i in chosen for ids in groups.values() for i in ids), 14)
        self.assertEqual(build.click_slots({20: groups[3][::-1], 48: groups[9]}), chosen)
        for mid in range(64):
            click = dsp.shield(mid)
            self.assertTrue(70 <= len(click)/48 <= 150)
            self.assertTrue(.07 <= np.max(abs(click)) <= .1)

    def test_distinct_roar_leads_preserve_event_duration(self):
        x, alt = tone(380), tone(520, 26600)
        a = dsp.roar(x, x, alt, -112, 451)
        b = dsp.roar(x, alt, x, 98, 453)
        self.assertEqual((len(a), len(b)), (len(x), len(x)))
        self.assertNotEqual(dsp.encode(a), dsp.encode(b))
        self.assertLess(abs(dsp.lufs(b) - dsp.lufs(x)), .1)

    def test_twin_gun_master(self):
        x = np.stack((tone(560), tone(715)), axis=1)
        for kind in ("near", "far", "echo", "cycling", "burst", "rocket"):
            y = dsp.cannon(x, kind, 10)
            self.assertTrue(-14 <= dsp.lufs(y) <= -11)
            self.assertLess(dsp.true_peak(y), .95)


if __name__ == "__main__":
    unittest.main()
