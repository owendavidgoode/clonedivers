"""Run with python -B tools/forge-lab/test_population_journal.py."""
import unittest
from population_journal import audit, windows


def batch(i, tag, b=0):
    return f"10:20:00.000 CHAOS_LEDGER: start={i} count=1 dropped=0 rows={tag},42,5,1,{i},a0,5,{b},1|"


def reset(n, births, lost=0):
    return (f"CHAOS_LEDGER_TOTAL: reason=reset seen={n+lost} sent={n} queued=0 dropped={lost} "
            f"highwater=512 births=0,{births},0 null_returns=0,0,0 alias={births} near=0 "
            "unlocated=0 unrelated_or_late=0")


class Journal(unittest.TestCase):
    def test_detail_limit_is_independent(self):
        lines = [batch(i, 'B') for i in range(150)]
        lines += ['CHAOS_TRACE_OVERFLOW: kind=0 limit=96', reset(150, 150)]
        a, b = audit(lines + lines)['segments']
        self.assertEqual(a, b)
        self.assertTrue(a['journal_complete'])
        self.assertEqual(a['callbacks']['alias'], 150)
        self.assertEqual(a['detail_overflows'], {'0': 1})

    def test_negative_controls(self):
        good = batch(0, 'B')
        for bad in ([good], [good, reset(1, 1, 5)], [good, reset(1, 0)],
                    [good[:-1], reset(1, 1)], [batch(1,'B'), reset(1, 1)],
                    [good, good, reset(2, 2)], [good, reset(1, 1).replace('queued=0', 'queued=2')]):
            self.assertFalse(audit(bad)['segments'][0]['journal_complete'])

    def test_split(self):
        lines = [batch(0, 'A'), batch(1, 'X'), batch(2, 'Q', 4), batch(3, 'B'),
                 'CHAOS_AIR_RESULT: requested=0 waiting=2 refused=8 selection_exhausted=8 done=8 queued=0',
                 reset(4, 1)]
        segment = audit(lines)['segments'][0]
        self.assertTrue(segment['journal_complete'])
        self.assertEqual(segment['candidates'], {'A_located': 1, 'X_located': 1})
        self.assertEqual(segment['air']['exhausted_zero_request_passes'], 1)
        self.assertEqual(segment['constructors']['Q_outpost'], 1)
        self.assertEqual(segment['births'], [0, 1, 0])

    def test_balance_requires_continuous_eligible_seconds(self):
        full = [(5, t, t, True, (20, 10, 10), (0, 1, 0)) for t in range(300)]
        self.assertTrue(windows(full)[0]['complete'])
        self.assertEqual(windows(full)[0]['observed_median_pct'], [50, 25, 25])
        partial = full[1:] + full[-1:]
        self.assertFalse(windows(partial)[0]['complete'])
        self.assertFalse(windows(full[1:] + [(5, 0, 0, True, (1, 2, 3), (0, 0, 0))])[0]['complete'])


if __name__ == '__main__':
    unittest.main()
