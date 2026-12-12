"""Read-only scan of content-addressed appearance pack UNIT dependencies."""
from __future__ import annotations

import argparse
import collections
import hashlib
import json
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[2]
UNIT = 0xe0a48d0be9a7453f
ENTRY = struct.Struct('<QQQQQQQIIIIII')
HELMETS = {'de118ad3932e0a23': 'Sev', '7b23e3c0ab4cf618': 'Fixer',
           'c96cb2e72d7a0525': 'Scorch', '781134771dd69fbe': 'Boss'}
WALKERS = {'79e4b3d2da5e45e3': 'Patriot', 'c2d449ecf7facab1': 'Emancipator',
           '7b2326f6fd9c8069': 'Lumberer', '35dbf54f016f3624': 'Breakthrough'}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def garments():
    src = ROOT/'forge-mods/lego-compact-leaf-writer'
    rows = json.loads((src/'lego-garments.json').read_bytes())['garments']
    fixed = re.findall(r'\{"([0-9a-fA-F]{16})",(\d+),(\d+),aliases_(\d+)\}',
                       (src/'src/pinned_data.c').read_text())
    result = {}
    for key, count, aliases, index in fixed:
        nodes = list(range(int(count)-int(aliases), int(count)))
        result[key.lower()] = dict(name='fixed_'+index, node_count=int(count), maps=[nodes]*4,
                                   alias_count=int(aliases), faction='empire')
    for row in rows:
        key = row['resource'].lower()
        result[key] = dict(name=row['name'], node_count=row['node_count'], alias_count=len(row['aliases']),
                           faction=row['faction'], mesh_nodes=[m['mesh_node'] for m in row['meshes']],
                           maps=[m.get('map') for m in row['meshes']])
    if (len(fixed), len(rows), len(result)) != (7, 72, 79):
        raise ValueError('compact garment registry changed or duplicated')
    return result


def u32(blob, offset):
    return struct.unpack_from('<I', blob, offset)[0]


def table(blob, field):
    base = u32(blob, field)
    if not base:
        return []
    count = u32(blob, base)
    if count > 10000:
        raise ValueError('invalid table size')
    return [base + u32(blob, base+4+4*i) for i in range(count)]


def unit(blob):
    base = u32(blob, 52)
    size = u32(blob, base) if base else 0
    if size > 65535 or base+16+136*size > len(blob):
        raise ValueError('unexpected hierarchy')
    skeleton = blob[base+16+128*size:base+16+136*size]
    parents = [struct.unpack_from('<H', skeleton, 4*i+2)[0] for i in range(size)]
    maps = []
    for start in table(blob, 88):
        bones, _, relative, _ = struct.unpack_from('<4I', blob, start)
        if bones > 65535:
            raise ValueError('bad bone count')
        maps.append(list(struct.unpack_from(f'<{bones}I', blob, start+relative)))
    refs = [list(struct.unpack_from('<2I', blob, start+44)) for start in table(blob, 100)]
    errors = []
    if any(node >= size for node in parents):
        errors.append('parent')
    if any(node >= size for row in maps for node in row):
        errors.append('bone')
    if any(node >= size for row in refs for node in row):
        errors.append('mesh')
    return dict(sha256=digest(blob), nodes=size, skeleton=digest(skeleton),
                maps=maps, meshes=refs, errors=errors)


def archive(data):
    magic, types, count = struct.unpack_from('<III', data)
    if magic != 0xf0000011 or 72+32*types+80*count > len(data):
        raise ValueError('invalid archive')
    records = {}
    for n in range(count):
        row = ENTRY.unpack_from(data, 72+32*types+80*n)
        if row[1] != UNIT:
            continue
        key = f'{row[0]:016x}'
        start, size = row[2], row[7]
        if key in records or start+size > len(data):
            raise ValueError('duplicate or truncated UNIT '+key)
        try:
            records[key] = unit(data[start:start+size])
        except (struct.error, ValueError) as exc:
            raise ValueError(f'{key} {size}: {exc}') from exc
    return records


def audit(directory, index, catalogs):
    directory.mkdir(parents=True, exist_ok=True)
    registry = garments()
    archives = {}
    issues = []
    report = {'coverage': [], 'issues': issues, 'compactCount': len(registry)}
    baseline = {}
    for catalog in catalogs:
        pack = json.loads(catalog.read_bytes())['pack']
        side = 'empire' if 'empire' in catalog.name else 'clonedivers'
        expected = {k:v for k,v in registry.items() if v['faction'] == side}
        defaults = {x['id'] for x in pack['options'] if x['default']}
        if not {'mixed-droids', 'mixed-covenant', 'droids', 'covenant'} <= defaults:
            issues.append([side, 'mixed roster defaults'])
        if len(pack['textureProfiles']) != 5:
            issues.append([side, 'unexpected tier count'])
        for tier in pack['textureProfiles']:
            tier = tier['id']
            selected = {}
            compact = {}
            for entry in pack['files']:
                if tier not in entry.get('textureProfiles', [tier]):
                    continue
                if not re.fullmatch(r'[a-f0-9]{16}\.patch_\d+', entry['name']):
                    continue
                key = entry['sha256']
                if key not in archives:
                    body = Path(index[key]).read_bytes()
                    if digest(body) != key or len(body) != entry['size']:
                        raise ValueError('wrong blob '+key)
                    archives[key] = archive(body)
                    for uid, record in archives[key].items():
                        if record['errors']:
                            issues.append([side, tier, key, uid, record['errors']])
                if side not in entry['modes']:
                    continue
                if (entry.get('option') and entry['option'] not in defaults) or entry.get('unlessOption') in defaults:
                    continue
                for uid, row in archives[key].items():
                    selected[uid] = dict(row, patch=entry['name'], source=key)
            for uid, spec in expected.items():
                row = selected.get(uid)
                if not row or row['nodes'] != spec['node_count'] or row['maps'][-4:] != spec['maps']:
                    issues.append([side, tier, uid, 'compact registry mismatch'])
                    continue
                if 'mesh_nodes' in spec and [x[1] for x in row['meshes'][-4:]] != spec['mesh_nodes']:
                    issues.append([side, tier, uid, 'mesh node mismatch'])
                compact[uid] = spec['name']
            for uid in set(expected) | WALKERS.keys() | HELMETS.keys():
                row = selected.get(uid)
                if not row or not row['meshes']:
                    issues.append([side, tier, uid, 'missing mesh'])
                    continue
                signature = (row['skeleton'], row['maps'], row['meshes'])
                if baseline.setdefault((side,uid), signature) != signature:
                    issues.append([side, tier, uid, 'skeleton/skin changed between tiers'])
                if uid in WALKERS:
                    if row['nodes'] != (106 if side == 'empire' else 198) or len(row['meshes']) != 8:
                        issues.append([side, tier, uid, 'walker rig mismatch'])
                    if side == 'empire' and row['maps'][0] != [12,14,19,20,23,28,29,32]:
                        issues.append([side, tier, uid, 'walker skin mismatch'])
            file = directory/f'{side}-{tier}.json'
            file.write_text(json.dumps(dict(catalog=digest(catalog.read_bytes()), defaults=sorted(defaults),
                                            compact=compact, units=selected), sort_keys=True))
            report['coverage'].append(dict(catalog=pack['version'], tier=tier, compact=len(compact),
                                           units=len(selected), file=file.name, sha256=digest(file.read_bytes())))
    report['archives'] = len(archives)
    report['unitsBeforeOverrides'] = sum(map(len, archives.values()))
    (directory/'summary.json').write_text(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--index', type=Path, required=True, help='JSON map of SHA256 to local main blob path')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('catalogs', type=Path, nargs='+')
    args = parser.parse_args()
    result = audit(args.out, json.loads(args.index.read_bytes()), args.catalogs)
    print(result['archives'], 'archives,', result['unitsBeforeOverrides'], 'unit records,',
          len(result['issues']), 'issues')
    if result['issues']:
        raise SystemExit(1)
