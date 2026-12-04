#!/usr/bin/env python3
"""Prepare a visual-only Illuminate Stingray-to-Vulture trial; never install it."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from clonewars_v23 import build_clones_full_v8 as B
from clonewars_v23 import build_skybox_units as S

STINGRAY = 0x19E18B46EC55D94A
VULTURE = 0xBB81AC6ECEB5273A


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path('C:/Users/goode/Clonedivers-QA/exports/clones-full-v8'))
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--stream-alignment', type=int, choices=(16, 64), default=16)
    args = parser.parse_args()
    if args.output.exists():
        raise FileExistsError(args.output)
    index = json.loads(Path('D:/ClaudeWork/empire-forge/native-index-25480438.json').read_text())
    native = B.NATIVE_ARCH.NativeSlim(Path('D:/HellForge/game/data'))
    winners = {}
    for archive in sorted(args.source.glob('*.patch_*'), key=lambda p: int(p.name.split('patch_')[-1]) if p.name.split('patch_')[-1].isdigit() else -1):
        if not archive.name.split('patch_')[-1].isdigit():
            continue
        paths = tuple(archive.with_name(archive.name + s) for s in B.P.SUFFIXES)
        for row in B.P.directory(archive):
            winners[row[:2]] = B.P.Resource(archive, row, paths)

    def parts(key: tuple[int, int], *, native_only: bool = False) -> tuple[bytes, ...]:
        if not native_only and key in winners:
            return winners[key].parts()
        provider = index[f'{key[0]:016x}.{key[1]:016x}'][0]
        row = provider['row']
        return tuple(native.read(provider['archive'] + suffix, row[2 + i], row[7 + i])
                     if row[7 + i] else b'' for i, suffix in enumerate(B.P.SUFFIXES))

    target, stream, target_gpu = parts((STINGRAY, B.UNIT_T), native_only=True)
    donor, _, donor_gpu = parts((VULTURE, B.UNIT_T))
    if stream or struct.unpack_from('<Q', target, 16)[0]:
        raise ValueError('Expected native inline, unstreamed geometry')
    layouts = B.VC.pointers(target, 92)
    meshes = B.VC.pointers(target, 100)
    skins = B.VC.pointers(target, 88)
    if (len(layouts), len(meshes), len(skins)) != (3, 19, 18):
        raise ValueError('Native Stingray render schema differs')
    bones = parts((STINGRAY, B.BONES_T), native_only=True)[0]
    bone_names = set(x.decode() for x in re.findall(rb'[A-Za-z_][A-Za-z_0-9]{3,}', bones))
    named = {S.murmur64a(name) >> 32: name for name in bone_names}
    mesh_names = [struct.unpack_from('<I', target, at + 40)[0] for at in meshes]
    resolved = [named.get(h, '') for h in mesh_names]
    if resolved[0] != 'ship_culling' or any(not name.startswith('g_ias') for name in resolved[1:]):
        raise ValueError('Expected explicit Stingray visual/shadow LOD names')
    joint_at = struct.unpack_from('<I', target, 52)[0]
    joint_count = struct.unpack_from('<I', target, joint_at)[0]
    joint_hashes = struct.unpack_from(f'<{joint_count}I', target, joint_at + 16 + 132 * joint_count)
    root_joint = joint_hashes.index(S.murmur64a('StingrayEntityRoot') >> 32)
    dl = B.VC.pointers(donor, 92)[0]
    signature = [struct.unpack_from('<3I', donor, dl + 8 + 20 * i)
                 for i in range(struct.unpack_from('<I', donor, dl + 328)[0])]
    if signature != [(5, 4, 0), (0, 2, 0), (1, 30, 0), (4, 33, 0), (4, 33, 1), (4, 33, 2), (4, 33, 3)]:
        raise ValueError('Vulture static vertex signature differs')
    vc, stride = struct.unpack_from('<II', donor, dl + 352)
    ic = struct.unpack_from('<I', donor, dl + 392)[0]
    vo, vb, io, ib = struct.unpack_from('<4I', donor, dl + 416)
    if stride != 36 or vb != vc * 36 or ib // ic not in (2, 4):
        raise ValueError('Vulture buffer contract differs')
    indices = donor_gpu[io:io + ib]
    if len(indices) != ib or vo + vb > len(donor_gpu):
        raise ValueError('Truncated donor geometry')
    index_format = 'H' if ib // ic == 2 else 'I'
    if max(struct.unpack(f'<{ic}{index_format}', indices)) >= vc:
        raise ValueError('Donor index exceeds its vertex buffer')
    gpu = bytearray(target_gpu)
    new_layouts = []
    for li, required in enumerate((36, 28, 20)):
        at = layouts[li]
        if struct.unpack_from('<I', target, at + 356)[0] != required:
            raise ValueError('Native target stride differs')
        expected = ([(0, 2, 0), (1, 30, 0), (4, 33, 0), (4, 33, 1), (4, 33, 2), (7, 33, 0), (6, 28, 0)],
                    [(0, 2, 0), (1, 30, 0), (4, 33, 0), (7, 33, 0), (6, 28, 0)],
                    [(0, 2, 0), (1, 30, 0), (4, 33, 0)])[li]
        actual = [struct.unpack_from('<3I', target, at + 8 + 20 * i)
                  for i in range(struct.unpack_from('<I', target, at + 328)[0])]
        if actual != expected:
            raise ValueError('Native target vertex signature differs')
        layout = bytearray(target[at:at + 448])
        if li < 2:
            encoded = bytearray()
            for vi in range(vc):
                v = donor_gpu[vo + vi * stride:vo + (vi + 1) * stride]
                # Strip static RGBA prefix. Preserve exact position/normal/UV bytes.
                encoded.extend(v[4:20] + (v[20:32] if li == 0 else v[20:24])
                               + struct.pack('<2e4B', 1.0, 0.0, 0, 0, 0, 0))
            gpu.extend(bytes(-len(gpu) % 64))
            new_vo = len(gpu)
            gpu.extend(encoded)
            gpu.extend(bytes(-len(gpu) % 64))
            new_io = len(gpu)
            gpu.extend(indices)
            for off, value in ((352, vc), (392, ic), (396, 0 if ib // ic == 2 else 1),
                               (416, new_vo), (420, len(encoded)), (424, new_io), (428, ib)):
                struct.pack_into('<I', layout, off, value)
        new_layouts.append(bytes(layout))
    donor_map = B.VC.material_map(donor)
    if len(donor_map) != 1:
        raise ValueError('Expected one Vulture material')
    thin, material = next(iter(donor_map.items()))
    identity = (1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1.)
    skin = struct.pack('<4I16fI4I', 1, 16, 80, 84, *identity, root_joint, 1, 12, 1, 0)
    new_meshes = []
    for mi, at in enumerate(meshes):
        nm, mo = struct.unpack_from('<2I', target, at + 104)
        ng, go = struct.unpack_from('<2I', target, at + 120)
        if mi == 0:
            new_meshes.append(target[at:at + max(128, mo + 4 * nm, go + 24 * ng)])
            continue
        header = bytearray(target[at:at + 128])
        skin_i, layout_i = struct.unpack_from('<ii', header, 56)
        if skin_i < 0 or layout_i not in (0, 1):
            raise ValueError('Unexpected visual mesh skin/layout')
        struct.pack_into('<2I', header, 104, 1, 128)
        struct.pack_into('<2I', header, 120, 1, 132)
        header.extend(struct.pack('<I6I', thin, 0, 0, vc, 0, ic, 0))
        new_meshes.append(bytes(header))
    result = bytearray(target)

    def append(field: int, data: bytes) -> None:
        result.extend(bytes(-len(result) % 16))
        struct.pack_into('<I', result, field, len(result))
        result.extend(data)

    append(88, S._pack_pointer_table([skin] * len(skins)))
    append(92, S._pack_pointer_table(new_layouts))
    append(100, S._pack_mesh_info_table(new_meshes, mesh_names))
    material_map = dict(B.VC.material_map(target))
    if thin in material_map and material_map[thin] != material:
        raise ValueError('Vulture thin material key collides')
    material_map.update(donor_map)
    append(112, struct.pack('<I', len(material_map)) + struct.pack(f'<{len(material_map)}I', *material_map)
           + struct.pack(f'<{len(material_map)}Q', *material_map.values()))
    compiled = bytes(result), b'', bytes(gpu)
    if not B.P.unit_safe(compiled, target):
        raise ValueError('Native Stingray preservation contract failed')
    resources = {(STINGRAY, B.UNIT_T): B.P.Generated(compiled)}

    def include_material(mid: int) -> None:
        key = mid, B.MAT_T
        if key in resources:
            return
        p = parts(key)
        resources[key] = B.P.Generated(p)
        raw = p[0]
        parent = struct.unpack_from('<Q', raw, 24)[0]
        if parent:
            include_material(parent)
        nt = struct.unpack_from('<I', raw, 64)[0]
        if nt > 256 or 136 + 12 * nt > len(raw):
            raise ValueError('Material texture table contract differs')
        for i in range(nt):
            tid = struct.unpack_from('<Q', raw, 136 + 4 * nt + 8 * i)[0]
            if tid:
                resources.setdefault((tid, B.TEX_T), B.P.Generated(parts((tid, B.TEX_T))))

    include_material(material)
    args.output.mkdir(parents=True)
    archive = args.output / '9ba626afa44a3aa3.patch_1103'
    template = args.source / '9ba626afa44a3aa3.patch_35'
    B.P.write_archive(archive, template.read_bytes()[:72], resources, stream_alignment=args.stream_alignment)
    paths = tuple(archive.with_name(archive.name + s) for s in B.P.SUFFIXES)
    reread = {r[:2]: B.P.Resource(archive, r, paths).parts() for r in B.P.directory(archive)}
    if set(reread) != set(resources) or any(reread[k] != v.parts() for k, v in resources.items()):
        raise ValueError('Trial archive roundtrip failed')
    report = {'diagnosticOnly': True, 'runtimeAccepted': False, 'noInstalledWrites': True,
              'sourceDirectory': str(args.source), 'sourceDonorMainSha256': B.sha256_bytes(donor),
              'nativeTargetMainSha256': B.sha256_bytes(target),
              'nativeUnitSafe': True, 'nativeEntityAiPhysicsRigPreserved': True,
              'collisionMeshPreserved': True, 'replacedNamedMeshes': resolved[1:],
              'nativeRootJoint': root_joint, 'donor': f'{VULTURE:016x}', 'target': f'{STINGRAY:016x}',
              'resources': len(resources), 'vertices': vc, 'indices': ic,
              'files': {p.name: {'bytes': p.stat().st_size, 'sha256': B.sha256_file(p)} for p in paths},
              'limits': ['Live native flight/weapon/death and material-residency review required.',
                         'Fixed Vulture silhouette replaces all named intact/damaged/shadow LODs; original wing/hatch articulation is absent.',
                         'No faction reassignment: remains an Illuminate gameplay entity with Vulture appearance.',
                         'This candidate inherits its source donor tier; use a separate matching-tier build for each texture profile.']}
    (args.output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
