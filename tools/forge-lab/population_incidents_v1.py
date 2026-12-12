"""Offline version 1 comparison of the ten r22 local03 holds and five r23 sessions.

Input is the archived r22-24 folder and persistent folder. Never infer a
successful clear, crash cause or an unlogged zero from a completed hold.
"""
import argparse
from collections import Counter
from datetime import datetime
import json
from pathlib import Path
import re
from statistics import median


def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def lines(path):
    return path.read_text(encoding='utf-8-sig',errors='replace').splitlines()


def seconds(text):
    if 'T' in text:
        parsed = datetime.fromisoformat(text)
        if parsed.utcoffset() is None:
            raise ValueError('missing UTC offset')
        return parsed.timestamp() % 86400
    h,m,s = map(float,text.split(':'))
    return 3600*h + 60*m + s


def delta(end,start):
    return round((end-start+43200)%86400-43200,3)


def cutoff(review, clean):
    if review['faults']:
        row = review['faults'][0]
        return seconds(row[0]),'fault'
    stalls = [re.match(r'(\S+) MAIN_THREAD_STALL_SAMPLE: gap_ms=(\d+) state=4\b',s) for s in clean]
    times = [seconds(m[1])-int(m[2])/1000 for m in stalls if m]
    if len(times)!=1:
        raise ValueError('missing or ambiguous stall timing')
    return times[0],'stall'


def classify(text):
    known = {'CHAOS_OWNED_ALIAS_BIRTH':'alias', 'CHAOS_TRANSPORT_SPAWN':'transport',
             'CHAOS_BREACH_SOURCE':'breach', 'CHAOS_SENSOR_NODE':'sensor',
             'SEAF_LAAT_SHOTDOWN':'shotdown', 'HEAVY_SEAF_CULL':'cull',
             'SEAF_LAAT_ENROLL':'enroll', 'SEAF_LAAT_ARRIVAL':'arrival',
             'CC_REMOVE_REQUEST':'corpse', 'CHAOS_THEATER_TELEMETRY':'live'}
    prefix = text.partition(':')[0]
    if prefix=='CHAOS_ORIGINAL_VARIANT_REQUEST' and 'resource=bc242702fb46b7e7 ' in text:
        yield 'voxOriginalRequest',1
    if prefix == 'explosions':
        match = re.match(r'explosions: type (\d+) x(\d+)',text)
        if match:
            yield 'explosions',int(match[2])
            yield 'type'+match[1],int(match[2])
    if prefix in known:
        if prefix=='CHAOS_SENSOR_NODE' and 'corrected=' not in text:
            return
        if prefix=='CHAOS_SENSOR_NODE' and 'resource=bc242702fb46b7e7 ' in text:
            yield 'voxCorrection',1
        if prefix=='HEAVY_SEAF_CULL' and 'culled=' not in text:
            return
        if prefix=='CHAOS_THEATER_TELEMETRY':
            yield 'live',{k:int(v) for k,v in re.findall(r'(\w+)=(\d+)\b',text)
                          if k in ('real_em_live','walking_ai','chaos_tracked','em_free','queued','air_f','air_e')}
        else:
            yield known[prefix],1
        if prefix=='SEAF_LAAT_SHOTDOWN' and 'passengers_cleared=6' in text:
            yield 'sixSeats',1


def records(session,start,length):
    result = []
    for name in ('mod-clonedivers.chaos-invasions','mod-local.heavy-seaf-presence',
                 'mod-local.faster-corpse-cleanup','coop-diagnostics'):
        for row in lines(session/(name+'.log')):
            if not re.match(r'^\d\d:\d\d:\d\d\.\d+ ',row):
                continue
            clock, text = row.split(' ',1)
            time = delta(seconds(clock),start)
            if 0<=time<length:
                result.extend((time,k,v) for k,v in classify(text))
    return sorted(result,key=lambda r:r[0])


def window(records, lo, hi):
    if hi<=lo:
        raise ValueError('invalid interval')
    live, counts, recent = [],Counter(),{}
    for time,key,value in records:
        if not lo<=time<hi:
            continue
        if key=='live':
            live.append(value)
            continue
        if key=='sixSeats' and 'cull' in recent and (hi-time)<=recent['cull']<=(hi-time+1):
            counts['cullWithin1sBeforeSixSeats'] += 1
        counts[key]+=value
        recent[key]=round(hi-time,3)
    return dict(seconds=round(hi-lo,3), counts=counts,
                latestSecondsBeforeEnd={k:v for k,v in recent.items() if not k.startswith('type')},
                lastLive=live[-1] if live else None, samples=len(live),
                median={k:median(v[k] for v in live) for k in live[0]} if live else None,
                peak={k:max(v[k] for v in live) for k in live[0]} if live else None)


def episode(label,session,landing,end,status,mode,mission_type=None):
    start=seconds(landing['in_control'])
    length=delta(end,start)
    rows=records(session,start,length)
    if not any(k=='live' for _,k,_ in rows):
        raise ValueError('no telemetry for '+label)
    mods={m['id']:[m['version'],m['hash']] for m in read(session/'modset.json')['mods']}
    signatures = []
    for row in lines(session/'mod-clonedivers.chaos-invasions.log'):
        if ' CHAOS_SENSOR_NODE: corrected=' in row:
            dt=delta(seconds(row.split()[0]),start)
            if 0<=dt<length:
                signatures.append(dict(secondsBeforeEnd=round(length-dt,3),
                                       **dict(re.findall(r'(resource|entity|node|count|action)=(\S+)',row))))
    return dict(label=label, sensors=signatures, outcome=status, mode=mode, planet=landing['planet'],
                mission=landing['mission'], difficulty=landing['difficulty'], missionType=mission_type,
                mods=mods, full=window(rows,0,length), last10=window(rows,max(0,length-10),length),
                first120=window(rows,0,120) if length>=120 else None)


def analyze(harness,persistent):
    result=[]
    for file in sorted(harness.glob('*-local03-1211-*/report.json')):
        r=read(file)
        if not r.get('completed'):
            continue
        events={k:v for k,v in r['events']}
        if events['stop']['clean'] is not True or 'shot return' not in events:
            raise ValueError('missing return or clean exit')
        folder=harness/'harness'/'runs'/Path(events['session']['run'].replace('\\','/')).name/'hellforge-session'
        landed=events['landing']
        result.append(episode(r['start'], folder, landed,
                              seconds(landed['in_control'])+events['hold'],'clean hold',r['mode']))
    base_count=len(result)
    if base_count!=10:
        raise ValueError('expected ten completed local03 captures')
    for label in ('r23probe01','r23nocensus01','r23nocensus02','r23noair01','r23noairlighter01'):
        stage=persistent/'live'/label
        session=Path(read(stage/'session.json')['hellforge_run'])
        events=[json.loads(s) for s in lines(stage/'stages.jsonl')]
        matches=[e['fixture'] for e in events if e['event']=='board-match']
        for landing in (e for e in events if e['event']=='landing'):
            number=landing['round']
            returns=[e for e in events if e['event']=='return' and e['round']==number]
            if returns:
                # Exclude ship/loading time. First mission reset after this landing.
                resets=[seconds(s.split()[0]) for s in lines(session/'mod-clonedivers.chaos-invasions.log')
                        if ' CHAOS_MISSION_RESET:' in s and delta(seconds(s.split()[0]),seconds(landing['in_control']))>0]
                end,status=resets[0],'reset before return'
            else:
                end,status=cutoff(read(persistent/'incidents'/label/'review.json'),
                                  lines(session/'mod-clonedivers.clean-exit.log'))
            m=[x for x in matches if (x['planet'],x['mission'])==(landing['planet'],landing['mission'])]
            result.append(episode(label+'-'+str(number),session,landing,end,status,events[0]['mode'],
                                  m[0]['mission_type'] if len(m)==1 else None))
    return dict(schema=1, baselineCount=base_count, episodes=result,
                limits='Assisted, unequal exposure. Start rounded to seconds. Event counts are logged observations. '
                       'A grouped explosion line contributes its multiplicity, not attribution to every actor. '
                       'Culls and other diagnostics may be suppressed. Complete hold means controlled return only.')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('harness',type=Path)
    parser.add_argument('persistent',type=Path)
    args=parser.parse_args()
    print(json.dumps(analyze(args.harness,args.persistent),indent=2))
