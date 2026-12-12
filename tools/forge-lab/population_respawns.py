"""Correlate archived status, player inventory and local secondary events.

This report does not infer ticket debit, teammate identity, attribution of
respawn or dispatch from a harness event. Input must cover one session <12 h.
"""
import argparse
from datetime import datetime
from pathlib import Path
import re
import json


def seconds(utc):
    t=datetime.fromisoformat(utc)
    if t.utcoffset() is None:
        raise ValueError('missing time zone')
    return t.timestamp()


def sightings(lines, pattern, start):
    for line in lines:
        match=re.match(r'(\d\d):(\d\d):(\d\d\.\d+).*?'+pattern,line)
        if match:
            t=int(match[1])*3600+int(match[2])*60+float(match[3])
            yield start+(t-start+43200)%86400-43200,match.groups()[3:]


def review(stages, shield, melee):
    rows=list(stages)
    start=seconds(rows[0]['utc'])
    if not 0 <= seconds(rows[-1]['utc'])-start < 43200:
        raise ValueError('session too long or unordered')
    avatars=list(sightings(shield,r'Found your Helldiver \(avatar (\d+), inventory row 0\)',start))
    equips=list(sightings(melee,'staying armed for next respawn',start))
    missions=[t for t,_ in sightings(melee,'mission start: preloaded',start)]
    pending=None
    results=[]
    for row in rows:
        t=seconds(row['utc'])
        if row['event']!='status':
            if pending and row['event'].startswith('reinforce'):
                pending['harness'].append(row['event'])
            continue
        if row['state']!=4:
            pending=None
        elif row['life']==2 and not pending:
            pending=dict(observed=row['utc'],harness=[],status='unresolved')
            results.append(pending)
        elif row['life']==3 and pending:
            lower=seconds(pending['observed'])
            boundary=max((m for m in missions if m<=t),default=None)
            before=[int(v[0]) for x,v in avatars if boundary is not None and boundary<=x<lower]
            after=[int(v[0]) for x,v in avatars if lower<=x<=t]
            equipment=[round(x-lower,3) for x,_ in equips if lower<=x<=t]
            strong=(before and len(after)==1 and after[0]!=before[-1] and len(equipment)==1)
            pending.update(status='new avatar and secondary' if strong else 'status only',
                           previous=before[-1] if before else None,observations=after,
                           equipment_after_s=equipment,alive=row['utc'],poll_gap_s=round(t-lower,3))
            pending=None
    return dict(events=results,limit=__doc__)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('stages',type=Path)
    p.add_argument('session',type=Path)
    args=p.parse_args()
    def read(path):
        return path.read_text(encoding='utf-8-sig',errors='replace').splitlines()
    print(json.dumps(review(map(json.loads,read(args.stages)),
        read(args.session/'mod-cowboybingus.vanilla-plus-megapack.log'),
        read(args.session/'mod-vibeslacker.dedicated-melee-slot.log')),indent=2))
