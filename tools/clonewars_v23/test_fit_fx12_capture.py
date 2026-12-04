"""Explicit excerpt provenance and real PCM boundary regressions; no game/device."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import wave

import numpy as np
from fit_fx12_capture import excerpt, excerpt_windows, main


class ExcerptTests(unittest.TestCase):
    def test_deployment_at_66_seconds_uses_explicit_pcm_not_old_windows(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / 'source.wav'
            samples = np.zeros(72000, dtype='<i2')
            samples[66000:67000] = 12345
            with wave.open(str(source), 'wb') as stream:
                stream.setparams((1, 2, 1000, 0, 'NONE', 'not compressed'))
                stream.writeframes(samples.tobytes())
            windows = excerpt_windows(['deployment-observed:66:67'], 72)
            for label, start, stop in windows:
                excerpt(root / (label + '.wav'), source, start, stop)
            with wave.open(str(root / 'deployment-observed.wav'), 'rb') as stream:
                actual = np.frombuffer(stream.readframes(stream.getnframes()), dtype='<i2')
            self.assertEqual(len(actual), 1000)
            self.assertTrue(np.all(actual == 12345))
            self.assertFalse((root / 'deployment-22-to-35s.wav').exists())
            with self.assertRaises(FileExistsError):
                excerpt(root / 'deployment-observed.wav', source, 66, 67)
            for start, stop in ((-1, 2), (70, 73), (float('nan'), 2), (5, 5)):
                with self.assertRaises(ValueError):
                    excerpt(root / 'invalid.wav', source, start, stop)
                self.assertFalse((root / 'invalid.wav').exists())

    def test_legacy_excerpts_without_windows_fail_before_output(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            with patch.object(sys, 'argv', ['fit', 'missing.wav', '--matches', 'missing.json',
                    '--media', '1', '--output', str(root / 'report.json'), '--excerpts', str(root / 'clips')]):
                with self.assertRaisesRegex(ValueError, 'explicit --excerpt-window'):
                    main()
            self.assertFalse((root / 'report.json').exists())
            self.assertFalse((root / 'clips').exists())

    def test_invalid_duplicate_and_out_of_capture_windows(self):
        for values in (['../escape:1:2'], ['x:1:2', 'x:2:3'], ['x:0:73'], ['x:nan:2'], ['x:2:1']):
            with self.assertRaises(ValueError):
                excerpt_windows(values, 72)


if __name__ == '__main__':
    unittest.main(verbosity=2)
