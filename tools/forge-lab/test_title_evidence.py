"""Synthetic controls only. No hd2h, desktop, game or process audio."""
import json
from pathlib import Path
import struct
import tempfile
import threading
import unittest
from unittest import mock
import wave

import numpy as np

import title_check as check
import title_evidence as title


class Startup(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.session = dict(run=str(self.root), game="game.exe", pid=11, session="one", hellforge_run="test")
        self.idle = True
        self.window = threading.Event()
        self.changes = {}
        self.state = self.enterContext(mock.patch.object(title, "_state", side_effect=[None, self.session]))
        self.bind = self.enterContext(mock.patch.object(title, "binding", side_effect=lambda m, p: m))
        self.record = self.enterContext(mock.patch.object(title.recorder, "capture", side_effect=self.capture))
        self.enterContext(mock.patch.object(title, "_shot", side_effect=self.shot))
        self.probe = title.TitleProbe(None, lambda: self.idle, label="test", mode="empire", seconds=45,
                                     note=lambda msg: None)
        self.wav = self.root / "audio/test.wav"

    def shot(self, pid, image):
        self.assertEqual(pid, 11)
        image.write_bytes(b"test")
        self.window.set()
        return dict(size=[1024, 768])

    def capture(self, session, seconds, path, *, observe_session):
        self.assertEqual(observe_session(), self.session)
        self.assertTrue(self.window.wait(2))
        with wave.open(str(path), "wb") as f:
            f.setparams((2, 2, 48000, 0, "NONE", "NONE"))
            f.writeframes(bytes(192000)+b"\x20\x00"*96000*(seconds-1))
        details = dict(image="game.exe", frames=seconds*48000, rate=48000, channels=2, startNs=10**9,
                       stopNs=46*10**9, packets=100, gaps=[[0, 4200]], timestampErrors=0, discontinuities=[])
        details.update(self.changes)
        return details

    def run_probe(self):
        with self.probe as probe:
            probe.note("game running, pid 11")
            return probe.finish(self.session)

    def test_bound_and_complete(self):
        result = self.run_probe()
        self.assertEqual(result["capturedSeconds"], 45)
        self.assertFalse(result["runtimeAccepted"])
        meta = json.loads(self.wav.with_suffix(".json").read_bytes())
        self.assertEqual(meta["status"], "complete")
        self.assertEqual(meta["startNs"], 10**9)
        self.assertTrue(meta["shots"])

    def test_no_marker(self):
        with self.assertRaises(RuntimeError), self.probe as probe:
            probe.finish(self.session)
        self.record.assert_not_called()

    def test_wrong_pid(self):
        with self.assertRaises(RuntimeError), self.probe as probe:
            probe.note("game running, pid 12")
        self.record.assert_not_called()

    def test_unapproved(self):
        self.idle = 1  # Even truthy values are refused.
        with self.assertRaises(RuntimeError):
            self.run_probe()
        self.record.assert_not_called()

    def test_already_active(self):
        self.state.side_effect = [self.session]
        with self.assertRaises(RuntimeError):
            self.run_probe()
        self.record.assert_not_called()

    def test_user_activity(self):
        with self.assertRaises(RuntimeError), self.probe as probe:
            probe.note("game running, pid 11")
            self.assertTrue(self.window.wait(2))
            self.idle = False
            probe.finish(self.session)
        self.assertFalse(list((self.root / "audio").iterdir()))

    def test_no_route(self):
        self.changes.update(error="route unavailable")
        with self.assertRaises(RuntimeError):
            self.run_probe()
        self.assertFalse(list((self.root / "audio").iterdir()))

    def test_dropped_interval(self):
        self.changes.update(gaps=[[0, 42000], [96000, 96480]], discontinuities=[98000])
        result = self.run_probe()
        self.assertEqual(result["status"], "partial")
        self.assertFalse(self.wav.exists())
        path = self.wav.with_suffix(".partial.wav")
        meta = json.loads(path.with_suffix(".json").read_bytes())
        self.assertEqual(meta["gaps"], self.changes["gaps"])
        with self.assertRaises(ValueError):
            title.recorder.validate(path, meta, self.session)
        self.assertTrue(check.continuity(meta, dict(startSec=4, stopSec=42))["intervalUnbroken"])
        self.assertFalse(check.continuity(meta, dict(startSec=2, stopSec=40))["intervalUnbroken"])

    def test_diagnostic_is_not_promoted(self):
        self.changes.update(gaps=[[0, 42000]])
        path = Path(self.run_probe()["capture"])
        self.assertEqual(path, self.wav.with_suffix(".partial.wav"))
        with mock.patch.object(check, "pictures", return_value=dict(frameCoverage=True)), \
                mock.patch.object(check, "soundtrack", return_value=dict(startSec=4, stopSec=42, audioMatched=True)):
            report = check.compare(path, "empire", "one", 11, None)
            self.assertTrue(report["intervalCandidate"])
            self.assertFalse(report["evidenceReady"])
            with self.assertRaises(ValueError):
                check.compare(path, "commandos", "one", 11, None)

    def test_bad_timestamps_leave_no_partial(self):
        self.changes.update(timestampErrors=1, gaps=[[0, 42000]])
        with self.assertRaises(ValueError):
            self.run_probe()
        self.assertFalse(list((self.root / "audio").iterdir()))

    def test_no_replace(self):
        self.wav.parent.mkdir()
        self.wav.write_bytes(b"old")
        with self.assertRaises(ValueError):
            self.run_probe()
        self.assertEqual(self.wav.read_bytes(), b"old")
        self.record.assert_not_called()


class Recheck(unittest.TestCase):
    def test_time_control(self):
        rng = np.random.default_rng(22)
        template = rng.normal(scale=900, size=20000)
        x = np.pad(template, (4000, 3000))
        a = check.soundtrack(x, template)
        self.assertTrue(a["audioMatched"])
        self.assertEqual((a["startSec"], a["stopSec"]), (2, 12))
        self.assertFalse(check.soundtrack(x[::-1], template)["audioMatched"])
        self.assertFalse(check.soundtrack(np.zeros_like(x), template)["audioMatched"])
        self.assertFalse(check.soundtrack(x[4000:], template)["audioMatched"])
        x[8000:10000] = 0
        self.assertEqual(check.soundtrack(x, template)["weakSeconds"], [2])

    def test_images(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            meta = dict(startNs=0, captureId="0"*32, shots=[])
            folder = root / meta["captureId"]
            folder.mkdir()
            for i in range(10):
                file = folder / f"{i:03d}.png"
                file.write_bytes(b"\x89PNG\r\n\x1a\n"+bytes(8)+struct.pack(">II", 5, 7)+bytes([i]))
                meta["shots"].append(dict(startNs=i*10**9, stopNs=i*10**9+10**8, size=[5, 7],
                                          image=file.name, sha256=title.recorder.identify(file)))
            result = dict(startSec=1.4, stopSec=8.1)
            self.assertTrue(check.pictures(root, meta, result)["frameCoverage"])
            self.assertFalse(check.pictures(root, meta, dict(result, stopSec=9.1))["frameCoverage"])
            file.write_bytes(b"changed")
            with self.assertRaises(ValueError):
                check.pictures(root, meta, result)


if __name__ == "__main__":
    unittest.main()
