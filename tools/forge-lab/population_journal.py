"""Read saved Chaos .56 diagnostics without treating requests as visual proof."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
from statistics import median

ORIGINS = ('alias', 'near', 'unlocated', 'unrelated_or_late')
SOURCES = {2:'breach', 3:'escort', 4:'outpost'}
TAGS = 'QNBCAXTLPR'
PATTERN = re.compile(r'CHAOS_(LEDGER(?:_TOTAL|_LIVE)?|AIR_RESULT|TRACE_OVERFLOW): (.*)')


def triple(text):
    result = tuple(map(int, text.split(',')))
    if len(result) != 3 or min(result) < 0:
        raise ValueError('invalid triplet')
    return result


def windows(samples):
    """Diagnostic bins on the mission clock. Never interpolate missed seconds."""
    grouped = defaultdict(list)
    for epoch, age, sampled, health, live, unknown in samples:
        grouped[epoch, int(age // 300)].append((age, sampled, health, live, unknown))
    results = []
    for (epoch, index), records in sorted(grouped.items()):
        valid = [r for r in records if r[2] and sum(r[3]) >= 30 and 0 <= r[0]-r[1] <= 1]
        filled = len({int(r[0]) for r in valid})
        results.append(dict(epoch=epoch, start=index*300, samples=len(records),
                            missing_seconds=300-filled, complete=filled == 300,
                            max_unknown=max(sum(r[4]) for r in records),
                            observed_median_pct=[round(median(100*r[3][f]/sum(r[3]) for r in valid), 2)
                                                 for f in range(3)] if valid else None))
    return results


def summarize(lines):
    rows, samples, errors = [], [], []
    total = None
    air, details = Counter(), Counter()
    for number, kind, fields in lines:
        try:
            if kind == 'LEDGER_TOTAL':
                total = fields
                seen, sent, queued, dropped, high = (int(fields[k]) for k in
                                                       ('seen', 'sent', 'queued', 'dropped', 'highwater'))
                if sent != len(rows) or seen != sent + queued + dropped or not 0 <= queued <= high <= 512 or dropped:
                    errors.append(f'{number} ledger loss or inconsistent checkpoint')
            elif kind == 'LEDGER':
                data = fields['rows'].split('|')
                n = int(fields['count'])
                if data.pop() or len(data) != n or not 1 <= n <= 8:
                    errors.append(f'{number} malformed batch')
                if int(fields['start']) != len(rows) or int(fields['dropped']):
                    errors.append(f'{number} discontinuity or dropped rows')
                for row in data:
                    tag, ms, epoch, family, entity, resource, a, b, c = row.split(',')
                    values = tuple(map(int, (ms, epoch, family, entity, a, b, c)))
                    if len(tag) != 1 or tag not in TAGS or min(values) < 0 or max(values) >= 2**32 or values[2] > 2:
                        raise ValueError('invalid event')
                    if tag in 'CAX' and values[-1] > 1 or tag == 'B' and values[-2] >= 4:
                        raise ValueError('invalid origin')
                    rows.append((tag, *values, int(resource, 16)))
            elif kind == 'LEDGER_LIVE':
                samples.append((int(fields['epoch']), float(fields['age']), float(fields['sampled']),
                                int(fields['health']) == 1, triple(fields['known_live']), triple(fields['unknown'])))
            elif kind == 'AIR_RESULT':
                requested = int(fields['requested'])
                exhausted = int(fields['selection_exhausted'])
                air['passes'] += 1
                air['zero_request_passes'] += requested == 0
                air['exhausted_zero_request_passes'] += exhausted > 0 and requested == 0
                for name in ('requested','waiting','refused','selection_exhausted','done','queued'):
                    air[name] += int(fields[name])
            elif kind == 'TRACE_OVERFLOW':
                details[fields['kind']] += 1
        except (KeyError, ValueError, OverflowError) as exc:
            errors.append(f'{number} parse error {exc}')

    tags, origins, candidates, sources = Counter(), Counter(), Counter(), Counter()
    births, nulls = [0]*3, [0]*3
    callback_ids = Counter()
    seats = Counter()
    for tag, ms, epoch, family, eid, a, b, c, resource in rows:
        tags[tag] += 1
        if tag in 'QN':
            nulls[family] += tag == 'N'
            sources[tag + '_' + SOURCES.get(b, 'other')] += 1
            if not c or c == 2**32-1:
                sources['missing_source_id'] += 1
        elif tag == 'B':
            births[family] += 1
            callback_ids[epoch, eid] += 1
            origins[ORIGINS[b] if b < 4 else 'invalid'] += 1
            origins['job_active' if a else 'no_active_job'] += 1
        elif tag in 'CAX':
            candidates[tag + ('_located' if c else '_unlocated')] += 1
        elif tag in 'TL':
            seats['dispatch' if tag == 'T' else 'retired'] += b

    closed = total is not None and total.get('reason') == 'reset'
    if closed:
        try:
            if int(total['queued']) or len(rows) != int(total['seen']):
                errors.append('unflushed records at reset')
            if (triple(total['births']) != tuple(births) or triple(total['null_returns']) != tuple(nulls)
                    or any(int(total[o]) != origins[o] for o in ORIGINS)):
                errors.append('final counters disagree')
        except (KeyError, ValueError) as exc:
            errors.append(f'missing reset fields {exc}')
    return dict(closed=closed, journal_complete=closed and bool(rows) and not errors,
                row_count=len(rows), errors=errors[:10], error_count=len(errors), final=total,
                events=tags, epochs=sorted({r[2] for r in rows}), births=births, null_returns=nulls,
                repeated_callback_ids=sum(n-1 for n in callback_ids.values()),
                callbacks=origins, candidates=candidates, constructors=sources, seats=seats,
                detail_overflows=details, air=air, live_windows=windows(samples))


def audit(lines):
    records, segments = [], []
    for number, line in enumerate(lines, 1):
        match = PATTERN.search(line)
        if match:
            kind, payload = match.groups()
            fields = dict(re.findall(r'(\w+)=(\S+)', payload))
            records.append((number, kind, fields))
            if kind == 'LEDGER_TOTAL' and fields.get('reason') == 'reset':
                segments.append(summarize(records))
                records = []
    if records:
        segments.append(summarize(records))
    return dict(faction_order=['bots', 'squids', 'bugs'], segments=segments,
                diagnostic_only=True, assessment='No attribution, placement, visibility or impact proof')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    with parser.parse_args().log.open(encoding='utf-8', errors='replace') as stream:
        print(json.dumps(audit(stream), indent=2))
