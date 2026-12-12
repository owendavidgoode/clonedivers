"""Only synthetic data and a private subprocess. No playback, activation or desktop."""
import json
from pathlib import Path
import subprocess
import sys
import time
import threading
import unittest
from unittest.mock import patch, MagicMock

import isolated_audio as iso
import segmented_audio as sc
import test_segmented_audio as fixtures


def synthetic(pid, image, seconds, ring, meta, running, *, buffer_ms, created):
    if (pid, created, buffer_ms) != (123, 10000, 500):
        raise RuntimeError("Wrong synthetic route")
    if seconds == 60:
        raise SystemExit(10)
    meta.update(startNs=time.perf_counter_ns(), streamOpenRequestedUtc=sc.timestamp(),
                image=image, pid=pid, created=created, timestampErrors=0, gaps=[[48000, 48013]],
                discontinuities=[96000], anomalies=[dict(frame=48000, qpcDeltaFrames=13, flags=0)],
                reader=dict(capacityFrames=480, anomalyCount=1), deviceSteps=[], devicePosition=dict(otherSteps=0))
    for _ in range(12500):
        ring.writeframesraw(fixtures.SECOND[:1920])
    while running():
        time.sleep(.002)


class FakeKernel:
    def __init__(self):
        self.value = 0

    def GetCurrentThread(self):
        return threading.get_native_id()

    def GetThreadPriority(self, thread):
        assert thread == threading.get_native_id()
        return self.value

    def SetThreadPriority(self, thread, value):
        assert threading.current_thread() is threading.main_thread()
        assert thread == threading.get_native_id() and value in (0, 1)
        self.value = value
        return 1


def command():
    # The isolated child has no inherited test mocks or site directories.
    dirs = [str(Path(__file__).resolve().parent), str(Path(sc.recorder.__file__).resolve().parent)]
    code = (f"import sys; sys.path[:0]={dirs!r}; import test_isolated_audio as t; "
            "t.iso._thread_api = t.FakeKernel; t.iso._pipes(); t.iso._worker(t.synthetic)")
    return [sys.executable, "-I", "-S", "-B", "-u", "-c", code]


class WorkerTests(unittest.TestCase):
    def setUp(self):
        base = fixtures.SegmentsTests()
        self.addCleanup(base.doCleanups)
        self.perf = perf = time.perf_counter_ns
        base.setUp()
        base.now.side_effect = perf  # Original fixtures use a fixed fake marker time.
        self.base = base
        self.enterContext(patch.object(iso, "_command", command))

    def recorder(self, **kwargs):
        f = self.base
        return sc.Segments(f.manifest, f.paths, f.guard, buffer_ms=500, isolated=True, **kwargs)

    def test_reader_priority_opt_in_and_metadata(self):
        f = self.base
        for kw in (dict(boost_reader=True), dict(boost_reader=1, isolated=True)):
            with self.assertRaises(ValueError):
                sc.Segments(f.manifest, f.paths, f.guard, buffer_ms=500, **kw)
        with patch.object(iso, "_thread_api") as api:
            with iso._reader_priority(False) as off:
                self.assertIsNone(off)
            api.assert_not_called()
            with self.recorder(boost_reader=True) as r:
                job = r._begin("boost", "continuous")
                job["window"] = (3, 5)
                file = r.wait("boost")
                meta = json.loads(file.with_suffix(".json").read_bytes())
                scheduling = meta["reader"]["scheduling"]
                self.assertEqual(scheduling["applied"], 1)
                self.assertEqual(scheduling["initial"], 0)
                self.assertEqual(scheduling["scope"], "child-capture-thread")
                self.assertNotEqual(scheduling["threadId"], threading.get_native_id())
            api.assert_not_called()

    def test_reader_priority_restored_on_error(self):
        fake = FakeKernel()
        with patch.object(iso, "_thread_api", return_value=fake):
            with self.assertRaisesRegex(RuntimeError, "synthetic"):
                with iso._reader_priority(True):
                    self.assertEqual(fake.value, 1)
                    raise RuntimeError("synthetic")
        self.assertEqual(fake.value, 0)

    def test_reader_priority_refusal_or_mismatch(self):
        for readings, writes in [([0x7fffffff], []), ([0], [0]), ([0, 0, 0], [1, 1]), ([0, 1], [1, 0])]:
            fake = MagicMock()
            fake.GetThreadPriority.side_effect = readings
            fake.SetThreadPriority.side_effect = writes
            with patch.object(iso, "_thread_api", return_value=fake), self.assertRaises(RuntimeError):
                with iso._reader_priority(True):
                    pass
            self.assertEqual(fake.SetThreadPriority.call_count, len(writes))

    def test_real_subprocess_and_exact_windows(self):
        with self.recorder() as r:
            self.assertNotEqual(r.ring.proc.pid, r.session["pid"])
            self.assertFalse(hasattr(r.ring, "parts"))
            self.assertIsNone(r.ring.sample(123, 126))
            chunks, gaps, cuts = r.ring.sample(0, 120)
            self.assertEqual(len(chunks), 12000)
            self.assertEqual(b"".join(chunks), fixtures.SECOND * 120)
            self.assertEqual((gaps, cuts), ([[48000, 48013]], [96000]))
            job = r._begin("complete", "continuous")
            job["window"] = (3, 6)
            dest = r.wait("complete")
            meta = json.loads(dest.with_suffix(".json").read_bytes())
            self.assertEqual(meta["packets"], 300)
            self.assertEqual(meta["reader"]["boundCreated"], 10000)
            self.assertEqual(meta["reader"]["processId"], r.ring.proc.pid)
            self.assertTrue(meta["reader"]["isolatedProcess"])
            self.assertNotIn("scheduling", meta["reader"])
            self.assertEqual(meta["startNs"], r.ring.meta["startNs"]+3*sc.NS)
        self.assertEqual(r.ring.proc.returncode, 0)

    def test_dropped_and_partial_remain_unqualified(self):
        for keep in (False, True):
            label = "partial" if keep else "dropped"
            with self.assertRaisesRegex(ValueError, "1 process gaps and 1"):
                with self.recorder(keep_partial=keep) as r:
                    job = r._begin(label, "continuous")
                    job["window"] = (1, 3)
                    r.wait(label)
            self.assertFalse(job["path"].exists())
            row = json.loads(job["path"].with_suffix("."+label+".json").read_bytes())
            self.assertEqual(row["readerAnomalies"][0]["frame"], 0)
            self.assertEqual(row["status"], label)
            self.assertEqual(row["gaps"], [[0, 13]])
            self.assertEqual(row["discontinuities"], [48000])

    def test_control_and_trigger_use_same_clock(self):
        with self.recorder() as r:
            origin = r.ring.meta["startNs"]
            def clock():
                return origin + when*sc.NS if threading.current_thread() is threading.main_thread() else self.perf()
            when = 9
            self.base.now.side_effect = clock
            r.control("bridge", 1)
            for event, when in zip(sc.ORDER, (9, 10, 12, 13)):
                r.mark("actual", event, "test", 32)
            self.base.now.side_effect = self.perf
            self.assertTrue(r.wait("bridge").exists())
            path = r.wait("actual")
            self.assertEqual(sc.recorder.timeline(path, "test", 32)["trigger"], 6)

    def test_limit_history_retains_overlapping_defects(self):
        ring = sc.Ring()
        ring.frames = 126 * sc.RATE
        ring.meta = dict(gaps=[[1, 48000], [48000, 48002]], discontinuities=[1, 47999, 48000])
        iso._prune(ring)
        self.assertEqual(ring.meta, dict(gaps=[[48000, 48002]], discontinuities=[48000]))

    def test_guard_and_pid_change_stop_child(self):
        for why in ("input", "change"):
            with self.assertRaises(RuntimeError):
                with self.recorder() as r:
                    if why == "input":
                        self.base.guard.return_value = False
                    else:
                        self.base.live["created"] += 1
                    self.assertTrue(r.ending.wait(1))
                    r._check()
            self.assertIsNotNone(r.ring.proc.poll())
            self.assertFalse(list(r.output.rglob("*.wav")))
            self.base.guard.return_value = True

    def test_dead_worker_and_failed_prime(self):
        failure = self.recorder(seconds=60)
        with self.assertRaises(RuntimeError):
            with failure:
                self.fail("Unexpected prime")
        self.assertTrue(failure.ring.proc.stdout.closed)
        self.assertIsNotNone(failure.ring.proc.returncode)
        with self.assertRaises(RuntimeError):
            with self.recorder() as r:
                r.ring.proc.kill()
                self.assertTrue(r.ending.wait(1))
                r._check()

        self.assertTrue(r.ring.proc.stdout.closed)
        self.assertIsNotNone(r.ring.proc.returncode)

    def test_no_parent_heartbeat(self):
        with subprocess.Popen(command(), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE) as p:
            self.assertIn("hello", json.loads(p.stdout.readline()))
            p.stdin.write(iso._line(dict(game=str(self.base.paths.exe), pid=123, created=10000,
                                         seconds=50, bufferMs=500, pulse=time.perf_counter_ns())))
            p.stdin.flush()
            self.assertNotEqual(p.wait(timeout=3), 0)
            self.assertIn(b"heartbeat expired", p.stderr.read())

    def test_opt_in_and_binding(self):
        f = self.base
        for args in (dict(isolated=True),dict(isolated=1, buffer_ms=400)):
            with self.assertRaises(ValueError):
                sc.Segments(f.manifest, f.paths, f.guard, **args)
        row = dict(game=str(f.paths.exe), pid=123, created=10000, seconds=300, bufferMs=500)
        for key, value in (("pid", False), ("game", sys.executable), ("created", 0), ("bufferMs", 1001)):
            with self.assertRaises(ValueError):
                iso._config(row | {key: value})

    @unittest.skipUnless(sys.platform == "win32", "Windows backend")
    def test_ctypes_rejects_creation_mismatch(self):
        import importlib.util
        spec = importlib.util.spec_from_file_location("private_loopback", Path(__file__).with_name("process_loopback.py"))
        backend = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(backend)
        def query(proc, created, *rest):
            created._obj.value = 10000
            return True
        with patch.object(backend.kernel, "GetProcessTimes", side_effect=query):
            backend.verify_creation(1, 10000)
            with self.assertRaisesRegex(RuntimeError, "creation time"):
                backend.verify_creation(1, 10001)
