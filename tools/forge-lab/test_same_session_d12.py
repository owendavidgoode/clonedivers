"""Synthetic catalogue preparation only; no game imports or calls."""
from datetime import UTC, datetime, timedelta
import unittest

from prepare_same_session_d12 import prepare


class Preparation(unittest.TestCase):
    def setUp(self):
        self.now = datetime(2026, 11, 30, tzinfo=UTC)
        self.prior = {'pid': 42, 'run': 'run52', 'hellforge_run': 'forge52'}
        self.row = {'planet': 100, 'difficulty': 12, 'operation_index': 80,
                    'record_index': 0, 'mission': 100, 'mission_type': 89, 'seed': 123,
                    'race': 2, 'region_tags': [1]}
        self.catalogue = {**self.prior, 'capturedUtc': self.now.isoformat(), 'missions': [self.row]}

    def test_flag_priority_preserves_exact_record_and_defers_landing(self):
        flag = {**self.row, 'mission_type': 85, 'seed': 987, 'region_tags': [1, 4]}
        self.catalogue['missions'].append(flag)
        result = prepare(self.prior, self.catalogue, self.now)
        self.assertEqual(result['selection']['fixture'], flag)
        self.assertNotIn('landedUtc', result)
        self.assertEqual(result['observationBudgetSeconds'], 2700)
        self.assertEqual(result['observedMandatoryObjectives'], [])

    def test_upload_fallback_and_unavailable_do_not_invent_fixture(self):
        self.assertEqual(prepare(self.prior, self.catalogue, self.now)['selection']['fixture'], self.row)
        for kind, tags in ((83, [1]), (85, [3]), (89, [1, 3])):
            with self.subTest(kind=kind, tags=tags):
                self.catalogue['missions'] = [{**self.row, 'mission_type': kind, 'region_tags': tags}]
                result = prepare(self.prior, self.catalogue, self.now)
                self.assertIsNone(result['selection']['fixture'])
                self.assertEqual(result['status'], 'declared-fixture-unavailable')

    def test_stale_changed_session_and_incomplete_records_refuse(self):
        bad = []
        for field in ('pid', 'run', 'hellforge_run'):
            bad.append({**self.catalogue, field: 'different'})
        for seconds in (-1, 301):
            bad.append({**self.catalogue, 'capturedUtc': (self.now-timedelta(seconds=seconds)).isoformat()})
        for patch in ({'difficulty': 1}, {'planet': 268}, {'seed': None}):
            bad.append({**self.catalogue, 'missions': [{**self.row, **patch}]})
        for catalogue in bad:
            with self.subTest(catalogue=catalogue), self.assertRaises(ValueError):
                prepare(self.prior, catalogue, self.now)

    def test_prior_return_is_allowed_but_stop_or_restore_refuse(self):
        prepare({**self.prior, 'returnToShip': True}, self.catalogue, self.now)
        for field in ('stop', 'restored', 'restorationVerified', 'cleanupEndedUtc'):
            with self.subTest(field=field), self.assertRaises(ValueError):
                prepare({**self.prior, field: True}, self.catalogue, self.now)
