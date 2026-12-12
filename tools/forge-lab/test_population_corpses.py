"""Run with python -B tools/forge-lab/test_population_corpses.py."""
import unittest
from population_corpses import audit


class TestQueue(unittest.TestCase):
    lines = [
        'CC_LEDGER: epoch=1 start=0 count=3 dropped=0 rows='
        'X,80000,1005,44990,123,1,13136,20000,0,0|'
        'P,80000,1205,44990,123,2,23,20000,0,0|'
        'U,95003,1205,44990,123,2,15005,20000,0,0|',
        'CC_LEDGER: epoch=1 start=3 count=1 dropped=0 rows=R,99000,2,3,abc,2,20001,20000,0,27|',
        'CC_LEDGER_TOTAL: epoch=1 closed=1 seen=4 sent=4 pending=0 dropped=0 requests=1 unseen=1'
    ]

    def test_observations(self):
        result = audit(self.lines)['epochs'][0]
        self.assertTrue(result['queue_log_complete'])
        self.assertEqual(result['absent_health'],1)
        self.assertEqual(result['requests_below_logged_delay'],0)
        self.assertEqual(result['unrequested_unseen_below_delay'],1)
        self.assertEqual(result['adjacent_same_resource_candidates'][0]['combined_observed_ms'],28139)

    def test_no_join_on_mismatched_hash(self):
        result = audit([self.lines[0].replace('1005,44990,123','1005,44990,124'),*self.lines[1:]])
        self.assertEqual(result['epochs'][0]['adjacent_same_resource_candidates'],[])

    def test_invalid(self):
        for lines in [self.lines[:-1],self.lines[1:],self.lines+self.lines,
                      [self.lines[0][:-1],*self.lines[1:]],
                      [*self.lines[:2],self.lines[2].replace('dropped=0','dropped=1')]]:
            self.assertFalse(audit(lines)['epochs'][0]['queue_log_complete'])

    def test_legacy(self):
        result = audit(['CC_REMOVE_REQUEST: seq=1 entity=1 unit=2 resource=04 native_phase=2 '
                        'factory_time=25.0 queue_age=20.005 requested=1 health=observed_terminal'])['epochs'][0]
        self.assertEqual(result['terminal_health'],1)
        self.assertFalse(result['queue_log_complete'])
        self.assertEqual(result['no_delay_logged'],1)


if __name__=='__main__':
    unittest.main()
