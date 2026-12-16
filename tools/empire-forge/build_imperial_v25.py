#!/usr/bin/env python3
"""Build and re-open the Empire-only 1052 overlay. Never installs or launches."""
import argparse
from collections import Counter
from functools import lru_cache
import struct

import numpy as np

import empire_port as P
import imperial_art as art
import imperial_pack as pack
from imperial_preview import preview, triangles
import visuals_v25 as V
from visuals_v25 import require, u
from imperial_pack import B, D, M, VC, KEYS

OUT = V.STAGE/"imperial_blasters_v25"
NAME = V.BUNDLE+"1052"
INDEX = V.FORGE/"native-index-25480438.json"
BUILD = "6e3a4e8c89be8d376f34b8118fafe3048756b96b7bdf3f3110306193b7b0945f"


def label(key: tuple) -> str:
    return "%016x.%016x" % key


def materials(native) -> tuple:
    material = native(M.NATIVE_MATERIAL,V.MAT)
    lut = native(M.NATIVE_LUT,V.TEX)
    parent = native(M.NATIVE_PARENT,V.MAT)
    for identity,parts in [(M.NATIVE_MATERIAL,material),(M.NATIVE_LUT,lut),(M.NATIVE_PARENT,parent)]:
        pins = tuple(M.PINS.get(f"{identity:016x}.{suffix}",P.sha(b"")) for suffix in ("main","stream","gpu"))
        D.verify_parts(str(identity),parts,pins)
    binding = B.H.murmur64("material_lut")>>32
    original,off = M.texture_bindings(material[0])[binding]
    require(original == M.NATIVE_LUT, "native LUT")
    resources, ids, styles = {}, {}, {}
    for style,(rgb,roughness) in art.STYLES.items():
        path = "clonedivers/empire/v25/blasters/"+style
        mid = B.H.murmur64(path+"/material")
        tid = B.H.murmur64(path+"/material_lut")
        clone = bytearray(material[0])
        struct.pack_into("<Q",clone,off,tid)
        pixels, edits = M.recolor_lut(*lut,rgb,roughness)
        resources[mid,V.MAT] = P.Generated((bytes(clone),b"",b""))
        resources[tid,V.TEX] = P.Generated((lut[0],lut[1],pixels))
        V.check(resources[tid,V.TEX].parts())
        ids[style] = mid
        styles[style] = dict(linearRGB=list(rgb),roughnessControl=roughness,material=f"{mid:016x}",
                             lut=f"{tid:016x}",edits=len(edits))
    require(len(resources)==8, "private hash collision")
    return resources, ids, styles


def validate(target: int, parts: tuple, stock: tuple, ids: dict, magazine: tuple | None) -> dict:
    raw,stream,gpu = parts
    old = stock[0]
    require(not stream and P.unit_safe(parts,old), "unit_safe rejected")
    prefix = bytearray(raw[:len(old)])
    for field in (48,88,92,100,112):
        prefix[field:field+4] = old[field:field+4]
    require(prefix==old, "native rig or controller changed")
    require(VC.lod_descriptors(raw)==VC.lod_descriptors(old), "LOD assignment")
    mapping = VC.material_map(raw)
    require(mapping==VC.material_map(old)|{KEYS[k]:v for k,v in ids.items()}, "material contract")
    frames,named = pack.rig(raw)
    meshes,skins,layouts = (VC.pointers(raw,k) for k in (100,88,92))
    old_layout = VC.pointers(old,92)[-1]
    vo = u(old,old_layout+416)
    end = vo+u(old,old_layout+420)
    require(gpu[:end]==stock[2][:end], "original vertices changed")
    old_count = u(old,old_layout+352)
    checks = grip_count = animated_count = 0
    lod0 = VC.lod_descriptors(old)[0][0]
    for mi,(at,prior) in enumerate(zip(meshes,VC.pointers(old,100),strict=True)):
        require(raw[at+36:at+104]==old[prior+36:prior+104], "draw identity")
        thin = pack.keys(raw,at)
        require(thin[:len(pack.keys(old,prior))]==pack.keys(old,prior) and
                set(thin)<=mapping.keys(), "slot mismatch")
        si,li = struct.unpack_from("<2i",raw,at+56)
        if si<0:
            require(pack.groups(raw,at)==pack.groups(old,prior), "rigid draw changed")
            continue
        la,sa = layouts[li],skins[si]
        n,mo,bo,_ = struct.unpack_from("<4I",raw,sa)
        bones = struct.unpack_from(f"<{n}I",raw,sa+bo)
        palettes = pack.remaps(raw,sa)
        require(max(bones)<len(frames) and len(palettes)==len(pack.groups(raw,at)), "palette size")
        nv,stride = struct.unpack_from("<II",raw,la+352)
        vo,vb,io,ib = struct.unpack_from("<4I",raw,la+416)
        require(nv*stride==vb and ib==u(raw,la+392)*2 and io+ib==len(gpu), "buffer size")
        idx = np.frombuffer(gpu,"<u2",ib//2,io)
        xyz = np.ndarray((nv,3),"<f4",gpu,vo+stride-36,(stride,4))
        weights = np.ndarray((nv,),"<f4",gpu,vo+stride-8,(stride,))
        skin = np.ndarray((nv,4),"u1",gpu,vo+stride-4,(stride,1))
        # Independent retention check. Every native face touching the lower
        # grip and every animated face outside the replaced slide must keep
        # its exact corners, material and bone palette.
        old_sa = VC.pointers(old,88)[si]
        require(raw[sa:sa+u(raw,sa+12)]==old[old_sa:old_sa+u(old,old_sa+12)], "bind tables")
        old_maps = pack.remaps(old,old_sa)
        original = np.frombuffer(stock[2],"<u2",u(old,old_layout+392),u(old,old_layout+424))
        required = Counter()
        retained = Counter()
        for slot,base,_,first,length,pal in pack.groups(old,prior):
            vi = original[first:first+length].reshape(-1,3).astype(int)+base
            world = xyz[vi]+frames[u(raw,at+48),3,:3]
            bone = np.asarray(bones)[np.asarray(old_maps[pal])[skin[vi,0]]]
            moving = ((bone!=named["boss"]) & (bone!=(18 if target==art.PISTOL else -1))).any(1)
            grip = ((world[:,:,2]<.04) & (abs(world[:,:,1])<.085)).any(1)
            if target==art.PISTOL:
                grip &= (bone!=18).all(1)
            if mi==lod0:
                grip_count += int(grip.sum())
                animated_count += int(moving.sum())
            required.update((slot,old_maps[pal],tuple(face)) for face in vi[grip|moving])
        for j,(slot,base,count,first,length,pal) in enumerate(pack.groups(raw,at)):
            require(first+length<=len(idx) and length%3==0 and length>0 and
                    base+count<=nv and pal==j, "draw bounds")
            local = idx[first:first+length].astype(int)
            vi = base+local
            require(local.max()<count and max(palettes[pal])<n and
                    np.all(weights[vi]==1) and skin[vi,0].max()<len(palettes[pal]), "skin range")
            if base>=old_count:
                require(len(palettes[pal])==1 and not skin[vi].any(), "authored skin")
                bi = palettes[pal][0]
                joint = bones[bi]
                require(joint==named["boss"] or (target==art.PISTOL and joint==18), "unknown draw bone")
                bind = np.frombuffer(raw,"<f4",16,sa+mo+64*bi).reshape(4,4)
                require(np.allclose(bind@frames[joint],frames[u(raw,at+48)],atol=1e-6), "bind mismatch")
                p = xyz[vi].reshape(-1,3,3)
                cross = np.cross(p[:,1]-p[:,0],p[:,2]-p[:,0])
                require(np.all(np.linalg.norm(cross,axis=1)>1e-11), "collapsed authored faces")
                # Decode the octahedral normal and check against actual triangle order.
                codes = np.ndarray((nv,),"<u4",gpu,vo+stride-24,(stride,))[vi[::3]]
                xy = np.stack([codes&1023,(codes>>10)&1023],axis=1)/511.5-1
                z = 1-np.abs(xy).sum(1)
                xy -= np.sign(xy)*np.maximum(0,-z[:,None])
                require(np.all((cross*np.column_stack([xy,z])).sum(1)>0), "reversed authored face")
                require(u(raw,at+36)==10 or thin[slot] in KEYS.values(), "unbound private slot")
            else:
                retained.update((slot,palettes[pal],tuple(face)) for face in vi.reshape(-1,3))
            checks += 1
        require(not required-retained, ("native grip or motion loss",mi))
    require(grip_count>0, "no native contact faces")
    tri,colors = triangles(parts,magazine)
    new = tri[colors<4]
    tip = frames[named["attach_muzzle"],3,:3]
    require(abs(new[:,:,1].max()-tip[1])<1e-5, "muzzle drift")
    require(set(colors)>={0,1,2,3,4}, "missing styles or hand contact")
    require((tri[colors==4][:,:,2]<.01).any(), "missing lower grip")
    proof = dict(checkedGroups=checks,unchangedNativeVertices=old_count,unchangedControlPrefix=True,
                 lod0NativeGripFaces=grip_count,lod0RetainedAnimatedFaces=animated_count,
                 authoredLod0Triangles=len(new),muzzleError=float(abs(new[:,:,1].max()-tip[1])))
    if magazine:
        cell = tri[colors==5]
        low,high = cell.min((0,1)),cell.max((0,1))
        hit = ((new.max(1)>low)&(new.min(1)<high)).all(axis=1)
        gap = np.maximum(0,np.maximum(new.min(1)-high,low-new.max(1)))
        nearest = np.linalg.norm(gap,axis=1).min()
        require(not hit.any() and nearest<.002, ("magazine bounds",hex(target),hit.sum(),nearest))
        proof.update(magazineBounds=[low.tolist(),high.tolist()],authoredAabbIntersections=0,
                     nearestTriangleBounds=float(nearest))
    return proof


def build(verify_only: bool) -> None:
    data = V.QA/"game/data"
    require(B.H.verify_native_build(data)==BUILD, "unsupported game build")
    require(V.digest(INDEX)=="90caaa9aa45972254b23b0cc320c83d44c975b86d18bc11900dafd09641d1dbe", "native index")
    index = P.read(INDEX)
    reader = B.N.NativeSlim(data)
    reader.chunk = lru_cache(maxsize=8)(reader.chunk)

    @lru_cache(maxsize=24)
    def native(i: int, t: int) -> tuple:
        provider = index[label((i,t))][0]
        return reader.resource(provider["archive"],i,t)[1]

    stack = {key:r for number in range(1000,1052)
             for key,r in V.archive(V.STAGE/"ultra_streamed"/(V.BUNDLE+str(number))).items()}
    controls = {int(r["unit"][:16],16):r for r in P.read(V.FORGE/"weapons-round2-astra/typed-coverage.json")}
    resources,ids,styles = materials(native)
    records,cells = {},{}
    for i,(name,style,mag) in art.TARGETS.items():
        row = controls[i]
        require(row["modelState"]=="native UNIT fallback" and name in row["catalogNames"]
                and len(row["snapshotUnitConsumers"])==1, name)
        stock = native(i,V.UNIT)
        D.verify_parts(name,stock,tuple(row["nativeMainStreamGpuSha256"]))
        parts,record = pack.compile_unit(i,stock,ids)
        cells[i] = None
        if mag:
            if i==art.PISTOL:
                existing = V.cpu(stack[mag,V.UNIT])
                require(not any(g[4] for m in VC.pointers(existing,100) for g in pack.groups(existing,m)),
                        "shared magazine now visible")
            else:
                require((mag,V.UNIT) not in stack, "magazine override")
                cells[i] = native(mag,V.UNIT)
        record.update(name=name,model=style,nativeSHA256=list(map(P.sha,stock)),sha256=list(map(P.sha,parts)),
                      magazine=f"{mag:016x}" if mag else None,nativePath=row["nativePath"])
        resources[i,V.UNIT] = P.Generated(parts)
        records[f"{i:016x}"] = record
    require(not resources.keys() & stack.keys(), "collision with Empire")
    if not verify_only:
        OUT.mkdir()
        with (V.STAGE/"ultra_streamed"/(V.BUNDLE+"1051")).open("rb") as file:
            P.write_archive(OUT/NAME,file.read(72),resources,stream_alignment=64)
    actual = V.archive(OUT/NAME)
    require(actual.keys()==resources.keys(), "overlay membership")
    for key,r in actual.items():
        require(r.parts()==resources[key].parts(), ("roundtrip",label(key)))
    external = set()
    pending = list(actual)
    visited = set()
    while pending:
        key = pending.pop()
        if key in visited:
            continue
        visited.add(key)
        i,t = key
        if key in actual:
            raw = V.cpu(actual[key])
        else:
            external.add(key)
            raw = native(i,t)[0]
            if key in stack:
                raw = V.cpu(stack[key])
        if t==V.UNIT:
            pending.extend((v,V.MAT) for v in VC.material_map(raw).values())
            for field,kind in ((8,0x18dead01056b72e9),(32,0xa486d4045106165c)):
                ref = struct.unpack_from("<Q",raw,field)[0]
                if ref:
                    pending.append((ref,kind))
            if i in art.TARGETS and art.TARGETS[i][2]:
                pending.append((art.TARGETS[i][2],V.UNIT))
        if t==V.MAT:
            parent = struct.unpack_from("<Q",raw,24)[0]
            if parent:
                pending.append((parent,V.MAT))
            pending.extend((tex,V.TEX) for _,tex in V.textures(raw) if tex)
    private = {k:r for k,r in actual.items() if k[1]!=V.UNIT}
    resolved = D.verify_closure(private,sorted(external),index)
    for i in art.TARGETS:
        parts = actual[i,V.UNIT].parts()
        records[f"{i:016x}"].update(validate(i,parts,native(i,V.UNIT),ids,cells[i]))
    files = {NAME+suffix:V.digest(OUT/(NAME+suffix)) for suffix in P.SUFFIXES}
    report = dict(weapons=records,materials=styles,files=files,nativeBuild=BUILD,dependencies=resolved,
                  inheritedOverrides=sorted(label(k) for k in external & stack.keys()),runtimeVerified=False)
    if verify_only:
        require(P.read(OUT/"weapons.json")==report, "receipt changed")
    else:
        for i in art.TARGETS:
            preview(i,actual[i,V.UNIT].parts(),cells[i],OUT/f"{i:016x}.png")
        V.save(OUT/"weapons.json",report)
    print(len(records),"targets",len(resolved),"dependencies",files)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify-only",action="store_true")
    build(parser.parse_args().verify_only)
