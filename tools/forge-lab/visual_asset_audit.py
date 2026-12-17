"""Read-only scan of content-addressed appearance pack UNIT dependencies and DX12 root shaders."""
from __future__ import annotations

import argparse
import collections
import hashlib
import json
import math
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[2]
WEAPONS = frozenset(json.loads((ROOT/'build-inputs/weapon-preview-units.json').read_bytes())['units'])
UNIT = 0xe0a48d0be9a7453f
DX12_SHADER = 0xeac0b497876adedf
SHADER_VERSION = 0x0120  # build 25480438, first little-endian word in MAIN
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
    if base + 4 > len(blob):
        raise ValueError('invalid table size')
    count = u32(blob, base)
    table_end = base + 4 + 4 * count
    if count > 10000 or table_end > len(blob):
        raise ValueError('invalid table size')
    offsets = [base + u32(blob, base+4+4*i) for i in range(count)]
    if len(set(offsets)) != count or any(off < table_end or off >= len(blob) for off in offsets):
        raise ValueError('duplicate or out-of-bounds table entry')
    return offsets


def check_disjoint(spans, limit, message):
    prev_end = 0
    for lo, hi in sorted(spans):
        if lo < prev_end or hi > limit:
            raise ValueError(message)
        prev_end = hi


def weapon_errors(blob, base, nodes, meshes):
    """Selector framing uses mesh/LOD boxes. Equipped size also depends on the node transforms."""
    errors = []

    def bounds(offset, label):
        values = struct.unpack_from('<7f', blob, offset)
        spans = [values[i+3] - values[i] for i in range(3)]
        # Flat sight planes are valid. A point or inverted box cannot frame a weapon.
        if (not all(map(math.isfinite, values)) or min(spans) < 0 or
                max(spans) <= 1e-6 or values[6] <= 1e-6):
            errors.append(f'{label} invalid weapon bounds')
            return None
        return values

    for i, start in enumerate(meshes):
        box = bounds(start+8, f'mesh {i}')
        node = u32(blob, start+44)
        if box is None or node >= nodes:
            continue  # the common reference check reports missing nodes
        matrix = struct.unpack_from('<16f', blob, base+16+64*(nodes+node))
        # Project the eight corners by interval arithmetic. Python doubles can
        # represent results which would overflow a Stingray float32.
        widths = []
        for axis in range(3):
            lo = hi = matrix[12+axis]
            for j in range(3):
                a, b = matrix[4*j+axis]*box[j], matrix[4*j+axis]*box[j+3]
                lo += min(a, b)
                hi += max(a, b)
            if not (-3.4028234663852886e38 <= lo <= hi <= 3.4028234663852886e38):
                errors.append(f'mesh {i} non-finite transformed weapon bounds')
                break
            widths.append(hi-lo)
        else:
            if max(widths) <= 1e-6:
                errors.append(f'mesh {i} collapsed transformed weapon bounds')
    lod_spans = []
    lod_bytes = 0
    for i, start in enumerate(table(blob, 48)):
        if start + 20 > len(blob):
            raise ValueError('truncated weapon LOD table')
        count, levels = struct.unpack_from('<II', blob, start+12)
        end = 20 + 4*(levels+count)
        lod_bytes += end + 40 * count
        if start+end > len(blob) or lod_bytes > len(blob):
            raise ValueError('truncated or overlapping weapon LOD table')
        lod_spans.append((start, start+end))
        for j in range(count):
            relative = u32(blob, start+20+4*(levels+j))
            if relative < end or start+relative+40 > len(blob):
                raise ValueError('invalid weapon LOD footer')
            lod_spans.append((start+relative, start+relative+40))
            bounds(start+relative, f'LOD {i}/{j}')
            scale, = struct.unpack_from('<f', blob, start+relative+32)
            if not math.isfinite(scale) or scale <= 1e-6:
                errors.append(f'LOD {i}/{j} invalid weapon scale')
    check_disjoint(lod_spans, len(blob), 'overlapping weapon LOD footer')

    for node in range(nodes):
        offset = base+16+64*node
        local = struct.unpack_from('<16f', blob, offset)
        world = struct.unpack_from('<16f', blob, offset+64*nodes)
        # Local TRS stores three signed scales after rotation and translation.
        # World matrices carry the composed scale in the three basis vectors.
        if (not all(map(math.isfinite, local+world)) or
                min(map(abs, local[12:15])) <= 1e-6 or
                any(math.hypot(*world[i:i+3]) <= 1e-6 for i in (0, 4, 8))):
            errors.append(f'node {node} invalid weapon transform scale')
    return errors


def unit(blob, *, weapon=False):
    base = u32(blob, 52)
    size = u32(blob, base) if base else 0
    if size > 65535 or base+16+136*size > len(blob):
        raise ValueError('unexpected hierarchy')
    skeleton = blob[base+16+128*size:base+16+136*size]
    parents = [struct.unpack_from('<H', skeleton, 4*i+2)[0] for i in range(size)]
    maps = []
    bone_spans = []
    bone_bytes = 0
    for start in table(blob, 88):
        if start + 16 > len(blob):
            raise ValueError('truncated bone map')
        bones, _, relative, _ = struct.unpack_from('<4I', blob, start)
        bone_bytes += 16 + 4 * bones
        if bones > 65535 or relative < 16 or start + relative + 4 * bones > len(blob) or bone_bytes > len(blob):
            raise ValueError('bad bone count')
        bone_spans.append((start, start + 16))
        bone_spans.append((start + relative, start + relative + 4 * bones))
        maps.append(list(struct.unpack_from(f'<{bones}I', blob, start+relative)))
    check_disjoint(bone_spans, len(blob), 'overlapping bone map')
    meshes = table(blob, 100)
    check_disjoint([(start, start + 52) for start in meshes], len(blob), 'overlapping mesh header')
    refs = [list(struct.unpack_from('<2I', blob, start+44)) for start in meshes]
    errors = weapon_errors(blob, base, size, meshes) if weapon else []
    if any(node >= size for node in parents):
        errors.append('parent')
    if any(node >= size for row in maps for node in row):
        errors.append('bone')
    if any(node >= size for row in refs for node in row):
        errors.append('mesh')
    return dict(sha256=digest(blob), nodes=size, skeleton=digest(skeleton),
                maps=maps, meshes=refs, errors=errors)


def archive(data: bytes, shaders: dict[str, int] | None = None) -> dict:
    """Standalone scans reject stale versions. A pack resolves later patches first."""
    magic, types, count = struct.unpack_from('<III', data)
    header_end = 72 + 32 * types + 80 * count
    if magic != 0xf0000011 or header_end > len(data):
        raise ValueError('invalid archive')
    records = {}
    roots = {} if shaders is None else shaders
    unit_entries = []
    unit_spans = []
    unit_bytes = 0
    for n in range(count):
        row = ENTRY.unpack_from(data, 72+32*types+80*n)
        if row[1] == DX12_SHADER:
            key = f'{row[0]:016x}'
            start, size = row[2], row[7]
            if start < header_end or size < 24 or start+size > len(data):
                raise ValueError('truncated DX12 shader header '+key)
            # References share the resource type and can carry older metadata
            # versions. Only GPU-backed roots supply compiled shaders.
            if u32(data, start+16) != row[9]:
                raise ValueError('inconsistent DX12 shader GPU size '+key)
            if not row[9]:
                continue
            version = u32(data, start)
            if key in roots:
                raise ValueError('duplicate DX12 shader '+key)
            roots[key] = version
            if shaders is None and version != SHADER_VERSION:
                raise ValueError(f'DX12 shader {key} version 0x{version:04x}, expected 0x{SHADER_VERSION:04x}')
            continue
        if row[1] != UNIT:
            continue
        key = f'{row[0]:016x}'
        start, size = row[2], row[7]
        unit_bytes += size
        if key in records or start < header_end or start+size > len(data) or unit_bytes > len(data) - header_end:
            raise ValueError('duplicate or truncated UNIT '+key)
        records[key] = None
        unit_spans.append((start, start+size))
        unit_entries.append((key, start, size))
    check_disjoint(unit_spans, len(data), 'overlapping UNIT payload')
    for key, start, size in unit_entries:
        try:
            records[key] = unit(data[start:start+size], weapon=key in WEAPONS)
        except (struct.error, ValueError) as exc:
            raise ValueError(f'{key} {size}: {exc}') from exc
    return records


def shader_issues(entries: list[dict], headers: dict[str, dict[str, int]]) -> list[list]:
    """An unconditional repair covers optional variants, never the reverse."""
    covered = set()
    issues = []
    for entry in sorted(entries, key=lambda e: int(e['name'].split('_')[-1]), reverse=True):
        for mode in entry['modes']:
            for key, version in headers[entry['sha256']].items():
                identity = (mode, entry['name'].split('.')[0], key)
                condition = (entry.get('option'), entry.get('unlessOption'))
                if (identity, (None, None)) in covered or (identity, condition) in covered:
                    continue
                covered.add((identity, condition))
                if version != SHADER_VERSION:
                    issues.append([mode, entry['name'], key,
                                   f'DX12 shader version 0x{version:04x}, expected 0x{SHADER_VERSION:04x}'])
    return issues


def audit(directory, index, catalogs):
    directory.mkdir(parents=True, exist_ok=True)
    registry = garments()
    archives = {}
    headers = {}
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
            patches = []
            compact = {}
            for entry in pack['files']:
                if tier not in entry.get('textureProfiles', [tier]):
                    continue
                if not re.fullmatch(r'[a-f0-9]{16}\.patch_\d+', entry['name']):
                    continue
                patches.append(entry)
                key = entry['sha256']
                if key not in archives:
                    body = Path(index[key]).read_bytes()
                    if digest(body) != key or len(body) != entry['size']:
                        raise ValueError('wrong blob '+key)
                    headers[key] = {}
                    archives[key] = archive(body, headers[key])
                    for uid, record in archives[key].items():
                        if record['errors']:
                            issues.append([side, tier, key, uid, record['errors']])
                if side not in entry['modes']:
                    continue
                if (entry.get('option') and entry['option'] not in defaults) or entry.get('unlessOption') in defaults:
                    continue
                for uid, row in archives[key].items():
                    selected[uid] = dict(row, patch=entry['name'], source=key)
            issues.extend([side, tier, *issue] for issue in shader_issues(patches, headers))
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
