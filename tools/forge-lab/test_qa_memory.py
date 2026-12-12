import unittest

from qa_memory import GIB, Pressure, replay


class MemoryGuardTests(unittest.TestCase):
    def test_control_and_ramp(self):
        p = Pressure()
        for t in range(480):
            self.assertIsNone(p.feed(t, (34 + t%2)*GIB, 10*GIB))
        for t in range(480, 482):
            self.assertIsNone(p.feed(t, (35+t-480)*GIB, 9*GIB))
        self.assertEqual(p.feed(482, 37*GIB), "rapid-private-growth")
        self.assertEqual(p.feed(490, 21*GIB), "rapid-private-growth")

    def test_absolute_and_system(self):
        self.assertEqual(Pressure().feed(0, 43*GIB), "qa-private-limit")
        self.assertEqual(Pressure().feed(0, 34*GIB, 5*GIB), "host-commit-reserve")
        self.assertIsNone(Pressure().feed(0, 2*GIB, 5*GIB))
        self.assertIsNone(Pressure().feed(0, 27*GIB, 6*GIB))

    def test_stale_and_startup_samples(self):
        p = Pressure()
        self.assertIsNone(p.feed(0, 22*GIB))
        self.assertIsNone(p.feed(6, 38*GIB))
        self.assertIsNone(p.feed(90, 41*GIB))
        with self.assertRaises(ValueError):
            p.feed(90, 42*GIB)
        with self.assertRaises(ValueError):
            p.feed(91, 0)

    def test_evidence_is_not_a_soak(self):
        rows = [dict(pid=5, utc=f"2026-12-12T04:55:0{i}Z", privateBytes=32*GIB) for i in range(4)]
        self.assertFalse(replay(rows)["qualified"])
        rows[-1]["pid"] = 6
        with self.assertRaises(ValueError):
            replay(rows)
        with self.assertRaises(ValueError):
            replay([])


if __name__ == "__main__":
    unittest.main()
