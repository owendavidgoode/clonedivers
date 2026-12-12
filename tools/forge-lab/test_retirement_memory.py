import unittest

from retirement_memory import MIB, PAGE_FIELDS, compare, summary


def readings(phase, end):
    return [dict(t=t, phase=phase, **{k: v * MIB for k, v in zip(PAGE_FIELDS,
            (100+t, 1500, 1000, 1024, 500, 210+t, 100, 50, 50))}) for t in range(0, end+1, 2)]


class Retirement(unittest.TestCase):
    def test_final_ten_seconds(self):
        rows = readings("active", 10)+readings("post", 300)
        post = summary(rows, "post")
        self.assertEqual(post["commit"], 395*MIB)
        self.assertEqual(post["kernelNonpaged"], 50*MIB)
        self.assertEqual(post["systemCache"], 505*MIB)

    def test_no_short_or_broken_endpoint(self):
        rows = readings("post", 300)
        for bad in (rows[:-1], rows[5:], rows[:20]+rows[23:], rows[::-1],
                    rows[:-1]+[rows[-1] | dict(commit=-1)]):
            with self.assertRaises(ValueError):
                summary(bad, "post")

    def test_no_cache_subtraction_or_approval(self):
        idle = summary(readings("idle", 30), "idle")
        post = summary(readings("post", 300), "post")
        result = compare(idle, post | {"kernelNonpaged": 700*MIB})
        self.assertEqual(result["deltaBytes"]["commit"], 280*MIB)
        self.assertFalse(result["commitOver512MiB"])
        self.assertTrue(result["nonpagedOver512MiB"])
        self.assertFalse(result["qualified"])
        self.assertFalse(compare(idle, idle | dict(commit=idle["commit"]+512*MIB))["commitOver512MiB"])
        with self.assertRaises(ValueError):
            compare(idle, post | dict(physical=0))


if __name__ == "__main__":
    unittest.main()
