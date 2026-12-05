import unittest
from datetime import UTC, date, datetime, timedelta
from audit35_living_population import audit, bounds

START = datetime(2026, 12, 5, tzinfo=UTC)


def census(seconds, live=(10, 10, 80), dead=(0, 0, 0), unknown=(0, 0, 0), health=True):
    stamp = (START+timedelta(seconds=seconds)).strftime('%H:%M:%S.%f')[:12]
    raw = [live[i]+dead[i]+unknown[i] for i in range(3)]
    result = f'{stamp} CHAOS_POPULATION_TARGET: native=Bugs bots={raw[0]} squids={raw[1]} bugs={raw[2]}\n'
    if health:
        triple = lambda values: ','.join(map(str, values))
        result += f'{stamp} CHAOS_POPULATION_HEALTH: raw={triple(raw)} known_live={triple(live)} known_dead={triple(dead)} unknown={triple(unknown)} selection_possible={triple([live[i]+unknown[i] for i in range(3)])}\n'
    return result


class AuditTests(unittest.TestCase):
    def run_log(self, lines, start=START, end=START+timedelta(seconds=900)):
        return audit(''.join(lines).encode(), date(2026, 12, 5), start, end)

    def test_confirmed_dead_corpses_do_not_distort_living_ratio(self):
        result = self.run_log([census(s, dead=(0, 0, 200)) for s in range(0, 631, 15)])
        self.assertEqual(set(result['gates'].values()), {'pass'})
        self.assertFalse(result['releaseQualified'])

    def test_unknown_actors_cannot_be_silently_discarded(self):
        result = self.run_log([census(s, unknown=(20, 0, 0)) for s in range(0, 631, 15)])
        self.assertEqual(result['gates']['livingComposition'], 'insufficient')
        self.assertEqual(bounds([10, 10, 80], [20, 0, 0])[0][1], .25)

    def test_all_unknown_never_matures(self):
        result = self.run_log([census(s, live=(0, 0, 0), unknown=(10, 10, 80)) for s in range(0, 631, 15)])
        self.assertEqual(result['matureSampleCount'], 0)

    def test_missing_health_breaks_continuity(self):
        result = self.run_log([census(s, health=s != 300) for s in range(0, 631, 15)])
        self.assertEqual(result['continuousHealthCensusSeconds'], 315)
        self.assertEqual(result['gates']['longLivingCensus'], 'insufficient')

    def test_nonmature_rows_cannot_be_cherry_picked_away(self):
        result = self.run_log([census(s, live=(10, 10, 80) if s % 30 else (1, 1, 8)) for s in range(0, 631, 15)])
        self.assertEqual(result['continuousMatureCensusSeconds'], 0)
        self.assertEqual(result['gates']['livingComposition'], 'insufficient')

    def test_duplicate_rows_fail_and_do_not_add_samples(self):
        lines = [census(s) for s in range(0, 631, 15)]
        lines.insert(3, census(30))
        result = self.run_log(lines)
        self.assertTrue(result['errors'])
        self.assertEqual(result['sampleCount'], 43)
        self.assertEqual(result['gates']['livingComposition'], 'insufficient')

    def test_leg_window_excludes_other_mission(self):
        result = self.run_log([census(s) for s in range(0, 631, 15)], start=START+timedelta(seconds=600))
        self.assertEqual(result['sampleCount'], 3)
        self.assertEqual(result['gates']['longLivingCensus'], 'insufficient')

    def test_mismatched_health_counts_fail(self):
        result = self.run_log([census(30).replace('raw=10,10,80', 'raw=10,10,81')])
        self.assertTrue(result['errors'])
        self.assertFalse(result['samples'][0]['healthPaired'])

    def test_midnight_window_and_unrelated_log_order(self):
        lines = [census(s) for s in range(86370, 86461, 15)]
        lines.insert(2, '23:59:59.999 unrelated late callback\n00:00:00.001 unrelated event\n')
        result = self.run_log(lines, START+timedelta(seconds=86370), START+timedelta(seconds=86460))
        self.assertFalse(result['errors'])
        self.assertEqual(result['continuousHealthCensusSeconds'], 90)

    def test_unknown_tail_cannot_hide_behind_early_balanced_samples(self):
        lines = [census(s) if s <= 180 else census(s, live=(0, 0, 0), unknown=(10, 10, 80)) for s in range(0, 691, 15)]
        result = self.run_log(lines)
        self.assertEqual(set(result['gates'].values()), {'insufficient'})
        self.assertGreater(result['potentiallyMatureSampleCount'], result['matureSampleCount'])
        self.assertEqual(result['continuousKnownLivingCensusSeconds'], 180)

    def test_short_unknown_tail_fails_final_three_even_with_eighty_percent(self):
        lines = [census(s) if s < 660 else census(s, live=(0, 0, 0), unknown=(10, 10, 80)) for s in range(0, 691, 15)]
        result = self.run_log(lines)
        self.assertGreater(result['potentiallyMatureWithinToleranceFraction'], .8)
        self.assertEqual(result['gates']['livingComposition'], 'insufficient')

    def test_previous_day_rows_cannot_rebase_to_next_mission_date(self):
        lines = [census(s) for s in range(0, 631, 15)]
        result = self.run_log(lines, START+timedelta(days=1), START+timedelta(days=1,seconds=900))
        self.assertEqual(result['sampleCount'], 0)
        self.assertEqual(set(result['gates'].values()), {'insufficient'})

    def test_midnight_before_first_census_uses_ship_clock_and_small_interleaving(self):
        lines = ['23:59:59.500 ship startup before mission\n']
        for second in range(0,631,15):
            lines.append(census(86400+second))
            if second == 0:
                lines.append('23:59:59.999 delayed unrelated callback\n00:00:00.001 ship callback\n')
        result = self.run_log(lines, START+timedelta(days=1), START+timedelta(days=1,seconds=900))
        self.assertFalse(result['errors'])
        self.assertEqual(set(result['gates'].values()), {'pass'})
        self.assertEqual(result['continuousKnownLivingCensusSeconds'],630)

    def test_ambiguous_half_day_clock_gap_fails_closed(self):
        lines=['00:00:00.000 session startup\n']+[census(s) for s in range(46800,47431,15)]
        result=self.run_log(lines,START+timedelta(hours=13),START+timedelta(hours=13,seconds=900))
        self.assertTrue(any('Ambiguous log date' in e['error'] for e in result['errors']))
        self.assertEqual(set(result['gates'].values()), {'insufficient'})


if __name__ == '__main__':
    unittest.main(verbosity=2)
