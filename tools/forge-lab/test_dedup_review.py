"""Independent dedup review, temp files only; no real backup archives touched."""
import hashlib
import os
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import deduplicate_qa_backups as dedup


class ConcurrentEditReview(unittest.TestCase):
    def test_canonical_edit_after_digest_before_stat_is_refused(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            canonical, duplicate = root/'first.bin', root/'second.bin'
            canonical.write_bytes(b'original')
            duplicate.write_bytes(b'original')
            expected = hashlib.sha256(b'original').hexdigest()
            digest = dedup.digest
            def edit_after_digest(path):
                result = digest(path)
                if path == duplicate:
                    canonical.write_bytes(b'changed!')
                return result
            with mock.patch.object(dedup, 'digest', side_effect=edit_after_digest):
                with self.assertRaises(ValueError):
                    dedup.merge_identical(root, canonical, duplicate, expected)
            self.assertEqual(duplicate.read_bytes(), b'original')
            self.assertFalse(canonical.samefile(duplicate))

    def test_identical_files_merge_and_second_pass_releases_nothing(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            canonical, duplicate = root/'first.bin', root/'second.bin'
            for path in (canonical, duplicate):
                path.write_bytes(b'original')
            expected = hashlib.sha256(b'original').hexdigest()
            self.assertEqual(dedup.merge_identical(root, canonical, duplicate, expected), 8)
            self.assertTrue(canonical.samefile(duplicate))
            self.assertEqual(duplicate.read_bytes(), b'original')
            self.assertEqual(dedup.merge_identical(root, canonical, duplicate, expected), 0)

    def test_existing_hardlink_with_wrong_digest_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            canonical, duplicate = root/'first.bin', root/'second.bin'
            canonical.write_bytes(b'corrupt!')
            os.link(canonical, duplicate)
            with self.assertRaises(ValueError):
                dedup.merge_identical(root, canonical, duplicate, hashlib.sha256(b'original').hexdigest())

    def test_edit_during_link_preserves_duplicate_and_removes_temporary(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            canonical, duplicate = root/'first.bin', root/'second.bin'
            for path in (canonical, duplicate):
                path.write_bytes(b'original')
            link = os.link
            def edited_link(source, target):
                link(source, target)
                canonical.write_bytes(b'new bytes, longer')
            with mock.patch.object(dedup.os, 'link', side_effect=edited_link):
                with self.assertRaises(ValueError):
                    dedup.merge_identical(root, canonical, duplicate, hashlib.sha256(b'original').hexdigest())
            self.assertEqual(duplicate.read_bytes(), b'original')
            self.assertEqual(len(list(root.iterdir())), 2)

    def test_equal_size_edit_with_same_timestamp_preserves_both_versions(self) -> None:
        original = b'original'
        changed = b'updated!'
        expected = hashlib.sha256(original).hexdigest()
        real_link = os.link
        for name in ('first.bin', 'second.bin'):
            with self.subTest(edited=name), tempfile.TemporaryDirectory() as directory:
                root = Path(directory).resolve()
                canonical, duplicate = root/'first.bin', root/'second.bin'
                for path in (canonical, duplicate):
                    path.write_bytes(original)
                edited = root/name
                previous = edited.stat()

                def rewrite(source: Path, target: Path) -> None:
                    real_link(source, target)
                    edited.write_bytes(changed)
                    os.utime(edited, ns=(previous.st_atime_ns, previous.st_mtime_ns))
                    self.assertEqual(previous.st_mtime_ns, edited.stat().st_mtime_ns)

                with mock.patch.object(dedup.os, 'link', side_effect=rewrite):
                    with self.assertRaisesRegex(ValueError, 'Concurrent backup edit'):
                        dedup.merge_identical(root, canonical, duplicate, expected)
                self.assertFalse(canonical.samefile(duplicate))
                self.assertEqual(edited.read_bytes(), changed)
                self.assertEqual((duplicate if edited == canonical else canonical).read_bytes(), original)
                self.assertEqual(set(root.iterdir()), {canonical, duplicate})

    def test_refused_link_leaves_other_file_untouched(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            canonical, duplicate = root/'first.bin', root/'second.bin'
            for path in (canonical, duplicate):
                path.write_bytes(b'original')
            expected = hashlib.sha256(b'original').hexdigest()
            existing = duplicate.with_name(duplicate.name + '.dedup-fixed')
            existing.write_bytes(b'unrelated')
            with mock.patch.object(dedup.uuid, 'uuid4', return_value=mock.Mock(hex='fixed')):
                with self.assertRaises(FileExistsError):
                    dedup.merge_identical(root, canonical, duplicate, expected)
            self.assertEqual(existing.read_bytes(), b'unrelated')
            self.assertEqual(canonical.read_bytes(), b'original')
            self.assertEqual(duplicate.read_bytes(), b'original')
            self.assertFalse(canonical.samefile(duplicate))

    def test_replace_failure_preserves_both_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            canonical, duplicate = root/'first.bin', root/'second.bin'
            for path in (canonical, duplicate):
                path.write_bytes(b'original')
            with mock.patch.object(dedup.os, 'replace', side_effect=OSError('simulated refusal')):
                with self.assertRaises(OSError):
                    dedup.merge_identical(root, canonical, duplicate, hashlib.sha256(b'original').hexdigest())
            self.assertFalse(canonical.samefile(duplicate))
            self.assertEqual(duplicate.read_bytes(), b'original')
            self.assertEqual(canonical.read_bytes(), b'original')
            self.assertEqual(len(list(root.iterdir())), 2)


if __name__ == '__main__':
    unittest.main()
