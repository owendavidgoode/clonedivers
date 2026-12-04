"""Synthetic migration space controls; no game, staging or real volume mutation."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import staging_space as space

GIB = 1024**3


class StagingSpace(unittest.TestCase):
    def probe(self, device, free):
        return {'device': device, 'freeBytes': free}

    def test_shared_volume_refuses_case_two_independent_checks_would_pass(self):
        sizes = [(10 * GIB, 10 * GIB)]
        # Two independent conservative requirements can fit while their sum does not.
        observed = self.probe(1, 25 * GIB)
        separate = space.evaluate(sizes, observed, self.probe(2, 25 * GIB))
        self.assertTrue(separate['sufficient'])
        shared = space.evaluate(sizes, observed, observed)
        self.assertFalse(shared['sufficient'])
        self.assertEqual(shared['requiredSharedFreeBytes'], 32 * GIB)

    def test_hardlinked_preimage_retention_needs_backup_new_and_restore_bytes(self):
        # old10 survives via an alias; distinct backup10 + new10 + restore temp10.
        report = space.evaluate([(10, 10)], self.probe(1, 25), self.probe(1, 25), reserve_bytes=0)
        self.assertEqual(report['sharedPeakAdditionalBytes'], 30)
        self.assertFalse(report['sufficient'])
        self.assertEqual(report['replacementReleaseCreditBytes'], 0)

    def test_shared_exact_threshold_and_lower_free_observation(self):
        sizes = [(10, 10)]
        good = space.evaluate(sizes, self.probe(1, 32), self.probe(1, 32), reserve_bytes=2)
        self.assertTrue(good['sufficient'])
        low = space.evaluate(sizes, self.probe(1, 32), self.probe(1, 31), reserve_bytes=2)
        self.assertFalse(low['sufficient'])

    def test_retained_backups_and_restore_temporary_share_peak(self):
        result = space.requirements([(10, 10), (10, 10)])
        self.assertEqual(result['targetPeakAdditionalBytes'], 40)
        self.assertEqual(result['backupPeakAdditionalBytes'], 20)
        self.assertEqual(result['sharedPeakAdditionalBytes'], 60)

    def test_shrink_then_grow_does_not_assume_freed_target_bytes(self):
        result = space.requirements([(4, 9), (12, 3)])
        self.assertEqual(result['stagedAdditionalBytesUpperBound'], 16)
        self.assertEqual(result['targetPeakAdditionalBytes'], 28)
        self.assertEqual(result['backupPeakAdditionalBytes'], 12)
        self.assertEqual(result['sharedPeakAdditionalBytes'], 40)

    def test_absent_prior_file_needs_no_backup_credit(self):
        result = space.requirements([(11, 0)])
        self.assertEqual(result['backupPeakAdditionalBytes'], 0)
        self.assertEqual(result['sharedPeakAdditionalBytes'], 11)

    def test_alias_drive_letters_do_not_determine_volume(self):
        with patch.object(space, 'volume_probe', side_effect=[self.probe(7, 15), self.probe(7, 15)]):
            with self.assertRaises(space.InsufficientSpace) as raised:
                space.check_space([(10, 10)], Path('D:/historical-alias'), Path('C:/backups'), reserve_bytes=0)
        self.assertTrue(raised.exception.report['sameVolume'])

    def test_missing_destination_probes_existing_ancestor_read_only(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name).resolve()
            child = root/'future'/'target'
            with patch.object(space.shutil, 'disk_usage', return_value=type('Usage', (), {'free': 123})()):
                result = space.volume_probe(child)
            self.assertEqual(result['probeDirectory'], str(root))
            self.assertEqual(result['device'], root.stat().st_dev)
            self.assertEqual(result['freeBytes'], 123)
            self.assertFalse(child.exists())

    def test_invalid_sizes_or_unidentified_volume_refuse(self):
        for rows in ([], [(-1, 2)], [(True, 2)], [(1, 1.5)]):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                space.requirements(rows)
        with self.assertRaises(ValueError):
            space.evaluate([(1, 1)], {'freeBytes': 10}, self.probe(1, 10))
        with self.assertRaises(ValueError):
            space.volume_probe(Path('relative'))


if __name__ == '__main__':
    unittest.main()
