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


if __name__ == "__main__":
    unittest.main()
