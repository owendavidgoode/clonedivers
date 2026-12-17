"""Read-only scan of content-addressed appearance pack UNIT dependencies and DX12 root shaders."""
from __future__ import annotations

import argparse
import collections
import hashlib
from functools import lru_cache
import importlib
import json
import math
from pathlib import Path
import re
import struct
import sys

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


def check_lod_steps(blob, meshes):
    spans = []
    footer_offsets = []
    unordered = False
    remaining = len(blob)
    starts = table(blob, 48)
    if starts:
        root = u32(blob, 48)
        spans.append((root, root+4+4*len(starts)))
    for i, start in enumerate(starts):
        if start+20 > len(blob):
            raise ValueError('truncated weapon LOD table')
        footers, levels = struct.unpack_from('<II', blob, start+12)
        header = 20 + 4*(levels+footers)
        if start+header > len(blob) or levels > 10000:
            raise ValueError('invalid LOD transition table')
        remaining -= header + 40*footers + 12*levels
        if remaining < 0:
            raise ValueError('truncated or overlapping weapon LOD table')
        spans.append((start, start+header))
        for j in range(footers):
            at = start + u32(blob, start+20+4*(levels+j))
            if at < start+header or at+40 > len(blob):
                raise ValueError('invalid weapon LOD footer')
            spans.append((at, at+40))
            footer_offsets.append((i, j, at))
        previous = math.inf
        for j in range(levels):
            rel = u32(blob, start+20+4*j)
            if rel < header or start+rel+12 > len(blob):
                raise ValueError('invalid LOD transition offset')
            high, low, count = struct.unpack_from('<ffI', blob, start+rel)
            if not (math.isfinite(high) and 0 <= low <= high <= previous):
                unordered = True
            previous = low
            remaining -= 4*count
            if remaining < 0 or count > 10000 or start+rel+12+4*count > len(blob):
                raise ValueError('truncated LOD descriptors')
            if any(u32(blob, start+rel+12+4*i) >= len(meshes) for i in range(count)):
                raise ValueError('invalid LOD mesh')
            spans.append((start+rel, start+rel+12+4*count))
    check_disjoint(spans, len(blob), 'overlapping weapon LOD spans')
    if unordered:
        raise ValueError('unordered LOD transition')
    return footer_offsets


def check_draws(blob, gpu):
    """Return only material IDs used by nonempty, enabled local draws."""
    layouts = table(blob, 92)
    binding = u32(blob, 112)
    mapping = {}
    if binding:
        n = u32(blob, binding)
        if binding+4+12*n > len(blob):
            raise ValueError('truncated material bindings')
        for i in range(n):
            thin = u32(blob, binding+4+4*i)
            value, = struct.unpack_from('<Q', blob, binding+4+4*n+8*i)
            if mapping.setdefault(thin, value) != value:
                raise ValueError('ambiguous material binding')
    used = set()
    meshes = table(blob, 100)
    check_lod_steps(blob, meshes)
    for m in meshes:
        if not u32(blob, m+36):
            continue
        layout = u32(blob, m+60)
        if layout >= len(layouts):
            raise ValueError('invalid draw layout')
        at = layouts[layout]
        vertices, stride = struct.unpack_from('<II', blob, at+352)
        indices, fmt = struct.unpack_from('<II', blob, at+392)
        vo, vb, io, ib = struct.unpack_from('<4I', blob, at+416)
        width = 2 if fmt == 0 else 4
        if (fmt > 1 or not stride or vertices*stride > vb or indices*width != ib
                or vo+vb > len(gpu) or io+ib > len(gpu)):
            raise ValueError('invalid GPU layout extent')
        slots, keys = struct.unpack_from('<II', blob, m+104)
        groups, offset = struct.unpack_from('<II', blob, m+120)
        if m+keys+4*slots > len(blob) or m+offset+24*groups > len(blob):
            raise ValueError('invalid draw table')
        for j in range(groups):
            slot, base, count, first, length, _ = struct.unpack_from('<6I', blob, m+offset+24*j)
            if not length:
                continue
            if slot >= slots or base+count > vertices or first+length > indices:
                raise ValueError('invalid GPU draw extent')
            corners = memoryview(gpu)[io+first*width:io+(first+length)*width]
            if max(corners.cast('H' if width == 2 else 'I')) >= count:
                raise ValueError('GPU index outside draw')
            thin = u32(blob, m+keys+4*slot)
            if thin not in mapping:
                raise ValueError(f'unbound material {thin:08x}')
            used.add(mapping[thin])
    return used


def shader_root(material, resolve):
    """Follow effective material parents until a compiled DX12 root is reached."""
    seen = set()
    while material:
        if material in seen:
            raise ValueError('material parent cycle')
        seen.add(material)
        resource = resolve(material)
        if resource is None:
            raise ValueError(f'missing material {material:016x}')
        main, gpu = resource
        if len(main) < 24 or u32(main, 16) != len(gpu):
            raise ValueError('material GPU size mismatch')
        if gpu:
            if u32(main, 0) != SHADER_VERSION:
                raise ValueError(f'stale shader root {material:016x}')
            return material
        if len(main) < 32:
            raise ValueError('truncated material parent')
        material, = struct.unpack_from('<Q', main, 24)
    raise ValueError('material has no shader root')


def verify_geometry(entries, index, native):
    """Check winning local draws for one already-filtered selector."""
    winners = {}
    for entry in sorted(entries, key=lambda e: int(e['name'].split('_')[-1])):
        path = Path(index[entry['sha256']])
        with path.open('rb') as file:
            magic, types, count = struct.unpack('<III', file.read(12))
            if magic != 0xf0000011:
                raise ValueError('invalid archive')
            file.seek(72+32*types)
            for _ in range(count):
                row = ENTRY.unpack(file.read(ENTRY.size))
                if row[1] in (UNIT, DX12_SHADER):
                    winners[row[:2]] = (entry, row)

    def parts(entry, row):
        values = []
        for lane, key in ((0, 'sha256'), (2, 'gpuSha256')):
            with Path(index[entry[key]]).open('rb') as file:
                file.seek(row[2+lane])
                data = file.read(row[7+lane])
                if len(data) != row[7+lane]:
                    raise ValueError('truncated resource extent')
                values.append(data)
        return values

    @lru_cache(maxsize=16)
    def resolve(mid):
        owner = winners.get((mid, DX12_SHADER))
        return parts(*owner) if owner else native(mid)

    errors = []
    checked = set()
    for (uid, kind), owner in winners.items():
        if kind != UNIT:
            continue
        try:
            blob, gpu = parts(*owner)
            if struct.unpack_from('<Q', blob, 16)[0]:
                raise ValueError('external geometry requires provider review')
            for issue in unit(blob, weapon=True)['errors']:
                if f'{uid:016x}' in WEAPONS or 'scale' in issue or 'collapsed' in issue:
                    errors.append([f'{uid:016x}', issue])
            for mid in sorted(check_draws(blob, gpu) - checked):
                shader_root(mid, resolve)
                checked.add(mid)
        except (ValueError, struct.error) as exc:
            errors.append([f'{uid:016x}', str(exc)])
    return errors


def weapon_errors(blob, base, nodes, meshes, parents, maps):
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

    # A disabled helper may deliberately have tiny finite scales. A shared
    # node remains subject to all scale checks if any enabled mesh uses it.
    inactive = {u32(blob, s+44) for s in meshes if not u32(blob, s+36)}
    inactive -= {u32(blob, s+44) for s in meshes if u32(blob, s+36)}
    inactive.difference_update(parent for child, parent in enumerate(parents) if child != parent)
    for palette in maps:
        inactive.difference_update(palette)
    for i, start in enumerate(meshes):
        if not u32(blob, start+36):
            if not all(map(math.isfinite, struct.unpack_from('<7f', blob, start+8))):
                errors.append(f'mesh {i} non-finite weapon bounds')
            continue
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
    for i, j, at in check_lod_steps(blob, meshes):
        bounds(at, f'LOD {i}/{j}')
        scale, = struct.unpack_from('<f', blob, at+32)
        if not math.isfinite(scale) or scale <= 1e-6:
            errors.append(f'LOD {i}/{j} invalid weapon scale')

    for node in range(nodes):
        offset = base+16+64*node
        local = struct.unpack_from('<16f', blob, offset)
        world = struct.unpack_from('<16f', blob, offset+64*nodes)
        if node in inactive and all(map(math.isfinite, local+world)):
            continue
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
    errors = weapon_errors(blob, base, size, meshes, parents, maps) if weapon else []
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


def native_materials(data, providers):
    sys.path.insert(0, str(ROOT/'tools'))
    reader = importlib.import_module('hd2-native-archives').NativeSlim(data)
    lookup = json.loads(providers.read_bytes())

    def resolve(mid):
        entries = lookup.get(f'{mid:016x}.{DX12_SHADER:016x}')
        if not entries:
            return None
        provider = entries[0]
        row = provider['row']
        if row[:2] != [mid, DX12_SHADER]:
            raise ValueError('native material identity mismatch')
        return (reader.read(provider['archive'], row[2], row[7]),
                reader.read(provider['archive']+'.gpu_resources', row[4], row[9]))
    return resolve


def audit(directory, index, catalogs, native=None):
    directory.mkdir(parents=True, exist_ok=True)
    registry = garments()
    archives = {}
    headers = {}
    issues = []
    report = {'coverage': [], 'issues': issues, 'compactCount': len(registry)}
    report['defaultDrawClosureChecked'] = native is not None
    verified_gpu = set()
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
            active = {}
            for entry in pack['files']:
                if tier not in entry.get('textureProfiles', [tier]):
                    continue
                if (native and side in entry['modes'] and
                        ('option' not in entry or entry['option'] in defaults)
                        and entry.get('unlessOption') not in defaults):
                    if entry['name'] in active:
                        raise ValueError('duplicate selected file')
                    active[entry['name']] = entry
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
            if native:
                chosen = []
                for entry in patches:
                    if active.get(entry['name']) is not entry:
                        continue
                    gpu = active[entry['name']+'.gpu_resources']
                    key = gpu['sha256']
                    if key not in verified_gpu:
                        with Path(index[key]).open('rb') as file:
                            if (Path(file.name).stat().st_size != gpu['size'] or
                                    hashlib.file_digest(file, 'sha256').hexdigest() != key):
                                raise ValueError('wrong GPU companion '+key)
                        verified_gpu.add(key)
                    chosen.append(dict(entry, gpuSha256=key))
                issues.extend([side, tier, *issue] for issue in verify_geometry(chosen, index, native))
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
    parser.add_argument('--native-data', type=Path, help='Check selected GPU draws and shader chains')
    parser.add_argument('--native-index', type=Path)
    parser.add_argument('catalogs', type=Path, nargs='+')
    args = parser.parse_args()
    if bool(args.native_data) != bool(args.native_index):
        parser.error('supply both --native-data and --native-index')
    native = native_materials(args.native_data, args.native_index) if args.native_data else None
    result = audit(args.out, json.loads(args.index.read_bytes()), args.catalogs, native)
    print(result['archives'], 'archives,', result['unitsBeforeOverrides'], 'unit records,',
          len(result['issues']), 'issues')
    if result['issues']:
        raise SystemExit(1)
