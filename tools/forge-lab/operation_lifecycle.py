"""Reconcile saved mission transitions and progression diagnostics.

No profile or game access. A result is evidence of a request, never proof of a
debit, an unlock, the HUD timer, a payout or the required status of a site.
"""
import argparse
from collections import Counter
from datetime import datetime, timezone
import hashlib
import re
import json
from pathlib import Path
from uuid import UUID

from operation_receipt import CAP, START, events, number, receipt, require


def participant_set(values):
    require(isinstance(values, list) and values and
            all(isinstance(value, str) and value.strip() for value in values),
            "missing participant identity")
    require(len(set(values)) == len(values), "duplicate participant identity")
    return set(values)


def recorded_body(backend, event):
    data = (backend / 'mission-bodies' / event['file']).read_bytes()
    require(hashlib.sha256(data).hexdigest() == event['sha256'], 'body changed during review')
    return json.loads(data)


def registration(lines, first_read):
    # Mod logs only have UTC time of day. This comparison is meaningful
    # exclusively within the same session, less than half a day apart.
    syncs, names = [], set()
    for line in lines:
        if ' CHAOS_INIT: ' in line:
            label = re.search(r' d12_name="([^"]+)"', line)
            if label:
                names.add(label.group(1))
        if first_read and ' CHAOS_D12_ITEM: synced mixId=2686115976 copyOf=2695783738 level=12 ' in line:
            t = datetime.strptime(line.split()[0],'%H:%M:%S.%f')
            ref = datetime.fromisoformat(first_read.replace('Z','+00:00'))
            require(ref.utcoffset() == timezone.utc.utcoffset(ref),'non-UTC progression read')
            elapsed = (ref - ref.replace(hour=t.hour,minute=t.minute,second=t.second,
                                         microsecond=t.microsecond)).total_seconds()
            syncs.append(round((elapsed + 43200) % 86400 - 43200, 6))
    before = [v for v in syncs if v>0]
    return dict(initialD12Names=sorted(names), firstProgressionReadUtc=first_read,
                lastD12SyncBeforeReadSeconds=min(before) if before else None,
                order='sync before read' if before else 'late sync' if syncs and max(syncs)<0 else 'unknown',
                carouselVerified=False)


def diagnostics(backend):
    """Keep non-mission service observations unbound. No ID in consume body."""
    stats, progression, updates = Counter(), Counter(), Counter()
    first_read = None
    accepted = 0
    for line in (backend / 'requests.jsonl').read_text(encoding='utf-8-sig').splitlines():
        row = json.loads(line)
        route = row['path']
        if route.startswith('/Stats/profile/') and route.endswith('/summary'):
            stats[str(row['status'])] += 1
        elif route == '/Progression/inventory/consume':
            if (row['method'], row['status'], row['mode'], row['authorization'], row['outcome']) == (
                    'POST', 200, 'LocalSession', 'session_known', 'items_consumed'):
                accepted += 1
        elif route == '/Progression' or route.startswith('/Progression/'):
            progression[str(row['status'])] += 1
            if (route == '/Progression' and first_read is None and row['status']==200 and
                    row['method']=='GET' and row['outcome']=='local_profile'):
                first_read = row['timeUtc']
        elif route in ('/Operation/Update','/Operation/Mission/Update','/Operation/Mission/Activity'):
            updates[route + ' ' + str(row['status'])] += 1
    hashes = Counter(hashlib.sha256(p.read_bytes()).hexdigest()
                     for p in (backend / 'mission-bodies').glob('*-Progression_inventory_consume.json'))
    log = backend.parent/'mod-clonedivers.chaos-invasions.log'
    lines = log.read_text(encoding='utf-8-sig',errors='replace').splitlines() if log.is_file() else []
    return dict(registration=registration(lines,first_read),
                profileSummaryStatuses=stats, progressionStatuses=progression, updateStatuses=updates,
                inventoryConsume=dict(accepted=accepted, bodies=sum(hashes.values()),
                                      repeatedBodies=sum(n-1 for n in hashes.values()),
                                      debitVerified=False, missionBound=False))


def assess(backend, *, include_diagnostics=True):
    backend = Path(backend)
    original = receipt(backend)
    starts, identifiers, caps = {}, set(), {}
    start = None
    # The base receipt keeps the latest cap. Revisit every cap so an abandoned
    # identity cannot be silently reused, even with an identical operation ID.
    for route, body, event in events(backend):
        if route == START:
            start = event['file']
            starts[start] = event['sha256']
        elif route == CAP:
            mid = body['missionId']
            require(UUID(mid).int != 0, 'zero mission identity')
            if start not in caps:
                require(mid not in identifiers, 'mission identity reused across starts')
                identifiers.add(mid)
                caps[start] = []
            caps[start].append(number(body, 'maxRewards'))
    result = []
    for mission in original['missions']:
        create = recorded_body(backend, mission['create'])
        begin = recorded_body(backend, mission['start'])
        key = mission['start']['file']
        require(starts.get(key) == mission['start']['sha256'], 'start changed during review')
        matches = [op for op in create['operations'] if op['id'] == mission['operationId']]
        require(len(matches) == 1, 'ambiguous operation in create')
        op = matches[0]
        require(number(op, 'warId') == number(begin, 'warId'), 'war changed at start')
        invited = participant_set(begin['participants'])
        entry, = [m for m in op['missions'] if m['index'] == mission['missionIndex']]
        record = dict(mission, rewardCaps=caps.get(key, []), startParticipants=len(invited),
                      race=number(op, 'race'), campaignId=number(op, 'campaignId'),
                      warId=number(op, 'warId'), backendType=number(entry, 'type'))
        if mission['state'] == 'ended':
            end = recorded_body(backend, mission['end'])
            for field, name in [('warSeasonId','warId'), ('race','race'), ('type','backendType'),
                                ('campaignId','campaignId')]:
                require(number(end, field) == record[name], 'terminal mismatch ' + field)
            returned = participant_set([p['platformAccountId'] for p in end['participants']])
            # A legitimate late join or departure can change the roster. Such
            # a trace cannot certify that the same players extracted.
            record.update(sameRoster=invited == returned, joined=len(returned-invited),
                          absent=len(invited-returned), recordedObjectives=[
                              dict(ordinal=i, **obj) for i,obj in enumerate(mission['objectives'])],
                          extractionOfStarters=sum(p['extracted'] for p in end['participants']
                                                   if p['platformAccountId'] in invited))
        result.append(record)
    transitions = []
    for before, after in zip(result, result[1:]):
        if before['state'] == 'abandoned':
            transitions.append(dict(previous=before.get('missionId'), following=after.get('missionId'),
                                    abandonUtc=before['abandon']['timeUtc'], nextStartUtc=after['start']['timeUtc'],
                                    withdrawalUiVerified=False))
    return dict(original, lifecycleSchema=1, missions=result, service=diagnostics(backend) if include_diagnostics else None,
                afterAbandon=transitions, mandatorySitesVerified=False, unlockVerified=False,
                statsVerified=False, progressionVerified=False)


def compare_sites(mission, observed):
    """Check an independently reviewed complete ordered site list for one end.

    Observations must explicitly name every ordinal, including optional sites.
    Identical IDs at distinct positions are deliberately not collapsed. The
    backend does not provide unique site keys or mandatory flags.
    """
    require(mission['state'] == 'ended' and mission.get('missionId') and
            observed.get('missionId') == mission['missionId'], 'missing or mismatched end identity')
    sites = observed['sites']
    require(isinstance(sites, list) and sites and len(sites) == len(mission['recordedObjectives']),
            'incomplete objective observations')
    required, failed = [], []
    for event, site in zip(mission['recordedObjectives'], sites):
        require(number(site,'ordinal') == event['ordinal'] and number(site,'id') == event['id'] and
                site['succeeded'] is event['succeeded'] and type(site['required']) is bool,
                'site order, identity, requirement or outcome mismatch')
        if site['required']:
            required.append(event['ordinal'])
            if not event['succeeded']:
                failed.append(event['ordinal'])
    require(required, 'no mandatory site observed')
    return dict(requiredOrdinals=required, failedRequiredOrdinals=failed,
                backendMissionSuccess=mission['missionSuccess'], physicalSiteIdentityVerified=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('backend', type=Path)
    parser.add_argument('--sites', type=Path, help='independently reviewed mission ID and ordered site observations')
    args = parser.parse_args()
    try:
        report = assess(args.backend)
        if args.sites:
            observed = json.loads(args.sites.read_text(encoding='utf-8-sig'))
            matches = [m for m in report['missions'] if m.get('missionId') == observed.get('missionId')]
            require(len(matches)==1, 'missing or ambiguous observation identity')
            report['siteComparison'] = compare_sites(matches[0],observed)
        print(json.dumps(report,indent=2))
    except (ValueError, OSError, KeyError, TypeError, AttributeError) as exc:
        parser.error(f'incomplete lifecycle evidence ({exc})')
