"""Regression fixtures for assisted landing-site timing. No game installation required."""

from __future__ import annotations

import unittest

from landing_timing import associate, calls, elapsed, parse

BASE = (
    "SEAF_SITE: lane=wave squad=1 rc=0 valid=1 probes=4 miss=1 bad=1 near=1 hit=1 "
    "total_us=300202 search_us=200 probe_us=195 worst_us=170 worst_at=2 "
    "dispatch_us=300000 other_us=1"
)
BOUND = BASE + " first=4 turn=2 age_ms=250 version=2"
SLOW = "SEAF call-in: squad 1 took 300 ms (sent)"
DEFER = (
    "SEAF_SITE: lane=manual squad=2 rc=4 valid=1 probes=2 miss=2 bad=0 near=0 hit=0 "
    "total_us=3020 search_us=3000 probe_us=2995 worst_us=2950 worst_at=2 "
    "dispatch_us=0 other_us=20 first=0 turn=1 age_ms=0 version=3"
)


class LandingTiming(unittest.TestCase):
    def test_native_total_has_no_attribution(self) -> None:
        for revision in (18, 19):
            sites, totals = calls(["00:00:09.990 " + SLOW], revision, 0.0)
            rows = associate([dict(endSeconds=10.0, intervalMs=318.0, phase="3")], sites, totals)
            self.assertEqual(("total only", 0), (rows[0]["timing"], rows[0]["turn"]))
            self.assertFalse(sites)

    def test_measure_and_defer(self) -> None:
        for message, revision in ((BASE, 20), (BOUND, 21)):
            with self.subTest(revision=revision):
                row = parse(message, revision)
                self.assertEqual(("dispatch", 4, 170), (row["dominant"], row["probes"], row["worst_us"]))
        row = parse(DEFER, 21)
        self.assertEqual(("search", 4, 0), (row["dominant"], row["rc"], row["hit"]))

    def test_rounding_and_ambiguity(self) -> None:
        row = parse(BASE.replace("300202", "300203"), 20)
        self.assertEqual("dispatch", row["dominant"])
        mixed = BASE.replace("300000", "150000").replace("other_us=1", "other_us=150002")
        self.assertEqual("mixed", parse(mixed, 20)["dominant"])
        self.assertIsNone(parse(BASE.replace("valid=1", "valid=0"), 20)["dominant"])

    def test_reject_impossible_records(self) -> None:
        for source, before, after in (
            (BOUND, "squad=1", "squad=-1"),
            (BOUND, "turn=2", "turn=1"),
            (BOUND, "miss=1", "bad=1"),
            (BOUND, " version=2", ""),
            (BOUND, "hit=1", "hit=0"),
            (BOUND, "worst_us=170", "worst_us=196"),
            (BOUND, "probe_us=195", "probe_us=201"),
            (BOUND, "first=4", "first=5"),
            (BOUND, "valid=1", "valid=2"),
            (BOUND, "300202", "300204"),
            (BOUND, "300202", "300200"),
            (BOUND, "lane=wave", "lane=other"),
            (BOUND, "probes=4 miss=1", "probes=5 miss=2"),
            (BOUND, "turn=2", "turn=8"),
            (BOUND, "version=2", "version=18446744073709551616"),
            (DEFER, "rc=4", "rc=3"),
            (DEFER, "rc=4", "rc=0"),
            (DEFER, "worst_at=2", "worst_at=3"),
            (DEFER, "first=0 turn=1", "first=83 turn=22"),
            (DEFER, "rc=4", "rc=6"),
        ):
            with self.subTest(after=after), self.assertRaises(ValueError):
                parse(source.replace(before, after), 21)

    def test_clock_rollover(self) -> None:
        anchor = 86400 - 3
        self.assertAlmostEqual(-1.0, elapsed("23:59:56.000 control", anchor)[0])
        self.assertAlmostEqual(3.002, elapsed("00:00:00.002 control", anchor)[0])
        with self.assertRaises(ValueError):
            elapsed("24:00:00.100 control", anchor)

    def test_mandatory_clocks_and_pair_integrity(self) -> None:
        before = "00:00:10.000 " + BOUND
        after = "00:00:10.001 " + SLOW
        for seq in (
            [before],
            [after],
            [before, after, after],
            [before, after.replace("300", "420")],
            [before, after.replace("squad 1", "squad 2")],
            [before, after.replace("001", "200")],
            [before, after.replace("10.", "09.")],
            [BOUND],
            ["10:00:02.500 SEAF_SITE: "],
            [before, after.replace("sent", "search pending")],
        ):
            with self.subTest(lines=seq), self.assertRaises(ValueError):
                calls(seq, 21, 0.0)

    def test_control_and_candidate_formats_separate(self) -> None:
        for line, revision in ((BOUND, 20), (BOUND, 19), (BASE, 21), (DEFER, 20)):
            with self.subTest(revision=revision), self.assertRaises(ValueError):
                parse(line, revision)

    def test_gap_overlap_and_no_double_assignment(self) -> None:
        sites, totals = calls(["00:00:09.990 " + BASE, "00:00:09.990 " + SLOW], 20, 0)
        gap = dict(endSeconds=10.0, intervalMs=311.0, phase="3")
        next_gap = dict(endSeconds=11.0, intervalMs=311.0, phase="3")
        rows = associate([gap, next_gap], sites, totals)
        self.assertEqual(["dispatch", "unmatched"], [r["timing"] for r in rows])
        self.assertAlmostEqual(10.0, rows[0]["deltaMs"])
        self.assertEqual("ambiguous", associate([gap, gap], sites, totals)[0]["timing"])
        self.assertEqual("ambiguous", associate([gap], sites, totals * 2)[0]["timing"])
        late = dict(endSeconds=10.062, intervalMs=250.0, phase="3")
        self.assertEqual("unmatched", associate([late], sites, totals)[0]["timing"])
        with self.assertRaises(ValueError):
            associate([dict(gap, intervalMs=float("nan"))], sites, totals)

    def test_no_manufactured_pairs(self) -> None:
        self.assertEqual([], associate([], [], []))
        self.assertEqual(([], []), calls(["00:00:10.000 SEAF shuttle 3 called in"], 19, 0.0))


if __name__ == "__main__":
    unittest.main()
