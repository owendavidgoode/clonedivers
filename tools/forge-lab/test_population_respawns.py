import unittest
from population_respawns import review


class Respawns(unittest.TestCase):
    rows=[dict(event='status',utc='2026-12-11T23:59:59Z',state=4,life=2),
          dict(event='reinforcement-denied',utc='2026-12-11T23:59:59.3Z'),
          dict(event='status',utc='2026-12-12T00:00:03Z',state=4,life=3)]
    shield=['23:59:50.000 Found your Helldiver (avatar 3, inventory row 0)',
            '00:00:00.000 Found your Helldiver (avatar 5, inventory row 0)']
    melee=['23:59:42.000 mission start: preloaded',
           '23:59:59.800 staying armed for next respawn']

    def test_midnight(self):
        event,=review(self.rows,self.shield,self.melee)['events']
        self.assertEqual('new avatar and secondary',event['status'])
        self.assertEqual(4,event['poll_gap_s'])
        self.assertEqual([5],event['observations'])
        self.assertEqual(['reinforcement-denied'],event['harness'])

    def test_ambiguous(self):
        for shield,melee in [(self.shield,[]),(self.shield*2,self.melee),
                             (self.shield,self.melee[1:]),(self.shield[:1],self.melee),
                             (self.shield,self.melee+self.melee[1:])]:
            event,=review(self.rows,shield,melee)['events']
            self.assertEqual('status only',event['status'])

    def test_cannot_bridge_ship(self):
        rows=self.rows[:2]+[dict(self.rows[2],state=3)]+self.rows[2:]
        event,=review(rows,self.shield,self.melee)['events']
        self.assertEqual('unresolved',event['status'])
