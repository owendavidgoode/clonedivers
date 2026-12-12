"""Verify selected K-2SO and melee assets using prior verified stock metadata only."""
import argparse
import collections
import json
from pathlib import Path
import struct

from visual_asset_audit import ENTRY, UNIT, ROOT, digest, table, u32

MAT = 0xeac0b497876adedf
TEX = 0xcd4238c6a0c69e32


def q(data, at):
    return struct.unpack_from('<Q', data, at)[0]


def unit_references(data):
    for offset, kind in ((8, 0x18dead01056b72e9), (32, 0xa486d4045106165c), (16, 0xc4f0f4be7fb0c8d6)):
        if q(data, offset):
            yield q(data, offset), kind
    if q(data, 16):
        raise ValueError('external geometry not covered')
    base = u32(data, 112)
    count = u32(data, base) if base else 0
    if count > 10000 or base+4+count*12 > len(data):
        raise ValueError('invalid draw mapping')
    thin = {u32(data, base+4+4*j): q(data, base+4+4*count+8*j) for j in range(count)}
    draws = set()
    for mesh in table(data, 100):
        if not u32(data, mesh+36):
            continue
        slots, materials = struct.unpack_from('<II', data, mesh+104)
        groups, start = struct.unpack_from('<II', data, mesh+120)
        for j in range(groups):
            group = mesh+start+24*j
            if u32(data, group+16):
                slot = u32(data, group)
                if slot >= slots:
                    raise ValueError('material slot outside draw list')
                draws.add(thin[u32(data, mesh+materials+4*slot)])
    for material in sorted(draws):
        yield material, MAT


def audit(args):
    prior = json.loads(args.report.read_bytes())
    native = json.loads(args.native_index.read_bytes())
    index = json.loads(args.index.read_bytes())
    directories = {}
    evidence = []
    source = (ROOT/'forge-mods/dedicated-melee-slot/src/melee_slot.c').read_text().lower()
    kits = prior['meleePackages']
    if len(kits) != 6 or len(prior['k2Catalogue']['occupiedKeys']) != 22:
        raise ValueError('unexpected target count')
    for kit in kits:
        if kit['entity'] not in source or not all(x in source for x in kit['packages']):
            raise ValueError('melee package registration changed')
        if any(f'{x}.ad9c6d9ed1e5e77a' not in native for x in kit['packages']):
            raise ValueError('unknown native package')
    for mode, catalog in [('clonedivers',args.clones), ('commandos',args.clones), ('empire',args.empire)]:
        pack = json.loads(catalog.read_bytes())['pack']
        historical = next(x for x in prior['selections'] if x['mode']==mode and not x['unavailableSelectedMains'])
        defaults = {x['id'] for x in pack['options'] if x['default']}
        if mode == 'clonedivers':
            defaults.discard('commandos')
        if mode == 'commandos':
            defaults.add('commandos')
        for tier in pack['textureProfiles']:
            name = tier['id']
            effective = {}
            for entry in sorted(pack['files'], key=lambda x: int(x['name'].split('.patch_')[1].split('.')[0])):
                if not entry['name'][-1].isdigit() or mode not in entry['modes'] or name not in entry.get('textureProfiles',[name]):
                    continue
                if (entry.get('option') and entry['option'] not in defaults) or entry.get('unlessOption') in defaults:
                    continue
                sha = entry['sha256']
                path = Path(index[sha])
                if sha not in directories:
                    data = path.read_bytes()
                    if digest(data)!=sha:
                        raise ValueError('unexpected archive')
                    directories[sha] = {}
                    for n in range(u32(data,8)):
                        row = ENTRY.unpack_from(data, 72+32*u32(data,4)+80*n)
                        directories[sha][row[:2]] = (path, row[2], row[7])
                effective.update(directories[sha])

            def read(key):
                file, pos, size = effective[key]
                with file.open('rb') as stream:
                    stream.seek(pos)
                    return stream.read(size)

            counts = collections.Counter()
            for row in historical['units']:
                key = int(row['unit'],16), UNIT
                if key in effective:
                    refs = list(unit_references(read(key)))
                    counts['selectedUnits'] += 1
                elif row['origin']['kind']=='native':
                    refs = [(int(d['id'],16), int(d['type'],16)) for d in row['dependencies']]
                    refs.append(key)
                    counts['stockUnitsFromIndex'] += 1
                else:
                    raise ValueError('no selected garment '+row['unit'])
                for uid, kind in list(refs):
                    if kind != MAT:
                        continue
                    if (uid, kind) in effective:
                        mat = read((uid,kind))
                        parent = q(mat,24)
                        if parent:
                            refs.append((parent,MAT))
                        n = u32(mat,64)
                        if n > 10000 or 136+12*n > len(mat):
                            raise ValueError('invalid material')
                        refs.extend((q(mat,136+4*n+8*i),TEX) for i in range(n))
                    else:
                        for mat in row['materials']:
                            if int(mat['id'],16)==uid:
                                refs.append((int(mat['parent'],16),MAT))
                                refs.extend((int(t['texture'],16),TEX) for t in mat['textureBindings'])
                for uid, kind in refs:
                    if not uid:
                        continue
                    if (uid,kind) in effective:
                        counts['selectedReferences'] += 1
                    elif f'{uid:016x}.{kind:016x}' in native:
                        counts['stockReferences'] += 1
                    else:
                        raise ValueError(f'{name}/{mode}/{row["unit"]} missing {uid:016x}.{kind:016x}')
            evidence.append(dict(mode=mode, tier=name, **counts))
    return dict(history=digest(args.report.read_bytes()), stockIndex=digest(args.native_index.read_bytes()),
                coverage=evidence, limits='Stock dependencies from build 25480438 metadata. No live residency or visual inference.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('report','native-index','index','empire','clones','out'):
        parser.add_argument('--'+option, required=True, type=Path)
    arguments = parser.parse_args()
    result = audit(arguments)
    arguments.out.write_text(json.dumps(result,indent=2))
    print(len(result['coverage']), 'selections')
