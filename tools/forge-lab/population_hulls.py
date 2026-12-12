"""Match archived Empire hull samples with ordinary camera screenshot times.

Positions are debug-camera observations. A matching time and world are not
evidence of the rendered POV. Never write a live origin file from this report.
"""
import argparse
from collections import Counter, defaultdict
from datetime import datetime
import hashlib
import json
from math import atan2, degrees, dist, hypot, isfinite
from pathlib import Path
import re


def vector(text):
    values = tuple(map(float,text.split(',')))
    if len(values) != 3 or not all(isfinite(v) and abs(v) < 1e6 for v in values):
        raise ValueError('unknown vector')
    return values


def load_samples(lines):
    samples = {}
    rows = defaultdict(list)
    for line in lines:
        record = re.match(r'(\d\d:\d\d:\d\d\.\d+) QA_EMPIRE (SAMPLE|ROW) ',line)
        if not record:
            continue
        time,kind = record.groups()
        values = dict(re.findall(r'(\w+)=(\S+)',line))
        n = int(values['n'])
        if kind=='ROW':
            if values.get('label') == 'a':
                rows[n].append(values)
        elif n in samples:
            raise ValueError('ambiguous sample number across sessions')
        else:
            h,m,s = map(float,time.split(':'))
            samples[n]=dict(values,t=h*3600+m*60+s,rows=rows[n])
    return samples


def delta(s,t):
    return (s-t+43200)%86400-43200


def association(samples, utc):
    precise = datetime.fromisoformat(utc)
    if precise.utcoffset() is None:
        return dict(reason='missing UTC offset')
    t = precise.timestamp()%86400
    n = min(samples, key=lambda i:abs(delta(samples[i]['t'],t)), default=None)
    if n is None or abs(delta(samples[n]['t'],t))>1.25:
        return dict(reason='missing contemporaneous sample')
    if not all(i in samples for i in (n-1,n,n+1)):
        return dict(reason='missing adjacent sample')
    group = [samples[i] for i in (n-1,n,n+1)]
    if not (1.5 < delta(group[1]['t'],group[0]['t']) < 2.6 and
            1.5 < delta(group[2]['t'],group[1]['t']) < 2.6):
        return dict(reason='sample cadence gap')
    if any(item.get('state')!='4' or item.get('gen')!=group[1].get('gen') for item in group):
        return dict(reason='outside stable surface world')
    if any(item.get('a')!='1/4/4' or len(item['rows'])!=4 for item in group):
        return dict(reason='missing selector or incomplete four-hull observation')
    try:
        cams = [vector(s['camera']) for s in group]
        if max(dist(x,cams[1]) for x in cams)>5 or cams[1]==(0,0,0):
            return dict(reason='unstable debug camera')
        poses=[]
        for sample in group:
            if any(r.get('gen')!=sample['gen'] or r.get('state')!='4' or
                   r.get('continuous')!='1' for r in sample['rows']):
                return dict(reason='world or continuity mismatch')
            poses.append({int(r['serial']):vector(r['pos']) for r in sample['rows']})
        if any(len(p)!=4 or set(p)!=set(poses[1]) or len(set(p.values()))!=4 for p in poses):
            return dict(reason='ambiguous or replaced identity')
        aim=[]
        for serial,pos in sorted(poses[1].items()):
            if any(dist(p[serial],pos)>5 for p in poses):
                return dict(reason='unstable hull')
            x,y,z = [u-v for u,v in zip(pos,cams[1])]
            if z<=0 or hypot(x,y)<1:
                return dict(reason='camera not below hull')
            aim.append(dict(serial=serial,xyz=pos,azimuth_from_positive_x_deg=round(degrees(atan2(y,x))%360,2),
                            elevation_deg=round(degrees(atan2(z,hypot(x,y))),2)))
    except (KeyError,ValueError):
        return dict(reason='missing or invalid pose')
    return dict(reason='manual review only',samples=[n-1,n,n+1],world=group[1]['gen'],
                dt_ms=round(delta(group[1]['t'],t)*1000),camera=cams[1],aim=aim)


def review(log, stages):
    samples = load_samples(log.read_text(encoding='utf-8',errors='replace').splitlines())
    frames=[]
    for line in stages.read_text(encoding='utf-8').splitlines():
        row=json.loads(line)
        if row.get('event')!='frame':
            continue
        name=row['file']
        path=stages.parent/name
        info = association(samples,row['utc'])
        if path.suffix.lower()!='.png' or path.resolve().parent!=stages.parent.resolve() or not path.is_file():
            info=dict(reason='missing original frame')
        else:
            info['sha256']=hashlib.sha256(path.read_bytes()).hexdigest()
        frames.append(dict(file=name,utc=row['utc'],**info))
    return dict(counts=Counter(f['reason'] for f in frames),frames=frames,qualified=False,
                limitation='No proof of hull visibility, active POV, targeting or hostile origins')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('log',type=Path)
    p.add_argument('stages',type=Path)
    args=p.parse_args()
    print(json.dumps(review(args.log,args.stages),indent=2))
