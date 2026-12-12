"""Review existing companion summaries and correlate possible targets within each run.

The two logs have no shared time base. EIDs can be reused. A unique match
is a lead for review, never proof of a hit or of visible laser operation.
"""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re


def review(log, chaos):
    candidates=defaultdict(list)
    for line in chaos.splitlines():
        match=re.search(r'CHAOS_(OWNED_ALIAS_BIRTH|GUNSHIP_SPAWN): .*?\bentity=(\d+) resource=([0-9a-fA-F]{16})\b',line)
        if match:
            source,actor,resource=match.groups()
            candidates[actor].append((source,resource.lower()))
    def lookup(actor,expected=None):
        found=candidates.get(actor,[])
        if len(found)!=1:
            return dict(entity=int(actor),match='ambiguous' if found else 'missing')
        source,key=found[0]
        if expected and expected.lower()!=key:
            return dict(entity=int(actor),match='resource mismatch')
        return dict(entity=int(actor),match='id and resource' if expected else 'id only',source=source,resource=key)
    def count(expr):
        m=re.search(expr,log)
        return int(m[1]) if m else None
    settings=dict(re.findall(r'^(sentries|guard dogs|sentry safety|SEAF safety): (on|off)\b',log,re.M))
    unknown=[dict(reported_hash=key,**lookup(actor,key)) for actor,key in re.findall(
        r"target check:[^\n]+ at target (\d+): type ([0-9a-fA-F]{16}) is not in the mod's enemy list",log)]
    checks=[dict(before=int(before),after=int(after),**lookup(actor)) for actor,before,after in re.findall(
        r'damage check:[^\n]+ target (\d+) went from (\d+) to (\d+) health',log)]
    return dict(working=count(r'working frames (\d+)'),laser=count(r'laser_frames=(\d+)'),
                settings=settings,no_dog_reported='dogs: none out yet' in log,
                sentries=re.findall(r'sentry: (.+? #\d+) out \(',log),unknown=unknown,checks=checks)


def archived(runs):
    reports={}
    for folder in sorted(runs.glob('*-mods-hellforge')):
        log=folder/'logs/SmarterGuardDogsAndSentries.log'
        other=folder/'hellforge-session/mod-clonedivers.chaos-invasions.log'
        if log.is_file():
            reports[folder.name]=review(log.read_text(errors='replace',encoding='utf-8'),
                other.read_text(errors='replace',encoding='utf-8') if other.is_file() else '')
    return dict(limit=__doc__,settings=Counter(str(row['settings']) for row in reports.values()),
                working_runs=sum(bool(row['working']) for row in reports.values()),
                laser_runs=sum(bool(row['laser']) for row in reports.values()),
                missing_laser_counts=sum(row['laser'] is None for row in reports.values()),runs=reports)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('runs',type=Path)
    print(json.dumps(archived(parser.parse_args().runs),indent=2))
