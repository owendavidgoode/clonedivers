"""Only synthetic Guard/execute adapters; no Live construction or game calls."""
import hashlib
import json
from datetime import UTC, datetime, timedelta
from pathlib import Path
import tempfile
import unittest

import manual_qa_step as step


class Fake:
    def __init__(self, root):
        self.manifest = {'pid': 7, 'run': str(root), 'hellforge_run': str(root/'forge')}
        self.clock = 0
        self.start = datetime(2026, 12, 1, tzinfo=UTC)
        self.view = {'state': 4, 'ready': False, 'life': 3,
                     'wait_reason': 'avatar is still spawning'}
        self.reads = 0
        self.inputs = self
        self.sent = []
        self.end = False
        self.slow = False

    def active(self): return self.manifest.copy()
    def crashed(self, manifest): return False
    def ended(self, manifest): return self.end
    def connect(self, manifest): pass
    def utcnow(self): return self.start+timedelta(seconds=self.clock)
    def tactical(self):
        self.reads += 1
        if self.slow: self.clock = 100
        return self.view
    def perform(self, **kwargs): self.sent.append(kwargs)
    def shoot(self, manifest, path):
        path.write_bytes(b'fake')
        return {'file': str(path)}


class RejectedTactical(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.live = Fake(self.root)
        self.trial = {'pid': 7, 'run': str(self.root),
                      'landedUtc': self.live.start.isoformat(), 'observationBudgetSeconds': 90}
        self.path = self.root/'trial.json'
        self.path.write_text(json.dumps(self.trial))

    def execute(self):
        return step.execute(self.path, 'input', keys=('W',), seconds=.3,
                            live=self.live, utcnow=self.live.utcnow,
                            monotonic=lambda: self.live.clock)

    def test_rejected_exact_read_saved_before_refusal_without_input(self):
        views = [self.live.view, {'state': 3, 'ready': True, 'health': {'current': 125}},
                 {'state': 4, 'ready': True, 'health': {'current': 0}},
                 {'state': 4, 'ready': True, 'health': {'current': 0x80000000}},
                 {'state': 4, 'ready': True}]
        for view in views:
            with self.subTest(view=view):
                self.live.view = view
                before = self.live.reads
                result = self.execute()
                disk = json.loads(Path(result['receipt']).read_text())
                self.assertEqual(disk['rejectedTactical']['tactical'], view)
                self.assertEqual(disk['rejectedTactical']['atUtc'], self.live.utcnow().isoformat())
                self.assertEqual(disk['error'], 'Refused: Mission avatar is not ready/alive')
                self.assertEqual(disk['status'], 'refused')
                self.assertEqual(self.live.reads, before+1)
                self.assertEqual(disk['inputs'], [])
                self.assertEqual(disk['samples'], [])
                self.assertEqual(self.live.sent, [])

    def test_healthy_path_unchanged_and_no_rejected_record(self):
        self.live.view = {'state': 4, 'ready': True, 'health': {'current': 125}}
        result = self.execute()
        self.assertEqual(result['status'], 'completed')
        self.assertNotIn('rejectedTactical', result)
        self.assertEqual(len(self.live.sent), 1)

    def test_boundary_failure_still_prevents_read(self):
        self.live.end = True
        result = self.execute()
        self.assertIn('Mission/end recorded', result['error'])
        self.assertEqual(self.live.reads, 0)
        self.assertNotIn('rejectedTactical', result)
        self.assertFalse(self.live.sent)

    def test_slow_healthy_read_still_rechecks_deadline(self):
        self.live.view = {'state': 4, 'ready': True, 'health': {'current': 125}}
        self.live.slow = True
        result = self.execute()
        self.assertEqual(result['status'], 'refused')
        self.assertIn('budget expired', result['error'])
        self.assertFalse(self.live.sent)

    def test_failed_diagnostic_save_preserves_refusal(self):
        receipt = {'inputs': []}
        def fail(): raise OSError('synthetic disk failure')
        guard = step.Guard(self.live, self.trial, self.live.manifest, 15,
                           self.live.utcnow, lambda: self.live.clock, self.path,
                           hashlib.sha256(self.path.read_bytes()).hexdigest(), receipt, fail)
        with self.assertRaisesRegex(step.Refused, 'Mission avatar is not ready/alive'):
            guard.check(.45)
        self.assertEqual(receipt['rejectedTactical']['tactical'], self.live.view)
        self.assertEqual(receipt['rejectedTactical']['reserveSeconds'], .45)
        self.assertIn('synthetic disk failure', receipt['rejectedTacticalSaveError'])
        self.assertFalse(self.live.sent)


if __name__ == '__main__': unittest.main(verbosity=2)
