"""Compile original Empire cosmetic meshes into native 25480438 draw tables."""
import importlib
import struct

import numpy as np

import imperial_art as art
import visuals_v25 as V
from visuals_v25 import require, u

D = importlib.import_module("build-lego-stud-blaster-production")
B, M = D.B, D.M
VC = B.V
KEYS = {style: B.H.murmur64("empire_v25_"+style) >> 32 for style in art.STYLES}


def rig(raw: bytes) -> tuple:
    a = u(raw, 52)
    n = u(raw, a)
    matrices = np.frombuffer(raw, "<f4", n*16, a+16+64*n).reshape(n,4,4)
    hashes = struct.unpack_from(f"<{n}I", raw, a+16+132*n)
    named = {}
    for name in ("boss","attach_mag","attach_optic","attach_muzzle","IK_left","IK_right"):
        key = B.H.murmur64(name) >> 32
        if key in hashes:
            require(hashes.count(key) == 1, name)
            named[name] = hashes.index(key)
    require(np.allclose(matrices[named["boss"]], np.eye(4)), "nonidentity root")
    return matrices, named


def remaps(raw: bytes, at: int) -> list:
    root = at+u(raw, at+12)
    result = []
    for i in range(u(raw, root)):
        off, n = struct.unpack_from("<II", raw, root+4+8*i)
        result.append(struct.unpack_from(f"<{n}I", raw, root+off))
    return result


def skin_record(raw: bytes, at: int, maps: list) -> bytes:
    header = raw[at:at+u(raw,at+12)]
    table = bytearray(4+8*len(maps))
    struct.pack_into("<I", table, 0, len(maps))
    for j, mapping in enumerate(maps):
        struct.pack_into("<II", table, 4+j*8, len(table), len(mapping))
        table.extend(struct.pack(f"<{len(mapping)}I", *mapping))
    return header+table


def groups(raw: bytes, at: int) -> list:
    return [struct.unpack_from("<6I", raw, at+u(raw,at+124)+24*j)
            for j in range(u(raw,at+120))]


def keys(raw: bytes, at: int) -> tuple:
    return struct.unpack_from(f"<{u(raw,at+104)}I", raw, at+u(raw,at+108))


def mesh_record(raw: bytes, at: int, slots: tuple, rows: list, bounds=None) -> bytes:
    head = bytearray(raw[at:at+128])
    if bounds:
        struct.pack_into("<7f", head, 8, *bounds)
    struct.pack_into("<II", head, 104, len(slots), 128)
    struct.pack_into("<II", head, 120, len(rows), 128+4*len(slots))
    return bytes(head)+struct.pack(f"<{len(slots)}I", *slots)+b"".join(
        struct.pack("<6I", *row) for row in rows)


def keep_triangles(target: int, boss: int, xyz: np.ndarray, joints: np.ndarray) -> np.ndarray:
    # Preserve the original hand interface below the overlap with the new
    # silhouette, plus every animated submesh except the re-skinned slide.
    active = joints != boss
    if target == art.PISTOL:
        active &= joints != 18
    front, height = {
        art.SAI:(.238,.076), art.AR:(.192,.092), art.PISTOL:(.113,.060),
        art.GL:(.230,.078), art.SHEAR:(.227,.083),
    }[target]
    lower = (xyz[:,:,2] < height) & (xyz[:,:,1] < front) & (xyz[:,:,1] > -.094)
    return active.any(axis=1) | (lower & (joints == boss)).any(axis=1)


def box(old: tuple, points: np.ndarray) -> tuple:
    low = np.minimum(old[:3],points.min(axis=0)-.002)
    high = np.maximum(old[3:6],points.max(axis=0)+.002)
    return (*low,*high,max(old[6],np.linalg.norm(np.maximum(abs(low),abs(high)))))


def compile_unit(target: int, stock: tuple, ids: dict) -> tuple:
    raw, stream, gpu = stock
    require(not stream and not any(raw[16:24]), "external geometry")
    matrices, anchors = rig(raw)
    boss = anchors["boss"]
    tip = matrices[anchors["attach_muzzle"],3,:3].tolist()
    models = [art.author(target, tip, level) for level in range(3)]
    meshes, skins, layouts = (VC.pointers(raw, f) for f in (100,88,92))
    li = len(layouts)-1
    la = layouts[li]
    sig = [struct.unpack_from("<3I", raw, la+8+20*i) for i in range(u(raw,la+328))]
    nv, stride = struct.unpack_from("<II", raw, la+352)
    expected = [(0,2,0),(1,30,0),(4,33,0),(4,33,1),(4,33,2),(7,0,0),(6,28,0)]
    require((stride == 36 and sig == expected) or
            (stride == 40 and sig == [(5,4,0)]+expected), "layout signature")
    vo,vb,io,ib = struct.unpack_from("<4I", raw, la+416)
    require(nv*stride==vb and u(raw,la+392)*2==ib and io+ib==len(gpu), "layout extent")
    pos = np.ndarray((nv,3),"<f4",gpu,vo+stride-36,(stride,4))
    weight = np.ndarray((nv,),"<f4",gpu,vo+stride-8,(stride,))
    bone = np.ndarray((nv,),"u1",gpu,vo+stride-4,(stride,))
    old_indices = np.frombuffer(gpu,"<u2",ib//2,io)
    vertices = bytearray(gpu[vo:vo+vb])
    indices = bytearray()
    new_meshes, new_skins, proof = [], {}, []
    cache = {}
    lods = VC.lod_descriptors(raw)
    for mi, at in enumerate(meshes):
        si, layout = struct.unpack_from("<2i",raw,at+56)
        slots, original = keys(raw,at), groups(raw,at)
        if si < 0:
            require(layout < li, "shared rigid layout")
            new_meshes.append(mesh_record(raw,at,slots,original))
            continue
        require(layout==li and si not in new_skins, "shared skin or unexpected layout")
        sa = skins[si]
        n,mo,bo,_ = struct.unpack_from("<4I",raw,sa)
        bones = struct.unpack_from(f"<{n}I",raw,sa+bo)
        stock_maps = remaps(raw,sa)
        maps = []
        frame = matrices[u(raw,at+48)]
        require(np.allclose(frame[:3,:3],np.eye(3),atol=1e-6), "rotated mesh")
        translation = frame[3,:3]
        rows = []
        removed = kept = 0
        for slot,base,count,start,length,palette in original:
            ix = old_indices[start:start+length].reshape(-1,3)
            vi = ix.astype(int)+base
            require(np.all(weight[vi]==1), "mixed skin weights")
            joints = np.asarray(bones)[np.asarray(stock_maps[palette])[bone[vi]]]
            selected = ix[keep_triangles(target,boss,pos[vi]+translation,joints)]
            removed += len(ix)-len(selected)
            kept += len(selected)
            if selected.size:
                rows.append((slot,base,count,len(indices)//2,selected.size,len(maps)))
                maps.append(stock_maps[palette])
                indices.extend(selected.tobytes())
        shadow = u(raw,at+36)==10
        lod = min(j for j, level in enumerate(lods) if mi in level)
        detail = 0 if shadow or lod>=3 else 1 if lod>=1 else 2
        model = models[detail]
        local = np.array(model.positions)-translation
        vertex_key = detail,tuple(translation)
        if vertex_key not in cache:
            cache[vertex_key] = len(vertices)//stride
            for point,normal in zip(local,model.normals,strict=True):
                if stride==40:
                    vertices.extend(b"\xff"*4)
                vertices.extend(struct.pack("<3fI12xf4B",*point,B.packed_normal(normal),1.,0,0,0,0))
        require(len(local)<65536, "group too large")
        if not shadow:
            slots += tuple(KEYS.values())
        for component,joint in [("boss",boss)]+([("slide",18)] if target==art.PISTOL else []):
            bi = bones.index(joint)
            bind = np.frombuffer(raw,"<f4",16,sa+mo+64*bi).reshape(4,4)
            require(np.allclose(bind@matrices[joint],frame,atol=1e-6), "native inverse bind")
            for style in ([None] if shadow else art.STYLES):
                draw = [v for face in model.faces if face["component"]==component
                        and (style is None or face["material"]==style) for v in face["indices"]]
                if draw:
                    slot = 0 if shadow else slots.index(KEYS[style])
                    rows.append((slot,cache[vertex_key],len(local),len(indices)//2,len(draw),len(maps)))
                    maps.append((bi,))
                    indices.extend(np.asarray(draw,dtype="<u2").tobytes())
        bounds = box(struct.unpack_from("<7f",raw,at+8),local)
        new_meshes.append(mesh_record(raw,at,slots,rows,bounds))
        new_skins[si] = skin_record(raw,sa,maps)
        proof.append(dict(mesh=mi,lod=lod,shadow=shadow,retainedTriangles=kept,
                          replacedTriangles=removed,authoredTriangles=len(model.faces)))
    out = bytearray(gpu[:vo])+vertices
    out.extend(bytes(-len(out)%64))
    new_io = len(out)
    out.extend(indices)
    new_layouts = [raw[a:a+448] for a in layouts]
    head = bytearray(new_layouts[li])
    struct.pack_into("<I",head,352,len(vertices)//stride)
    struct.pack_into("<I",head,392,len(indices)//2)
    struct.pack_into("<4I",head,416,vo,len(vertices),new_io,len(indices))
    new_layouts[li] = head
    unit = bytearray(raw)

    def append(field: int, block: bytes) -> None:
        unit.extend(bytes(-len(unit)%16))
        struct.pack_into("<I",unit,field,len(unit))
        unit.extend(block)

    start = u(raw,48)
    lod = bytearray(raw[start:u(raw,52)])
    for at in VC.pointers(raw,48):
        for j in range(u(raw,at+12)):
            offset = at-start+u(raw,at+20+4*(u(raw,at+16)+j))
            values = box(struct.unpack_from("<7f",lod,offset),np.array(models[2].positions))
            struct.pack_into("<7f",lod,offset,*values)
    names = struct.unpack_from(f"<{len(meshes)}I",raw,u(raw,100)+4+4*len(meshes))
    append(48,lod)
    append(88,B.pointer_table([new_skins[i] for i in range(len(skins))]))
    append(92,B.pointer_table(new_layouts))
    append(100,B.pointer_table(new_meshes,names))
    mapping = VC.material_map(raw)
    require(not set(mapping).intersection(KEYS.values()), "material key collision")
    mapping.update({KEYS[style]:ids[style] for style in art.STYLES})
    append(112,struct.pack(f"<I{len(mapping)}I{len(mapping)}Q",len(mapping),*mapping,*mapping.values()))
    parts = bytes(unit),b"",bytes(out)
    require(B.P.unit_safe(parts,raw) and VC.lod_descriptors(parts[0])==lods, "unit_safe or LOD")
    return parts,dict(draws=proof,anchors={name:matrices[j,3,:3].tolist() for name,j in anchors.items()},
                      nativeJointCount=len(matrices),unit_safe=True)


def triangles(parts: tuple, magazine: tuple | None = None) -> tuple:
    raw, _, gpu = parts
    matrices, anchors = rig(raw)
    result, paints = [], []

    def collect(x, data, transform, cell):
        meshes = VC.pointers(x,100)
        layouts = VC.pointers(x,92)
        for mi in VC.lod_descriptors(x)[0]:
            at = meshes[mi]
            if u(x,at+36) not in (9,265):
                continue
            la = layouts[u(x,at+60)]
            nv, stride = u(x,la+352), u(x,la+356)
            pos = np.ndarray((nv,3),"<f4",data,u(x,la+416)+(4 if stride==40 else 0),(stride,4))
            idx = np.frombuffer(data,"<u2",u(x,la+392),u(x,la+424))
            ma = u(x,52)
            frame = np.frombuffer(x,"<f4",16,ma+16+64*(u(x,ma)+u(x,at+48))).reshape(4,4)
            frame = frame @ transform
            xyz = pos @ frame[:3,:3]+frame[3,:3]
            for slot,base,_,first,n,_ in groups(x,at):
                pts = xyz[idx[first:first+n].astype(int)+base].reshape(-1,3,3)
                result.append(pts)
                key = keys(x,at)[slot]
                paints.extend([5 if cell else list(KEYS.values()).index(key) if key in KEYS.values() else 4]*len(pts))

    collect(raw,gpu,np.eye(4),False)
    if magazine:
        collect(magazine[0],magazine[2],matrices[anchors["attach_mag"]],True)
    return np.concatenate(result), np.asarray(paints)
