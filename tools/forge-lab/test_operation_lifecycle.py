"""Offline fixtures only."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import operation_lifecycle as lifecycle
import operation_receipt as op


class Lifecycle(unittest.TestCase):
    def setUp(self):
        directory = TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.bodies = self.root / 'mission-bodies'
        self.bodies.mkdir()
        self.events = []
        self.mid = '2c883889-38cf-4245-b700-80962e6ce794'
        self.create = dict(operations=[dict(id=7, warId=801, planetIndex=33, difficulty=12,
                                           race=3, campaignId=4, missions=[dict(type=1,index=0)])])
        base = dict(operationId=7, missionIndex=0, territoryIndex=72, planetIndex=33)
        self.start = dict(base, warId=801,participants=['sensitive'])
        self.cap = dict(missionId=self.mid,maxRewards=9)
        self.end = dict(base, warSeasonId=801,race=3,campaignId=4,type=1,missionId=self.mid,
                        missionSuccess=False, difficultyType=12,
                        participants=[dict(platformAccountId='sensitive',extracted=True)],
                        objectives=[dict(id=110,succeeded=done) for done in (False,True,False)])
        self.add(op.CREATE,self.create)
        self.add(op.START,self.start)
        self.add(op.CAP,self.cap)

    def add(self, route, body):
        sec=len(self.events)
        name=f'1100{sec:02d}001-'+route[1:].replace('/','_')+'.json'
        (self.bodies/name).write_text(json.dumps(body))
        self.events.append(dict(method='POST',path=route,timeUtc=f'2026-12-11T11:00:{sec:02d}.002Z',
                                outcome=op.OUTCOMES.get(route,'items_consumed'),status=200,
                                mode='LocalSession',authorization='session_known'))

    def result(self):
        (self.root/'requests.jsonl').write_text(''.join(json.dumps(r)+'\n' for r in self.events))
        return lifecycle.assess(self.root)

    def test_retries_repeated_sites_and_privacy(self):
        for _ in range(2):
            self.add('/Progression/inventory/consume',dict(consumedItems=[]))
            self.add(op.END,self.end)
        report=self.result()
        self.assertNotIn('sensitive',json.dumps(report))
        self.assertFalse(report['qualified'] or report['paymentVerified'] or report['statsVerified'])
        mission,=report['missions']
        self.assertFalse(mission['missionSuccess'])
        self.assertEqual(1,mission['extractionOfStarters'])
        self.assertEqual(1,len(mission['retries']))
        self.assertEqual(1,report['service']['inventoryConsume']['repeatedBodies'])
        observed=dict(missionId=self.mid,sites=[dict(site,required=i!=2)
                      for i,site in enumerate(mission['recordedObjectives'])])
        result=lifecycle.compare_sites(mission,observed)
        self.assertEqual([0,1],result['requiredOrdinals'])
        self.assertEqual([0],result['failedRequiredOrdinals'])
        for bad in (dict(observed,missionId='wrong'),dict(observed,sites=observed['sites'][1:]),
                    dict(observed,sites=observed['sites'][::-1])):
            with self.assertRaises(ValueError):
                lifecycle.compare_sites(mission,bad)

    def test_declared_end_context(self):
        for field in ('type','warSeasonId','race','campaignId'):
            with self.subTest(field=field):
                self.add(op.END,dict(self.end,**{field:999}))
                with self.assertRaisesRegex(ValueError,'terminal mismatch'):
                    self.result()
                self.events.pop()

    def test_abandon_then_new_identity(self):
        self.add(op.ABANDON,dict(operationIds=[7]))
        self.add(op.CREATE,self.create)
        self.add(op.START,self.start)
        self.add(op.CAP,dict(self.cap,missionId=self.mid[:-1]+'5'))
        report=self.result()
        self.assertFalse(report['afterAbandon'][0]['withdrawalUiVerified'])
        self.events.pop()
        self.add(op.CAP,self.cap)
        with self.assertRaisesRegex(ValueError,'reused'):
            self.result()

    def test_late_join_does_not_prove_starter_extraction(self):
        self.add(op.END,dict(self.end,participants=[dict(platformAccountId='another',extracted=True)]))
        mission,=self.result()['missions']
        self.assertFalse(mission['sameRoster'])
        self.assertEqual((1,1,0),(mission['joined'],mission['absent'],mission['extractionOfStarters']))

    def test_item_order_across_midnight(self):
        text=' CHAOS_D12_ITEM: synced mixId=2686115976 copyOf=2695783738 level=12 in archive'
        read='2026-12-11T00:00:01Z'
        r=lifecycle.registration(['23:59:59.500'+text, '00:00:01.200'+text],read)
        self.assertEqual(1.5,r['lastD12SyncBeforeReadSeconds'])
        self.assertEqual('late sync',lifecycle.registration(['00:00:02.400'+text],read)['order'])
        self.assertEqual('unknown',lifecycle.registration(['00:00:01.000'+text],read)['order'])
        self.assertEqual('unknown',lifecycle.registration([],read)['order'])
        self.assertFalse(r['carouselVerified'])

    def test_duplicate_participant(self):
        self.add(op.END,dict(self.end,participants=self.end['participants']*2))
        with self.assertRaisesRegex(ValueError,'duplicate participant'):
            self.result()
