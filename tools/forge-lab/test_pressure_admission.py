"""Synthetic records with known authored capacity margins and exact batch boundaries."""

from __future__ import annotations

import unittest

from pressure_admission import assess

STAMP = "01:02:03.004 "
SUMMARY = (
    "CHAOS_PRESSURE: epoch=7 batch=0 lane=1 f=1 start=30.000 end=60.050 close=0 lost=0 overflow=0 "
    "calls=7 kind=2,0,1,0,2,2 invalid=0,0,0,0,0,0 bind=2,0,0,0,1 ties=1 positive=2 dry=1 "
    "common=2,1,0 need=2,2,0 cargo=3,2,11"
)
S1 = (
    "CHAOS_PRESSURE_POINT: epoch=7 batch=0 lane=1 f=1 i=2 age=31.000 need=20 room=19 "
    "load=1,1,6,0 margin=19,800,656,18000,89 cap=660 walk=516 queue=13 tracker=6 promised=19 "
    "alias=200,4,100,104 other=2,0 freight=0,0 ships=0,0,0 weight=106,106,106"
)
S2 = (
    "CHAOS_PRESSURE_POINT: epoch=7 batch=0 lane=1 f=1 i=5 age=56.100 need=40 room=39 "
    "load=2,2,12,0 margin=39,770,601,17890,39 cap=660 walk=494 queue=6 tracker=0 promised=6 "
    "alias=200,4,101,103 other=4,1 freight=1,6 ships=1,0,0 weight=121,123,121"
)
SEAL = "CHAOS_PRESSURE_SEAL: epoch=7 batch=0 mask=16 points=2"
END = "CHAOS_PRESSURE_END: epoch=7 batches=1 lost=0 handoff=0 age=61.125 ships=0,1,0"
SELECT = (
    "CHAOS_PRESSURE: epoch=7 batch=0 lane=0 f=0 start=30.000 end=60.050 close=0 lost=0 overflow=0 "
    "calls=6 kind=2,1,0,1,0,2 invalid=0,0,1,0,0,0 bind=0,0,0,0,0 ties=0 positive=0 dry=0 "
    "common=0,0,0 need=0,0,2 cargo=0,0,0"
)
ROWS = [STAMP + line for line in (SUMMARY, S1, S2, SEAL, END)]


class ReadPressure(unittest.TestCase):
    def test_independent_receipts(self) -> None:
        from pressure_admission import journal

        data = assess(ROWS)
        page = (
            STAMP
            + "CHAOS_LEDGER: start=0 count=2 dropped=0 rows=T,31500,7,1,11,0,1,6,1|T,31999,7,1,12,0,2,5,0"
        )
        finish = (
            STAMP
            + "CHAOS_LEDGER_TOTAL: reason=reset seen=2 sent=2 queued=0 dropped=0 open=0 ledger_version=2"
        )
        matched = journal([page, finish], data)["7"]["transports"]["Squids"]
        self.assertTrue(matched["amountsMatch"])
        self.assertFalse(matched["balanced"])
        self.assertEqual((3, 2, 1), (matched["gateHulls"], matched["issuedHulls"], matched["bound"]))
        changed = journal([page.replace("2,5,0", "2,4,0"), finish], data)["7"]["transports"]["Squids"]
        self.assertFalse(changed["balanced"])
        self.assertEqual(1, changed["gapSeats"])
        dup = journal([page.replace("2,5,0", "1,5,0"), finish], data)["7"]["transports"]["Squids"]
        self.assertFalse(dup["balanced"])
        for seq in (
            [page],
            [finish],
            [page, page, finish],
            [page.replace("dropped=0", "dropped=1"), finish],
            [page.replace("count=2", "count=3"), finish],
            [page, finish.replace("open=0", "open=1")],
            [page.replace("31999,7", "31999,10"), finish],
        ):
            with self.assertRaises(ValueError):
                journal(seq, data)

    def test_recorded_examples_constrain_all_totals(self) -> None:
        changes = (
            (0, "need=2,2,0", "need=0,0,4"),
            (0, "dry=1", "dry=2"),
            (0, "common=2,1,0", "common=0,0,0"),
            (0, "common=2,1,0", "common=2,2,0"),
            (0, "common=2,1,0", "common=2,0,0"),
            (0, "common=2,1,0", "common=2,1,1"),
            (0, "positive=2", "positive=1"),
            (0, "bind=2,0,0,0,1 ties=1", "bind=2,0,0,0,0 ties=0"),
            (0, "bind=2,0,0,0,1 ties=1", "bind=2,0,1,0,1 ties=2"),
            (-1, "ships=0,1,0", "ships=2,2,0"),
            (-1, "ships=0,1,0", "ships=0,3,0"),
        )
        for i, old, new in changes:
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                lines = ROWS[:]
                self.assertIn(old, lines[i])
                lines[i] = lines[i].replace(old, new)
                assess(lines)

    def test_unseen_denials_are_possible_only_between_examples(self) -> None:
        more = ROWS[:]
        more[0] = (
            more[0]
            .replace("calls=7", "calls=8")
            .replace("0,2,2 invalid", "0,3,2 invalid")
            .replace("need=2,2,0", "need=2,2,1")
            .replace("bind=2,0,0,0,1", "bind=2,1,0,0,1")
        )
        self.assertEqual(3, assess(more)[7]["totals"]["transport"]["Squids"]["decisions"]["denied"])
        for index in (3, 2):
            copy = more[:]
            copy[2] = copy[2].replace("i=5", f"i={index}")
            with self.assertRaises(ValueError):
                assess(copy)

    def test_identification_separate_from_sum(self) -> None:
        from pressure_admission import journal

        start = STAMP + "CHAOS_LEDGER: start=0 count=2 dropped=0 rows=T,31500,7,1,11,0,1,6,1|"
        finish = (
            STAMP
            + "CHAOS_LEDGER_TOTAL: reason=reset seen=2 sent=2 queued=0 dropped=0 open=0 ledger_version=2"
        )
        for actor, flag, expected in (
            (12, 1, True),
            (0, 1, False),
            (0xFFFFFFFF, 1, False),
            (11, 1, False),
            (12, 0, False),
        ):
            with self.subTest(actor=actor, bound=flag):
                page = start + f"T,31999,7,1,{actor},0,2,5,{flag}"
                review = journal([page, finish], assess(ROWS))["7"]["transports"]["Squids"]
                self.assertTrue(review["amountsMatch"])
                self.assertEqual(expected, review["balanced"])
                self.assertEqual(1 + flag, review["bound"])
                self.assertEqual(2 if actor == 11 else 0, review["repeatedActorRows"])
                self.assertEqual(int(actor in (0, 0xFFFFFFFF)), review["missingActors"])

    def test_reversed_unknown_or_unclosed_receipts(self) -> None:
        from pressure_admission import journal

        record = (
            STAMP
            + "CHAOS_LEDGER: start=0 count=2 dropped=0 rows=T,31500,7,1,11,0,1,6,1|T,31999,7,1,12,0,2,5,1"
        )
        end = (
            STAMP
            + "CHAOS_LEDGER_TOTAL: reason=reset seen=2 sent=2 queued=0 dropped=0 open=0 ledger_version=2"
        )
        trial = assess(ROWS)
        self.assertEqual(journal([record + "|", end], trial)["7"]["journalRows"], 2)
        for page in (
            record.replace("31999", "31499"),
            record.replace("31999", "4294967295"),
            record.replace("T,31999", "?,31999"),
            record.replace("T,31999", "VV,31999"),
            record.replace("12,0,2", "12,GG,2"),
            record + "||",
            record.replace("0,2,5,1", "0,0,5,1"),
        ):
            with self.subTest(record=page), self.assertRaises(ValueError):
                journal([page, end], trial)
        for header in (
            end + " seen=2",
            end.replace("version=2", "version=1"),
            end.replace(" ledger_version=2", ""),
            end.replace(" queued=0", ""),
        ):
            with self.subTest(header=header), self.assertRaises(ValueError):
                journal([record, header], trial)
        with self.assertRaises(ValueError):
            journal([record, end, end], trial)
        trial[10] = trial[7]
        with self.assertRaises(ValueError):
            journal([record.replace(",7,", ",10,"), end, record, end], trial)

    def test_previous_commitment_bounds_against_exhaustive_allocations(self) -> None:
        from pressure_admission import retained_limits
        from itertools import product

        for old0, old1, now0, now1, vis0, vis1 in product(range(4), repeat=6):
            before = old0 + old1
            current = now0 + now1
            unseen = max(old0 + now0 - vis0, 0) + max(old1 + now1 - vis1, 0)
            alone = max(now0 - vis0, 0) + max(now1 - vis1, 0)
            example = dict(
                need=20, alias=[0, before + current, vis0 + vis1, unseen], margin=[18, 80, 80, 80, 80]
            )
            result = retained_limits(example, before)
            self.assertLessEqual(result["bounds"][0], unseen - alone)
            self.assertGreaterEqual(result["bounds"][1], unseen - alone)
            if result["assessment"] == "sufficient contribution":
                self.assertGreaterEqual(unseen - alone, 2)
            if result["assessment"] == "insufficient contribution":
                self.assertLess(unseen - alone, 2)

    def test_sparse_visible_allocation(self) -> None:
        from pressure_admission import retained_limits

        p = dict(need=20, margin=[15, 70, 80, 90, 92], alias=[0, 10, 100, 7])
        self.assertEqual([5, 7], retained_limits(p, 8)["bounds"])
        self.assertEqual("sufficient contribution", retained_limits(p, 8)["assessment"])
        self.assertEqual([2, 7], retained_limits(dict(p, alias=[3, 10, 100, 7]), 8)["bounds"])

    def test_remaining_rejections_must_be_realisable(self) -> None:
        # Two extra denials. Each has one minimum and neither has aliases.
        more = ROWS[:]
        more[0] = (
            more[0]
            .replace("calls=7", "calls=9")
            .replace("0,2,2 invalid", "0,4,2 invalid")
            .replace("need=2,2,0", "need=2,2,2")
            .replace("bind=2,0,0,0,1", "bind=4,0,0,0,1")
            .replace("dry=1", "dry=3")
        )
        self.assertEqual(4, assess(more)[7]["totals"]["transport"]["Squids"]["decisions"]["denied"])
        for key, value in (
            ("bind=4,0,0,0,1 ties=1", "bind=4,2,0,0,1 ties=2"),
            ("common=2,1,0", "common=2,2,0"),
            ("common=2,1,0", "common=2,1,1"),
        ):
            self.assertIn(key, more[0])
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                assess([more[0].replace(key, value), *more[1:]])
        valid = more[0].replace("bind=4,0,0,0,1 ties=1", "bind=4,1,0,0,1 ties=2")
        assess([valid, *more[1:]])

    def test_transport_state_must_permit_request(self) -> None:
        for trial in (
            S2.replace("ships=1,0,0", "ships=0,1,0"),
            S2.replace("ships=1,0,0", "ships=0,0,1"),
            S2.replace("freight=1,6", "freight=1,0")
            .replace("121,123,121", "109,111,109")
            .replace("494", "506"),
            S2.replace("freight=1,6", "freight=2,6")
            .replace("121,123,121", "121,125,121")
            .replace("1,0,0 weight", "2,0,0 weight"),
        ):
            with self.subTest(row=trial), self.assertRaises(ValueError):
                assess(ROWS[:2] + [STAMP + trial] + ROWS[3:])
        with self.assertRaises(ValueError):
            assess([s.replace(" f=1 ", " f=2 ").replace("mask=16", "mask=32") for s in ROWS])
        with self.assertRaises(ValueError):
            assess(ROWS[:-1] + [ROWS[-1].replace("0,1,0", "0,0,1")])

    def test_other_limits_and_missing_baseline(self) -> None:
        from pressure_admission import retained_limits

        sample = dict(need=40, margin=[33, 880, 770, 9000, 12], alias=[50, 200, 60, 190])
        self.assertIsNone(retained_limits(sample, None)["bounds"])
        self.assertEqual("other limit", retained_limits(sample, 180)["assessment"])
        with self.assertRaises(ValueError):
            retained_limits(sample, 201)
        with self.assertRaises(ValueError):
            retained_limits(dict(sample, margin=[41, 41, 41, 41, 41]), 180)

    def test_epoch_evidence_and_missing_boundary(self) -> None:
        from pressure_admission import retained_exposure

        # Synthetic epochs with carried known references and separate new pending work.
        init = STAMP + "CHAOS_INIT: version=0.5.74 build=25480438 sdk=20 preset=clone-wars"
        line = (
            STAMP + "CHAOS_OWNED_ALIAS_BOUNDARY: pending=1,0,2 known=1,2,0 carry=capacity_only "
            "current_planning=reset no_cancellation_claim=1 closing_epoch=7 detached=1 "
            "process_stale_births=1 process_stale_health=0 process_stale_kills=0"
        )
        later = [s.replace("epoch=7", "epoch=10") for s in ROWS]
        epochs = assess(ROWS + later)
        next_line = line.replace("epoch=7", "epoch=10")
        middle = line.replace("epoch=7", "epoch=8")
        runs = retained_exposure([init, *ROWS, line, middle, *later, next_line], epochs)
        self.assertIsNone(runs["7"]["priorKnown"])
        self.assertEqual(3, runs["10"]["priorKnown"])
        self.assertEqual([0, 3], runs["10"]["examples"][0]["bounds"])
        self.assertIsNone(retained_exposure([init, *ROWS, *later, next_line], epochs)["10"]["priorKnown"])
        for rows in (
            [init, *ROWS, line, line, *later, next_line],
            [init, *ROWS, next_line, *later, line],
            [init, *ROWS, line.replace("known=1", "known=613"), *later, next_line],
            [init, *ROWS, line.replace("known=1", "known=10"), *later, next_line],
            [init, *ROWS, line, *later, next_line.replace("known=1", "known=0")],
            [init, *ROWS, line.replace("detached=1", "detached=0"), *later, next_line],
            [init.replace(".74", ".70"), *ROWS, line, *later, next_line],
            [init, *ROWS, line, *later, next_line, STAMP + "CHAOS_HOST_MIGRATION: old=1"],
            [*ROWS, init, line, *later, next_line],
            [init, line, *ROWS, *later, next_line],
            [init, *ROWS, *later, line, next_line],
            [init, *ROWS, later[0], line, *later[1:], next_line],
            [init, *ROWS, line, middle.replace("known=1", "known=0"), *later, next_line],
            [init, *ROWS, line, middle, middle, *later, next_line],
            [init, *ROWS, line, next_line],
            [
                init,
                *ROWS,
                line,
                *later,
                next_line,
                line.replace("epoch=7", "epoch=11").replace("known=1", "known=0"),
            ],
        ):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                retained_exposure(rows, epochs)

    def test_correct_ledger(self) -> None:
        a = assess(ROWS)[7]
        y = a["totals"]["transport"]["Squids"]
        self.assertEqual(y["calls"], 7)
        self.assertEqual(y["minimum"], {"walk": 2, "descriptors": 0, "roster": 0, "lifetime": 0, "family": 1})
        self.assertEqual(y["decisions"]["hull"], 1)
        self.assertEqual(y["decisions"]["denied"], 2)
        self.assertEqual(y["cargo"], [3, 2, 11])
        self.assertEqual(y["noCargo"], 1)
        self.assertEqual(a["batches"][0]["examples"][1]["age"], 56100)

    def test_two_channels(self) -> None:
        trials = ROWS[:3] + [STAMP + SELECT, STAMP + SEAL.replace("16", "17"), ROWS[4]]
        totals = assess(trials)[7]["totals"]
        self.assertEqual(totals["selection"]["Bots"]["decisions"]["reserve"], 1)
        self.assertEqual(totals["selection"]["Bots"]["decisions"]["unknown"], 1)
        self.assertEqual(totals["transport"]["Squids"]["calls"], 7)
        with self.assertRaises(ValueError):
            assess(ROWS[:3] + trials[4:])

    def test_epochs_not_merged(self) -> None:
        data = ROWS + ["unrelated"] + [s.replace("epoch=7", "epoch=10") for s in ROWS]
        self.assertEqual(list(assess(data)), [7, 10])
        with self.assertRaises(ValueError):
            assess(ROWS + ROWS)

    def test_two_distinct_batches(self) -> None:
        next_batch = [
            s.replace("batch=0", "batch=1")
            .replace("close=0", "close=1")
            .replace("30.000", "63.000")
            .replace("60.050", "93.050")
            .replace("31.000", "64.000")
            .replace("56.100", "89.100")
            for s in ROWS[:-1]
        ]
        finish = ROWS[-1].replace("batches=1", "batches=2").replace("61.125", "93.050")
        x = assess(ROWS[:-1] + next_batch + [finish])
        self.assertEqual(x[7]["totals"]["transport"]["Squids"]["calls"], 14)
        next_batch[0] = next_batch[0].replace("63.000", "60.000")
        with self.assertRaises(ValueError):
            assess(ROWS[:-1] + next_batch + [finish])

    def test_truncations_and_replays(self) -> None:
        for i in range(len(ROWS)):
            with self.subTest(i=i), self.assertRaises(ValueError):
                assess(ROWS[:i] + ROWS[i + 1 :])
            with self.subTest(i=i), self.assertRaises(ValueError):
                assess(ROWS[:i] + [ROWS[i]] + ROWS[i:])
        for data in ([], ROWS[::-1], ROWS[:-1] + [ROWS[-1].replace("epoch=7", "epoch=13")]):
            with self.assertRaises(ValueError):
                assess(data)

    def test_tampered_terms(self) -> None:
        replacements = (
            (0, "calls=7", "calls=8"),
            (0, "ties=1", "ties=2"),
            (0, "dry=1", "dry=0"),
            (0, "common=2,1,0", "common=2,1,2"),
            (0, "need=2,2,0", "need=2,1,0"),
            (0, "cargo=3,2,11", "cargo=3,2,13"),
            (0, "overflow=0", "overflow=1"),
            (0, "lost=0", "lost=1"),
            (0, "positive=2", "positive=0"),
            (0, "close=0", "close=2"),
            (0, "calls=7", "calls=4294967296"),
            (0, "calls=7", "f=7"),
            (0, "epoch=7", "epoch=-1"),
            (1, "need=20", "need=21"),
            (1, "walk=516", "walk=517"),
            (1, "promised=19", "promised=18"),
            (1, "margin=19", "margin=18"),
            (1, "weight=106,106,106", "weight=106,106,105"),
            (1, "age=31.000", "age=NaN"),
            (1, "room=19", "room=20"),
            (1, "100,104", "100,103"),
            (1, "i=2", "i=5"),
            (1, "lane=1", "lane=0"),
            (1, "age=31.000", "age=26.000"),
            (2, "freight=1,6", "freight=0,6"),
            (2, "1,0,0 weight", "0,0,0 weight"),
            (2, "39,770", "39,0"),
            (2, "lane=1", "lane=2"),
            (2, "load=2", "load=1"),
            (2, "121,123,121", "121,121,121"),
            (2, "age=56.100", "age=61.000"),
            (3, "mask=16", "mask=17"),
            (3, "points=2", "points=3"),
            (4, "handoff=0", "handoff=1"),
            (4, "lost=0", "lost=1"),
            (4, "age=61.125", "age=55.000"),
            (4, "batches=1", "batches=2"),
        )
        for i, old, new in replacements:
            lines = ROWS[:]
            self.assertIn(old, lines[i])
            lines[i] = lines[i].replace(old, new)
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                assess(lines)

    def test_zero_issued_without_a_gate_call(self) -> None:
        good = [STAMP + SELECT, STAMP + SEAL.replace("mask=16 points=2", "mask=1 points=0"), ROWS[-1]]
        self.assertFalse(assess(good)[7]["totals"]["transport"])
        with self.assertRaises(ValueError):
            assess([good[0].replace("cargo=0,0,0", "cargo=1,0,0"), *good[1:]])


if __name__ == "__main__":
    unittest.main()
