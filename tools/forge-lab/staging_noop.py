"""Optional content-verified allocation plan; no staging or runtime entrypoint."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path


def key(path: Path) -> str:
    return os.path.normcase(str(Path(path).resolve(strict=False))).casefold()


def stamp(path: Path) -> tuple | None:
    try:
        s = path.stat()
    except FileNotFoundError:
        return None
    if not path.is_file():
        raise ValueError('Allocation row is not a regular file')
    return (s.st_dev, s.st_ino, s.st_size, s.st_mtime_ns)


def verified_hash(path: Path) -> tuple[str, tuple]:
    before = stamp(path)
    if before is None:
        raise ValueError('Required allocation source/target missing')
    with path.open('rb') as f:
        digest = hashlib.file_digest(f, 'sha256').hexdigest()
    if stamp(path) != before:
        raise ValueError('File changed while verifying no-op content')
    return digest, before


def build_plan(static_rows, generated_rows) -> dict:
    """Read-only proof creation; generated rows are (target, maximum new bytes)."""
    result = {'format': 1, 'rows': []}
    seen = set()
    for source, target in static_rows:
        source, target = Path(source), Path(target)
        target_key = key(target)
        if target_key in seen:
            raise ValueError('Duplicate canonical allocation target')
        seen.add(target_key)
        source_hash, source_stat = verified_hash(source)
        target_stat = stamp(target)
        same = None
        if target_stat is not None and source_stat[2] == target_stat[2]:
            target_hash, target_stat = verified_hash(target)
            if source_hash == target_hash:
                same = source_hash
        if stamp(source) != source_stat or stamp(target) != target_stat:
            raise ValueError('Content proof drift')
        result['rows'].append({'source': key(source), 'target': target_key,
                               'newBytes': source_stat[2], 'oldBytes': target_stat[2] if target_stat else 0,
                               'noopSha256': same, 'generated': False})
    for target, limit in generated_rows:
        target = Path(target)
        if key(target) in seen or type(limit) is not int or limit < 0:
            raise ValueError('Duplicate or invalid generated allocation row')
        seen.add(key(target))
        old = stamp(target)
        result['rows'].append({'source': None, 'target': key(target), 'newBytes': limit,
                               'oldBytes': old[2] if old else 0, 'noopSha256': None, 'generated': True})
    return result


def snapshot(plan: dict) -> dict:
    """Detach a caller's mutable object and validate schema before allocation."""
    value = json.loads(json.dumps(plan))
    if set(value) != {'format', 'rows'} or value['format'] != 1 or not value['rows']:
        raise ValueError('Invalid allocation plan')
    seen = set()
    for row in value['rows']:
        if set(row) != {'source','target','newBytes','oldBytes','noopSha256','generated'}:
            raise ValueError('Invalid allocation row schema')
        if type(row['generated']) is not bool or any(type(row[n]) is not int or row[n] < 0 for n in ('newBytes','oldBytes')):
            raise ValueError('Invalid allocation bounds')
        if not isinstance(row['target'], str) or not Path(row['target']).is_absolute() or key(Path(row['target'])) != row['target'] or row['target'] in seen:
            raise ValueError('Duplicate/noncanonical allocation target')
        seen.add(row['target'])
        if row['generated']:
            if row['source'] is not None or row['noopSha256'] is not None:
                raise ValueError('Generated rows cannot receive no-op credit')
        elif not isinstance(row['source'], str) or not Path(row['source']).is_absolute() or key(Path(row['source'])) != row['source']:
            raise ValueError('Static source must be canonical')
        digest = row['noopSha256']
        if digest is not None and (not isinstance(digest,str) or len(digest)!=64 or any(c not in '0123456789abcdef' for c in digest) or row['newBytes'] != row['oldBytes']):
            raise ValueError('Invalid no-op proof')
    return value


def verify_row(row: dict, source: Path, target: Path) -> bool:
    """Return True only for a freshly proven no-op; drift always refuses."""
    source, target = Path(source), Path(target)
    if key(target) != row['target'] or (not row['generated'] and key(source) != row['source']):
        raise ValueError('Allocation row identity changed')
    src, dst = stamp(source), stamp(target)
    if src is None or src[2] > row['newBytes'] or (not row['generated'] and src[2] != row['newBytes']) or (dst[2] if dst else 0) > row['oldBytes']:
        raise ValueError('Allocation size ceiling changed')
    expected = row['noopSha256']
    if expected is not None:
        if dst is None:
            raise ValueError('No-op target disappeared')
        source_hash, source_stat = verified_hash(source)
        target_hash, target_stat = verified_hash(target)
        if source_hash != expected or target_hash != expected or stamp(source) != source_stat or stamp(target) != target_stat:
            raise ValueError('No-op content drift; allocation forbidden')
        return True
    return False


def verify_layout(plan: dict, static_rows, generated_rows) -> None:
    rows = plan['rows']
    if len(rows) != len(static_rows) + len(generated_rows):
        raise ValueError('Allocation row count changed')
    for row, (source, target) in zip(rows, static_rows):
        if row['generated']:
            raise ValueError('Static/generated order changed')
        verify_row(row, source, target)
    for row, (target, limit) in zip(rows[len(static_rows):], generated_rows, strict=True):
        if not row['generated'] or key(target) != row['target'] or row['newBytes'] != limit:
            raise ValueError('Generated target/order/ceiling changed')
        current = stamp(Path(target))
        if (current[2] if current else 0) > row['oldBytes']:
            raise ValueError('Generated preimage grew beyond allocation plan')


def generated_text(plan: dict, target: Path, text: str) -> None:
    matches = [row for row in plan['rows'] if row['target'] == key(target)]
    if len(matches) != 1 or not matches[0]['generated']:
        raise ValueError('Unexpected generated target')
    # Existing write_text/save use UTF-8 text-mode newline translation.
    if len(text.replace('\n', os.linesep).encode('utf-8')) > matches[0]['newBytes']:
        raise ValueError('Generated bytes exceed plan before writing source fixture')


def allocation_sizes(plan: dict) -> list[tuple[int,int]]:
    """Pure conservative rows for existing staging_space.check_space."""
    plan = snapshot(plan)
    rows = [(0,0) if r['noopSha256'] is not None else (r['newBytes'],r['oldBytes']) for r in plan['rows']]
    # Generated fixture sources themselves also consume new space; no deletion credit.
    rows.extend((r['newBytes'],0) for r in plan['rows'] if r['generated'])
    return rows
