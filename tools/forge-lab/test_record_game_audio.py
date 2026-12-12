"""Offline process recorder controls. Never loads WASAPI, the game, or the QA harness."""
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock
import wave

sys.path.insert(0, str(Path(__file__).resolve().parent))
import record_game_audio as recorder


class RecorderEvidence(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.session = dict(run=tmp.name, session="original", pid=10, hellforge_run="backend", game="game.exe")
        self.folder = self.root / "audio"
        self.path = self.folder / "test.wav"
        self.payload = b"\x14\x00" * 96000
        self.override = {}
        self.active = self.enterContext(mock.patch.object(recorder, "active", return_value=self.session))
        self.capture = self.enterContext(mock.patch.object(recorder, "capture", side_effect=self.fake_capture))

    def fake_capture(self, session, seconds, path):
        with wave.open(str(path), "wb") as w:
            w.setparams((2, 2, 48000, 0, "NONE", "NONE"))
            w.writeframes(self.payload)
        details = dict(image="game.exe", pid=10, frames=48000, rate=48000, channels=2,
                       startNs=1_000_000_000, stopNs=2_000_000_000, packets=100,
                       timestampErrors=0, discontinuities=[], gaps=[])
        details.update(self.override)
        return details

    def read(self):
        return json.loads(self.path.with_suffix(".json").read_text())

    def test_complete_and_reverify(self):
        self.assertEqual(recorder.record("test", 1), self.path)
        meta = self.read()
        self.assertEqual(meta["scope"], "wasapi-process-tree")
        self.assertEqual(meta["status"], "complete")
        self.assertEqual(meta["kind"], "continuous")
        with wave.open(str(self.path)) as stream:
            self.assertEqual(stream.getnframes(), meta["frames"])
        recorder.record("triggered", 1, kind="triggered")
        other = json.loads((self.folder / "triggered.json").read_text())
        self.assertNotEqual(other["captureId"], meta["captureId"])
        self.assertEqual(other["kind"], "triggered")
        self.path.write_bytes(self.path.read_bytes()[:-4] + b"\x00"*4)
        with self.assertRaisesRegex(ValueError, "changed"):
            recorder.validate(self.path, meta, self.session)

    def test_bad_labels_and_durations(self):
        for label, seconds in [("../escape", 1), ("", 1), ("bad", 0), ("bad", True), ("bad", 121)]:
            with self.assertRaises(ValueError):
                recorder.record(label, seconds)
        self.capture.assert_not_called()

    def test_preserve_wav_and_sidecar(self):
        self.folder.mkdir()
        for p in (self.path, self.path.with_suffix(".json")):
            p.write_bytes(b"prior")
            with self.assertRaises(ValueError):
                recorder.record("test", 1)
            self.assertEqual(p.read_bytes(), b"prior")
            p.unlink()
        self.capture.assert_not_called()

    def test_competing_file_during_recording(self):
        def race(*args):
            self.path.write_bytes(b"prior")
            return self.fake_capture(*args)
        self.capture.side_effect = race
        with self.assertRaises(FileExistsError):
            recorder.record("test", 1)
        self.assertEqual(self.path.read_bytes(), b"prior")
        self.assertEqual(self.read()["status"], "failed")

    def test_untrusted_capture_rejected(self):
        cases = ({"pid": 12}, {"image": "browser.exe"}, {"scope": "default-output-mix"},
                 {"packets": 0}, {"frames": 12}, {"gaps": [[2000, 4000]]},
                 {"discontinuities": [23]}, {"timestampErrors": 1}, {"stopNs": 0})
        for i, changes in enumerate(cases):
            self.override = changes
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                recorder.record(f"test{i}", 1)
            self.assertFalse((self.folder / f"test{i}.wav").exists())
            self.assertEqual(json.loads((self.folder / f"test{i}.json").read_text())["status"], "failed")

    def test_silent_bus_and_empty_bus(self):
        for i, data in enumerate((b"", bytes(192000))):
            self.payload = data
            with self.assertRaises(ValueError):
                recorder.record(f"silent{i}", 1)

    def test_no_route(self):
        self.override = {"error": "activation unavailable"}
        with self.assertRaisesRegex(RuntimeError, "activation unavailable"):
            recorder.record("test", 1)
        self.assertEqual(self.read()["status"], "failed")
        self.assertFalse(self.path.exists())

    def test_session_change_before_start_and_after_stop(self):
        new = dict(self.session, session="other")
        self.active.side_effect = [self.session, new]
        with self.assertRaisesRegex(RuntimeError, "session changed"):
            recorder.record("early", 1)
        self.capture.assert_not_called()
        self.active.side_effect = [self.session, self.session, new]
        with self.assertRaisesRegex(RuntimeError, "session changed"):
            recorder.record("test", 1)
        self.assertEqual(self.read()["session"], "original")
        self.assertEqual(self.read()["status"], "failed")

    def marked(self, times=(1.1, 1.3, 1.5, 1.8)):
        qa = SimpleNamespace(capture=SimpleNamespace(shoot=lambda pid, p: p.write_bytes(b"image")))
        def observed(*args):
            for event, t in zip(("identity", "trigger", "effect", "stop"), times):
                with mock.patch.object(recorder.time, "perf_counter_ns", return_value=round(t * 1e9)):
                    recorder.mark("test", event, "Relay", 22)
            return self.fake_capture(*args)
        with mock.patch.dict(sys.modules, {"holistic_qa": qa}):
            self.capture.side_effect = observed
            recorder.record("test", 1, kind="triggered")

    def test_visual_timing_and_wrong_item(self):
        self.marked()
        self.assertEqual(recorder.timeline(self.path, "Relay", 22)["trigger"], .3)
        for args in [("Personal", 43), ("Relay", 43), ("Other", 22)]:
            with self.assertRaisesRegex(ValueError, "Wrong item"):
                recorder.timeline(self.path, *args)
        next(self.folder.rglob("*.png")).write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "Visual"):
            recorder.timeline(self.path, "Relay", 22)

    def test_startup_padding_at_trigger_fails(self):
        self.override = {"gaps": [[0, 1000]]}
        self.marked((1.001, 1.01, 1.3, 1.8))
        with self.assertRaisesRegex(ValueError, "gap"):
            recorder.timeline(self.path, "Relay", 22)

    def test_reject_continuous_unbound_or_failed_receipts(self):
        self.marked()
        meta = self.read()
        for change in (dict(kind="continuous"), dict(sha256=None), dict(callbackErrors=["overflow"]),
                       dict(callbackStatuses=[1])):
            self.path.with_suffix(".json").write_text(json.dumps(meta | change))
            with self.subTest(change=change), self.assertRaisesRegex(ValueError, "Incomplete"):
                recorder.timeline(self.path, "Relay", 22)

    def test_image_time_and_identity_must_belong_to_event(self):
        self.marked()
        meta = self.read()
        dest = self.folder / meta["captureId"]
        first = dest / "identity.json"
        identity = json.loads(first.read_text())
        last = json.loads((dest / "effect.json").read_text())
        for change in (dict(imageNs=meta["stopNs"]), dict(imageNs=meta["startNs"]+315_000_000),
                       dict(image=last["image"], sha256=last["sha256"]), dict(timeNs=True)):
            first.write_text(json.dumps(identity | change))
            with self.subTest(change=change), self.assertRaises(ValueError):
                recorder.timeline(self.path, "Relay", 22)
        self.path.with_suffix(".json").write_text(json.dumps(meta | {"gaps": [[47000, 48000]]}))
        first.write_text(json.dumps(identity))
        last.update(imageNs=meta["startNs"]+990_000_000)
        (dest / "stop.json").write_text(json.dumps(last | dict(
            event="stop", timeNs=meta["startNs"]+900_000_000, image="final.png")))
        (dest / "final.png").write_bytes((dest / last["image"]).read_bytes())
        with self.assertRaisesRegex(ValueError, "gap"):
            recorder.timeline(self.path, "Relay", 22)

    def test_reverse_timing(self):
        self.marked((1.1, 1.7, 1.2, 1.9))
        with self.assertRaisesRegex(ValueError, "order"):
            recorder.timeline(self.path, "Relay", 22)


if __name__ == "__main__":
    unittest.main()
