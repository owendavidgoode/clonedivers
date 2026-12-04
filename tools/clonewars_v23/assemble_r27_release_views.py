"""Assemble fresh local r27 tier selections, preserving all source views."""
from pathlib import Path
import copy,hashlib,json,os,shutil,struct,sys
sys.path.insert(0,'tools')
from clonewars_v23 import build_clones_full_v8 as B
from clonewars_v23.prepare_local_review_view import main as prepare_main
ROOT=Path('D:/ClaudeWork/swarm-packs/clones-r27-armored07')
BASE=Path('D:/ClaudeWork/swarm-packs/clones-r26-v8/built')
NEUTRAL=Path('C:/Users/goode/Clonedivers-QA/exports/atte-transparent-neutral-02/9ba626afa44a3aa3.patch_1102')
TIERS={'full':0,'lighter':0,'reduced1024':1024,'reduced512':512,'potato256':256}
parts=tuple(NEUTRAL.with_name(NEUTRAL.name+s) for s in B.P.SUFFIXES)
original={row[:2]:B.P.Resource(NEUTRAL,row,parts).parts() for row in B.P.directory(NEUTRAL)}
if any(kind==B.UNIT_T for _,kind in original):raise ValueError('Neutral overlay must not change UNITs')

def reduce_texture(parts,cap):
 cpu,stream,gpu=parts
 height,width=struct.unpack_from('<II',cpu,204)
 if not cap or max(width,height)<=cap:return parts,None
 if cpu[276:280]!=b'DX10':raise ValueError('Unsupported texture envelope')
 fmt=struct.unpack_from('<I',cpu,320)[0]
 if fmt not in (71,83,98):raise ValueError('Unreviewed donor format')
 block=8 if fmt==71 else 16
 levels=struct.unpack_from('<I',cpu,220)[0]
 dims=[(max(1,width>>i),max(1,height>>i)) for i in range(levels)]
 sizes=[max(1,(w+3)//4)*max(1,(h+3)//4)*block for w,h in dims]
 floor=struct.unpack_from('<I',cpu,8)[0]
 chain=stream if stream else gpu
 if len(chain)!=sum(sizes):raise ValueError('Incomplete source mip chain')
 if stream and (floor>=levels or gpu!=chain[sum(sizes[:floor]):]):raise ValueError('Resident source tail differs')
 drop=next(i for i,(w,h) in enumerate(dims) if max(w,h)<=cap)
 retained=chain[sum(sizes[:drop]):]
 # Every retained compressed block is copied verbatim. All retained levels now
 # fit the standard512 resident floor, so emit the supported unstreamed envelope.
 header=bytearray(cpu)
 header[4:192]=bytes(188)
 struct.pack_into('<I',header,8,0xffffffff)
 nw,nh=dims[drop]
 struct.pack_into('<II',header,204,nh,nw)
 struct.pack_into('<I',header,220,levels-drop)
 struct.pack_into('<I',header,212,0)
 return (bytes(header),b'',retained),{'from':[width,height],'to':[nw,nh],'droppedMips':drop,'retainedBlocksExact':True,'resident':True}

receipts=[]
for tier,cap in TIERS.items():
 output=ROOT/'built'/tier
 changes={}; resized=[]
 for key,value in original.items():
  after,note=reduce_texture(value,cap) if key[1]==B.TEX_T else (value,None)
  changes[key]=B.P.Generated(after)
  if note:resized.append({'resource':f'{key[0]:016x}',**note})
 target=output/NEUTRAL.name
 if target.exists():raise FileExistsError(target)
 B.P.write_archive(target,NEUTRAL.read_bytes()[:72],changes,stream_alignment=16 if tier=='full' else 64)
 tc=tuple(target.with_name(target.name+s) for s in B.P.SUFFIXES)
 readback={r[:2]:B.P.Resource(target,r,tc).parts() for r in B.P.directory(target)}
 if readback!={k:v.parts() for k,v in changes.items()}:raise ValueError('Neutral readback differs')
 for key,old in original.items():
  if key[1]!=B.TEX_T and readback[key]!=old:raise ValueError('Shader/material changed')
 export=json.loads((BASE/tier/'clonedivers-export.json').read_text())
 selection=copy.deepcopy(export['Selection'])
 if len(selection['Files'])!=144 or any('patch_110' in r['Name'] for r in selection['Files']):raise ValueError('Baseline selection is not clean144')
 prepared=ROOT/f'baseline-prepared-{tier}.json'
 prepared_data=json.loads(Path('C:/Users/goode/Clonedivers-QA/exports/clones-full-dec03-refined-03-view/prepared.json').read_text())
 prepared_data.update(output=str(BASE/tier),selection=selection)
 if prepared_data.get('packId')!='pack.e9f12495-c8e7-49f8-89d3-53538a9e9939':raise ValueError('Missing stageable Clones pack identity')
 prepared.write_text(json.dumps(prepared_data,indent=2)+'\n')
 view=ROOT/'release-views'/tier
 sys.argv=['prepare_local_review_view','--base-prepared',str(prepared),'--overlay',str(output),'--output',str(view),'--version','2026.12.04-r27-armored07-neutral02']
 prepare_main()
 actual=json.loads((view/'prepared.json').read_text())['selection']
 names=[r['Name'] for r in actual['Files']]
 if len(names)!=147 or len(set(names))!=147 or any('patch_1103' in n for n in names):raise ValueError('Release selection mixes Vulture trial')
 if not all(NEUTRAL.name+s in names for s in B.P.SUFFIXES):raise ValueError('Missing neutral overlay')
 receipt={'tier':tier,'selectionFiles':147,'vulture1103Excluded':True,'neutralMaterialAndShaderExact':True,'neutralMipChanges':resized,'baselineHashesInherited':True,'acceptedComponentsObservedOnFull':True,'entireReleaseSelectionRuntimeTested':False,'noInstalledWrites':True,'viewReceipt':str(view/'view-receipt.json')}
 (output/'neutral-tier-receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
 receipts.append(receipt)
(ROOT/'r27-release-view-summary.json').write_text(json.dumps({'candidate':'Clonesr27','published':False,'views':receipts},indent=2)+'\n')
print('PASS: five147-file release views, no1103, all readbacks exact')
