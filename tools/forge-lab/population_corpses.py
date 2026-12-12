"""Read .12 corpse queue ledgers and .11 capped logs without inferring visibility."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re

KINDS = dict(phase='P', wrapper='W', handoff='H', replaced='X', unseen='U', descriptor_change='D')
KEY = re.compile(r'CC_(LEDGER_TOTAL|LEDGER|QUEUE|REMOVE_REQUEST): (.*)')


def record(tag, stamp, eid, unit, resource, phase, age, delay, tier, flags):
    if tag not in {'P','W','H','X','U','D','R'} or phase not in (1,2) or (tier is not None and not 0 <= tier <= 3):
        raise ValueError('invalid row')
    return dict(tag=tag, stamp_ms=stamp, entity=eid, unit=unit, resource=f'{resource:016x}',
                phase=phase, age_ms=age, delay_ms=delay, tier=tier, flags=flags)


def decode(fields):
    data = fields['rows'].split('|')
    if data.pop() or not 1 <= len(data) <= 6 or len(data) != int(fields['count']):
        raise ValueError('incomplete batch')
    for text in data:
        tag, stamp, eid, unit, resource, phase, age, delay, tier, flags = text.split(',')
        yield record(tag, int(stamp), int(eid), int(unit), int(resource,16), int(phase),
                     int(age), int(delay), int(tier), int(flags))


def legacy(kind, fields):
    flags = int(fields['requested'])
    if kind == 'REMOVE_REQUEST':
        flags |= {'observed_absent_record':2, 'observed_terminal':4}.get(fields['health'], 0)
    return record('R' if kind == 'REMOVE_REQUEST' else KINDS[fields['event']],
                  round(float(fields['factory_time'])*1000), int(fields['entity']),
                  int(fields['unit']), int(fields['resource'],16), int(fields['native_phase']),
                  round(float(fields['queue_age'])*1000), round(float(fields.get('delay',0))*1000),
                  int(fields['tier']) if 'tier' in fields else None, flags)


def describe(epoch, rows, last, errors, detail):
    tags = Counter(r['tag'] for r in rows)
    closed = bool(last and last.get('closed') == '1')
    if closed and (last.get('pending') != '0' or last.get('seen') != str(len(rows)) or
                   last.get('requests') != str(tags['R']) or last.get('unseen') != str(tags['U'])):
        errors.append('reset totals differ')
    requests = [r for r in rows if r['tag'] == 'R']
    missing = [r for r in rows if r['tag'] == 'U' and not r['flags'] & 1 and r['age_ms'] < r['delay_ms']]
    candidates = []
    for old, new in zip(rows, rows[1:]):
        # Same unit does not prove the renderer or death model survived a swap.
        if (old['tag'] != 'X' or old['phase'] != 1 or new['tag'] != 'P' or new['phase'] != 2 or
                old['entity'] == new['entity'] or
                any(old[k] != new[k] for k in ('unit','stamp_ms','resource'))):
            continue
        candidates.append(dict(unit=old['unit'], resource=old['resource'], first=old['entity'],
                               second=new['entity'], replaced_ms=old['age_ms'], at_ms=new['stamp_ms']))
    exits = {(r['unit'], r['resource'], r['entity']):r for r in missing}
    for pair in candidates:
        exit_row = exits.get((pair['unit'], pair['resource'], pair['second']))
        if exit_row and exit_row['stamp_ms'] >= pair['at_ms']:
            pair['unseen_ms'] = exit_row['age_ms']
            pair['combined_observed_ms'] = pair['replaced_ms'] + exit_row['stamp_ms'] - pair['at_ms']
    result = dict(epoch=epoch, closed=closed, queue_log_complete=closed and bool(rows) and not errors,
                  errors=errors, last_checkpoint=last, events=tags, queue_rows=len(rows),
                  unrequested_unseen_below_delay=len(missing), adjacent_same_resource_candidates=candidates,
                  request_min_ms=min((r['age_ms'] for r in requests), default=None),
                  request_max_ms=max((r['age_ms'] for r in requests), default=None),
                  requests_below_logged_delay=sum(r['age_ms']<r['delay_ms'] for r in requests),
                  no_delay_logged=sum(not r['delay_ms'] for r in requests),
                  absent_health=sum(bool(r['flags']&2) for r in requests),
                  terminal_health=sum(bool(r['flags']&4) for r in requests))
    if detail:
        result['rows'] = rows
    return result


def audit(lines, detail=False):
    grouped, errors, last = defaultdict(list), defaultdict(list), {}
    initial, legacy_errors = [], []
    for i, text in enumerate(lines, 1):
        match = KEY.search(text)
        if not match:
            continue
        kind, payload = match.groups()
        fields = dict(re.findall(r'(\w+)=(\S+)', payload))
        if kind in ('QUEUE', 'REMOVE_REQUEST'):
            try:
                initial.append(legacy(kind, fields))
            except (ValueError, KeyError) as err:
                legacy_errors.append(f'{i} {err}')
            continue
        epoch = fields.get('epoch','unknown')
        rows = grouped[epoch]
        try:
            if epoch=='unknown' or last.get(epoch,{}).get('closed')=='1':
                errors[epoch].append(f'{i} invalid epoch transition')
            if int(fields['dropped']):
                errors[epoch].append(f'{i} overflow')
            if kind == 'LEDGER':
                if int(fields['start']) != len(rows):
                    errors[epoch].append(f'{i} sequence gap')
                rows.extend(decode(fields))
            else:
                last[epoch]=fields
                sent=int(fields['sent'])
                if sent != len(rows) or sent+int(fields['pending'])+int(fields['dropped']) != int(fields['seen']):
                    errors[epoch].append(f'{i} counter mismatch')
        except (KeyError, ValueError, IndexError) as err:
            errors[epoch].append(f'{i} {err}')
    epochs = [describe(k,v,last.get(k),errors[k],detail) for k,v in grouped.items()]
    if not epochs and initial:
        epochs.append(describe('legacy-capped',initial,None,legacy_errors,detail))
    return dict(epochs=epochs, renderer='unknown', diagnostic_only=True,
                limitation='Epochs are tracking intervals. A queue exit, replacement or request cannot prove disappearance.')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log',type=Path)
    parser.add_argument('--detail',action='store_true')
    args=parser.parse_args()
    with args.log.open(encoding='utf-8', errors='replace') as stream:
        print(json.dumps(audit(stream,args.detail),indent=2))
