#!/usr/bin/env python3
"""Regenerate G36 v2 from supported native assets and authored source, offline.

Only writes a new caller-selected output directory. Does not edit installation,
manifests, localization, release pins or staged QA artifacts. Patch slot is
explicit; release integration must allocate a contiguous available slot.
"""
from __future__ import annotations

import argparse
import functools
import importlib.util
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('stud_production_materials', ROOT/'tools/build-lego-stud-blaster-v2.py')
M = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = M
spec.loader.exec_module(M)
B = M.B
# Immutable resource-payload reference. Filename and report path are not inputs.
V2_ARCHIVE_SHA = ('0e586986dabfee0723f7dbd250bfe5ed708bf30c9cd1eb61bf7a02184c6cc0c5',
                  M.sha(b''), '527a864a5a0204c559dfccc1e22ce3e406fbc75ebb72782b91cf3fd3e451d0a2')


def archive_name(slot: int) -> str:
    if type(slot) is not int or not 1000 <= slot <= 9999:
        raise ValueError('Choose an explicit asset patch slot between1000 and9999')
    return f'9ba626afa44a3aa3.patch_{slot}'


def verify_parts(label: str, parts: tuple[bytes, ...], expected: tuple[str, ...]) -> None:
    if len(parts) != 3 or tuple(M.sha(p) for p in parts) != expected:
        raise ValueError(f'Supported native payload differs: {label}')


def compose(native_unit: tuple[bytes, ...], material: tuple[bytes, ...],
            lut: tuple[bytes, ...], parent: tuple[bytes, ...], *, mesh: B.S.Mesh | None = None) -> tuple[dict, dict]:
    """Pure asset authoring. Never opens a path or consumes prior candidates."""
    empty=M.sha(b'')
    verify_parts('P19 UNIT',native_unit,(B.NATIVE_MAIN_SHA,empty,B.NATIVE_GPU_SHA))
    verify_parts('P19 material',material,tuple(M.PINS[f'ddaa95e612f4468f{s}'] for s in ('.main','.stream','.gpu')))
    verify_parts('P19 LUT',lut,tuple(M.PINS[f'd1c943c12a564150{s}'] for s in ('.main','.stream','.gpu')))
    verify_parts('P19 root material',parent,(M.PINS['2659a0b89d51d5a8.main'],empty,M.PINS['2659a0b89d51d5a8.gpu']))
    if struct.unpack_from('<Q',material[0],24)[0] != M.NATIVE_PARENT or struct.unpack_from('<Q',parent[0],24)[0]:
        raise ValueError('Native material parent contract changed')
    # The reviewed geometry packer appends a compatibility map. Preserve it
    # byte-for-byte, but restore the original live map below; its old private
    # IDs are unreferenced bytes, not resources/dependencies or placeholder shaders.
    compatibility_ids={name:B.H.murmur64('clonedivers/lego_stud_blaster/v1/'+name) for name in B.COLORS}
    generated,gpu,geometry=B.build_unit(native_unit[0],mesh or B.S.make_mesh(),compatibility_ids)
    unit=bytearray(generated)
    unit[112:116]=native_unit[0][112:116]
    for authored,native in zip(B.V.pointers(generated,100),B.V.pointers(native_unit[0],100),strict=True):
        count,offset=struct.unpack_from('<2I',generated,authored+104)
        native_count,native_offset=struct.unpack_from('<2I',native_unit[0],native+104)
        if count != native_count: raise ValueError('Native material-slot count changed')
        unit[authored+offset:authored+offset+4*count]=native_unit[0][native+native_offset:native+native_offset+4*count]
    bindings=M.texture_bindings(material[0])
    lut_key=B.H.murmur64('material_lut')>>32
    lut_identity,lut_offset=bindings[lut_key]
    if lut_identity != M.NATIVE_LUT: raise ValueError('Native LUT binding changed')
    resources={};styles={};ids=[]
    for name,(color,roughness) in M.STYLE.items():
        mat_id=B.H.murmur64(f'clonedivers/lego_stud_blaster/v2/{name}/material')
        tex_id=B.H.murmur64(f'clonedivers/lego_stud_blaster/v2/{name}/material_lut')
        clone=bytearray(material[0]);struct.pack_into('<Q',clone,lut_offset,tex_id)
        pixels,edits=M.recolor_lut(*lut,color,roughness)
        resources[mat_id,B.V.MATERIAL]=B.P.Generated((bytes(clone),b'',b''))
        resources[tex_id,M.TEXTURE]=B.P.Generated((lut[0],lut[1],pixels))
        ids.append(mat_id)
        styles[name]={'material':f'{mat_id:016x}','lut':f'{tex_id:016x}',
                      'linearRGB':color,'roughnessControl':roughness,'lutEdits':edits}
    mapping=B.V.material_map(bytes(unit));keys=list(mapping)
    table=B.u32(unit,112);count=B.u32(unit,table)
    for key,identity in zip(M.DRAW_KEYS,ids,strict=True):
        struct.pack_into('<Q',unit,table+4+4*count+8*keys.index(key),identity)
    if not B.P.unit_safe((bytes(unit),b'',gpu),native_unit[0]): raise ValueError('Native rig/controller preservation failed')
    resources[B.UNIT,B.P.UNIT]=B.P.Generated((bytes(unit),b'',gpu))
    external={(M.NATIVE_PARENT,B.V.MATERIAL)}
    external.update((i,M.TEXTURE) for k,(i,_) in bindings.items() if k!=lut_key)
    external.update((i,M.TEXTURE) for i,_ in M.texture_bindings(parent[0]).values())
    external.update((i,B.V.MATERIAL) for k,i in mapping.items() if k not in M.DRAW_KEYS)
    report={'geometry':geometry,'styles':styles,'externalResourceKeys':sorted(external),
            'sourceArtifactDependency':False,'nativeShaderGpuModified':False}
    return resources,report


def verify_closure(resources: dict, external: list[tuple[int,int]], index: dict) -> list[dict]:
    for identity,kind in resources:
        if (identity,kind)!=(B.UNIT,B.P.UNIT) and f'{identity:016x}.{kind:016x}' in index:
            raise ValueError(f'Private identity collides with native: {identity:016x}')
    result=[]
    for identity,kind in external:
        label=f'{identity:016x}.{kind:016x}'
        if not index.get(label): raise ValueError(f'Missing supported native dependency: {label}')
        result.append({'id':f'{identity:016x}','type':f'{kind:016x}','nativeProviders':index[label]})
    return result


def write_candidate(out: Path, slot: int, header: bytes, resources: dict) -> dict:
    name=archive_name(slot)
    if out.exists() or out.is_symlink(): raise FileExistsError('Output must be a fresh directory')
    out.mkdir(parents=True)
    archive=out/name
    B.P.write_archive(archive,header,resources)
    companions=tuple(archive.with_name(archive.name+s) for s in B.P.SUFFIXES)
    directory=B.P.directory(archive)
    if {r[:2] for r in directory} != set(resources): raise ValueError('Archive membership changed')
    for row in directory:
        if B.P.Resource(archive,row,companions).parts()!=resources[row[:2]].parts(): raise ValueError('Archive roundtrip changed')
    hashes=tuple(M.sha(p.read_bytes()) for p in companions)
    if hashes!=V2_ARCHIVE_SHA:
        raise ValueError('Regenerated payload differs from preview-qualified v2; preserve output for review, do not integrate')
    return {p.name:{'size':p.stat().st_size,'sha256':h} for p,h in zip(companions,hashes,strict=True)}


def main(argv: list[str] | None = None) -> int:
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--native-data',type=Path,default=Path('D:/HellForge/game/data'))
    parser.add_argument('--index',type=Path,default=Path('D:/ClaudeWork/empire-forge/native-index-25480438.json'))
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--slot',type=int,required=True)
    args=parser.parse_args(argv)
    archive_name(args.slot)
    if args.out.exists() or args.out.is_symlink(): raise FileExistsError('Output must be a fresh directory')
    bundles_sha=B.H.verify_native_build(args.native_data)
    index=json.loads(args.index.read_text(encoding='utf-8'))
    native=B.N.NativeSlim(args.native_data)
    native.chunk=functools.lru_cache(maxsize=2)(native.chunk)
    source_pins={}
    def stock(identity: int,kind: int) -> tuple[bytes,...]:
        label=f'{identity:016x}.{kind:016x}'
        providers=index.get(label)
        if not providers: raise ValueError(f'Native source missing from index: {label}')
        parts=native.resource(providers[0]['archive'],identity,kind)[1]
        source_pins[label]={'archive':providers[0]['archive'],'sha256':[M.sha(p) for p in parts]}
        return parts
    unit=stock(B.UNIT,B.P.UNIT)
    material=stock(M.NATIVE_MATERIAL,B.V.MATERIAL)
    lut=stock(M.NATIVE_LUT,M.TEXTURE)
    parent=stock(M.NATIVE_PARENT,B.V.MATERIAL)
    resources,report=compose(unit,material,lut,parent)
    report['dependencies']=verify_closure(resources,report.pop('externalResourceKeys'),index)
    provider=source_pins[f'{B.UNIT:016x}.{B.P.UNIT:016x}']['archive']
    files=write_candidate(args.out,args.slot,native.read(provider,0,72),resources)
    report.update(status='PRODUCTION_SOURCE_REPRODUCED_V2_NOT_DEPLOYED',installed=False,
                  outputSlot=args.slot,nativeBundleSha256=bundles_sha,sourcePins=source_pins,
                  files=files,v2ArchiveHashesExact=True,resourceCount=len(resources),
                  builderSha256=M.sha(Path(__file__).read_bytes()),
                  limitations=['Patch slot availability/contiguous manifest assignment belongs to final integration.',
                               'No runtime qualification inferred from reproducibility; use recorded live gates.',
                               'No manifest, localization, release pin or installation change.'])
    (args.out/'production-report.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({'status':report['status'],'files':files,'v2ArchiveHashesExact':True},indent=2))
    return 0


if __name__=='__main__':raise SystemExit(main())
