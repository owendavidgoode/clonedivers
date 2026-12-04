"""Targeted r27 changed-asset closure, respecting explicit native package dependencies."""
from pathlib import Path
import hashlib,json,struct,sys
sys.path.insert(0,'tools')
from clonewars_v23 import build_clones_full_v8 as B
from clonewars_v23 import build_skybox_units as S
root=Path('D:/ClaudeWork/swarm-packs/clones-r27-armored07')
native=json.loads(Path('D:/ClaudeWork/empire-forge/native-index-25480438.json').read_text())
reports=[]
for tier in ('full','lighter','reduced1024','reduced512','potato256'):
 view=root/(sys.argv[1] if len(sys.argv)>1 else 'release-views')/tier
 selection=json.loads((view/'prepared.json').read_text())['selection']
 winners={}
 for filename in sorted((r['Name'] for r in selection['Files'] if r['Name'].split('patch_')[-1].isdigit()),key=lambda n:int(n.split('patch_')[-1])):
  p=view/filename;parts=tuple(p.with_name(p.name+s) for s in B.P.SUFFIXES)
  for row in B.P.directory(p):winners[row[:2]]=B.P.Resource(p,row,parts)
 package=winners[S.SKYBOX_PACKAGE_ID,S.PACKAGE_T].parts()[0]
 resident={(rid,kind) for kind,rid in struct.iter_unpack('<QQ',package[16:])}
 seen=set();missing=[];native_retained=[]
 def dependency(key):
  if key in winners:return winners[key].parts()[0]
  label=f'{key[0]:016x}.{key[1]:016x}'
  if key in resident and label in native:
   native_retained.append(label);return None
  missing.append(label);return None
 def material(mid):
  key=mid,B.MAT_T
  if key in seen:return
  seen.add(key);raw=dependency(key)
  if raw is None:return
  parent=struct.unpack_from('<Q',raw,24)[0]
  if parent:material(parent)
  if not parent:return
  nt=struct.unpack_from('<I',raw,64)[0]
  if nt>1000 or 136+nt*12>len(raw):raise ValueError('Texture schema differs')
  for i in range(nt):
   tid=struct.unpack_from('<Q',raw,136+nt*4+8*i)[0]
   if tid:dependency((tid,B.TEX_T))
 for style in S.MATERIAL_STYLES:material(S.murmur64a(f'clonedivers/skybox/v1/mat/{style}'))
 material(0xc2d15937fee0fbf0)
 if missing:raise ValueError((tier,missing))
 neutral=root/'built'/tier/'neutral-tier-receipt.json'
 data=json.loads(neutral.read_text());data.pop('runtimeTestedThisTier',None)
 data.update(acceptedComponentsObservedOnFull=True,entireReleaseSelectionRuntimeTested=False)
 neutral.write_text(json.dumps(data,indent=2)+'\n')
 report={'tier':tier,'files':len(selection['Files']),'resourcesInPack':len(winners),'changedMaterialClosureVisited':len(seen),'missingDependencies':missing,'nativeShaderDependenciesExplicitlyResident':sorted(set(native_retained)),'vulture1103Excluded':all('patch_1103' not in r['Name'] for r in selection['Files']),'preparedSha256':hashlib.sha256((view/'prepared.json').read_bytes()).hexdigest(),'entireReleaseSelectionRuntimeTested':False}
 reports.append(report)
summary={'passed':True,'candidate':'Clonesr27','published':False,'installed':False,'fullExactReproduction':True,'scope':'Changed private ship materials, neutral donor, explicit resident package native shader references. Baseline contracts inherited; this is not a new full-pack gameplay pass.','tiers':reports}
(root/('r27-contiguous-closure-summary.json' if len(sys.argv)>1 else 'r27-closure-summary.json')).write_text(json.dumps(summary,indent=2)+'\n')
s=json.loads((root/'r27-release-view-summary.json').read_text())
for row in s['views']:
 row.pop('runtimeTestedThisTier',None)
 row.update(acceptedComponentsObservedOnFull=True,entireReleaseSelectionRuntimeTested=False)
(root/'r27-release-view-summary.json').write_text(json.dumps(s,indent=2)+'\n')
print(json.dumps(summary,indent=2))
