"""Static graphics, donor and E-Web checks for the selected Empire stack."""
from collections import Counter
import csv
import io
from pathlib import Path
import struct
import subprocess
import zipfile

import numpy as np

import build_eweb_visual as E
import empire_port as P
import verify_candidate as VC
from visuals_v25 import (FORGE, MAT, UNIT, TEX, archive, check, cpu, dimensions, require, sources, table, textures, u)


def closed_surface(triangles: np.ndarray) -> dict:
    edges = Counter((tuple(t[j]),tuple(t[(j+1)%3])) for t in triangles for j in range(3))
    require(all(n == edges[b,a] == 1 for (a,b),n in edges.items()), "non-manifold or inconsistent winding")
    volume = np.linalg.det(triangles.astype(float)).sum()/6
    require(volume > 0, "negative or collapsed shell")
    return dict(triangles=len(triangles),signedVolume=float(volume),unpairedEdges=0)


def eweb(resources: dict) -> dict:
    for key,pin in E.PINS.items():
        require(P.sha(cpu(resources[key])) == pin, key)
    private = cpu(resources[E.RED])
    require(private == E.recolor(cpu(resources[E.GREEN])), "changed E-Web particle or color")
    package = cpu(resources[E.PACK])
    require(P.sha(package) == "7e9c0e41bf5b7c158ed23a70e0e1678bb8070bcdff05288e2d207073194ff0c0", "loadout")
    entries = list(struct.iter_unpack("<QQ",package[16:]))
    require(all(entries.count(key[::-1])==1 for key in (E.RED,E.GREEN,E.UNIT)), "loadout members")
    raw,_,gpu = resources[E.UNIT].parts()
    require(P.sha(gpu) == "4f74058d0a70f2731043f33322507894178fd93193ade7a4714e485fbda3a1db", "unreviewed E-Web layout")
    la, = VC.pointers(raw,92)
    nv,stride = struct.unpack_from("<II",raw,la+352)
    vo,vb,io,ib = struct.unpack_from("<4I",raw,la+416)
    require(stride==48 and nv*stride==vb and io+ib==len(gpu), "E-Web vertex extent")
    positions = np.ndarray((nv,3),"<f4",gpu,vo+4,(stride,4))
    weights = np.ndarray((nv,4),"<f2",gpu,vo+36,(stride,2)).astype(float)
    joints = np.ndarray((nv,4),"u1",gpu,vo+44,(stride,1))
    require(np.isfinite(positions).all() and (weights>=0).all() and
            np.allclose(weights.sum(axis=1),1,atol=0.001), "E-Web skin")
    indices = np.frombuffer(gpu,"<u2",count=ib//2,offset=io)
    bones = u(raw,u(raw,52))
    skin, = VC.pointers(raw,88)
    nb,_,bo,ro = struct.unpack_from("<4I",raw,skin)
    bone_map = struct.unpack_from(f"<{nb}I",raw,skin+bo)
    require(max(bone_map)<bones, "skin palette")
    draws = set()
    for mesh in VC.pointers(raw,100):
        require(struct.unpack_from("<2i",raw,mesh+56)==(0,0) and
                max(struct.unpack_from("<2I",raw,mesh+44))<bones, "mesh skeleton")
        for j in range(u(raw,mesh+120)):
            _,base,n,first,length,palette = struct.unpack_from("<6I",raw,mesh+u(raw,mesh+124)+24*j)
            require(base==0 and n==nv and first+length<=len(indices) and palette==j, "draw extent")
            ids = indices[first:first+length]
            off,count = struct.unpack_from("<II",raw,skin+ro+4+8*j)
            remap = struct.unpack_from(f"<{count}I",raw,skin+ro+off)
            require(max(remap)<nb and count<=64 and int(ids.max())<nv and
                    joints[ids][weights[ids]>0].max()<count, "skin index")
            draws.add((first,length))
    require(sum(length for _,length in draws)==len(indices), "draw coverage")
    triangles = positions[indices].reshape(-1,3,3)
    previous = Path.home()/"OneDrive/Desktop/clonedivers/dist/empire-atst-tie-2026-11-01/eweb58-telescoping-v2"
    old = archive(previous/"bundle/9ba626afa44a3aa3.patch_0")[E.UNIT].parts()[2]
    require(P.sha(old)=="83317fea011a00794bbe31e20871477ed1085537b1e7ac9ad628056812ca448e","v2 pin")
    legacy = np.ndarray((43791,3),"<f4",old,4,(48,4))[np.frombuffer(old,"<u2",offset=2101968)].reshape(-1,3,3)
    require(np.array_equal(legacy,np.concatenate((triangles[:14559],triangles[-38:]))),"inherited geometry")
    shells = [closed_surface(triangles[g["shaftTriangleIndices"]]) for g in P.read(previous/"report.json")["groups"]]
    shells.append(closed_surface(triangles[14559:-38]))
    return dict(vertices=nv,triangles=len(triangles),joints=bones,shells=shells,
                inheritedDegenerates=int((np.linalg.norm(np.cross(legacy[:,1]-legacy[:,0],
                        legacy[:,2]-legacy[:,0]),axis=1)==0).sum()),
                gpuSHA256=P.sha(gpu),privateParticleSHA256=P.sha(private),
                privateRGBKeys=20,nonRedPrivateKeys=0,sharedGreenAlsoLoaded=True,
                materials=[f"{key[0]:016x}" for key in E.MATS],runtimeRouteVerified=False)


def inspect_unit(r: P.Resource, exceptions: set) -> dict:
    x,_,gpu = r.parts()
    at = u(x,112)
    bindings = table(x,at,at+4) if at else []
    mapping = dict(bindings)
    require(len(mapping)==len(set(bindings)), ("conflicting thin key",r.row[:2]))
    result = dict(materials={f"{k:08x}":f"{v:016x}" for k,v in bindings},uv=[],drawn=[],
                  repeatedIdenticalBindings=len(bindings)-len(mapping))
    if u(x,16):
        result["externalGeometry"] = f"{struct.unpack_from('<Q',x,16)[0]:016x}"
        return result
    for la in VC.pointers(x,92):
        nv,stride = struct.unpack_from("<II",x,la+352)
        vo,vb,io,ib = struct.unpack_from("<4I",x,la+416)
        require(vo+vb<=len(gpu) and io+ib<=len(gpu) and nv*stride<=vb, ("vertex bounds",r.row[:2]))
        offset = 0
        for j in range(u(x,la+328)):
            semantic,fmt,channel = struct.unpack_from("<3I",x,la+8+20*j)
            if semantic==4 and nv:
                require(fmt in (1,33), "UV format")
                dtype = np.dtype("<f2" if fmt==33 else "<f4")
                uv = np.ndarray((nv,2),dtype,gpu,vo+offset,(stride,dtype.itemsize))
                require(np.isfinite(uv).all(), ("nonfinite UV",r.row[:2],channel))
                result["uv"].append([channel,nv,float(uv.min()),float(uv.max())])
            offset += {0:4,1:8,2:12,4:4,24:16,28:4,29:4,30:4,33:4,35:8}[fmt]
    used = set()
    for mesh in VC.pointers(x,100):
        if not u(x,mesh+36):
            continue
        n,off = struct.unpack_from("<II",x,mesh+104)
        keys = struct.unpack_from(f"<{n}I",x,mesh+off)
        for j in range(u(x,mesh+120)):
            idx,_,_,_,count,_ = struct.unpack_from("<6I",x,mesh+u(x,mesh+124)+24*j)
            if count:
                require(idx<n, "draw slot")
                thin = keys[idx]
                require(thin in mapping or (r.row[0],thin) in exceptions, ("missing material",r.row[0],thin))
                used.add(f"{thin:08x}")
    result["drawn"] = sorted(used)
    return result


def bindings(resources: dict) -> dict:
    index = P.read(FORGE/"native-index-25480438.json")
    exceptions = {(int(d["owner"][:16],16),int(d["key"],16)) for d in
                  P.read(FORGE/"native-dependency-exceptions.json") if d["role"]=="draw-thin-material"}
    dependencies = Counter()
    state_exceptions = {d["owner"][:16]:d["key"] for d in
                        P.read(FORGE/"native-dependency-exceptions.json") if d["role"]=="state-machine"}
    inherited = []
    units,materials = {},{}
    def resolve(i: int, kind: int) -> None:
        if not i:
            return
        if (i,kind) in resources:
            dependencies["pack"] += 1
        else:
            require(f"{i:016x}.{kind:016x}" in index, ("missing dependency",hex(i),hex(kind)))
            dependencies["nativeIndex"] += 1
    for (i,t),r in sorted(resources.items()):
        if t==UNIT:
            unit = inspect_unit(r,exceptions)
            units[f"{i:016x}"] = unit
            raw = cpu(r)
            for field,kind in [(8,0x18dead01056b72e9),(16,VC.GEOMETRY_GROUP),(32,0xa486d4045106165c)]:
                ref = struct.unpack_from("<Q",raw,field)[0]
                if field==32 and state_exceptions.get(f"{i:016x}")==f"{ref:016x}.{kind:016x}":
                    inherited.append(f"{i:016x}")
                else:
                    resolve(ref,kind)
                if field==16 and ref and (ref,kind) not in resources:
                    require(u(raw,48) and not VC.pointers(raw,48),("external LOD geometry",i))
            for value in unit["materials"].values():
                resolve(int(value,16),MAT)
        if t==MAT:
            raw = cpu(r)
            pairs = textures(raw)
            parent = struct.unpack_from("<Q",raw,24)[0] if len(raw)>=136 else 0
            resolve(parent,MAT)
            for _,tid in pairs:
                resolve(tid,TEX)
            materials[f"{i:016x}"] = dict(parent=f"{parent:016x}",slots=[
                [f"{k:08x}",f"{tid:016x}"] for k,tid in pairs])
    return dict(units=units,materials=materials,dependencies=dependencies,inheritedMissingState=inherited,
                unmappedHelpers={name:sorted(set(row["drawn"])-row["materials"].keys())
                                 for name,row in units.items() if set(row["drawn"])-row["materials"].keys()})


def donor_scan(resources: dict) -> dict:
    with (FORGE/"weapons-round2-astra/typed-coverage.csv").open(encoding="utf-8-sig") as file:
        gaps = {int(row["unit"][:16],16):row for row in csv.DictReader(file)
                if (int(row["unit"][:16],16),UNIT) not in resources}
    rigs = {}
    for (i,t),r in resources.items():
        if t==UNIT and r.row[9]:
            x = cpu(r)
            at = u(x,52)
            if at:
                rigs.setdefault(P.sha(x[at:at+16+136*u(x,at)]),[]).append(f"{i:016x}")
    leads = {f"{i:016x}":rigs[row["rigSha256"]] for i,row in gaps.items() if row["rigSha256"] in rigs}
    members = {}
    non_archives = []
    def inspect(name: str, file) -> None:
        header = file.read(72)
        if len(header)<72 or u(header,0)!=0xf0000011:
            non_archives.append(name)
            return
        nt,nf = struct.unpack_from("<II",header,4)
        require(nt<=50000 and nf<=50000, name)
        file.read(32*nt)
        rows = list(P.ROW.iter_unpack(file.read(nf*80)))
        require(len(rows)==nf,name)
        members[name] = dict(types=Counter(f"{r[1]:016x}" for r in rows),
                            sharedTextureIDs=[f"{r[0]:016x}" for r in rows if r[1]==TEX and r[:2] in resources],
                            sharedUnitIDs=[f"{r[0]:016x}" for r in rows if r[1]==UNIT and r[:2] in resources],
                            targetUnits=[f"{r[0]:016x}" for r in rows if r[1]==UNIT and r[0] in gaps])
    downloads = Path.home()/"Downloads"
    roots = [downloads,FORGE,Path("D:/Clonedivers-HellForge-cache"),Path.home()/"AppData/Local/hd2arsenal/mods"]
    for path in sorted(path for root in roots for path in root.rglob("*.zip")):
        if not zipfile.is_zipfile(path):
            continue
        with zipfile.ZipFile(path) as z:
            for member in z.namelist():
                if P.MAIN.fullmatch(Path(member).name):
                    with z.open(member) as data:
                        inspect(f"{path.as_posix()}/{member}",data)
    for path in downloads.glob("LAS 12*.rar"):
        inspect(path.name,io.BytesIO(subprocess.check_output(["tar","-xOf",str(path),"9ba626afa44a3aa3.patch_0"])))
    return dict(newSlots=[],missing={f"{i:016x}":r["catalogLabels"] for i,r in gaps.items()},
                sameRigLeads=leads,members=members,nonStingrayMembers=non_archives)


def compare_lighter() -> dict:
    full, lighter = sources(), sources("lighter")
    require(full.keys()==lighter.keys(),"selector mismatch")
    records, stale, unaligned = {}, [], []
    for name,path in full.items():
        src,other = archive(path),{}
        parts = tuple(Path(str(lighter[name])+suffix) for suffix in P.SUFFIXES)
        lengths = [p.stat().st_size for p in parts]
        for row in P.directory(lighter[name]):
            for lane,length in enumerate(lengths):
                if row[2+lane]+row[7+lane] > length:
                    require(lane==2 and row[1]==MAT and row[9]==0,("extent",name,row))
                    stale.append(dict(archive=name,material=f"{row[0]:016x}",gpuOffset=row[4],gpuLength=length))
            other[row[:2]] = P.Resource(lighter[name],row,parts)
        require(src.keys()==other.keys(),name)
        for key,r in src.items():
            if key[1]!=TEX:
                continue
            before,after = r.parts(),other[key].parts()
            meta = check(after)
            label = f"{key[0]:016x}"
            require(label not in records and dimensions(before[0])==dimensions(after[0]) and
                    check(before)["chainSHA256"]==meta["chainSHA256"],("lighter lost detail",label))
            if after[1] and other[key].row[3]%64:
                unaligned.append(dict(archive=name,texture=label,offset=other[key].row[3]))
            records[label] = meta
    return dict(textures=records,staleEmptyMaterialOffsets=stale,streamOffsetsNot64Aligned=unaligned)
