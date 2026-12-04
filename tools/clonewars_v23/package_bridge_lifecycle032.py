"""Package only final cis-fleet0.3.2 Lua into preserved accepted capital archives."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from clonewars_v23 import build_clones_full_v8 as B
from slim_lua_addon import embed

TIERS = ('full', 'lighter', 'reduced1024', 'reduced512', 'potato256')


def pin(path: Path) -> dict:
    with path.open('rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    return {'path': str(path), 'bytes': path.stat().st_size, 'sha256': digest}


def resources(main: Path) -> dict:
    companions = tuple(main.with_name(main.name + suffix) for suffix in B.P.SUFFIXES)
    return {row[:2]: B.P.Resource(main, row, companions).parts() for row in B.P.directory(main)}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--inputs', type=Path, required=True)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.output.exists():
        raise FileExistsError(args.output)
    source = args.source.read_bytes()
    if source.count(b"revision = '0.3.2'") != 1:
        raise ValueError('Only final lifecycle0.3.2 identity may be packaged')
    source_pin = pin(args.source)
    lua_key = B.CIS_FLEET_LUA_ID, B.LUA_T
    args.output.mkdir(parents=True)
    reports = []
    for tier in TIERS:
        original = args.inputs / tier / '9ba626afa44a3aa3.patch_35'
        source_parts = tuple(original.with_name(original.name + suffix) for suffix in B.P.SUFFIXES)
        before_pins = [pin(path) for path in source_parts]
        neutral = args.inputs / tier / '9ba626afa44a3aa3.patch_16'
        neutral_parts = tuple(neutral.with_name(neutral.name + suffix) for suffix in B.P.SUFFIXES)
        neutral_before = [pin(path) for path in neutral_parts]
        before = resources(original)
        if lua_key not in before:
            raise ValueError('Expected existing fleet Lua resource missing')
        output = args.output / tier
        output.mkdir()
        target = output / original.name
        target.write_bytes(embed(original.read_bytes(), source))
        for suffix in ('.stream', '.gpu_resources'):
            sidecar = original.with_name(original.name + suffix)
            os.link(sidecar, target.with_name(target.name + suffix))
        after = resources(target)
        changed = [key for key in before if after.get(key) != before[key]]
        if set(after) != set(before) or changed != [lua_key]:
            raise ValueError(('Changed resources beyond sole Lua addon', tier, changed))
        payload, stream, gpu = after[lua_key]
        size, format_id = struct.unpack_from('<II', payload)
        if format_id != 2 or size != len(source) or payload[8:] != source or stream or gpu:
            raise ValueError('Embedded source/readback differs')
        if before_pins != [pin(path) for path in source_parts]:
            raise ValueError('Accepted source archive changed')
        if neutral_before != [pin(path) for path in neutral_parts]:
            raise ValueError('Accepted neutral shard16 changed')
        target_parts = tuple(target.with_name(target.name + suffix) for suffix in B.P.SUFFIXES)
        preflight = B.PREFLIGHT.inspect_path(target, (target_parts[1].stat().st_size, target_parts[2].stat().st_size))
        if not preflight['passed']:
            raise ValueError(('Archive preflight failed', tier, preflight))
        preserved_types = {}
        for name, kind in [('UNIT', B.UNIT_T), ('MATERIAL_SHADER', B.MAT_T), ('TEXTURE', B.TEX_T), ('PACKAGE', B.PACKAGE_T)]:
            keys = [key for key in before if key[1] == kind]
            if any(before[key] != after[key] for key in keys):
                raise ValueError(('Protected resource differs', tier, name))
            preserved_types[name] = len(keys)
        report = {'tier': tier, 'revision': '0.3.2', 'runtimeQualified': False,
                  'changedResource': f'{lua_key[0]:016x}.{lua_key[1]:016x}',
                  'changedResourceCount': 1, 'resourceIdentitiesExact': True,
                  'allUnrelatedResourcePayloadsExact': True, 'preservedTypeCounts': preserved_types,
                  'sidecarsHardlinkedUnchanged': True, 'acceptedSourceTripletUnchanged': True,
                  'neutralShard16Unchanged': True, 'neutralSourcePins': neutral_before,
                  'nativeArchivePreflight': preflight, 'files': [pin(path) for path in target_parts]}
        (output / 'packaging-receipt.json').write_text(json.dumps(report, indent=2) + '\n')
        reports.append(report)
        print(json.dumps({'tier': tier, 'passed': True, 'changedResources': 1}), flush=True)
    if pin(args.source) != source_pin:
        raise ValueError('Final source changed during packaging')
    summary = {'candidate': 'cis-fleet0.3.2', 'source': source_pin,
               'installed': False, 'published': False, 'runtimeQualified': False,
               'acceptedArtAndNeutralPreserved': True, 'catalogEdited': False,
               'tiers': reports}
    (args.output / 'packaging-summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
