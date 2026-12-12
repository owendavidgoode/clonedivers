"""Validate actual indexed garment vertices using the MAIN audit and supplied GPU archives."""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import struct

import numpy as np

from garment_audit import (ENTRY, HELMET, HELMETS, LENS_TEXTURE, MENU_HELMETS, OPTIC, TEX, UNIT, digest,
                           label, menu_routes, pins, q, require, table, u32)


# Slots with zero indices across all four descriptors in the retained K-2SO
# body. Do not count placeholders as proof of a visible mesh.
EMPTY = set("""1e295ec591a1eec1 3e3750a7f3d6963c 59fdcd16b832cd60 821942ec27cc3b47
872b8be029c56201 8c08c063622f395f 9990bfb38a05a8ad 9c6fa8c200325cd9
ae7ec3b33eeff35d d91250760c8d7998""".split())


def lenses(xyz, uv, pixels):
    require(len(xyz)>0 and np.isfinite(uv).all(), 'missing lens triangles or UV')
    x,y,z = xyz.T
    require(x.min()<-.03 and x.max()>.03 and y.min()>.1 and z.min()>1.65 and z.max()<1.8,
            'bilateral lens region')
    # Sample indexed UV0 in stored DDS order. This checks data, not shader output.
    h,w = pixels.shape[:2]
    u,v = np.floor(uv.astype(float)*[w,h]).astype(int).T
    rgb = pixels[v%h,u%w,:3]
    sides = [rgb[x<0].mean(axis=0),rgb[x>0].mean(axis=0)]
    require(np.min(sides)>128, 'dark lens texels')
    return dict(indices=len(xyz), left=sides[0].tolist(),right=sides[1].tolist())


def geometry(blob, gpu, spec=None, pixels=None):
    draws = []
    for mesh in table(blob,100):
        if not u32(blob,mesh+36):
            continue
        groups = [struct.unpack_from('<6I',blob,mesh+u32(blob,mesh+124)+24*i)
                  for i in range(u32(blob,mesh+120))]
        if not any(g[4] for g in groups):
            draws.append(dict(indices=0))
            continue
        layout = table(blob,92)[u32(blob,mesh+60)]
        nv,stride = struct.unpack_from('<II',blob,layout+352)
        ni,wide = struct.unpack_from('<II',blob,layout+392)
        vo,vb,io,ib = struct.unpack_from('<4I',blob,layout+416)
        require(wide in (0,1) and vb==nv*stride and ib==ni*(4 if wide else 2)
                and vo+vb<=len(gpu) and io+ib<=len(gpu), 'layout span')
        indices = np.frombuffer(gpu,'<u4' if wide else '<u2',ni,io).astype(np.int64)
        cursor = 0
        attrs = {}
        for a in range(u32(blob,layout+328)):
            kind,fmt,layer = struct.unpack_from('<3I',blob,layout+8+20*a)
            attrs[kind,layer] = fmt,cursor
            cursor += {0:4,1:8,2:12,4:4,29:4,24:16,28:4,30:4,33:4,35:8}[fmt]
        require(cursor==stride and attrs[0,0][0]==2 and attrs[7,0][0] in (0,35) and attrs[6,0][0]==28,
                'vertex schema')
        xyz = np.ndarray((nv,3),'<f4',gpu,vo+attrs[0,0][1],(stride,4))
        channels = 4 if attrs[7,0][0]==35 else 1
        weights = np.ndarray((nv,channels),'<f2' if channels==4 else '<f4',gpu,
                             vo+attrs[7,0][1],(stride,2 if channels==4 else 4)).astype(float)
        ids = np.ndarray((nv,channels),'u1',gpu,vo+attrs[6,0][1],(stride,1))
        skin = table(blob,88)[u32(blob,mesh+56)]
        directory = skin+u32(blob,skin+12)
        bone_count = u32(blob,skin)
        graph_map = np.frombuffer(blob,'<u4',bone_count,skin+u32(blob,skin+8))
        assigned = set()
        used = []
        lens = None
        for slot,base,vertices,first,count,palette in groups:
            if not count:
                continue
            require(first+count<=ni and count%3==0 and palette<u32(blob,directory),'group span')
            offset,n = struct.unpack_from('<II',blob,directory+4+8*palette)
            mapping = np.frombuffer(blob,'<u4',n,directory+offset)
            refs = np.unique(indices[first:first+count])+base
            require(refs.max()<nv and refs.max()<base+vertices,'vertex range')
            positives = ids[refs][weights[refs]>0]
            require(len(positives) and positives.max()<n and mapping[positives].max()<bone_count,
                    'weighted selector')
            assigned.update(map(int,np.unique(graph_map[mapping[positives]])))
            if pixels is not None:
                at = u32(blob,112)
                nt = u32(blob,at)
                materials = {u32(blob,at+4+j*4):q(blob,at+4+4*nt+8*j) for j in range(nt)}
                if materials[u32(blob,mesh+u32(blob,mesh+108)+4*slot)]==OPTIC:
                    require(lens is None and attrs[4,0][0]==33, 'lens UV schema')
                    uv = np.ndarray((nv,2),'<f2',gpu,vo+attrs[4,0][1],(stride,2))
                    indexed = indices[first:first+count]+base
                    lens = lenses(xyz[indexed],uv[indexed],pixels)
            used.append(refs)
        active = np.unique(np.concatenate(used))
        error = float(np.abs(weights[active].sum(axis=1)-1).max())
        require(np.isfinite(xyz[active]).all() and np.min(weights[active])>=0 and error<.002,'skin weights')
        if spec:
            require(assigned<={a['node'] for a in spec['aliases']},'unowned compact vertex')
        require(pixels is None or lens is not None, "missing lens group")
        draws.append(dict(lenses=lens,indices=sum(g[4] for g in groups),vertices=len(active),error=error,
                          nodes=sorted(assigned),minimum=xyz[active].min(axis=0).tolist(),
                          maximum=xyz[active].max(axis=0).tolist()))
    return draws


def verified(stream, key, cache):
    if key not in cache:
        require(hashlib.file_digest(stream,'sha256').hexdigest()==key,'companion hash')
        cache.add(key)


def lens_texture(files,row,index,cache):
    name = row['providers'][label((LENS_TEXTURE,TEX))]
    sha = row['mains'][name]
    main = Path(index[sha]).read_bytes()
    require(digest(main)==sha, 'lens MAIN')
    for i in range(u32(main,8)):
        e = ENTRY.unpack_from(main,72+32*u32(main,4)+80*i)
        if e[:2]!=(LENS_TEXTURE,TEX):
            continue
        header = main[e[2]:e[2]+e[7]]
        h,w = struct.unpack_from('<II',header,204)
        require(header[192:196]==b'DDS ' and u32(header,320)==28 and 0<w==h<=512, 'lens DDS')
        payload = []
        for part,suffix in [(3,'.stream'),(4,'.gpu_resources')]:
            if not e[part+5]:
                continue
            match = [x for x in files if x['name']==name+suffix]
            require(len(match)==1,'lens companion')
            key = match[0]['sha256']
            with Path(index[key]).open('rb') as stream:
                verified(stream,key,cache)
                stream.seek(e[part])
                data = stream.read(e[part+5])
                require(len(data)==e[part+5], 'truncated lens payload')
                payload.append(data)
        require(payload and payload[0].endswith(payload[-1]),'resident texture tail')
        return np.frombuffer(payload[0],'u1',w*h*4).reshape(h,w,4)
    raise ValueError('lens texture not selected')


def assets(pack, row, targets, index, cache):
    files = [
        e for e in pack['files'] if row['mode'] in e['modes'] and row['tier'] in e.get('textureProfiles',[row['tier']])]
    pixels = lens_texture(files,row,index,cache) if row['mode']=='empire' else None
    groups = collections.defaultdict(set)
    for uid in targets:
        groups[row['items'][uid]['origin']].add(uid)
    for name,ids in groups.items():
        sha = row['mains'][name]
        main = Path(index[sha]).read_bytes()
        require(digest(main)==sha,'MAIN hash')
        pairs = [e for e in files if e['name']==name+'.gpu_resources']
        require(len(pairs)==1,'ambiguous GPU archive')
        companion = pairs[0]
        key = companion['sha256']
        with Path(index[key]).open('rb') as stream:
            verified(stream,key,cache)
            for i in range(u32(main,8)):
                entry = ENTRY.unpack_from(main,72+32*u32(main,4)+80*i)
                uid = f'{entry[0]:016x}'
                if entry[1]!=UNIT or uid not in ids:
                    continue
                body = main[entry[2]:entry[2]+entry[7]]
                require(digest(body)==row['items'][uid]['sha256'] and not entry[8], 'MAIN lineage or stream')
                stream.seek(entry[4])
                gpu = stream.read(entry[9])
                require(len(gpu)==entry[9], 'GPU range')
                yield uid,body,gpu,key,pixels if int(uid,16)==HELMET else None


def helmet_rig(blob):
    # Sev has an extra unweighted node on the donor. Compare the actual
    # named binding and palette routes, without equating whole skeletons.
    root = u32(blob,52)
    size = u32(blob,root)
    names = struct.unpack_from(f'<{size}I',blob,root+16+132*size)
    rigs = []
    for mesh in table(blob,100):
        if not u32(blob,mesh+36):
            continue
        at = table(blob,88)[u32(blob,mesh+56)]
        count,matrix,mapping,groups = struct.unpack_from('<4I',blob,at)
        bindings = []
        for i in range(count):
            name = names[u32(blob,at+mapping+4*i)]
            bind = struct.unpack_from('<16f',blob,at+matrix+64*i)
            bindings.append((name,bind))
        palettes = []
        for n in range(u32(blob,at+groups)):
            off,length = struct.unpack_from('<2I',blob,at+groups+4+n*8)
            palettes.append(tuple(bindings[u32(blob,at+groups+off+4*j)] for j in range(length)))
        rigs.append(tuple(palettes))
    return digest(repr(rigs).encode())


def check_menu(items, records):
    def materials(uid):
        return sorted(r for r in records[uid]['references'] if r.endswith('.cd4238c6a0c69e32'))

    for kit, (uid, donor, copy) in MENU_HELMETS.items():
        same_gpu = items[uid]['gpu']==items[donor]['gpu']
        if copy:
            require(same_gpu and items[uid]['helmetRig']==items[donor]['helmetRig']
                    and materials(uid) and materials(uid)==materials(donor), 'menu helmet drift '+kit)
        else:
            require(not same_gpu, 'DP-11 distinct helmet replaced')


def audit(report, index, clones, empire):
    menu_routes(report['selectors'])
    cache = set()
    specs = pins()
    results = []
    for row in report['checks']:
        mode = row['mode']
        side = 'empire' if mode=='empire' else 'clonedivers'
        manifest = (empire if mode=='empire' else clones).read_bytes()
        require(row['manifestSha256']==digest(manifest),'mismatched MAIN receipt')
        pack = json.loads(manifest)['pack']
        targets = {k for k,r in specs.items() if r['faction']==side}
        if mode=='empire':
            targets.update(report['selectors']['d2c578e1']+report['selectors']['d11da85b'])
        else:
            targets.update(HELMETS)
            targets.update(uid for uid,_,_ in MENU_HELMETS.values())
        for item in ('677bee02','37c61642'):
            targets.update(report['selectors'][item])
        items = {}
        for uid,blob,gpu,key,pixels in assets(pack,row,targets,index,cache):
            try:
                spec = specs[uid] if uid in specs and specs[uid]['faction']==side else None
                draws = geometry(blob,gpu,spec,pixels)
                require(len(draws)==4 and all((d['indices']==0)==(uid in EMPTY) for d in draws),
                        'unexpected LOD visibility')
            except Exception as exc:
                raise ValueError(f"{mode}/{row['tier']}/{uid} {exc}") from exc
            items[uid] = dict(archive=key, gpu=digest(gpu), draws=draws)
            if mode!='empire' and (uid in HELMETS or uid in {u for u,_,_ in MENU_HELMETS.values()}):
                items[uid]['helmetRig'] = helmet_rig(blob)
        require(items.keys()==targets,'target count')
        if mode!='empire':
            check_menu(items,row['items'])
        results.append(dict(mode=mode,tier=row['tier'],items=items))
    return dict(archives=len(cache),checks=results)


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('receipt','index','clones','empire','out'):
        parser.add_argument('--'+name,type=Path,required=True)
    args = parser.parse_args()
    result = audit(json.loads(args.receipt.read_bytes()),json.loads(args.index.read_bytes()),args.clones,args.empire)
    args.out.write_text(json.dumps(result,indent=2)+'\n',encoding='utf8')
    print(result['archives'],'verified GPU/stream archives')
