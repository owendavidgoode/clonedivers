"""Correlate archived status, player inventory and local secondary events.

This report does not infer ticket debit, teammate identity, attribution of
respawn or dispatch from a harness event. Input must cover one session <12 h.
"""
from __future__ import annotations

import argparse
from bisect import bisect_right
from collections import Counter
from datetime import datetime, timezone
from hashlib import sha256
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
    if not rows:
        raise ValueError('missing status history')
    start=seconds(rows[0]['utc'])
    if not 0 <= seconds(rows[-1]['utc'])-start < 43200:
        raise ValueError('session too long or unordered')
    avatars=list(sightings(shield,r'Found your Helldiver \(avatar (\d+), inventory row 0\)',start))
    equips=list(sightings(melee,'staying armed for next respawn',start))
    missions=[t for t,_ in sightings(melee,'mission start: preloaded',start)]
    pending=None
    results=[]
    previous_time=start
    mission=None
    for row in rows:
        t=seconds(row['utc'])
        if t<previous_time:
            raise ValueError('unordered stage time')
        previous_time=t
        if row['event'] in ('landing','state-change','actor-retired','return-intent','return','finished'):
            # These can occur without an intermediate status sample on the ship.
            if pending:
                pending['closedBy']=row['event']
                pending=None
            mission=row.get('round') if row['event']=='landing' else None
            continue
        if row['event']!='status':
            if pending and row['event'].startswith('reinforce'):
                pending['harness'].append(row['event'])
            continue
        if row['state']!=4:
            pending=None
        elif row['life']==2 and not pending:
            pending=dict(observed=row['utc'],harness=[],status='unresolved',mission=mission)
            if 'avatar' in row:
                pending['observedAvatar']=row['avatar']
            results.append(pending)
        elif row['life']==3 and pending:
            lower=seconds(pending['observed'])
            boundary=max((m for m in missions if m<=lower),default=None)
            if any(lower<m<=t for m in missions):
                pending['closedBy']='new mission preload'
                pending=None
                continue
            before=[int(v[0]) for x,v in avatars if boundary is not None and boundary<=x<lower]
            after=[int(v[0]) for x,v in avatars if lower<=x<=t]
            equipment=[round(x-lower,3) for x,_ in equips if lower<=x<=t]
            if 'avatar' in row:
                pending['aliveAvatar']=row['avatar']
            strong=(before and len(after)==1 and before[-1]>0 and after[0]>0 and after[0]!=before[-1]
                    and len(equipment)==1 and (('observedAvatar' not in pending and 'aliveAvatar' not in pending)
                    or (type(pending.get('observedAvatar')) is int and type(pending.get('aliveAvatar')) is int
                        and pending['observedAvatar']==before[-1] and pending['aliveAvatar']==after[0])))
            pending.update(status='new avatar and secondary' if strong else 'status only',
                           previous=before[-1] if before else None,observations=after,
                           equipment_after_s=equipment,alive=row['utc'],poll_gap_s=round(t-lower,3))
            pending=None
    return dict(events=results,limit=__doc__)


# Preserve independent death notifications. Five-second polling can miss a
# complete replacement or a final death when presentation stops between polls.
_BOUNDARIES = {"landing", "state-change", "actor-retired", "return-intent", "return", "finished"}
_KILL = re.compile(r"^(\d\d):(\d\d):(\d\d\.\d+)\s+qa_kill victim=([1-9][0-9]*)(?=\s|$)")
_MAX_POLL_AGE = 10.0


def observed_kills(stages: list[dict], events: list[dict], lines: list[str], closed: str) -> dict:
    """Associate an archived kill only with a recently polled living local avatar.

    Keep direct events and poll-based replacement evidence separate. A lack of
    subsequent polls establishes neither a respawn nor a reinforcement failure.
    """
    if not stages:
        raise ValueError("empty timeline")
    start, end = seconds(stages[0]["utc"]), seconds(closed)
    if not 0 <= end-start < 43200:
        raise ValueError("invalid lifetime")
    active = None
    prior = start
    times: list[float] = []
    history: list[tuple[int | None, dict]] = []
    for row in stages:
        t = seconds(row["utc"])
        if not prior <= t <= end:
            raise ValueError("status outside lifetime or unordered")
        prior = t
        kind = row["event"]
        if kind in _BOUNDARIES or (kind == "status" and row.get("state") != 4):
            active = row.get("round") if kind == "landing" else None
        elif kind != "status":
            continue
        times.append(t)
        history.append((active, row))

    results = []
    seen = Counter()
    previous = None
    for line in lines:
        if not re.match(r"^\S+\s+qa_kill(?:\s|$)", line):
            continue
        record = _KILL.match(line)
        if not record or int(record[1]) > 23 or int(record[2]) > 59 or float(record[3]) >= 60:
            raise ValueError("invalid death notification")
        t = int(record[1])*3600 + int(record[2])*60 + float(record[3])
        t = start + (t-start+43200)%86400 - 43200
        if previous is not None and t < previous:
            raise ValueError("unordered death notifications")
        previous = t
        victim = int(record[4])
        when = datetime.fromtimestamp(t, timezone.utc).isoformat(timespec="milliseconds")
        result = dict(utc=when, avatar=victim, mission=None, local=False, statusIndex=None,
                      observation="outside active field")
        results.append(result)
        if t < start or t > end:
            continue
        i = bisect_right(times, t)-1
        if i < 0:
            continue
        mission, before = history[i]
        if type(mission) is not int or mission <= 0:
            continue
        result["mission"] = mission
        result["observation"] = "no recent matching live avatar"
        if (before["event"] != "status" or before.get("life") != 3
                or type(before.get("avatar")) is not int or before["avatar"] != victim
                or t-times[i] > _MAX_POLL_AGE):
            continue
        result.update(local=True, sincePollSeconds=round(t-times[i], 3), observation="no following poll")
        seen[(mission, victim)] += 1
        if i+1 == len(history):
            continue
        following, after = history[i+1]
        if after["event"] != "status" or following != mission:
            result["observation"] = "field ended before next poll"
            continue
        result["untilPollSeconds"] = round(times[i+1]-t, 3)
        if times[i+1]-t > _MAX_POLL_AGE:
            result["observation"] = "next poll too late"
            continue
        result["observation"] = "death state not confirmed by next poll"
        if after.get("life") != 2 or type(after.get("avatar")) is not int or after["avatar"] != victim:
            continue
        matching = [j for j, entry in enumerate(events)
                    if entry["observed"] == after["utc"] and entry.get("observedAvatar") == victim
                    and entry.get("mission") == mission]
        if len(matching) == 1:
            result.update(observation="also observed by poll", statusIndex=matching[0])
    for r in results:
        if r["local"] and seen[(r["mission"], r["avatar"])] > 1:
            r.update(observation="repeated notification for same avatar", statusIndex=None)
    return dict(available=True, records=results, maxPollAgeSeconds=_MAX_POLL_AGE,
                matchedPolls=sum(r["statusIndex"] is not None for r in results),
                localWithoutPoll=sum(r["local"] and r["statusIndex"] is None for r in results),
                limitation="One record per notification. Never add notifications to polled death counts. "
                           "Status indices refer to the existing zero-based events list.")


def archived_kills(stages: Path, session: Path, rows: list[dict], events: list[dict]) -> dict:
    """Read the optional archive only when the QA session and terminal process agree."""
    directory = stages.parent
    log = session/"mod-harness.lab-controls.log"
    manifest, trace = directory/"session.json", directory/"process.json"
    if not all(file.is_file() for file in (log, manifest, trace)):
        return dict(available=False, reason="missing game log or process receipts")
    details = json.loads(manifest.read_bytes())
    process = json.loads(trace.read_bytes())
    if (details.get("profile") != "clonedivers-armory" or Path(details["hellforge_run"]).resolve() != session.resolve()
            or details["pid"] != process["process"] or details["created"] != process["created"]
            or process["runId"] != session.name or not process["events"]
            or process["events"][0]["event"] != "attached" or process["events"][-1]["event"] != "terminated"
            or seconds(process["events"][0]["utc"]) > seconds(rows[0]["utc"])):
        raise ValueError("different game run or missing terminal signal")
    raw = log.read_bytes()
    result = observed_kills(rows, events, raw.decode("utf-8-sig", errors="replace").splitlines(),
                            process["events"][-1]["utc"])
    return dict(result, sourceSha256=sha256(raw).hexdigest())


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('stages',type=Path)
    p.add_argument('session',type=Path)
    args=p.parse_args()
    def read(path):
        return path.read_text(encoding='utf-8-sig',errors='replace').splitlines()
    rows = list(map(json.loads,read(args.stages)))
    report = review(rows, read(args.session/'mod-cowboybingus.vanilla-plus-megapack.log'),
                    read(args.session/'mod-vibeslacker.dedicated-melee-slot.log'))
    report["direct"] = archived_kills(args.stages, args.session, rows, report["events"])
    print(json.dumps(report, indent=2))
