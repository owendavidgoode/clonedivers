"""Read saved Chaos35 logs for one mission; never infer living ratios from corpses."""
from __future__ import annotations
import argparse
from datetime import UTC, date, datetime, time, timedelta
import hashlib
import json
from pathlib import Path
import re

FACTIONS = ('bots', 'squids', 'bugs')
MAX_LOG_REORDER_SECONDS = 2.0


def fields(line: str) -> dict[str, str]:
    return dict(re.findall(r'(\w+)=(\S+)', line))


def triple(value: str) -> list[int]:
    parts = value.split(',')
    if len(parts) != 3 or any(not part.isdecimal() for part in parts):
        raise ValueError('Expected three nonnegative counts')
    return [int(part) for part in parts]


def bounds(live: list[int], unknown: list[int]) -> list[tuple[float, float]]:
    total = sum(live)
    if total <= 0:
        return [(0.0, 1.0)] * 3
    return [(live[i] / (total + sum(unknown) - unknown[i]),
             (live[i] + unknown[i]) / (total + unknown[i])) for i in range(3)]


def audit(raw: bytes, log_date: date, start: datetime, end: datetime) -> dict:
    if start.tzinfo is None or end.tzinfo is None or not start < end or end-start >= timedelta(days=1):
        raise ValueError('Explicit ordered UTC mission bounds required')
    start, end = start.astimezone(UTC), end.astimezone(UTC)
    if not log_date <= start.date() <= log_date+timedelta(days=1):
        raise ValueError('Mission window is outside the bounded session dates')
    samples: list[dict] = []
    target = None
    errors = []
    seen = set()
    highwater = None
    date_ambiguous = False
    for number, line in enumerate(raw.decode('utf-8-sig', errors='replace').splitlines(), 1):
        relevant = 'CHAOS_POPULATION_TARGET:' in line or 'CHAOS_POPULATION_HEALTH:' in line
        match = re.match(r'(\d\d):(\d\d):(\d\d\.\d+)', line)
        if not match:
            continue
        hour, minute, second = int(match[1]), int(match[2]), float(match[3])
        if hour >= 24 or minute >= 60 or second >= 60:
            if relevant:
                errors.append({'line': number, 'error': 'Invalid UTC clock'})
            continue
        seconds = hour * 3600 + minute * 60 + second
        if highwater is None:
            stamp = datetime.combine(log_date, time(), UTC)+timedelta(seconds=seconds)
        else:
            # Anchor to the session's first UTC date, including ship records before
            # the first census. Small interleaved callbacks do not move the day.
            midnight = datetime.combine(highwater.date(), time(), UTC)
            candidates = [midnight+timedelta(days=day, seconds=seconds) for day in (-1, 0, 1)]
            candidates.sort(key=lambda candidate: abs((candidate-highwater).total_seconds()))
            stamp = candidates[0]
            delta = (stamp-highwater).total_seconds()
            tied = abs(abs((candidates[1]-highwater).total_seconds())-abs(delta)) < 1e-6
            if tied or delta < -MAX_LOG_REORDER_SECONDS:
                if highwater <= end:
                    errors.append({'line': number, 'error': 'Ambiguous log date/clock order; no mission-day rebasing'})
                date_ambiguous = True
        if date_ambiguous:
            target = None
            continue
        highwater = stamp if highwater is None else max(highwater, stamp)
        if not relevant or not start <= stamp <= end:
            continue
        value = fields(line)
        if 'CHAOS_POPULATION_TARGET:' in line:
            sample = {'utc': stamp.isoformat(), 'seconds': (stamp-start).total_seconds(), 'line': number,
                      'native': value.get('native', '').lower(), 'healthPaired': False,
                      'raw': [int(value.get(f, '-1')) for f in FACTIONS]}
            if stamp in seen:
                errors.append({'line': number, 'error': 'Duplicate census timestamp'})
                target = None
                continue
            if samples and stamp < datetime.fromisoformat(samples[-1]['utc']):
                errors.append({'line': number, 'error': 'Census clock moved backwards'})
                target = None
                continue
            seen.add(stamp)
            samples.append(sample)
            target = sample
        elif 'CHAOS_POPULATION_HEALTH:' in line:
            try:
                if target is None or target['healthPaired'] or not 0 <= (stamp-datetime.fromisoformat(target['utc'])).total_seconds() <= 1:
                    raise ValueError('Health row lacks a unique adjacent target census')
                live, dead, unknown, raw_counts = [triple(value[k]) for k in ('known_live', 'known_dead', 'unknown', 'raw')]
                if raw_counts != target['raw'] or any(raw_counts[i] != live[i]+dead[i]+unknown[i] for i in range(3)):
                    raise ValueError('Health/raw count conservation mismatch')
                if triple(value['selection_possible']) != [live[i]+unknown[i] for i in range(3)]:
                    raise ValueError('Selection count mismatch')
                if target['native'] not in FACTIONS:
                    raise ValueError('Unknown primary faction')
                intervals = bounds(live, unknown)
                tolerance = all(lo >= expected-.05-1e-12 and hi <= expected+.05+1e-12
                                for (lo, hi), expected in zip(intervals, [.8 if f == target['native'] else .1 for f in FACTIONS], strict=True))
                target.update(healthPaired=True, knownLive=live, knownDead=dead, unknown=unknown,
                              guaranteedLivingTotal=sum(live), possibleLivingTotal=sum(live)+sum(unknown),
                              shareIntervals=intervals, withinToleranceForAllUnknownStates=tolerance)
            except (KeyError, ValueError) as error:
                errors.append({'line': number, 'error': str(error)})
    continuous = living_continuous = mature_continuous = longest = living_longest = mature_longest = 0.0
    eligible = []
    mature_count = 0
    previous = None
    for sample in samples:
        mature_now = sample.get('healthPaired', False) and sample['guaranteedLivingTotal'] >= 100 and sample['seconds'] >= 30
        gap = sample['seconds']-previous['seconds'] if previous is not None else 0
        linked = previous is not None and 0 < gap <= 45
        continuous = continuous+gap if linked and sample['healthPaired'] and previous['healthPaired'] else 0
        living_now = sample.get('guaranteedLivingTotal', 0) > 0
        living_before = previous is not None and previous.get('guaranteedLivingTotal', 0) > 0
        living_continuous = living_continuous+gap if linked and living_now and living_before else 0
        previous_mature = previous is not None and previous.get('healthPaired', False) and previous.get('guaranteedLivingTotal', 0) >= 100 and previous['seconds'] >= 30
        mature_continuous = mature_continuous+gap if linked and mature_now and previous_mature else 0
        longest = max(longest, continuous)
        living_longest = max(living_longest, living_continuous)
        mature_longest = max(mature_longest, mature_continuous)
        if mature_now:
            mature_count += 1
        possible_mature = sample['seconds'] >= 30 and sample.get('possibleLivingTotal', sum(sample['raw'])) >= 100
        if possible_mature:
            eligible.append(bool(mature_now and sample['withinToleranceForAllUnknownStates']))
        previous = sample
    fraction = sum(eligible)/len(eligible) if eligible else None
    composition = not errors and len(eligible) >= 3 and mature_longest >= 120 and fraction >= .8 and all(eligible[-3:])
    return {'logSha256': hashlib.sha256(raw).hexdigest(), 'missionStart': start.isoformat(), 'missionEnd': end.isoformat(),
            'sampleCount': len(samples), 'samples': samples, 'errors': errors,
            'continuousHealthCensusSeconds': longest, 'continuousKnownLivingCensusSeconds': living_longest, 'continuousMatureCensusSeconds': mature_longest,
            'matureSampleCount': mature_count, 'potentiallyMatureSampleCount': len(eligible), 'potentiallyMatureWithinToleranceFraction': fraction,
            'gates': {'longLivingCensus': 'pass' if not errors and living_longest >= 600 else 'insufficient',
                      'livingComposition': 'pass' if composition else 'insufficient'},
            'releaseQualified': False,
            'logDateMeaning': 'UTC date of the first timestamped session record, not the mission date or local log-header date; clocks reordered by more than2s make later day attribution unknown',
            'criteria': '600s census with confirmed living actors; >=100 known-living after30s; 120s uninterrupted mature census; >=80% potentially mature samples and final3 such samples must qualify within80/10/10 +/-5 points for every possible state of unknown actors. Unknown/unpaired potentially mature rows count against composition; missing/nonmature rows break continuity. Actor combat/AI/heavy species, cohorts and objective/extraction remain separate.'}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log', type=Path, required=True)
    parser.add_argument('--log-date', type=date.fromisoformat, required=True)
    parser.add_argument('--start', type=datetime.fromisoformat, required=True)
    parser.add_argument('--end', type=datetime.fromisoformat, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    result = audit(args.log.read_bytes(), args.log_date, args.start, args.end)
    with args.output.open('x', encoding='utf-8') as output:
        json.dump(result, output, indent=2)
        output.write('\n')
    print(json.dumps({k: v for k, v in result.items() if k != 'samples'}))
