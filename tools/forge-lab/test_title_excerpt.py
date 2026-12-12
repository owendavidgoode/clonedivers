"""Synthetic, offline title excerpt controls. No real endpoint, game or media."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock
import wave

import title_excerpt as ex


class Excerpts(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.native = self.root/"logs/sessions/one"
        self.session = dict(pid=5, session="test", run=str(self.root), hellforge_run=str(self.native),
                            profile="clonedivers-armory")
        self.game = str(self.root/"game/bin/helldivers2.exe")
        self.audio = self.root/"audio"
        self.audio.mkdir()
        self.data = bytes(4*1000)+b"\x2e\x00"*(8*48000-2000)
        self.result = dict(startSec=1., stopSec=3., audioMatched=True, frameCoverage=True,
                           intervalUnbroken=True, intervalCandidate=True)
        self.meta = dict(self.session, frames=4*48000, requestedSeconds=4, rate=48000, channels=2, packets=400,
                         scope=ex.recorder.SCOPE, game=self.game, image=self.game, captureId="a"*32,
                         status="partial", gaps=[[0, 1000], [170000, 175000]], continuityError="Missing capture interval",
                         discontinuities=[], timestampErrors=0, trimmedFrames=0, shots=[1], startNs=1, stopNs=4000000001)
        self.selection = dict(mode="empire", texture="full", options={}, catalogSha256="sha")
        self.enterContext(mock.patch.object(ex.check, "reference", return_value=(dict(selection=self.selection), range(4000))))
        self.enterContext(mock.patch.object(ex.check, "compare", return_value=self.result))
        self.save("session.json", self.session)
        self.save("clonedivers-export.json", dict(Selection=dict(Files=[])))
        self.save("before.json", dict(pack=dict(mode="empire", texture="full", options={}, manifest="sha", files=[])))

    def save(self, name, value):
        (self.root/name).write_text(json.dumps(value))

    def receipt(self):
        path = self.audio / ("test.partial.wav" if self.meta["status"] == "partial" else "test.wav")
        with wave.open(str(path), "wb") as fp:
            fp.setparams((2, 2, 48000, 0, "NONE", "NONE"))
            fp.writeframes(self.data)
        self.meta["sha256"] = ex.recorder.identify(path)
        self.save(path.with_suffix(".json"), self.meta)
        self.save("title.json", dict(capture=str(path), frameCount=1, runtimeAccepted=False,
                  capturedSeconds=4, **{k:self.meta[k] for k in ("status","gaps","continuityError","discontinuities")}))
        return ex.receipt(self.root, None, self.root)

    def test_complete_source(self):
        self.meta.update(status="complete", gaps=[], continuityError=None)
        record, data = self.receipt()
        self.assertEqual(record["sourceStatus"], "complete")
        self.assertEqual((record["firstFrame"], record["endFrameExclusive"]), (24000,168000))
        self.assertEqual(data, self.data[4*24000:4*168000])

    def test_partial_source_never_promoted(self):
        self.meta.update(gaps=[[0,24000],[168000,192000]])
        record, data = self.receipt()
        self.assertEqual(record["sourceStatus"], "partial")
        self.assertFalse(record["fullSessionAccepted"])
        self.assertFalse(record["runtimeAccepted"])
        self.assertEqual(len(data), 144000*4)

    def test_one_frame_overlap_at_either_margin(self):
        for gap in ([23999,24001],[167999,168001],[48000,48001]):
            self.meta.update(gaps=[gap])
            with self.assertRaises(ValueError):
                self.receipt()

    def test_wrong_source_or_timing(self):
        for change in (dict(pid=6), dict(game="other"), dict(image="other"), dict(scope="other"),
                       dict(packets=0), dict(timestampErrors=1), dict(discontinuities=[167999]),
                       dict(trimmedFrames=1), dict(callbackErrors=["fault"])):
            with self.subTest(change=change), mock.patch.dict(self.meta, change), self.assertRaises(ValueError):
                self.receipt()

    def test_missing_bookends(self):
        self.result["frameCoverage"] = False
        with self.assertRaises(ValueError):
            self.receipt()

    def test_verify_original_excerpts_and_metadata(self):
        record, data = self.receipt()
        path = self.root/"excerpt.wav"
        with wave.open(str(path), "wb") as fp:
            fp.setparams((2, 2, 48000, 0, "NONE", "NONE"))
            fp.writeframes(data)
        self.save("excerpt.json", dict(record, measured=ex.recorder.audio_metrics(path)))
        ex.verify(self.root, record, data)
        self.meta["extra"] = "modified"
        changed, _ = self.receipt()
        with self.assertRaises(ValueError):
            ex.verify(self.root, changed, data)
        with path.open("r+b") as fp:
            fp.seek(-1, 2)
            fp.write(b"\x01")
        with self.assertRaises(ValueError):
            ex.verify(self.root, record, data)


if __name__ == "__main__":
    unittest.main()
