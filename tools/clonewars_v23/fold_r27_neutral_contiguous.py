from pathlib import Path
import json,struct,sys,os
sys.path.insert(0,'tools')
from clonewars_v23 import build_clones_full_v8 as B
from clonewars_v23.prepare_local_review_view import main as prepare
ROOT=Path('D:/ClaudeWork/swarm-packs/clones-r27-armored07')
BASE=Path('D:/ClaudeWork/swarm-packs/clones-r26-v8/built')
reports=[]
for tier in ('full','lighter','reduced1024','reduced512','potato256'):
 src=BASE/tier/'9ba626afa44a3aa3.patch_16';sp=tuple(src.with_name(src.name+s) for s in B.P.SUFFIXES)
 before={r[:2]:B.P.Resource(src,r,sp).parts() for r in B.P.directory(src)}
 overlay=ROOT/'built'/tier/'9ba626afa44a3aa3.patch_1102';op=tuple(overlay.with_name(overlay.name+s) for s in B.P.SUFFIXES)
 neutral={r[:2]:B.P.Resource(overlay,r,op).parts() for r in B.P.directory(overlay)}
 after=dict(before);after.update(neutral)
 # Later baseline files must not override any accepted neutral payload with different bytes.
 for p in (BASE/tier).glob('*.patch_*'):
  suffix=p.name.split('patch_')[-1]
  if not suffix.isdigit() or int(suffix)<=16:continue
  cs=tuple(p.with_name(p.name+s) for s in B.P.SUFFIXES)
  for r in B.P.directory(p):
   if r[:2] in neutral and B.P.Resource(p,r,cs).parts()!=neutral[r[:2]]:raise ValueError(('Later conflict',tier,p.name,r[:2]))
 out=ROOT/'contiguous-overlays'/tier
 out.mkdir(parents=True,exist_ok=False)
 target=out/src.name
 B.P.write_archive(target,src.read_bytes()[:72],{k:B.P.Generated(v)for k,v in after.items()},stream_alignment=16 if tier=='full' else 64)
 tp=tuple(target.with_name(target.name+s)for s in B.P.SUFFIXES)
 readback={r[:2]:B.P.Resource(target,r,tp).parts()for r in B.P.directory(target)}
 if readback!=after:raise ValueError('Folded16 readback differs')
 if any(readback[k]!=v for k,v in before.items() if k not in neutral):raise ValueError('Unrelated original16 payload differs')
 if any(readback[k]!=v for k,v in before.items() if k[1]==B.UNIT_T):raise ValueError('UNIT geometry/skeleton changed')
 for suffix in B.P.SUFFIXES:
  original35=ROOT/'built'/tier/('9ba626afa44a3aa3.patch_35'+suffix)
  os.link(original35,out/original35.name)
 view=ROOT/'release-contiguous'/tier
 sys.argv=['prepare_local_review_view','--base-prepared',str(ROOT/f'baseline-prepared-{tier}.json'),'--overlay',str(out),'--output',str(view),'--version','2026.12.04-r27-armored07-neutral02']
 prepare()
 rows=json.loads((view/'prepared.json').read_text())['selection']['Files']
 if len(rows)!=144 or any('patch_110' in r['Name']for r in rows):raise ValueError('Not clean contiguous144')
 slots=sorted(int(r['Name'].split('patch_')[-1])for r in rows if r['Name'].split('patch_')[-1].isdigit())
 if slots!=list(range(48)):raise ValueError('Not contiguous0..47')
 reports.append({'tier':tier,'files':144,'slots':48,'contiguous0to47':True,'trial1102and1103Absent':True,'neutralResourcePayloadsExact':True,'originalUnitPayloadsExact':True,'unrelatedPatch16PayloadsExact':True,'laterNeutralConflicts':0,'viewReceipt':str(view/'view-receipt.json'),'patch16Files':[{'path':str(p),'bytes':p.stat().st_size,'sha256':B.sha256_file(p)}for p in tp]})
(ROOT/'r27-contiguous-release-summary.json').write_text(json.dumps({'passed':True,'published':False,'installed':False,'tiers':reports},indent=2)+'\n')
print('PASS all five contiguous144-file release views;16 neutral payloads exact and all UNITs unchanged')
