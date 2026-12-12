"""Only in-memory sample fixtures and temporary files. No Windows API, real game or desktop."""
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch, Mock

import segmented_audio as sc

SECOND = b"\x30\x00\x20\x00"*sc.RATE


class SegmentsTests(unittest.TestCase):
    def setUp(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        forge, harness = root/"forge", root/"harness"
        run = harness/"runs"/"local"
        native = forge/"logs"/"sessions"/"native"
        exe = forge/"game"/"bin"/"helldivers2.exe"
        for path in (run, native, exe.parent, harness/"state"):
            path.mkdir(parents=True)
        exe.touch()
        self.paths = SimpleNamespace(hellforge=forge, runs=harness/"runs", state=harness/"state", exe=exe,
                                     target="hellforge", profile="clonedivers-armory")
        self.manifest = dict(session="abc", target="hellforge", profile="clonedivers-armory", preset="private",
                             privacy="invite", created=10000, pid=123, run=str(run), hellforge_run=str(native))
        self.live = dict(self.manifest)
        self.games = Mock(return_value=[123])
        self.backend = Mock()
        self.enterContext(patch.dict(sys.modules, {
            "hd2h": SimpleNamespace(hellforge=SimpleNamespace(copy_games=self.games),
                                     capture=SimpleNamespace(shoot=lambda pid, p: p.write_bytes(b"synthetic"))),
            "hd2h.state": SimpleNamespace(State=lambda directory: SimpleNamespace(load=lambda: self.live)),
            "process_loopback": SimpleNamespace(stream_process=self.backend)
        }))
        self.guard = Mock(return_value=True)
        self.rec = sc.Segments(self.manifest, self.paths, self.guard)
        self.rec.output = run/"audio"
        self.rec.output.mkdir()
        self.rec.session = sc.binding(self.manifest, self.paths)
        self.ring = self.rec.ring
        self.ring.meta.update(startNs=sc.NS, streamOpenRequestedUtc=sc.timestamp(), image=str(exe),
                              gaps=[], discontinuities=[], timestampErrors=0)
        self.now = self.enterContext(patch.object(sc.time, "perf_counter_ns", return_value=9*sc.NS))

    def add(self, seconds):
        for _ in range(seconds):
            self.ring.writeframesraw(SECOND)

    def markers(self):
        for event, when in zip(sc.ORDER, (9, 10, 12, 13)):
            self.now.return_value = when*sc.NS
            self.rec.mark("test", event, "fixture", 32)
        return self.rec.jobs["test"]

    def test_early_long_reversed_markers(self):
        for times in [(2, 6, 7, 8), (9, 80, 120, 132), (9, 11, 10, 12)]:
            with self.assertRaises(ValueError):
                sc.window(sc.NS, [dict(timeNs=t*sc.NS) for t in times])

    def test_wrapped_pre_roll_gaps_and_corrupt_timestamp(self):
        self.add(130)
        self.assertLessEqual(len(self.ring.parts), 125)
        with self.assertRaises(ValueError):
            self.ring.take(0, 6)
        self.ring.meta["gaps"] = [[0, 50], [12*sc.RATE, 13*sc.RATE]]
        with self.assertRaises(ValueError):
            self.ring.take(11, 14)
        self.assertEqual(len(self.ring.take(13, 16)), 3)
        self.ring.meta["discontinuities"].append(15*sc.RATE)
        with self.assertRaises(ValueError):
            self.ring.take(13, 16)
        self.ring.meta["timestampErrors"] = 1
        with self.assertRaises(ValueError):
            self.ring.take(120, 122)

    def test_real_sidecar_timeline_and_padding(self):
        job = self.markers()
        self.add(26)
        self.assertIsNone(self.ring.take(*job["window"]))
        self.add(1)
        self.rec._save(job, self.ring.take(*job["window"]))
        marks = sc.recorder.timeline(job["path"], "fixture", 32)
        self.assertEqual(marks["trigger"], 6)
        meta = json.loads(job["path"].with_suffix(".json").read_bytes())
        self.assertEqual(meta["capturedSeconds"] - marks["trigger"], 18)
        self.assertEqual(meta["frames"], 24*sc.RATE)
        with self.assertRaises(ValueError):
            sc.recorder.timeline(job["path"], "wrong", 32)

    def test_abort_during_validation_removes_even_partial_samples(self):
        self.rec.control("test", 1)
        job = self.rec.jobs["test"]
        self.add(10)
        self.guard.side_effect = [True, True, False]
        with self.assertRaises(RuntimeError):
            self.rec._save(job, self.ring.take(*job["window"]))
        self.assertTrue(self.rec.ending.is_set())
        self.assertFalse(list(self.rec.output.rglob("*.wav")))

    def test_invalid_local_state_and_changed_pid(self):
        for key, bad in (("pid", 456), ("created", 10001), ("profile", "default"), ("preset", "public"), ("privacy", "public"),
                         ("run", self.manifest["hellforge_run"]), ("session", "new")):
            self.live = self.manifest | {key: bad}
            with self.assertRaises(RuntimeError):
                sc.binding(self.manifest, self.paths)
        self.live = self.manifest
        self.games.return_value = [123, 555]
        with self.assertRaises(RuntimeError):
            self.rec._check()
        self.assertTrue(self.rec.ending.is_set())

    def test_rejected_sequence_and_duplicate_paths(self):
        self.rec.mark("test", "identity", "fixture", 32)
        for event, item in (("trigger", "other"), ("effect", "fixture"), ("identity", "fixture")):
            with self.assertRaises(ValueError):
                self.rec.mark("test", event, item, 32)
        for label in ("TEST", "../../outside"):
            with self.assertRaises(ValueError):
                self.rec.control(label)
        with self.assertRaises(ValueError):
            self.rec.wait("test")

    def test_pre_roll_retains_precise_guarded_window_and_defects(self):
        self.now.return_value += sc.NS - 1
        self.rec.control("forward", 1)
        self.assertEqual(self.rec.jobs["forward"]["window"], (9, 10))
        self.rec.control("scene", 30, pre_roll=6)
        self.assertEqual(self.rec.jobs["scene"]["window"], (2, 32))
        self.add(33)
        self.ring.meta["gaps"] = [[3*sc.RATE, 3*sc.RATE+480]]
        with self.assertRaises(ValueError):
            self.ring.take(*self.rec.jobs["scene"]["window"])
        self.rec.control("exact", 120, pre_roll=8)
        self.assertEqual(self.rec.jobs["exact"]["window"], (0, 120))

    def test_pre_roll_rejects_missing_or_unsafe_history_before_reserving(self):
        for pre in (-1, True, "1", .5, 11, 9):
            with self.assertRaises(ValueError):
                self.rec.control("scene", 30, pre_roll=pre)
        with self.assertRaises(ValueError):
            self.rec.control("scene", 6, pre_roll=6)
        self.assertFalse(self.rec.jobs)
        self.assertFalse(list(self.rec.output.iterdir()))
        self.guard.return_value = False
        with self.assertRaises(RuntimeError):
            self.rec.control("scene", 30, pre_roll=6)
        self.assertFalse(self.rec.jobs)

    def test_background_control_and_trigger_overlap(self):
        def synthetic(pid, exe, duration, ring, meta, running):
            self.add(41)
            while running():
                self.rec.ending.wait(.005)
        self.backend.side_effect = synthetic
        with self.rec:
            self.rec.control("pre", 1)
            self.markers()
            self.assertTrue(self.rec.wait("pre").exists())
            self.assertTrue(self.rec.wait("test").exists())
        self.assertFalse(self.ring.parts)
        self.assertEqual(self.backend.call_count, 1)

    def broken_stream(self, pid, exe, duration, ring, meta, running):
        meta["gaps"] = [[1, 4], [3*sc.RATE-50, 3*sc.RATE+20],
                        [21*sc.RATE, 21*sc.RATE+16], [27*sc.RATE-4, 29*sc.RATE]]
        meta["discontinuities"] = [3*sc.RATE, 11*sc.RATE+8, 27*sc.RATE]
        self.add(41)
        while running():
            self.rec.ending.wait(.005)

    def test_buffer_option_requires_bounded_integer(self):
        for ms in (True, 0, -1, 99, 500.0, 1001):
            with self.subTest(ms=ms), self.assertRaises(ValueError):
                sc.Segments(self.manifest, self.paths, self.guard, buffer_ms=ms)

    def buffered_stream(self, pid, exe, duration, ring, meta, running, *, buffer_ms):
        self.assertEqual(buffer_ms, 500)
        self.assertTrue(self.rec.reader.is_alive())
        meta.update(reader=dict(requestedBufferMs=500, capacityFrames=9600, anomalyCount=3),
                    anomalies=[dict(frame=3*sc.RATE-50, qpcDeltaFrames=70),
                               dict(frame=27*sc.RATE, qpcDeltaFrames=50)])
        meta.update(devicePosition=dict(packets=1816, repeated=1815, zeroPositions=1816,
                                        continuous=0, otherSteps=0), deviceSteps=[])
        self.broken_stream(pid, exe, duration, ring, meta, running)

    def test_buffered_partial_or_metadata_only_always_denied(self):
        self.rec.buffer_ms = 500
        self.backend.side_effect = self.buffered_stream
        with self.assertRaisesRegex(ValueError, "3 process gaps and 2 discontinuities"):
            with self.rec:
                job = self.markers()
        failure = json.loads(job["path"].with_suffix(".dropped.json").read_bytes())
        self.assertEqual(failure["status"], "dropped")
        self.assertEqual(failure["reader"]["capacityFrames"], 9600)
        self.assertEqual(failure["readerWindowStartFrame"], 3*sc.RATE)
        self.assertTrue(failure["readerHistoryTruncated"])
        self.assertEqual(failure["readerAnomalies"], [dict(frame=-50, qpcDeltaFrames=70)])
        self.assertEqual(failure["discontinuities"], [0, 8*sc.RATE+8])
        self.assertEqual(failure["gaps"][0], [0, 20])
        self.assertFalse(list(self.rec.output.rglob("*.wav")))

    def test_measured_buffer_does_not_override_denied_media(self):
        self.rec.buffer_ms = 500
        self.rec.keep_partial = True
        self.backend.side_effect = self.buffered_stream
        with self.assertRaisesRegex(ValueError, "process gaps"):
            with self.rec:
                job = self.markers()
        partial = json.loads(job["path"].with_suffix(".partial.json").read_bytes())
        self.assertEqual(partial["status"], "partial")
        self.assertEqual(partial["reader"]["requestedBufferMs"], 500)
        self.assertFalse(job["path"].exists())

    def test_buffered_control_excludes_prior_discontinuity(self):
        self.rec.buffer_ms = 500
        self.backend.side_effect = self.buffered_stream
        with self.rec:
            self.rec.control("clean", 1)
            path = self.rec.wait("clean")
        result = json.loads(path.with_suffix(".json").read_bytes())
        self.assertEqual(result["readerAnomalies"], [])
        self.assertEqual(result["readerDevicePosition"]["repeated"], 1815)
        self.assertEqual(result["readerDeviceSteps"], [])
        self.assertFalse(result["readerDeviceHistoryTruncated"])
        self.assertEqual(result["status"], "complete")
        self.assertEqual(result["reader"]["capacityFrames"], 9600)

    def test_partial_is_opt_in_and_never_qualifies(self):
        self.backend.side_effect = self.broken_stream
        self.rec.keep_partial = True
        with self.assertRaisesRegex(ValueError, "3 process gaps and 2 discontinuities"):
            with self.rec:
                job = self.markers()
                self.rec.wait("test")
        self.assertFalse(job["path"].exists())
        path = job["path"].with_suffix(".partial.wav")
        meta = json.loads(path.with_suffix(".json").read_bytes())
        self.assertEqual(meta["status"], "partial")
        self.assertEqual(meta["gaps"], [[0,20],[18*sc.RATE,18*sc.RATE+16],[24*sc.RATE-4,24*sc.RATE]])
        self.assertEqual(meta["discontinuities"], [0,8*sc.RATE+8])
        self.assertEqual(sc.recorder.inspect_route(path, meta, self.rec.session)["sha256"], meta["sha256"])
        with self.assertRaisesRegex(ValueError, "Incomplete capture"):
            sc.recorder.timeline(path, "fixture", 32)

    def test_partial_default_discards_and_fails(self):
        self.backend.side_effect = self.broken_stream
        with self.assertRaisesRegex(ValueError, "process gaps"):
            with self.rec:
                self.markers()
        self.assertFalse(list(self.rec.output.rglob("*.wav")))

    def test_partial_requires_trusted_timestamps_and_active_binding(self):
        self.rec.keep_partial = True
        self.add(40)
        job = self.markers()
        self.ring.meta["timestampErrors"] = 1
        with self.assertRaisesRegex(ValueError, "timestamps"):
            self.ring.sample(*job["window"])
        self.ring.meta["timestampErrors"] = 0
        self.guard.side_effect = [True,True,False]
        with self.assertRaises(RuntimeError):
            self.rec._save(job, self.ring.take(*job["window"]), [[0, 1]])
        self.assertFalse(list(self.rec.output.rglob("*.wav")))

    def test_existing_partial_file_refused(self):
        (self.rec.output/"same.partial.wav").write_bytes(b"kept")
        with self.assertRaisesRegex(ValueError, "New recording label"):
            self.rec.control("same")
        self.assertEqual((self.rec.output/"same.partial.wav").read_bytes(), b"kept")

    def test_ended_native_session_or_wrong_process(self):
        result = Path(self.live["hellforge_run"])/"result.json"
        result.write_text(json.dumps(dict(gamePid=123, completedUtc=None)))
        self.rec._check()
        for state in (dict(gamePid=123, completedUtc="ended"), dict(gamePid=234)):
            result.write_text(json.dumps(state))
            with self.assertRaises(RuntimeError):
                sc.binding(self.manifest, self.paths)

    def test_input_during_stream_discards_pending_capture(self):
        def synthetic(pid, exe, duration, ring, meta, running):
            self.add(9)
            while running():
                self.rec.ending.wait(.005)
        self.backend.side_effect = synthetic
        with self.assertRaises(RuntimeError):
            with self.rec:
                self.rec.control("pending")
                self.guard.return_value = False
                self.assertTrue(self.rec.ending.wait(1))
        self.assertFalse(self.ring.parts)
        self.assertFalse(list(self.rec.output.rglob("*.wav")))

    def test_false_or_unavailable_guard_blocks_start(self):
        for response in (False, None):
            self.guard.return_value = response
            with self.assertRaises(RuntimeError):
                with sc.Segments(self.manifest, self.paths, self.guard):
                    self.fail()
        self.backend.assert_not_called()


if __name__ == "__main__":
    unittest.main()
