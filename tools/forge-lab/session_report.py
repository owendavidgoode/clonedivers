"""Summarize observed mission, director and memory evidence without claiming QA passes."""
from __future__ import annotations

import argparse
from collections import Counter
from datetime import datetime
import json
from pathlib import Path
import re


def native_crashes(session: Path) -> list[dict]:
    """Keep recorded faults separate from later runner/cleanup failures."""
    faults = []
    seen: set[str] = set()
    pattern = re.compile(r'\bcrash:\s+([0-9a-f]{8}) on thread (\d+) at (\S+)', re.IGNORECASE)
    for path in (session/'modloader.log', session/'game/modloader.log'):
        if not path.exists():
            continue
        # A later cleanup/diagnostic burst must not hide an earlier fault.
        # Stream text lines so normal log volume does not accumulate in memory.
        with path.open('r', encoding='utf-8-sig', errors='replace') as stream:
            for raw in stream:
                line = raw.rstrip('\r\n')
                match = pattern.search(line)
                if match and line not in seen:
                    seen.add(line)
                    faults.append({'source': str(path), 'line': line,
                                   'exceptionCode': match[1].lower(),
                                   'thread': int(match[2]), 'location': match[3]})
    return faults


def json_lines(path: Path) -> list[dict]:
    if not path.exists():
        return []
    lines = path.read_text(encoding='utf-8-sig').splitlines(keepends=True)
    result = []
    for index, line in enumerate(lines):
        try:
            result.append(json.loads(line))
        except json.JSONDecodeError:
            # A live producer may be halfway through its final record.
            if index != len(lines)-1 or line.endswith('\n'):
                raise
    return result


def shutdown(session: Path, guard_log: Path | None = None, process_code: int | None = None) -> dict:
    """Resolve the exact process and time interval. A zero exit code can be watchdog-assisted."""
    evidence = dict(guardAssistedQuit=False, runnerIntervention=False, fault=False)

    def verdict(reason):
        # Guard assistance remains relevant even when a crash or runner stop
        # is seen first. Missing evidence cannot clear known failures.
        if evidence['fault']:
            reason = 'fault'
        elif evidence['guardAssistedQuit']:
            reason = 'guard-assisted'
        elif evidence['runnerIntervention']:
            reason = 'runner-intervention'
        return dict(evidence, reason=reason, clean=reason == 'unassisted-quit')

    result_file = session / 'result.json'
    if not result_file.exists():
        return verdict('incomplete')
    result = json.loads(result_file.read_bytes())
    if result.get('runId') != session.name or not re.fullmatch(r'[0-9a-f]{32}', session.name):
        return verdict('wrong-session')
    evidence['fault'] = bool(native_crashes(session) or any(session.rglob('*.dmp')))
    flags = [result.get(k) for k in ('backendStopped', 'jobEmpty', 'gameExitedNaturally')]
    evidence['runnerIntervention'] = any(flag is False for flag in flags)
    missing = not all(flag is True for flag in flags)
    codes = [result.get('exitCode'), result.get('gameExitCode')]
    if process_code is not None:
        codes.append(process_code)
    for value in codes:
        try:
            code = int(str(value), 0)
        except ValueError:
            missing = True
            continue
        if not -(2**31) <= code < 2**32:
            missing = True
        elif (code & 0xffffffff) == 0xB7520003:
            evidence['runnerIntervention'] = True
        elif code:
            evidence['fault'] = True

    try:
        first = datetime.fromisoformat(result['startedUtc'])
        last = datetime.fromisoformat(result['completedUtc'])
        pid = result['gamePid']
        if not first.tzinfo or not last.tzinfo or last <= first or type(pid) is not int or pid <= 0:
            return verdict('invalid-interval')
    except (TypeError, ValueError, KeyError):
        return verdict('invalid-interval')
    guard_log = guard_log or session / 'clean-exit.log'
    markers = []
    invalid = False
    for path in (guard_log, guard_log.with_suffix('.journal')):
        if not path.is_file():
            continue
        for line in path.read_text(encoding='utf-8-sig').splitlines(keepends=True):
            match = re.match(r'^(\S+) pid=(\d+) (.+)', line)
            if not match or int(match[2]) != pid:
                continue
            try:
                when = datetime.fromisoformat(match[1])
                if first <= when <= last:
                    if not line.endswith('\n'):
                        invalid = True
                    markers.append(match[3])
            except (TypeError, ValueError):
                invalid = True
    evidence['guardAssistedQuit'] = any('TerminateProcess(' in m or 'guard_intervention=1' in m for m in markers)
    if any('unhandled fault' in m or 'teardown fault' in m or
           m.startswith(('passed on: exception', 'passed on: severe fault')) for m in markers):
        evidence['fault'] = True
    if invalid:
        return verdict('truncated-guard')
    if not guard_log.is_file():
        return verdict('guard-evidence-missing')
    if missing or (process_code is None and result.get('jobActiveAtStop')):
        return verdict('unconfirmed-exit')
    if (sum(m.startswith('loaded v') for m in markers) != 1 or
            not any(m.startswith('quit committed:') for m in markers)):
        return verdict('unconfirmed-quit')
    return verdict('unassisted-quit')


def summarize(session: Path, memory: Path | None, guard_log: Path | None = None) -> dict:
    requests = json_lines(session / 'backend/requests.jsonl')
    lifecycle = [{k: event[k] for k in ('timeUtc', 'path', 'status', 'outcome') if k in event}
                 for event in requests if event.get('path') in
                 ('/Operation/Mission/Start', '/Operation/Mission/end', '/Operation/Abandon')]
    missions = []
    for path in sorted((session / 'backend/mission-bodies').glob('*Mission_end.json')):
        body = json.loads(path.read_text(encoding='utf-8-sig'))
        missions.append({
            'source': str(path), 'missionId': body.get('missionId'),
            'difficulty': body.get('difficultyType'), 'planet': body.get('planetIndex'),
            'territory': body.get('territoryIndex'), 'success': body.get('missionSuccess'),
            'objectives': body.get('objectives', []),
            'extractedPlayers': sum(p.get('extracted') is True for p in body.get('participants', [])),
        })
    log = session / 'mod-clonedivers.chaos-invasions.log'
    text = log.read_text(encoding='utf-8-sig', errors='replace') if log.exists() else ''
    telemetry = []
    spawns: Counter[str] = Counter()
    skipped: Counter[str] = Counter()
    releases = []
    for line in text.splitlines():
        fields = dict(re.findall(r'(\w+)=([^\s]+)', line))
        if 'CHAOS_THEATER_TELEMETRY:' in line:
            telemetry.append({key: int(fields[key]) for key in
                              ('walking_ai', 'real_em_live', 'em_free', 'air_f', 'air_e') if key in fields})
        if 'CHAOS_SPAWN:' in line:
            spawns[fields.get('faction', 'unknown')] += 1
        if 'CHAOS_SKIP:' in line:
            skipped[fields.get('reason', 'unknown')] += 1
        if 'released=' in line and 'owned=' in line:
            releases.append(line)
    samples = json_lines(memory) if memory else []
    phases = []
    accepted = [e for e in lifecycle if e.get('status') == 200]
    for i, event in enumerate(accepted):
        start = datetime.fromisoformat(event['timeUtc'])
        end = datetime.fromisoformat(accepted[i+1]['timeUtc']) if i+1 < len(accepted) else None
        rows = [s for s in samples if datetime.fromisoformat(s['utc']) >= start
                and (end is None or datetime.fromisoformat(s['utc']) < end)]
        if not rows:
            continue
        counters = {}
        for key in ('privateBytes', 'gpuDedicatedBytes', 'gpuSharedBytes'):
            valid = [r for r in rows if isinstance(r.get(key), (int, float))]
            counters[key] = ({'first': valid[0][key], 'last': valid[-1][key],
                              'min': min(r[key] for r in valid), 'max': max(r[key] for r in valid),
                              'lastSampleUtc': valid[-1]['utc'], 'sampleCount': len(valid),
                              'missingSamples': len(rows)-len(valid)} if valid else
                             {'sampleCount': 0, 'missingSamples': len(rows)})
        phases.append({'afterEvent': event, 'lastSampleUtc': rows[-1]['utc'], 'sampleCount': len(rows),
                       'bytes': counters})
    return {'session': str(session), 'lifecycle': lifecycle, 'missionReports': missions,
            'director': {'samples': len(telemetry),
                         'max': {k: max(t[k] for t in telemetry if k in t)
                                 for k in sorted({k for t in telemetry for k in t})},
                         'spawnLogCounts': dict(spawns), 'skipReasons': dict(skipped),
                         'packageReleaseLines': releases},
            'memoryPhases': phases, 'crashDumps': [str(p) for p in session.rglob('*.dmp')],
            'nativeCrashes': native_crashes(session), 'shutdown': shutdown(session, guard_log),
            'qualification': 'Observed evidence only. Logged spawns do not prove visual identity; no automatic QA pass.'}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--session', type=Path, required=True)
    parser.add_argument('--memory', type=Path)
    parser.add_argument('--guard-log', type=Path, help='QA profile Local/Clonedivers/clean-exit.log')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    report = summarize(args.session, args.memory, args.guard_log)
    args.out.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
    print(json.dumps({'report': str(args.out), 'missions': len(report['missionReports']),
                      'director': report['director']['max'], 'crashDumps': len(report['crashDumps']),
                      'nativeCrashes': report['nativeCrashes']}))


if __name__ == '__main__':
    main()
