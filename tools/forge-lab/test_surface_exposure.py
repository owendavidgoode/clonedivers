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
