#!/usr/bin/env python3
"""Build an isolated patch_35 refinement; preserve source packs and unrelated resources."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from clonewars_v23 import build_clones_full_v8 as B
from clonewars_v23 import build_skybox_units as S


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path('C:/Users/goode/Clonedivers-QA/exports/clones-full-v8'))
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--stream-alignment', type=int, choices=(16, 64), default=16)
    parser.add_argument('--textured-hull', action='store_true', help='Use the actual textured ship hull shader and mapped panel surfaces')
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve() or args.output.exists():
        raise ValueError('Output must be a new directory distinct from the source pack')
    source = args.source / '9ba626afa44a3aa3.patch_35'
    components = tuple(source.with_name(source.name + suffix) for suffix in B.P.SUFFIXES)
    before = {str(p): B.sha256_file(p) for p in components}
    original = {(r[0], r[1]): B.P.Resource(source, r, components) for r in B.P.directory(source)}
    native_index = json.loads(Path('D:/ClaudeWork/empire-forge/native-index-25480438.json').read_text())
    native = B.NATIVE_ARCH.NativeSlim(Path('D:/HellForge/game/data'))
    prov = native_index[f'{S.TEMPLATE_SKYBOX_UNIT:016x}.{S.UNIT_T:016x}'][0]
    native_prov = native.read(prov['archive'], prov['row'][2], prov['row'][7])
    prov_main, _, prov_gpu = original[S.TEMPLATE_SKYBOX_UNIT, S.UNIT_T].parts()
    hull_categories = None
    if args.textured_hull:
        hull = original[0xC950A1AAAF6FE111, S.MAT_T].parts()[0]
        nt = struct.unpack_from('<I', hull, 64)[0]
        hull_categories = {}
        for i in range(nt):
            slot = struct.unpack_from('<I', hull, 136 + 4 * i)[0]
            texture = struct.unpack_from('<Q', hull, 136 + 4 * nt + 8 * i)[0]
            hull_categories[slot] = struct.unpack_from('<I', original[texture, S.TEX_T].parts()[0])[0]
    # Private identities already exist in v8 and are deliberately replaced.
    resources, dependencies, report = S.build_all_skybox_assets(
        native_prov, prov_main, prov_gpu,
        original[S.TEMPLATE_EMIS_MAT, S.MAT_T].parts()[0],
        original[S.TEMPLATE_1X1_TEX, S.TEX_T].parts()[0], native_index, set(),
        template_hull_material=original[0xC950A1AAAF6FE111, S.MAT_T].parts()[0] if args.textured_hull else None,
        textured_hull=args.textured_hull,
        hull_texture_categories=hull_categories,
    )
    if not args.textured_hull and any(key not in original for key in resources):
        raise ValueError('Refinement requires new package entries; refuse partial closure')
    merged = {key: B.P.Generated(res.parts()) for key, res in original.items()}
    merged.update(resources)
    package_key = S.SKYBOX_PACKAGE_ID, S.PACKAGE_T
    if args.textured_hull:
        package = bytearray(original[package_key].parts()[0])
        if (len(package) - 16) % 16:
            raise ValueError('Skybox package schema differs')
        entries = {(rid, kind) for kind, rid in struct.iter_unpack('<QQ', package[16:])}
        additions = (set(resources) | dependencies) - entries
        for rid, kind in sorted(additions, key=lambda key: (key[1], key[0])):
            if (rid, kind) not in merged and f'{rid:016x}.{kind:016x}' not in native_index:
                raise ValueError('Missing new resident package dependency')
            package.extend(struct.pack('<QQ', kind, rid))
        struct.pack_into('<I', package, 8, len(entries) + len(additions))
        merged[package_key] = B.P.Generated((bytes(package), b'', b''))
        report['texturedHullPackageEntriesAdded'] = len(additions)
    args.output.mkdir(parents=True)
    target = args.output / source.name
    B.P.write_archive(target, source.read_bytes()[:72], merged, stream_alignment=args.stream_alignment)
    target_components = tuple(target.with_name(target.name + suffix) for suffix in B.P.SUFFIXES)
    reread = {(r[0], r[1]): B.P.Resource(target, r, target_components) for r in B.P.directory(target)}
    if set(reread) != set(merged):
        raise ValueError('Archive resource identities changed')
    changed_keys = set(resources) | ({package_key} if args.textured_hull else set())
    if any(reread[key].parts() != original[key].parts() for key in original if key not in changed_keys):
        raise ValueError('Unrelated archive resource changed')
    if before != {str(p): B.sha256_file(p) for p in components}:
        raise ValueError('Source archive changed during candidate generation')
    report.update(sourceUnchanged=True, unrelatedResourcesExact=True,
                  resourceIdentitiesUnchanged=set(original) == set(merged), texturedHull=args.textured_hull,
                  outputFiles={str(p): {'bytes': p.stat().st_size, 'sha256': B.sha256_file(p)} for p in target_components})
    (args.output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({'passed': True, 'receipt': str(args.output / 'receipt.json')}))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
