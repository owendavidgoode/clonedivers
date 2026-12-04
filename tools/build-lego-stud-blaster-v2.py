#!/usr/bin/env python3
"""Build a separate G36 black/red native-material candidate; never install it."""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
QA = Path('D:/ClaudeWork/qa/v230-holistic')
SOURCE = QA/'lego-stud-blaster-source'
spec = importlib.util.spec_from_file_location('stud_v2_base', ROOT/'tools/build-lego-stud-blaster-candidate.py')
B = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = B
spec.loader.exec_module(B)
TEXTURE = 0xCD4238C6A0C69E32
NATIVE_MATERIAL = 0xDDAA95E612F4468F
NATIVE_PARENT = 0x2659A0B89D51D5A8
NATIVE_LUT = 0xD1C943C12A564150
PINS = {
    'redeemer-native.main':'33dd97e509e0351ca74789efb932e94bff0af74ec4c1cab9a7094f5e93f4abd3',
    'ddaa95e612f4468f.main':'4c2e62831fab7269234e1aa8e73f3eda709c763f26bc5314ddde483e6a8cf479',
    'ddaa95e612f4468f.stream':hashlib.sha256(b'').hexdigest(),
    'ddaa95e612f4468f.gpu':hashlib.sha256(b'').hexdigest(),
    'd1c943c12a564150.main':'45cf3e30991428f7ed499733a7384a550d038d1800e8edcacdd9ab20f7ad2e37',
    'd1c943c12a564150.stream':hashlib.sha256(b'').hexdigest(),
    'd1c943c12a564150.gpu':'03c8064d7fadb891d53d727bda4d68e9d8db260e6640b8da7bdbe1f3b2921e2e',
    '2659a0b89d51d5a8.main':'e3ac534cdc20ae16677831312c427e655bbec409052549e5a3f58052e1ac17ea',
    '2659a0b89d51d5a8.gpu':'8c836aa0f65ebab4e45210338c9e8add2aea4593548c0818e544590d762cdfd3',
}
STYLE = {'black_plastic':((.018, .020, .026), .30), 'red_gem':((.80, .015, .025), .12)}
DRAW_KEYS = (0x06FEA65D, 0x7C4A4A11)
DIAGNOSTIC_PINS = ('af202130b6ac3c5482ed3790db6014dcd9eee73f6529e523973f4f519beda861',
                   hashlib.sha256(b'').hexdigest(),
                   '2782a4e315d83d5ef8fce8504fd2187031acb9ef408d1adc683883462d1ed9ae')


def sha(blob: bytes) -> str:
    return hashlib.sha256(blob).hexdigest()


def texture_bindings(raw: bytes) -> dict[int, tuple[int, int]]:
    count = B.u32(raw, 64)
    if len(raw) < 136 + count * 12 or count > 256:
        raise ValueError('Invalid native texture table')
    result = {}
    for i in range(count):
        key = B.u32(raw, 136 + i * 4)
        offset = 136 + 4 * count + i * 8
        if key in result:
            raise ValueError('Duplicate native texture key')
        result[key] = (struct.unpack_from('<Q', raw, offset)[0], offset)
    return result


def recolor_lut(main: bytes, stream: bytes, gpu: bytes, color: tuple[float, ...], roughness: float) -> tuple[bytes, list[dict]]:
    """Keep the native DDS envelope; edit documented LUT channels, rebuild mips.

    Column numbers are one-based from ARoese/Helldivers-2-IDMask-Edit
    commit13c916e1c80d2aab31a3f62fe117c60874571291 ops/lut/ui.py and enums.py.
    RGB values are linear floating-point shader values, not encoded sRGB bytes.
    """
    if (len(main) != 340 or main[192:196] != b'DDS ' or main[276:280] != b'DX10'
            or struct.unpack_from('<II', main, 204) != (8, 23)
            or B.u32(main, 220) != 5 or struct.unpack_from('<5I', main, 320) != (10, 3, 0, 1, 0)
            or stream or len(gpu) != 1928):
        raise ValueError('Expected reviewed 23x8 RGBA16_FLOAT five-mip native LUT')
    if len(color) != 3 or any(not math.isfinite(v) or not 0 <= v <= 1 for v in color) or not 0 <= roughness <= 1:
        raise ValueError('Invalid authored color/roughness')
    pixels = [[list(struct.unpack_from('<4e', gpu, (y*23+x)*8)) for x in range(23)] for y in range(8)]
    edits = []
    def set_channels(row: int, column: int, channels: tuple[int, ...], values: tuple[float, ...], reason: str) -> None:
        pixel = pixels[row][column-1]
        before = [pixel[c] for c in channels]
        for channel, value in zip(channels, values, strict=True):
            pixel[channel] = value
        edits.append({'row':row, 'column':column, 'channels':channels, 'before':before, 'after':values, 'reason':reason})
    for y in range(8):
        for column in (1, 3, 6, 7, 13, 17, 18, 19, 20):
            set_channels(y,column,(0,1,2),color,'documented primary/detail/curvature/camo RGB')
        set_channels(y,1,(3,),(1.,),'documented disable-emissive material mode')
        set_channels(y,2,(1,),(0.,),'zero detail normal intensity')
        set_channels(y,7,(3,),(0.,),'no metallic mask inversion')
        set_channels(y,8,(0,1,2,3),(0.,0.,0.,0.),'zero metallic mask contributions')
        set_channels(y,10,(0,1,2,3),(0.,0.,0.,0.),'zero detail gloss mask contributions')
        set_channels(y,11,(0,),(roughness,),'documented roughness control')
        set_channels(y,14,(0,),(0.,),'zero emissive intensity')
        # Column15 is explicitly documented "Tint Override (Keep Zero)".
        set_channels(y,15,(0,1,2,3),(0.,0.,0.,0.),'disabled tint override')
        set_channels(y,22,(3,),(-1.,),'disabled camo selection')
    output = bytearray()
    width, height = 23, 8
    for level in range(5):
        output.extend(b''.join(struct.pack('<4e', *p) for row in pixels for p in row))
        if level == 4:
            break
        nw, nh = max(1,width//2), max(1,height//2)
        # Area averaging handles odd widths without omitting the last column.
        smaller = []
        for y in range(nh):
            row = []
            for x in range(nw):
                x0,x1,y0,y1=x*width/nw,(x+1)*width/nw,y*height/nh,(y+1)*height/nh
                value=[0.]*4
                for sy in range(math.floor(y0), math.ceil(y1)):
                    for sx in range(math.floor(x0), math.ceil(x1)):
                        weight=(min(x1,sx+1)-max(x0,sx))*(min(y1,sy+1)-max(y0,sy))/((x1-x0)*(y1-y0))
                        for c in range(4): value[c] += pixels[sy][sx][c]*weight
                row.append(value)
            smaller.append(row)
        pixels,width,height=smaller,nw,nh
    if len(output) != len(gpu):
        raise ValueError('Native texture payload dimensions changed')
    return bytes(output), edits


def main() -> int:
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args()
    if args.out.exists(): raise FileExistsError('Choose a fresh v2 output directory')
    native_root=Path('D:/HellForge/game/data')
    bundles_sha=B.H.verify_native_build(native_root)
    index=json.loads(Path('D:/ClaudeWork/empire-forge/native-index-25480438.json').read_text())
    for name,expected in PINS.items():
        if sha((SOURCE/name).read_bytes()) != expected: raise ValueError(f'Native source pin changed: {name}')
    source_pins=json.loads((SOURCE/'idmask-lut-source-pins.json').read_text())
    for row in source_pins:
        if sha(Path(row['local']).read_bytes()) != row['sha256']: raise ValueError('LUT authoring source changed')
    archive=QA/'lego-stud-blaster-native-material-diagnostic-v1/9ba626afa44a3aa3.patch_1101'
    companions=tuple(archive.with_name(archive.name+s) for s in B.P.SUFFIXES)
    if tuple(sha(p.read_bytes()) for p in companions) != DIAGNOSTIC_PINS:
        raise ValueError('Visible diagnostic archive changed')
    directory=B.P.directory(archive)
    if len(directory)!=1 or directory[0][:2]!=(B.UNIT,B.P.UNIT): raise ValueError('Wrong diagnostic UNIT')
    unit,stream,gpu=B.P.Resource(archive,directory[0],companions).parts()
    material=(SOURCE/'ddaa95e612f4468f.main').read_bytes()
    if struct.unpack_from('<Q',material,24)[0]!=NATIVE_PARENT: raise ValueError('Native shader parent changed')
    bindings=texture_bindings(material)
    lut_key=B.H.murmur64('material_lut')>>32
    if bindings[lut_key][0]!=NATIVE_LUT: raise ValueError('Native material LUT changed')
    lut_parts=tuple((SOURCE/f'd1c943c12a564150{s}').read_bytes() for s in ('.main','.stream','.gpu'))
    resources={}; styles={}; material_ids=[]
    for name,(color,roughness) in STYLE.items():
        mat_id=B.H.murmur64(f'clonedivers/lego_stud_blaster/v2/{name}/material')
        tex_id=B.H.murmur64(f'clonedivers/lego_stud_blaster/v2/{name}/material_lut')
        for identity,kind in ((mat_id,B.V.MATERIAL),(tex_id,TEXTURE)):
            if f'{identity:016x}.{kind:016x}' in index: raise ValueError('Private resource collides with native identity')
        clone=bytearray(material)
        struct.pack_into('<Q',clone,bindings[lut_key][1],tex_id)
        new_gpu,edits=recolor_lut(*lut_parts,color,roughness)
        resources[mat_id,B.V.MATERIAL]=B.P.Generated((bytes(clone),b'',b''))
        resources[tex_id,TEXTURE]=B.P.Generated((lut_parts[0],lut_parts[1],new_gpu))
        material_ids.append(mat_id)
        styles[name]={'material':f'{mat_id:016x}','lut':f'{tex_id:016x}','linearRGB':color,
                      'roughnessControl':roughness,'nativeMaterialOnlyChangedOffset':bindings[lut_key][1],
                      'textureHeaderExact':True,'mips':5,'lutEdits':edits}
    mapping=B.V.material_map(unit)
    table=B.u32(unit,112); count=B.u32(unit,table)
    output=bytearray(unit); unit_edits=[]
    keys=list(mapping)
    for key,material_id in zip(DRAW_KEYS,material_ids,strict=True):
        at=table+4+4*count+8*keys.index(key)
        unit_edits.append({'offset':at,'beforeHex':unit[at:at+8].hex(),'afterHex':struct.pack('<Q',material_id).hex(),'drawKey':f'{key:08x}'})
        struct.pack_into('<Q',output,at,material_id)
    restored=bytearray(output)
    for edit in unit_edits: restored[edit['offset']:edit['offset']+8]=bytes.fromhex(edit['beforeHex'])
    stock=(SOURCE/'redeemer-native.main').read_bytes()
    if bytes(restored)!=unit or not B.P.unit_safe((bytes(output),stream,gpu),stock):
        raise ValueError('Geometry/rig/native UNIT preservation failed')
    resources[B.UNIT,B.P.UNIT]=B.P.Generated((bytes(output),stream,gpu))
    # Read only selected archive directories, not multi-GB payloads, for collision/provider evidence.
    prepared=json.loads((QA/'prepared-empire.json').read_text())
    selected={}
    for row in prepared['selection']['Files']:
        p=Path(prepared['output'])/row['Name']
        if B.P.MAIN.fullmatch(p.name):
            for item in B.P.directory(p): selected.setdefault(item[:2],[]).append(str(p))
    for key in resources:
        if key!=(B.UNIT,B.P.UNIT) and key in selected: raise ValueError('Private resource collides with selected Empire asset')
    dependencies=[]
    external={(NATIVE_PARENT,B.V.MATERIAL), *( (identity,TEXTURE) for key,(identity,_) in bindings.items() if key!=lut_key)}
    parent_main=(SOURCE/'2659a0b89d51d5a8.main').read_bytes()
    if struct.unpack_from('<Q',parent_main,24)[0] != 0:
        raise ValueError('Reviewed native parent is no longer a root material')
    external.update((identity,TEXTURE) for identity,_ in texture_bindings(parent_main).values())
    external.update((identity,B.V.MATERIAL) for key,identity in mapping.items() if key not in DRAW_KEYS)
    for identity,kind in sorted(external):
        providers=index.get(f'{identity:016x}.{kind:016x}')
        if not providers: raise ValueError(f'Missing supported native dependency {identity:016x}')
        dependencies.append({'id':f'{identity:016x}','type':f'{kind:016x}','nativeProviders':providers,
                             'selectedOverrides':selected.get((identity,kind),[])})
    args.out.mkdir(parents=True)
    target=args.out/'9ba626afa44a3aa3.patch_1102'
    B.P.write_archive(target,archive.read_bytes()[:72],resources)
    out_companions=tuple(target.with_name(target.name+s) for s in B.P.SUFFIXES)
    result_directory=B.P.directory(target)
    if {r[:2] for r in result_directory}!=set(resources): raise ValueError('Archive resource membership differs')
    for row in result_directory:
        if B.P.Resource(target,row,out_companions).parts()!=resources[row[:2]].parts(): raise ValueError('Archive readback differs')
    files={p.name:{'size':p.stat().st_size,'sha256':sha(p.read_bytes()),'previousSha256':None} for p in out_companions}
    overlay={'format':1,'mode':'empire','gameBuild':'25480438','baseManifestSha256':prepared['selection']['ManifestSha256'],
             'main':target.name,'allowedResources':[{'id':f'{i:016x}','type':f'{t:016x}'} for i,t in sorted(resources)],
             'files':files,'candidateStatus':'AWAITING_LIVE_COLOR_AND_WORLD_ACCEPTANCE'}
    overlay_path=args.out/'overlay.json';overlay_path.write_text(json.dumps(overlay,indent=2)+'\n')
    report={'status':'AWAITING_LIVE_COLOR_AND_WORLD_ACCEPTANCE','installed':False,'nativeBuild':bundles_sha,
            'parentDefaultTexturesIncluded':True,'builderSha256':sha(Path(__file__).read_bytes()),
            'visibleBaseline':str(archive),'unitExactEdits':unit_edits,'unitGpuExact':True,'unitStreamExact':True,
            'allOtherUnitMainBytesExact':True,'nativeRigPreserved':True,'styles':styles,
            'nativeSourcePins':PINS,'authoringSourcePins':source_pins,'dependencies':dependencies,
            'parentShaderGpuUnchanged':True,'parentShaderPackaged':False,'archiveRoundTripExact':True,
            'files':files,'overlaySha256':sha(overlay_path.read_bytes()),
            'limitations':['Run54 qualified armory rendering only; v2 colors/opacity and world rendering need live review.',
                           'Native base-data/ID-mask/composite textures and their UV-zero sampling are retained.',
                           'All eight LUT rows use authored colors; LUT mip chain is regenerated with area filtering.',
                           'No localization/body/seat/weapon gameplay/controller changes.']}
    (args.out/'candidate-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({'status':report['status'],'resources':len(resources),'files':files,'overlaySha256':report['overlaySha256']},indent=2))
    return 0


if __name__=='__main__':
    raise SystemExit(main())
