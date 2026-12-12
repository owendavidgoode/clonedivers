import unittest
from population_incidents_v1 import classify, cutoff, delta, seconds, window


class Timing(unittest.TestCase):
    def test_stall_and_first_fault(self):
        stall=['00:00:03.200 MAIN_THREAD_STALL_SAMPLE: gap_ms=3400 state=4']
        ts,reason=cutoff({'faults':[]},stall)
        self.assertEqual('stall',reason)
        self.assertEqual(1.8,delta(ts,seconds('23:59:58.000')))
        self.assertEqual((2.0,'fault'),cutoff({'faults':[['00:00:02.000'],['00:00:03.000']]},stall))
        with self.assertRaises(ValueError):
            cutoff({'faults':[]},stall*2)

    def test_exact_windows(self):
        records=[(-1,'alias',1),(0,'alias',1),(2,'live',{'walking_ai':80}),
                 (4,'live',{'walking_ai':91}),(120,'alias',1)]
        report=window(records,0,120)
        self.assertEqual(report['counts']['alias'],1)
        self.assertEqual(report['median']['walking_ai'],85.5)
        self.assertEqual(report['peak']['walking_ai'],91)
        self.assertIsNone(window(records,5,120)['median'])

    def test_cull_signal_only(self):
        for gap,want in [(0.374,1),(1.001,0)]:
            report=window([(1,'cull',1),(1+gap,'sixSeats',1)],0,10)
            self.assertEqual(report['counts']['cullWithin1sBeforeSixSeats'],want)

    def test_logged_not_inferred(self):
        self.assertEqual(dict(classify('explosions: type 118 x9, the first at (0,0,0)')),
                         {'explosions':9,'type118':9})
        self.assertEqual(dict(classify('CHAOS_SENSOR_NODE: installed=1')), {})
        info=dict(classify('CHAOS_SENSOR_NODE: corrected=1 resource=bc242702fb46b7e7 action=root'))
        self.assertEqual(info,{'sensor':1,'voxCorrection':1})
        self.assertFalse(dict(classify('CHAOS_INIT: copyOf bc242702fb46b7e7')))
