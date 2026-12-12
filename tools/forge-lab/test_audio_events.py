"""Offline selector, character, effect and streamed dialogue controls. No live dependencies."""
import csv
import gzip
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np

import audit_character_audio as character
import audit_pack_audio_content as content
import audio_voice_evidence as voice


class Events(unittest.TestCase):
    def test_complete_witness(self):
        rows = [dict(selector=f"{tier}/{mode}/{','.join(sorted(opts))}", Texture=tier, Mode=mode)
                for empire in (False, True)
                for tier, mode, opts in character.V.enumerate_180_selectors(empire)]
        self.assertEqual(len(character.verified_witness(rows)), 360)
        for wrong in (rows + rows[:1], rows[1:], rows[1:] + rows[-1:],
                      [rows[0] | {"Texture": "lighter"}] + rows[1:]):
            with self.assertRaises(ValueError):
                character.verified_witness(wrong)

    def test_all_effect_pins(self):
        old = content.EWEB_ASSETS
        new = old | content.RELAY_R61
        self.assertEqual((len(old), len(new)), (6, 9))
        with patch.object(content.V, "sha256_bytes", side_effect=lambda value: value):
            self.assertTrue(content.check_effects(old, True, "test-r60"))
            self.assertTrue(content.check_effects(new, True, "test-r61"))
            self.assertFalse(content.check_effects({}, True, "test-r59"))
            self.assertFalse(content.check_effects({}, False, "test-r32"))
            for key in new:
                for broken in (new | {key: "wrong"}, {k: v for k, v in new.items() if k != key}):
                    with self.assertRaises(ValueError):
                        content.check_effects(broken, True, "test-r61")
            for key in (content.EWEB, content.EWEB_LOADOUT):
                with self.assertRaises(ValueError):
                    content.check_effects({key: old[key]}, False, "test-r32")

    def test_pilot_pair_and_native(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        selection = dict(mode="clonedivers", texture="full", options={}, catalogSha256="pinned")
        name = "voices.csv.gz"
        rows = [dict(mode="clonedivers", bank="content/audio/us/" + bank, stream="0123",
                     streamOwner="native", media="34", eventIds="42", sha256="expected", state="VAN_AUD")
                for bank in voice.FAMILIES["extraction"]]
        pack = dict(selectors={"full/clonedivers/": dict(lineList=name)}, catalogSha256="pinned")

        def save(lines):
            with gzip.open(root/name, "wt", encoding="utf8", newline="") as f:
                writer = csv.DictWriter(f, fieldnames=rows[0].keys())
                writer.writeheader()
                writer.writerows(lines)
            pack["lineListSha256"] = {name: voice.cap.identify(root/name)}
            (root/"content.json").write_text(json.dumps(dict(packs={"r31": pack})))

        save(rows)
        lines = voice.inventory(root, selection, "extraction", "r31")
        skipped = []
        self.assertEqual(voice.media(root, lines, skipped), {})
        self.assertEqual(len(skipped), 2)
        native = [r | dict(stream="3a56b668257659fc", sha256=voice.V.sha256_bytes(b"raw")) for r in lines]
        with patch.object(voice.V.N, "NativeSlim") as slim:
            slim.return_value.resource.return_value = ((0,)*8 + (3,), (b"", b"raw", b""))
            self.assertEqual(len(voice.media(root, native, [], root)), 1)
            with self.assertRaisesRegex(ValueError, "Unreviewed"):
                voice.media(root, lines, [], root)
            with self.assertRaisesRegex(ValueError, "bytes"):
                voice.media(root, [native[0] | {"sha256": "bad"}], [], root)
        with self.assertRaises(ValueError):
            voice.inventory(root, selection, "extraction", "r32")
        with self.assertRaises(ValueError):
            voice.inventory(root, selection | {"catalogSha256": "unrelated"}, "extraction", "r31")
        (root/"dummy.patch_1").touch()
        with patch.object(voice.V, "parse_directory", return_value=[(0x123, voice.V.STREAM) + (0,)*8]):
            with self.assertRaisesRegex(ValueError, "owner"):
                voice.media(root, lines, [])
        (root/name).write_bytes(b"changed")
        with self.assertRaises(ValueError):
            voice.inventory(root, selection, "extraction", "r31")
        save(rows[:1])
        with self.assertRaises(ValueError):
            voice.inventory(root, selection, "extraction", "r31")

    def test_controls_and_capture_gaps(self):
        rng = np.random.default_rng(6501)
        line = rng.normal(0, 1600, 24000)
        field = rng.normal(0, 30, 48000)
        field[:len(line)] += line
        coarse, fine = (voice.ev.reduce_pcm(field, kind) for kind in ("relay", "hmg"))
        controls = {k: rng.normal(0, 800, 8000) for k in ("a", "b")}

        def run(negatives, gaps=()):
            return voice.score("sha", [], line, len(field), coarse, fine, negatives, gaps)

        self.assertTrue(run(controls)["matched"])
        self.assertFalse(run(controls, [(0, 1)])["matched"])
        self.assertFalse(run(controls | {"a": fine})["matched"])
        self.assertFalse(run(controls | {"a": fine[:100]})["matched"])
        with self.assertRaises(ValueError):
            run({"a": fine})


if __name__ == "__main__":
    unittest.main()
