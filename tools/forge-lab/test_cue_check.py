"""In-memory cues and temporary PCM fixtures. No running game or audio hardware."""
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock
import wave

import numpy as np

import cue_check as cue


class CueEvidence(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.folder = self.root/"audio"
        self.folder.mkdir()
        self.rng = np.random.default_rng(265)
        self.args = SimpleNamespace(kind="relay", tones=[], launcher_dir=None, catalog=None,
                                    decoder=None, out=self.root/"check.json", replay=None, scene="quiet",
                                    pid=11, session="local", capture=None, negative=None)
        self.enterContext(mock.patch.object(cue.ev, "isolation", return_value=[]))
        self.references = self.enterContext(mock.patch.object(cue.ev, "references"))
        self.trigger = 6

    def fixture(self, label, at, seconds, item, item_type, inserts=()):
        path = self.folder/(label+".wav")
        tag = f"{at:032x}"
        dest = self.folder/tag
        dest.mkdir()
        x = self.rng.normal(0, 60, 48000*seconds)
        for t, template in inserts:
            i = round(t*48000)
            x[i:i+len(template)] += template
        with wave.open(str(path), "wb") as audio:
            audio.setparams((2, 2, 48000, 0, "NONE", "NONE"))
            audio.writeframes(np.column_stack((x, x)).astype("<i2").tobytes())
        start = at*10**9
        meta = dict(pid=11, session="local", run=str(self.root), hellforge_run="test", game="client",
                    scope=cue.recorder.SCOPE, status="complete", kind="triggered" if item else "continuous",
                    captureId=tag, image="client", packets=100, rate=48000, channels=2, frames=len(x),
                    startNs=start, stopNs=start+seconds*10**9, timestampErrors=0, discontinuities=[],
                    gaps=[], requestedSeconds=seconds, sha256=cue.recorder.identify(path))
        path.with_suffix(".json").write_text(json.dumps(meta))
        if item:
            for event, t in zip(("identity", "trigger", "effect", "stop"), (5, self.trigger, 6.2, 6.9)):
                ns = start+round(t*10**9)
                image = dest/(event+".png")
                image.write_bytes(b"stub")
                row = dict(event=event, item=item, itemType=item_type, pid=11, session="local", captureId=tag,
                           timeNs=ns, image=image.name, sha256=cue.recorder.identify(image), imageNs=ns+1)
                (dest/(event+".json")).write_text(json.dumps(row))
        return path

    def test_relay_and_personal(self):
        self.args.negative = self.fixture("personal", 1, 8, cue.PERSONAL, 43)
        a, b = (self.rng.normal(0, 800, 48000) for _ in range(2))
        label = cue.ev.EVENTS["relay"][0]
        self.references.return_value = dict(item=label, itemType=22), {18511614:a, 106073361:b}
        self.args.capture = self.fixture("relay", 12, 25, label, 22, [(7, a), (10, b), (14.011, b)])
        report = cue.analyze(self.args)
        self.assertEqual(report["control"], "personal pack")
        self.assertEqual(report["status"], "matched")
        self.assertFalse(report["summary"]["shutdownVerified"])
        self.args.negative = self.fixture("wrong", 42, 8, label, 22)
        with self.assertRaises(ValueError):
            cue.analyze(self.args)

    def test_hmg_and_overlap(self):
        self.args.kind = "hmg"
        self.args.negative = self.fixture("ambient", 1, 8, None, None)
        t = self.rng.normal(0, 800, 33024)
        label = cue.ev.EMPIRE_HMG
        self.references.return_value = dict(item=label, itemType=32), {7:t}
        self.args.capture = self.fixture("heavy", 12, 10, label, 32, [(6.1, t)])
        report = cue.analyze(self.args)
        self.assertEqual(report["status"], "matched")
        self.assertEqual(report["summary"]["strongestUnambiguous"], [7])
        self.assertEqual(len(report["summary"]["exploratoryOnsets"]), 1)
        self.args.negative = self.fixture("overlap", 10, 8, None, None)
        with self.assertRaises(ValueError):
            cue.analyze(self.args)
        self.args.negative = self.fixture("contaminated", 31, 8, None, None, [(1, t)])
        self.assertEqual(cue.analyze(self.args)["status"], "inconclusive")

    def test_core_comparison_cannot_bypass_separate_control(self):
        self.args.kind = "hmg"
        label = cue.ev.EMPIRE_HMG
        self.args.capture = self.fixture("item", 12, 10, label, 32)
        for n, at, item, item_type in (("overlap", 10, None, None), ("other", 25, label, 32)):
            self.args.negative = self.fixture(n, at, 8, item, item_type)
            with self.subTest(control=n), self.assertRaises(ValueError):
                cue.ev.observed(self.args, {}, dict(item=label, itemType=32))
        self.args.negative = self.fixture("failed", 34, 8, None, None)
        receipt = self.args.negative.with_suffix(".json")
        meta = json.loads(receipt.read_bytes())
        receipt.write_text(json.dumps(meta | {"callbackStatuses": [1]}))
        with self.assertRaisesRegex(ValueError, "Unbound"):
            cue.ev.observed(self.args, {}, dict(item=label, itemType=32))

    def test_cluster_rejects_tied_variants(self):
        rows = cue.cluster({1: [dict(seconds=4, ncc=.8)], 2: [dict(seconds=4.001, ncc=.78)]})
        self.assertEqual(len(rows), 1)
        self.assertTrue(rows[0]["ambiguous"])


if __name__ == "__main__":
    unittest.main()
