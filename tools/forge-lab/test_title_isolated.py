"""Synthetic isolated child only. No WASAPI activation or priority changes."""
import json
from pathlib import Path
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

import isolated_audio
import segmented_audio
import title_evidence as title


def _synthetic(pid, image, seconds, ring, meta, running, *, buffer_ms, created):
    if (seconds, buffer_ms, created) != (124, 500, 10000):
        raise RuntimeError("Unbound test reader")
    meta.update(pid=pid, image=image, created=created, startNs=time.perf_counter_ns(),
                streamOpenRequestedUtc=title.timestamp(), timestampErrors=0, trimmedFrames=0,
                gaps=[[0, 41000], [116*48000, 116*48000+480]], discontinuities=[],
                anomalies=[], deviceSteps=[], devicePosition=dict(otherSteps=0),
                reader=dict(capacityFrames=480, anomalyCount=0))
    for i in range(12001):
        ring.writeframesraw((b"\x30\x00\x41\x00" if i else b"\x10\x00\x20\x00")*480)
    while running():
        time.sleep(.003)


def _command():
    roots = [str(Path(__file__).resolve().parent), str(Path(title.recorder.__file__).resolve().parent),
             str(Path(title.recorder.__file__).resolve().parents[1])]
    code = (f"import sys; sys.path[:0]={roots!r}; import isolated_audio as a; "
            "import test_isolated_audio as fixture; import test_title_isolated as t; "
            "a._thread_api = fixture.FakeKernel; a._pipes(); a._worker(t._synthetic)")
    return [sys.executable, "-I", "-B", "-S", "-u", "-c", code]


class TitleReader(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.session = dict(game=str(self.root/"game/bin/helldivers2.exe"), session="film", pid=123,
                            run=str(self.root), hellforge_run=str(self.root/"logs/sessions/t"), created=10000)
        self.active = True
        self.trigger = threading.Event()
        self.enterContext(patch.object(title, "_state", side_effect=[None, self.session]))
        for module in (title, segmented_audio):
            self.enterContext(patch.object(module, "binding", return_value=self.session))
        self.enterContext(patch.object(title, "_shot", side_effect=self.shot))
        self.enterContext(patch.object(isolated_audio, "_command", _command))
        self.recorder = self.enterContext(patch.object(title.recorder, "capture"))
        self.enterContext(patch.object(title, "_now_ns", side_effect=self.clock))
        self.enterContext(patch.object(title, "Segments", side_effect=self.source))
        self.ring = None
        self.offset = 120
        self.probe = title.TitleProbe(None, lambda: self.active, label="startup", mode="commandos",
                                      isolated=True, boost_reader=True, note=lambda message: None)

    def source(self, *args, **kwargs):
        self.worker = segmented_audio.Segments(*args, **kwargs)
        self.ring = self.worker.ring
        return self.worker

    def clock(self):
        if self.ring and self.ring.frames:
            return self.ring.meta["startNs"] + self.offset*10**9
        return time.perf_counter_ns()

    def shot(self, pid, path):
        self.trigger.set()
        path.write_bytes(b"fixture")
        return dict(size=[16, 10])

    def run_probe(self):
        with self.probe as probe:
            probe.note("game running, pid 123")
            return probe.finish(self.session)

    def test_transfer_from_frame_zero_and_partial_receipt(self):
        import title_excerpt as ex
        result = self.run_probe()
        self.recorder.assert_not_called()
        self.assertEqual(result["status"], "partial")
        path = Path(result["capture"])
        meta = json.loads(path.with_suffix(".json").read_bytes())
        self.assertEqual(meta["frames"], 120*48000)
        self.assertEqual(meta["packets"], 12000)
        self.assertEqual(meta["trimmedFrames"], 0)
        self.assertEqual(path.read_bytes()[44:48], b"\x10\x00\x20\x00")
        receipt = ex.reader_receipt(self.session, result, meta)
        self.assertEqual(receipt["sourceReader"]["scheduling"]["applied"], 1)
        self.assertEqual(self.worker.ring.proc.returncode, 0)
        self.assertFalse((self.root/"audio/startup.wav").exists())
        for change in (dict(markerNs=meta["startNs"]+1), dict(fetchedNs=meta["stopNs"]-1),
                       dict(reader=meta["reader"] | {"boundCreated": 22}), dict(workerFrames=1),
                       dict(reader=meta["reader"] | {"scheduling": None}), dict(boostReader=False)):
            with self.assertRaises(ValueError):
                ex.reader_receipt(self.session, result, meta | change)
        t = dict(audioMatched=True, frameCoverage=True, intervalUnbroken=True, intervalCandidate=True,
                 startSec=20., stopSec=96.)
        self.assertEqual(ex.bounds(meta, t, 76*2000), (936000, 4632000))
        for extra in (dict(trimmedFrames=1), dict(gaps=[[950000, 950001]])):
            with self.assertRaises(ValueError):
                ex.bounds(meta | extra, t, 76*2000)

    def test_expired_transfer(self):
        self.offset = 124
        with self.assertRaises(TimeoutError):
            self.run_probe()
        self.assertFalse(list((self.root/"audio").iterdir()))

    def test_guard_stops_prime(self):
        with self.assertRaises(RuntimeError), self.probe as probe:
            probe.note("game running, pid 123")
            self.assertTrue(self.trigger.wait(2))
            self.active = False
            probe.finish(self.session)
        self.assertFalse(list((self.root/"audio").iterdir()))

    def test_explicit_opt_in_only(self):
        for kw in (dict(isolated=1), dict(boost_reader=True), dict(isolated=True, boost_reader=1)):
            with self.assertRaises(ValueError):
                title.TitleProbe(None, lambda: True, label="boot", mode="clonedivers", **kw)
