"""Read-only space forecast for future QA staging; does not stage or restore files.

Rows are in staging order, with candidate bytes ``new`` and installed bytes ``old``.
Assume each old file needs a distinct retained backup. No deletion credit is
taken: replaced inodes may survive through hardlinks. Existing candidates and
installed files are already included in measured used space. No deduplication or
backup reuse credit is taken.
"""
from __future__ import annotations

import argparse
from datetime import UTC, datetime
import json
from pathlib import Path
import shutil
import sys
from typing import Iterable

DEFAULT_RESERVE = 2 * 1024**3


class InsufficientSpace(ValueError):
    def __init__(self, report: dict):
        self.report = report
        super().__init__('Insufficient staging/restoration headroom on the resolved volume(s)')


def requirements(sizes: Iterable[tuple[int, int]]) -> dict[str, int]:
    """Calculate separate-volume and shared-volume additional-byte peaks."""
    rows = list(sizes)
    if not rows:
        raise ValueError('At least one staging row is required')
    new_total = old_total = 0
    for new, old in rows:
        if type(new) is not int or type(old) is not int or min(new, old) < 0:
            raise ValueError('Staging sizes must be nonnegative integers')
        new_total += new
        old_total += old
    # Candidate temporaries add new_total; restoration temporaries add old_total.
    # Without link-ownership proof none of those allocations is credited back.
    target_peak = new_total + old_total
    return {'targetPeakAdditionalBytes': target_peak,
            'backupPeakAdditionalBytes': old_total,
            'sharedPeakAdditionalBytes': target_peak + old_total,
            'stagedAdditionalBytesUpperBound': new_total,
            'replacementReleaseCreditBytes': 0, 'rowCount': len(rows)}


def volume_probe(path: Path) -> dict:
    """Resolve aliases, then inspect the nearest existing directory's volume.

    This is space accounting, not authorization of a staging/preference target.
    Callers must retain their independent link, path and ownership guards.
    """
    path = Path(path)
    if not path.is_absolute():
        raise ValueError('An absolute target/backup directory is required')
    resolved = path.resolve(strict=False)
    existing = resolved
    while not existing.exists():
        if existing.parent == existing:
            raise ValueError('No existing volume ancestor for ' + str(path))
        existing = existing.parent
    if not existing.is_dir():
        raise ValueError('Space probe requires a directory: ' + str(existing))
    before = existing.stat()
    free = shutil.disk_usage(existing).free
    after = existing.stat()
    if (before.st_dev, before.st_ino) != (after.st_dev, after.st_ino):
        raise ValueError('Volume probe directory changed during observation')
    if path.resolve(strict=False) != resolved:
        raise ValueError('Volume probe alias changed during observation')
    return {'requestedPath': str(path), 'resolvedPath': str(resolved),
            'probeDirectory': str(existing), 'device': after.st_dev, 'freeBytes': free}


def evaluate(sizes: Iterable[tuple[int, int]], target: dict, backups: dict,
             *, reserve_bytes: int = DEFAULT_RESERVE) -> dict:
    """Evaluate saved/read-only volume observations without any filesystem action."""
    if type(reserve_bytes) is not int or reserve_bytes < 0:
        raise ValueError('Reserve must be a nonnegative integer')
    for probe in (target, backups):
        if type(probe.get('device')) is not int or type(probe.get('freeBytes')) is not int or probe['freeBytes'] < 0:
            raise ValueError('Volume device and free bytes must be explicit integer observations')
    report = requirements(sizes)
    shared = target['device'] == backups['device']
    report.update(sameVolume=shared, targetVolume=target, backupVolume=backups,
                  reserveBytes=reserve_bytes,
                  assumption='Distinct retained backups; no reuse or replaced-inode release credit; stage and restore allocations retained conservatively',
                  limitation='Point-in-time forecast; excludes unrelated concurrent disk use and filesystem metadata beyond reserve')
    if shared:
        free = min(target['freeBytes'], backups['freeBytes'])
        required = report['sharedPeakAdditionalBytes'] + reserve_bytes
        report.update(requiredSharedFreeBytes=required, observedSharedFreeBytes=free, sufficient=free >= required)
    else:
        target_required = report['targetPeakAdditionalBytes'] + reserve_bytes
        backup_required = report['backupPeakAdditionalBytes'] + reserve_bytes
        report.update(requiredTargetFreeBytes=target_required, requiredBackupFreeBytes=backup_required,
                      sufficient=target['freeBytes'] >= target_required and backups['freeBytes'] >= backup_required)
    return report


def check_space(sizes: Iterable[tuple[int, int]], target: Path, backups: Path,
                *, reserve_bytes: int = DEFAULT_RESERVE) -> dict:
    report = evaluate(sizes, volume_probe(target), volume_probe(backups), reserve_bytes=reserve_bytes)
    report['checkedUtc'] = datetime.now(UTC).isoformat()
    if not report['sufficient']:
        raise InsufficientSpace(report)
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sizes-json', type=Path, required=True, help='JSON list of {new, old} byte-size objects')
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--backups', type=Path, required=True)
    parser.add_argument('--reserve-bytes', type=int, default=DEFAULT_RESERVE)
    args = parser.parse_args(argv)
    try:
        raw = json.loads(args.sizes_json.read_bytes())
        if not isinstance(raw, list):
            raise ValueError('Size input must be a JSON list')
        sizes = [(row['new'], row['old']) for row in raw]
        report = check_space(sizes, args.target, args.backups, reserve_bytes=args.reserve_bytes)
    except InsufficientSpace as error:
        print(json.dumps(error.report, indent=2))
        return 2
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(str(error), file=sys.stderr)
        return 2
    print(json.dumps(report, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
