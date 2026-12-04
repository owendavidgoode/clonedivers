#!/usr/bin/env python3
"""Derive a neutral gray AT-TE transparency trial from the preserved gold trial."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from clonewars_v23 import build_clones_full_v8 as B
from clonewars_v23.build_skybox_units import murmur64a
import build_turbolaser_vfx_r55 as T


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path('C:/Users/goode/Clonedivers-QA/exports/atte-transparent-diagnostic-01'))
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.output.exists():
        raise FileExistsError(args.output)
    source = args.source / '9ba626afa44a3aa3.patch_1102'
    components = tuple(source.with_name(source.name + suffix) for suffix in B.P.SUFFIXES)
    pins_before = {str(p): B.sha256_file(p) for p in components}
    resources = {r[:2]: B.P.Resource(source, r, components).parts() for r in B.P.directory(source)}
    target = 0xC2D15937FEE0FBF0, B.MAT_T
    original = resources[target]
    material = bytearray(original[0])
    parent = struct.unpack_from('<Q', material, 24)[0]
    if parent != 0x717B4E0431528B44:
        raise ValueError('Expected reviewed native transparency shader')
    reflected = {s.decode() for part in resources[parent, B.MAT_T]
                 for s in re.findall(rb'[A-Za-z_][A-Za-z_0-9]{2,}', part)}
    records = {name: [(vt, at) for _, vt, thin, at in T.parse_material_vars(material)[3]
                      if thin == murmur64a(name) >> 32]
               for name in ('color', 'color_damaged', 'intersect_intensity', 'opacity_mult')}
    edits = []
    # Direct shader-reflected names and schema-parsed locations, never guessed offsets.
    changes = {'color': (2, (0.68, 0.3925, 0.0476), (0.42, 0.42, 0.42)),
               'color_damaged': (2, (1.0, 0.3184, 0.2), (0.42, 0.42, 0.42)),
               'intersect_intensity': (0, (75.0,), (1.0,))}
    for name, (expected_type, expected, value) in changes.items():
        if name not in reflected or len(records[name]) != 1 or records[name][0][0] != expected_type:
            raise ValueError('Shader reflection/schema contract differs: ' + name)
        at = records[name][0][1]
        actual = struct.unpack_from(f'<{len(expected)}f', material, at)
        if any(abs(a - e) > 1e-6 for a, e in zip(actual, expected, strict=True)):
            raise ValueError('Original authored donor value differs: ' + name)
        before = bytes(material[at:at + len(value) * 4])
        struct.pack_into(f'<{len(value)}f', material, at, *value)
        edits.append({'name': name, 'thinHash': f'{murmur64a(name) >> 32:08x}',
                      'schemaOffset': at, 'before': actual, 'after': value, 'beforeHex': before.hex()})
    if len(records['opacity_mult']) != 1 or records['opacity_mult'][0][0] != 0:
        raise ValueError('Opacity schema differs')
    opacity_at = records['opacity_mult'][0][1]
    if abs(struct.unpack_from('<f', material, opacity_at)[0] - 0.15) > 1e-7:
        raise ValueError('Expected preserved opacity 0.15')
    reversed_material = bytearray(material)
    for edit in edits:
        at = edit['schemaOffset']
        before = bytes.fromhex(edit['beforeHex'])
        reversed_material[at:at + len(before)] = before
    if bytes(reversed_material) != original[0]:
        raise ValueError('Material changed beyond declared parameters')
    changed = dict(resources)
    changed[target] = bytes(material), original[1], original[2]
    if any(key[1] == B.UNIT_T for key in changed):
        raise ValueError('Material-only trial must contain no UNIT geometry')
    args.output.mkdir(parents=True)
    output = args.output / source.name
    B.P.write_archive(output, source.read_bytes()[:72], {k: B.P.Generated(v) for k, v in changed.items()})
    output_parts = tuple(output.with_name(output.name + suffix) for suffix in B.P.SUFFIXES)
    reread = {r[:2]: B.P.Resource(output, r, output_parts).parts() for r in B.P.directory(output)}
    if reread != changed or pins_before != {str(p): B.sha256_file(p) for p in components}:
        raise ValueError('Roundtrip/source preservation contract failed')
    report = {'runtimeAccepted': False, 'noInstalledWrites': True, 'sourceUnchanged': True,
              'materialOnly': True, 'geometrySkeletonPhysicsUnchanged': True,
              'opacityPreserved': 0.15, 'unrelatedResourcesExact': True, 'edits': edits,
              'files': [{'path': str(p), 'bytes': p.stat().st_size, 'sha256': B.sha256_file(p)} for p in output_parts],
              'limits': ['Neutral effects material retains the donor holographic behavior.',
                         'Native transparent shader has no original AT-TE albedo-map route; armor paint texture is not restored.',
                         'Gray color and reduced contact glow need actual rendered acceptance.']}
    (args.output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
