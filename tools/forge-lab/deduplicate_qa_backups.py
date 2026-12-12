#!/usr/bin/env python3
"""Preserve restored QA backup paths while sharing verified identical file bytes."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import sys
import uuid


def digest(path: Path) -> str:
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def contained(root: Path, path: Path) -> Path:
    resolved = path.resolve(strict=True)
    if not resolved.is_relative_to(root) or path.is_symlink():
        raise ValueError(f'Backup path escaped root: {path}')
    for parent in path.parents:
        if parent == root:
            break
        if parent.is_symlink() or parent.is_junction():
            raise ValueError(f'Reparse directory refused: {parent}')
    return resolved


def merge_identical(root: Path, canonical: Path, duplicate: Path, expected: str) -> int:
    """Atomic path replacement; neither source nor installed game files are modified."""
    canonical = contained(root, canonical)
    duplicate = contained(root, duplicate)
    # Bracket hashing as well as linking: a post-hash baseline would silently
    # accept an edit between the digest and that baseline.
    before = (canonical.stat(), duplicate.stat())
    if before[0].st_size != before[1].st_size:
        raise ValueError('Backup sizes differ')
    if digest(canonical) != expected or digest(duplicate) != expected:
        raise ValueError('Backup digest mismatch; preserving both files')
    def unchanged() -> bool:
        after = (canonical.stat(), duplicate.stat())
        return all((a.st_dev, a.st_ino, a.st_size, a.st_mtime_ns) ==
                   (b.st_dev, b.st_ino, b.st_size, b.st_mtime_ns)
                   for a, b in zip(before, after))
    if not unchanged():
        raise ValueError('Concurrent backup edit during hashing; preserving original path')
    if canonical.samefile(duplicate):
        return 0
    temporary = duplicate.with_name(duplicate.name + '.dedup-' + uuid.uuid4().hex)
    os.link(canonical, temporary)
    try:
        # An equal-length write can share its predecessor's timestamp. Check
        # the actual bytes we would replace, then the actual link we would
        # install. Keep the metadata bracket for changes during these reads.
        # Restored archives must still be quiescent until replacement.
        if (not unchanged() or not canonical.samefile(temporary)
                or digest(duplicate) != expected or digest(temporary) != expected
                or not unchanged() or not canonical.samefile(temporary)):
            raise ValueError('Concurrent backup edit; preserving original path')
        os.replace(temporary, duplicate)
        if not canonical.samefile(duplicate):
            raise ValueError('Hardlink replacement verification failed')
        return before[1].st_size if before[1].st_nlink == 1 else 0
    finally:
        if temporary.exists():
            temporary.unlink()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--receipt', type=Path, required=True)
    args = parser.parse_args()
    root = args.root.resolve(strict=True)
    # Only manifests whose restoration completed may supply immutable archives.
    known: dict[str, Path] = {}
    saved = 0
    with args.receipt.open('x', encoding='utf-8') as receipt:
        for manifest in sorted(root.glob('*/restoration.json')):
            contained(root, manifest)
            state = json.loads(manifest.read_text(encoding='utf-8'))
            if state.get('phase') != 'restored':
                continue
            count = 0
            for row in state['changes']:
                if not row.get('backup'):
                    continue
                path = contained(root, Path(row['backup']))
                if path.suffix != '.bin':
                    raise ValueError('Only original .bin archives may be consolidated')
                expected = row['previous']
                if expected not in known:
                    if digest(path) != expected:
                        raise ValueError(f'Historical backup corrupted: {path}')
                    known[expected] = path
                    continue
                canonical = known[expected]
                released = merge_identical(root, canonical, path, expected)
                saved += released
                receipt.write(json.dumps({'path': str(path), 'canonical': str(canonical),
                                          'sha256': expected, 'releasedBytes': released}) + '\n')
                receipt.flush()
                os.fsync(receipt.fileno())
                count += 1
            print(json.dumps({'directory': str(manifest.parent), 'verifiedLinks': count,
                              'releasedBytesTotal': saved}), flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
