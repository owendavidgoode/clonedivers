"""Measure the selected extraction shuttle in every tier. Offline and read-only."""
from pathlib import Path
import argparse
import struct
import math
import hashlib
import json
import numpy as np
import build_lambda_r55 as B
import empire_port as P
import verify_candidate as V

UNIT = 0xEF3A4136B21592CB


def require(value, message):
    if not value:
        raise ValueError(message)


def u(data, at):
    return struct.unpack_from('<I', data, at)[0]


def mesh(m, g, idx):
    obj = V.pointers(m,100)[idx]
    layout = V.pointers(m,92)[u(m,obj+60)]
    vcount,stride=struct.unpack_from('<2I',m,layout+352)
    vo,vb,io,ib=struct.unpack_from('<4I',m,layout+416)
    require(stride in (28,36) and vb==vcount*stride and vo+vb<=len(g) and io+ib<=len(g), 'layout')
    keys=struct.unpack_from(f'<{u(m,obj+104)}I',m,obj+u(m,obj+108))
    require(len(keys)==len(set(keys)),'duplicate material')
    for j in range(u(m,obj+120)):
        mat,base,cnt,start,num,skin=struct.unpack_from('<6I',m,obj+u(m,obj+124)+24*j)
        require(base+cnt<=vcount and 2*(start+num)<=ib and num>0 and num%3==0,'draw')
        ix=np.frombuffer(g,dtype='<u2',count=num,offset=io+start*2)
        require(int(ix.max())<cnt,'draw index')
        offset=vo+stride*base
        vs=np.ndarray((cnt,3),'<f4',g,offset,(stride,4))
        raw=np.ndarray((cnt,),'<u4',g,offset+12,(stride,))
        first=np.ndarray((cnt,),'u1',g,offset+stride-4,(stride,))
        require(np.isfinite(vs).all(),'nonfinite position')
        yield j,keys[mat],skin,vs,ix,raw,first


def bounds(x):
    return np.round(np.array([x.min(axis=0),x.max(axis=0)],float),4).tolist()


def aligned_area(vs,ix,raw):
    # Octahedral 10:10 normals. Compare indexed surface area, avoiding degenerate faces.
    x=(raw&1023).astype(float)*2/1023-1
    y=((raw>>10)&1023).astype(float)*2/1023-1
    z=1-np.abs(x)-np.abs(y)
    n=np.column_stack((x,y,z))
    lower=z<0
    n[lower,0]=(1-np.abs(y[lower]))*np.where(x[lower]>=0,1,-1)
    n[lower,1]=(1-np.abs(x[lower]))*np.where(y[lower]>=0,1,-1)
    a,b,c=vs[ix].reshape(-1,3,3).transpose(1,0,2)
    tri=np.cross(b-a,c-a)
    area=np.linalg.norm(tri,axis=1)
    sign=(tri*n[ix].reshape(-1,3,3).sum(axis=1)).sum(axis=1)
    return round(float(area[sign>0].sum()/area.sum()),6)


def rig(m):
    sp,=V.pointers(m,88)
    nb,mo,bo,ro=struct.unpack_from('<4I',m,sp)
    bones=struct.unpack_from(f'<{nb}I',m,sp+bo)
    require(0<nb<=64,'palette')
    groups=[]
    for i in range(u(m,sp+ro)):
        a,b=struct.unpack_from('<2I',m,sp+ro+4+8*i)
        groups.append([bones[x] for x in struct.unpack_from(f'<{b}I',m,sp+ro+a)])
    require(groups[:3]==[[223],[224],[45]] and groups[3][0]==189,'wrong hinge, cabin or ramp')
    root=u(m,52)
    count=u(m,root)
    require(count==225,'skeleton')
    errors=[]
    for i,bone in enumerate(bones):
        inv=np.frombuffer(m,dtype='<f4',count=16,offset=sp+mo+64*i).reshape(4,4)
        world=np.frombuffer(m,dtype='<f4',count=16,offset=root+16+64*(count+bone)).reshape(4,4)
        errors.append(float(np.max(abs(inv@world-np.eye(4)))))
    require(all(x<1e-5 for x in errors),'inverse bind mismatch')
    pivots=[struct.unpack_from('<3f',m,root+16+64*i+36) for i in (223,224)]
    return {'palette':nb,'groups':groups,'max_bind_error':max(errors),'pivots':pivots}


def angles(parsed,bone):
    keys=[]
    for e in parsed['entries']:
        if e['bone']!=bone: continue
        require(e['subtype']==5,'nonrotation wing channel')
        q=struct.unpack_from('<4f',e['bytes'],10)
        require(abs(np.linalg.norm(q)-1)<1e-5,'wing quaternion')
        keys.append((e['time'],math.degrees(2*math.atan2(np.linalg.norm(q[:3]),q[3]))))
    require(len(keys)>30,'missing keys')
    return np.array(keys)


def animation(archive,pivots,lc):
    clips={}
    n=0
    add=0
    raw=archive.read_bytes()
    for row in P.directory(archive):
        aid=row[0]
        if row[1]!=B.ANIMATION:continue
        parsed=lc.animation_parts(raw[row[2]:row[2]+row[7]])
        n+=1
        wing=parsed['initial'][134:136]
        require(len(wing)==2,'wing count')
        if all(x.hex()==B.ADDITIVE_IDENTITY_HEX for x in wing):
            add+=1
            continue
        for pivot,init in zip(pivots,wing):
            vals=struct.unpack('<10f',init)
            require(np.allclose(vals[:3],pivot,atol=1e-5) and np.isfinite(vals).all(),'invalid rig pivot')
        if aid not in B.EXTRACT_LIFTOFF_CLIPS|{B.TUTORIAL_EXTRACT_CLIP,B.APPROACH_FLYIN_CLIP}: continue
        left,right=[angles(parsed,b) for b in (134,135)]
        require(np.allclose(left,right,atol=1e-4),'wing asymmetry')
        t0,t1=(11,16) if aid==B.APPROACH_FLYIN_CLIP else (34.3,38.8) if aid==B.TUTORIAL_EXTRACT_CLIP else (1.9,6.2)
        expected=(1-np.cos(np.pi*np.clip((left[:,0]-t0)/(t1-t0),0,1)))/2
        if aid!=B.APPROACH_FLYIN_CLIP: expected=1-expected
        require(np.max(abs(135.529*expected-left[:,1]))<0.003,'wing timing')
        clips[f'{aid:016x}']={'keys':len(left),'movement_s':[t0,t1],'degrees':[left[0,1],left[-1,1]]}
    require(n==66 and add==12 and len(clips)==7,'animation coverage')
    return {'clips':n,'additive':add,'landing_departure':clips}


def triangles(row):
    pts=row[3][row[4]].reshape(-1,3,3)
    return {tuple(sorted(v.tobytes() for v in triangle)) for triangle in pts}


def audit(tier,folder,manifest,lc,stock,stock_ramp):
    files=[f for f in manifest['files'] if tier in f.get('textureProfiles',[tier])]
    pins={}
    for f in files:
        if any(x in f['name'] for x in ('patch_1036','patch_1038')):
            p=folder/f['name']
            with p.open('rb') as stream:
                digest=hashlib.file_digest(stream,'sha256').hexdigest()
            require(digest==f['sha256'] and p.stat().st_size==f['size'],'archive mismatch')
            pins[p.name]=digest
    require(len(pins)==6,'archive set')
    archive=folder/'9ba626afa44a3aa3.patch_1038'
    animation_file=folder/'9ba626afa44a3aa3.patch_1036'
    materials={r[0] for r in P.directory(animation_file) if r[1]==0xeac0b497876adedf}
    row,=[r for r in P.directory(archive) if r[:2]==(UNIT,P.UNIT)]
    m=archive.read_bytes()[row[2]:row[2]+row[7]]
    with Path(str(archive)+'.gpu_resources').open('rb') as hf:
        hf.seek(row[4])
        g=hf.read(row[9])
    require(P.unit_safe((m,b'',g),stock),'nonvisual unit fields changed')
    require(V.lod_descriptors(stock)==V.lod_descriptors(m),'draw selection changed')
    for table in (0,1):
        def transforms(z):
            root=u(z,52)
            p=root+16+table*64*u(z,root)
            return z[p:p+223*64]
        require(transforms(stock)==transforms(m),'retained node transform changed')
    data={'stock_sha':hashlib.sha256(stock).hexdigest(),'retained_transform_pairs':223,'pins':pins,'rig':rig(m),'draws':{}}
    data['animation']=animation(animation_file,data['rig']['pivots'],lc)
    mpos=u(m,112)
    n=u(m,mpos)
    mats=dict(zip(struct.unpack_from(f'<{n}I',m,mpos+4),struct.unpack_from(f'<{n}Q',m,mpos+4+4*n)))
    for idx in (0,1,2,3,6,7,8,9,10):
        shapes=list(mesh(m,g,idx))
        require(len(shapes)==(14 if idx<4 else 16),'body groups')
        j,key,skin,v,ix,raw,first=shapes[2]
        area=aligned_area(v,ix,raw)
        require(skin==2 and np.max(first[ix])==0 and area>0.98,'body skin/winding')
        require(abs(v[ix,0].min()+v[ix,0].max())<0.01,'lateral centering')
        data['draws'][idx]={'center_bounds':bounds(v[ix]),'center_triangles':len(ix)//3,'winding':area,'material':f'{mats[key]:016x}'}
        if idx<4:continue
        require(mats[key] in materials,'center material missing')
        j,key,skin,v,ix,raw,first=shapes[14]
        ramp=v[ix][first[ix]==0]
        require(skin==3 and len(ramp)>100,'missing ramp')
        data['draws'][idx]['ramp_bounds']=bounds(ramp)
        for group in (14,15):
            retained=triangles(shapes[group])
            require(retained and retained<=stock_ramp,'geometry missing from original boarding assembly')
            data['draws'][idx][f'native_triangles_group_{group}']=len(retained)
    return data


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tiers',type=Path)
    parser.add_argument('manifest',type=Path)
    parser.add_argument('out',type=Path)
    parser.add_argument('--reader',type=Path,default=B.DEFAULT_BK_TOOLS/'remaining-vehicles-lambda-core.py')
    parser.add_argument('--index',type=Path,default=B.DEFAULT_NAT_IDX)
    parser.add_argument('--native-data',type=Path,required=True)
    args=parser.parse_args()
    manifest=json.loads(args.manifest.read_bytes())['pack']
    lc=B.load_mod('lambda_reader',args.reader)
    import build_eweb_visual as E
    reader=E.N.NativeSlim(args.native_data)
    ref=json.loads(args.index.read_bytes())[f'{UNIT:016x}.{P.UNIT:016x}'][0]
    row=ref['row']
    stock=reader.read(ref['archive'],row[2],row[7])
    require(hashlib.sha256(stock).hexdigest()=='417ff3d623e265884b286c5defe030ecbe35a746024c8f538a897527bfdb040b','wrong build')
    gpu=reader.read(ref['archive']+'.gpu_resources',row[4],row[9])
    stock_ramp=set.union(*(triangles(x) for x in mesh(stock,gpu,10)))
    result={t['id']:audit(t['id'],args.tiers/t['id'],manifest,lc,stock,stock_ramp) for t in manifest['textureProfiles']}
    require(len(result)==5,'tier count')
    args.out.write_text(json.dumps(result,indent=2,allow_nan=False))
    print('PASS 5 tiers, 45 body groups, 25 visible ramp draws, 330 animation records')

if __name__=='__main__':
    main()
