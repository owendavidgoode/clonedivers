"""Prepare an unlaunched D12 trial from a fresh, root-captured catalogue only.

Offline: no session connection, staging, input, mission selection, or launch.
The catalogue envelope must contain pid/run/hellforge_run/capturedUtc and missions.
"""
from __future__ import annotations

import argparse
from datetime import UTC, datetime
import hashlib
import json
from pathlib import Path


FAMILIES = (85, 89)
REGIONS = ((1,), (1, 4))


def prepare(prior: dict, catalogue: dict, now: datetime) -> dict:
    for field in ('pid', 'run', 'hellforge_run'):
        if not prior.get(field) or catalogue.get(field) != prior[field]:
            raise ValueError(f'Catalogue must match prior {field}')
    if any(prior.get(k) for k in ('stop', 'cleanupEndedUtc', 'restorationVerified', 'restored')):
        raise ValueError('Prior game session has stopped or restored')
    captured = datetime.fromisoformat(catalogue['capturedUtc'])
    if captured.tzinfo is None or not 0 <= (now-captured).total_seconds() <= 300:
        raise ValueError('Catalogue must be a fresh aware timestamp, at most five minutes old')
    rows = catalogue['missions']
    if not isinstance(rows, list):
        raise ValueError('Catalogue missions must be a list')
    matches = []
    for row in rows:
        required = ('planet', 'difficulty', 'operation_index', 'record_index', 'mission',
                    'mission_type', 'seed', 'race')
        if any(type(row.get(k)) is not int for k in required):
            raise ValueError('Catalogue contains an incomplete fixture')
        if row['planet'] != 100 or row['difficulty'] != 12:
            raise ValueError('Catalogue must contain only declared planet100/D12 records')
        if row['mission_type'] in FAMILIES and tuple(row.get('region_tags') or ()) in REGIONS:
            matches.append(row)
    fixture = next((row for family in FAMILIES for row in matches
                    if row['mission_type'] == family), None)
    result = {k: prior[k] for k in ('pid', 'run', 'hellforge_run', 'candidate',
                                   'candidateSha256', 'localizationCandidate',
                                   'localizationSha256', 'backup') if k in prior}
    result.update(
        status='awaiting-ordinary-selection' if fixture else 'declared-fixture-unavailable',
        preparedUtc=now.isoformat(), deployment=False, stagingRequired=False,
        observationBudgetSeconds=2700,
        declaredSearch={'planets': [100], 'difficulty': 12, 'missionTypes': list(FAMILIES),
                        'regionTagSets': [list(tags) for tags in REGIONS],
                        'noReroll': True, 'purpose': 'Ordinary D12 completion and extraction'},
        observedCatalogue=catalogue, selection={'fixture': fixture},
        observedMandatoryObjectives=[],
        acceptance=['Accepted HTTP200 Mission/Start and Mission/end for the same new mission UUID',
                    'D12 difficulty and exact fixture independently verified after ordinary selection',
                    'Every required current HUD stage completed; end missionSuccess true',
                    'Required objectives succeeded and actual participant extracted',
                    'Visible debrief/statistics/rewards; no native fault'],
        pending=['Save accepted prior D1 end and visible debrief/ship evidence',
                 'Recheck active PID/run, no native crash, ship and ordinary D12 UI',
                 'Verify exact current fixture; review actual terrain map and current cursor',
                 'Confirm reviewed drop, ordinary loadout/Ready, accepted new Mission/Start',
                 'Record actual landedUtc and new mission UUID only after landing'],
        note='Preparation is not launch authorization or runtime acceptance. No landedUtc is fabricated.')
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--prior', type=Path, required=True)
    parser.add_argument('--catalogue', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    prior_bytes, catalogue_bytes = args.prior.read_bytes(), args.catalogue.read_bytes()
    result = prepare(json.loads(prior_bytes), json.loads(catalogue_bytes), datetime.now(UTC))
    result['provenance'] = {
        'priorReceipt': str(args.prior.resolve()), 'priorSha256': hashlib.sha256(prior_bytes).hexdigest(),
        'catalogueReceipt': str(args.catalogue.resolve()),
        'catalogueSha256': hashlib.sha256(catalogue_bytes).hexdigest(),
        'preparerSha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest()}
    with args.out.open('x', encoding='utf-8') as stream:
        json.dump(result, stream, indent=2)
        stream.write('\n')
    print(json.dumps({'status': result['status'], 'fixture': result['selection']['fixture'],
                      'receipt': str(args.out.resolve())}))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
