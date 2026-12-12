from pathlib import Path
import json
import tempfile
import unittest

import numpy as np
from PIL import Image

import surface_exposure as exposure


class Exposure(unittest.TestCase):
    def test_foreground_white_not_single_channel_or_sky(self):
        image = np.zeros((10, 8, 3), np.uint8)
        image[:6] = 255
        self.assertFalse(exposure.measure(image)["flag"])
        image[6:, :, 0] = 255
        self.assertFalse(exposure.measure(image)["flag"])
        image[:] = 0
        image[4:] = 250
        row = exposure.measure(image)
        self.assertTrue(row["flag"])
        self.assertEqual((row["white"], row["topWhite"], row["bottomWhite"]), (.6, .2, 1))

    def test_intervening_clear_samples_reset_groups(self):
        def readings(pattern):
            return exposure.episodes([dict(utc=f"2026-12-12T06:30:0{i}+00:00", flag=bool(n), file=str(i))
                                      for i, n in enumerate(pattern)])
        a, b = readings([1, 0, 1, 1])
        self.assertIsNone(a["previous"])
        self.assertEqual((a["next"], a["spanSeconds"]), ("1", 0))
        self.assertIsNone(b["next"])
        self.assertEqual((b["previous"], b["spanSeconds"]), ("1", 1))
        self.assertEqual(readings([0, 0]), [])

    def test_field_capture_burst_excludes_debrief_and_rejects_drift(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            rows = []
            for i, kind in enumerate(("field", "series", "series", "field", "debrief"), start=1):
                path = root / f"journey-{i:04d}-{kind}.png"
                Image.new("RGB", (10, 10), "black" if kind == "field" else "white").save(path)
                capture = dict(frame=str(path), sha256=exposure.sha(path))
                event = dict(still=capture) if kind == "series" else dict(request="review.json", **capture)
                rows.append(dict(step=i, utc=f"2026-12-12T06:30:0{i}+00:00", **event))
            doc = root / "field.jsonl"

            def read(events):
                doc.write_text("\n".join(json.dumps(r) for r in events), encoding="utf-8")
                return exposure.field_observations(doc)

            found = read([rows[0], dict(step=1, reply={}), *rows[1:]])
            self.assertEqual((found["samples"], found["flagged"]), (4, 2))
            self.assertEqual(found["episodes"][0]["next"], "journey-0004-field.png")
            for broken in ([], [rows[4]], rows[:1] + rows[2:], rows + rows[:1],
                           [rows[0], dict(rows[1], utc=rows[0]["utc"])],
                           [dict(rows[0], frame="../journey-0001-field.png")],
                           [dict(rows[0], sha256="0" * 64)], [rows[0], dict(rows[1], still={})]):
                with self.assertRaises(ValueError):
                    read(broken)
            Image.new("RGB", (10, 10), "black").save(root / "journey-0002-series.png")
            with self.assertRaisesRegex(ValueError, "changed journey image"):
                read(rows)


    def test_independent_missions_and_duplicate_rejection(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            rows = []
            for i in (1, 2):
                file = f"mission{i:02d}-surface-0040.png"
                Image.new("RGB", (20, 20), "white").save(root/file)
                rows.append(json.dumps(dict(event="frame", file=file, utc="2026-12-12T06:30:00+00:00")))
            doc = root/"stages.jsonl"
            doc.write_text("\n".join(rows))
            self.assertEqual(len(exposure.observations(doc)), 2)
            doc.write_text("\n".join(rows+rows))
            with self.assertRaises(ValueError):
                exposure.observations(doc)


    def test_scene_binds_audio_process_qpc_case_and_ordered_frames(self):
        import wave
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            folder = root/"frames-22"
            folder.mkdir()
            (root/"input").mkdir()
            audio = root/"harness"/"audio"
            audio.mkdir(parents=True)
            session = dict(session="abc", pid=72, created=9, profile="clonedivers-armory",
                           run=str(audio.parent), hellforge_run=str(root/"logs"/"sessions"/"id"))
            (root/"session.json").write_text(json.dumps(session))
            case = dict(session=session, plan={"item": 22}, status="failed")
            op = root/"input"/"ordinary-case.json"
            op.write_text(json.dumps(case))
            wav = audio/"scene-22.wav"
            with wave.open(str(wav), "wb") as file:
                file.setparams((2, 2, 48000, 0, "NONE", ""))
                file.writeframes(b"\x0a\x00"*96000)
            game = str(root/"game"/"bin"/"helldivers2.exe")
            meta = dict(**session, scope="wasapi-process-tree", image=game, game=game, status="complete",
                        kind="continuous", captureId="3"*32, sha256=exposure.sha(wav), packets=100,
                        rate=48000, channels=2, frames=48000, requestedSeconds=1, startNs=10**9,
                        stopNs=2*10**9, gaps=[], timestampErrors=0, discontinuities=[])
            rows = []
            for i in range(2):
                path = folder/f"{i:04d}.png"
                Image.new("RGB", (10, 10), ["white", "black"][i]).save(path)
                rows.append(dict(session="abc", pid=72, file=path.name, sha256=exposure.sha(path),
                                 utc=f"2026-12-12T09:00:00.{i*4+1}+00:00",
                                 startNs=1_100_000_000+i*400_000_000, stopNs=1_130_000_000+i*400_000_000))

            def attempt(events=rows, **change):
                wav.with_suffix(".json").write_text(json.dumps(meta | change))
                log = folder/"frames.ndjson"
                log.write_text("\n".join(map(json.dumps, events)))
                return exposure.scene_observations(log)

            result = attempt()
            self.assertFalse(result["qualified"])
            self.assertEqual(result["operationStatus"], "failed")
            self.assertEqual(result["flagged"], 1)
            self.assertEqual(result["frames"][1]["startSeconds"], .5)
            self.assertEqual(result["frames"][1]["endSeconds"], .53)
            for change in (dict(captureId=""), dict(sha256="x"), dict(kind="triggered"), dict(evidence={}),
                           dict(stopNs=1_999_950_000), dict(gaps=[[1, 2]]), dict(pid=3), dict(status="failed")):
                with self.subTest(change=change), self.assertRaises(ValueError):
                    attempt(**change)
            for change in (dict(pid=11), dict(startNs=1_000_000_000), dict(stopNs=2_000_000_001),
                           dict(utc="2026-12-12T09:00:08+00:00"), dict(file="../0001.png"), dict(sha256="0")):
                with self.subTest(change=change), self.assertRaises(ValueError):
                    attempt([rows[0], rows[1] | change])
            for invalid in ([], rows[::-1], rows + [dict(failed="interrupted")]):
                with self.assertRaises(ValueError):
                    attempt(invalid)
            op.write_text(json.dumps(case | {"plan": {"item": 43}}))
            with self.assertRaises(ValueError):
                attempt()


if __name__ == "__main__":
    unittest.main()
