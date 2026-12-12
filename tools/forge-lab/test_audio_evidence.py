"""Offline controls only. No endpoint, hardware, game, or proprietary inputs."""
from pathlib import Path
import sys
import tempfile
import unittest
import wave

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import audio_evidence as ev
import audio_voice_evidence as voice


class EvidenceControls(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))

    def write(self, name, x):
        path = self.root / name
        with wave.open(str(path), "wb") as w:
            w.setparams((2, 2, ev.RATE, 0, "NONE", "NONE"))
            w.writeframes(np.column_stack((x, x)).astype("<i2").tobytes())
        return path

    def test_independent_route_and_foreign_tone(self):
        phase = np.arange(ev.RATE) * 2*np.pi/ev.RATE
        a = np.sin(440*phase) * 300
        b = np.sin(880*phase) * 300
        left, right = self.write("left.wav", a), self.write("right.wav", b)
        self.assertEqual(len(ev.isolation(left, right)), 2)
        for invalid in (self.write("silent.wav", np.zeros_like(b)), self.write("shared.wav", a+b), right):
            with self.assertRaises(ValueError):
                ev.isolation(invalid, right)

    def test_known_lag_and_unrelated_or_reversed_source(self):
        rng = np.random.default_rng(77)
        ref = rng.normal(0, 800, 9600)
        background = rng.normal(0, 150, (ev.RATE, 2))
        positive = background.copy()
        positive[12000:21600] += ref[:, None]
        controls = ev.window(background, "hmg", {7: ref}, 0, 1)
        good = ev.window(positive, "hmg", {7: ref}, 0, 1)
        self.assertAlmostEqual(ev.matches("hmg", good, controls)[7][0]["seconds"], .25)
        self.assertFalse(ev.matches("hmg", good, good))
        for wrong in (ref[::-1], rng.normal(0, 800, 9600)):
            self.assertFalse(ev.matches("hmg", ev.window(positive, "hmg", {7: wrong}, 0, 1)))

    def test_a_single_transient_cannot_prove_sustained_loop(self):
        rng = np.random.default_rng(240)
        ref = rng.normal(0, 400, 48000)
        x = rng.normal(0, 30, (ev.RATE*6, 2))
        x[:48000] += ref[:, None]
        loop = {106073361: ref}
        self.assertFalse(ev.matches("relay", ev.window(x, "relay", loop, 0, 6)))
        p = int(ev.RATE*4.011)
        x[p:p+48000] += ref[:, None]
        self.assertIn(106073361, ev.matches("relay", ev.window(x, "relay", loop, 0, 6)))

    def test_dialogue_requires_same_offset_and_forward_waveform(self):
        rng = np.random.default_rng(241)
        ref = rng.normal(0, 800, ev.RATE//2)
        mix = rng.normal(0, 90, ev.RATE)
        mix[12000:36000] += ref
        for kind in ("relay", "hmg"):
            reduced = ev.reduce_pcm(mix, kind)
            forward = voice.compare(reduced, ref, kind)
            self.assertAlmostEqual(forward["seconds"], .25)
            self.assertGreater(forward["ncc"], .90)
            self.assertLess(forward["reverse"], .25)
            self.assertLess(voice.compare(reduced, ref[::-1], kind)["ncc"], .25)
            unrelated = rng.normal(0, 800, len(ref))
            self.assertLess(voice.compare(reduced, unrelated, kind)["ncc"], .25)

    def test_silence_or_short_window_never_pass(self):
        x = np.zeros(600)
        self.assertFalse(ev.correlation(x, np.arange(40)).any())
        with self.assertRaises(ValueError):
            ev.correlation(x, x[:40])
        with self.assertRaises(ValueError):
            ev.correlation(x, np.arange(601))


if __name__ == "__main__":
    unittest.main()
