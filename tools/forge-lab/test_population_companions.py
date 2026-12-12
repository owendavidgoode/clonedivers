import unittest
from population_companions import review


class CompanionReport(unittest.TestCase):
    log = """sentry safety: off
now: working frames 1792 of 28644
health: laser_frames=0
damage check: on (Machine Gun Sentry #1's target 745 went from 916 to 898 health of 950)
target check: Machine Gun Sentry #1 fired 1.5 s at target 637: type 2017c59865c37a84 is not in the mod's enemy list"""
    chaos = """CHAOS_OWNED_ALIAS_BIRTH: faction=2 entity=637 resource=2017c59865c37a84
CHAOS_GUNSHIP_SPAWN: entity=745 resource=282eb766c1ffa6a1
"""

    def test_match_confidence(self):
        r=review(self.log,self.chaos)
        self.assertEqual((1792,0,'off'),(r['working'],r['laser'],r['settings']['sentry safety']))
        self.assertEqual('id and resource',r['unknown'][0]['match'])
        self.assertEqual('id only',r['checks'][0]['match'])

    def test_ambiguous(self):
        r=review(self.log,self.chaos*2)
        self.assertEqual('ambiguous',r['unknown'][0]['match'])
        self.assertEqual('ambiguous',r['checks'][0]['match'])

    def test_missing_or_wrong(self):
        self.assertEqual('missing',review(self.log,'')['unknown'][0]['match'])
        self.assertEqual('resource mismatch',review(self.log,self.chaos.replace('2017','3017'))['unknown'][0]['match'])
        self.assertIsNone(review('','')['laser'])
