"""Collect per-actor QA leads without inferring damage, recall or visual success."""
import argparse
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]


def lines(path):
    if not path.is_file():
        return [], None
    raw = path.read_bytes()
    return raw.decode('utf-8-sig', errors='replace').splitlines(), hashlib.sha256(raw).hexdigest()


def summarize(folder):
    aliases = (ROOT/'forge-mods/faster-corpse-cleanup/src/owned_corpse_aliases.h').read_text()
    labels = dict(re.findall(r'0x([0-9a-f]{16})\), /\* ([^*]+) \*/', aliases))
    companion, chash = lines(folder/'logs/SmarterGuardDogsAndSentries.log')
    vendor, vhash = lines(folder/'hellforge-session/mod-cowboybingus.vanilla-plus-megapack.log')
    unknown = []
    for line in companion:
        match = re.search(r'target (\d+): type ([0-9a-f]{16}) is not in', line)
        if match:
            target, resource = match.groups()
            unknown.append(dict(target=int(target), resource=resource,
                                alias=labels.get(resource), observed=line.strip()))
    water = [line for line in vendor if 'shallow water diving' in line.lower()]
    return dict(run=folder.name, companionHash=chash, vendorHash=vhash,
                companionObservations=[x.strip() for x in companion if re.search(
                    r'^(damage check:|sentry safety:|SEAF safety:|dogs:|health:)|\bsentry: |\brover\b', x, re.I)],
                unknownTargets=unknown,
                waterEvents=water, waterErrors=[x for x in water if re.search(
                    r'\berror:|unsupported|disabled:|stopped after|failed', x, re.I)],
                waterCounters=[dict(observed=int(o), protected=int(p), restored=int(r))
                               for line in water for o,p,r in re.findall(
                                   r'observed=(\d+) protected=(\d+) restored=(\d+)',line)],
                qualified=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('runs', type=Path)
    parser.add_argument('--pattern', default='*-mods-hellforge')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    rows = [summarize(path) for path in sorted(args.runs.glob(args.pattern)) if path.is_dir()]
    if not rows:
        raise SystemExit('No archived runs matched')
    args.out.write_text(json.dumps(rows,indent=2))
    print(len(rows), 'runs,', sum(len(r['unknownTargets']) for r in rows), 'unrecognized targets,',
          sum(len(r['waterErrors']) for r in rows), 'water error lines')
