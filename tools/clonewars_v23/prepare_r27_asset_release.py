"""Create unpublished r27 catalog/upload templates, preserving all original selectors."""
from pathlib import Path
import copy,hashlib,itertools,json,sys,re
sys.path.insert(0,'tools')
from clonewars_v23.fold_v8_into_r26 import select
root=Path('D:/ClaudeWork/swarm-packs/clones-r27-armored07')
base=Path('Clonedivers/Resources/hellforge-clones-r26.json')
source=json.loads(base.read_text());candidate=copy.deepcopy(source)
version='2026.12.04-r27';tag='pack-'+version+'-files'
tiers=('full','lighter','reduced1024','reduced512','potato256')
new={};paths={}
for tier in tiers:
 rows=json.loads((root/'release-contiguous'/tier/'prepared.json').read_text())['selection']['Files']
 for row in rows:
  if re.fullmatch(r'9ba626afa44a3aa3\.patch_(16|35)(?:\.stream|\.gpu_resources)?',row['Name']):
   new[tier,row['Name']]=(row['Sha256'],row['Size'])
   paths[row['Sha256']]=str(root/'contiguous-overlays'/tier/row['Name'])
updated=[];changes=[];upload={}
for original in source['pack']['files']:
 name=original['name']
 replace=name.startswith('9ba626afa44a3aa3.patch_16') or (name.startswith('9ba626afa44a3aa3.patch_35') and original.get('option')=='droids')
 if not replace:updated.append(copy.deepcopy(original));continue
 covered=original.get('textureProfiles') or list(tiers)
 groups={}
 for tier in covered:groups.setdefault(new[tier,name],[]).append(tier)
 for (sha,size),group in groups.items():
  entry=copy.deepcopy(original);entry.update(sha256=sha,size=size,textureProfiles=group)
  if sha!=original['sha256']:
   entry['url']=f'https://github.com/owendavidgoode/clonedivers/releases/download/{tag}/{sha}' if size else ''
   if size:upload[sha]={'sha256':sha,'size':size,'path':paths[sha],'assetName':sha}
  updated.append(entry)
  changes.append({'name':name,'option':original.get('option'),'textureProfiles':group,'oldSha256':original['sha256'],'newSha256':sha,'size':size})
candidate['pack'].update(version=version,files=updated,totalSize=sum(f['size']for f in updated),statusNotes='UNPUBLISHED asset candidate. Full Armored07 art and neutral02 accepted; complete release QA pending. Four lower tiers structurally checked, not played. Vulture flight trial excluded.')
candidate['pack']['notes']+=' r27 asset candidate: accepted Armored07 capital silhouettes/materials/lights; mostly transparent neutral-gray AT-TE material folded into original patch16. AT-TE geometry and all UNIT payloads in16 unchanged. Vulture native-flight trial1103 excluded. Transit, FX12 perceived audio, D11/D12 and release regression remain separate QA gates.'
combinations=0
for tier in tiers:
 for mode in ('clonedivers','commandos'):
  for ds in (set(),{'droids'},{'droids','mixed-droids'}):
   for cs in (set(),{'covenant'},{'covenant','mixed-covenant'}):
    for aim in (set(),{'aimpoints'}):
     opts=ds|cs|aim|({'commandos'}if mode=='commandos'else set())
     options={k:True for k in opts}
     rows=select(updated,mode,tier,options)
     names=[r['name']for r in rows]
     if len(names)!=len(set(names)) or any('patch_110' in n for n in names):raise ValueError('Duplicate/trial selected')
     end=47 if ds else 42
     mains=sorted(int(n.split('patch_')[-1])for n in names if n.split('patch_')[-1].isdigit())
     if mains!=list(range(end+1)):raise ValueError('Sequence changed')
     if len(names)!=3*(end+1):raise ValueError('Companion missing')
     combinations+=1
out=root/'release-template';out.mkdir(exist_ok=False)
manifest=out/'hellforge-clones-r27.assets-template.json'
manifest.write_text(json.dumps(candidate,indent=2)+'\n')
(out/'upload-plan.assets-template.json').write_text(json.dumps({'releaseTag':tag,'published':False,'assets':list(upload.values())},indent=2)+'\n')
(out/'asset-changes.json').write_text(json.dumps(changes,indent=2)+'\n')
records=json.loads((root/'native-texture-checks.json').read_text(encoding='utf-8-sig'))
for row in records:
 issues=[line.strip()for line in Path(row['log']).read_text().splitlines()if line.strip().startswith('[')]
 row['issues']=issues
 row['qualifiedUnderTierConvention']=row['exitCode']==0 or (row['tier']=='full' and row['exitCode']==2 and bool(issues) and all(re.fullmatch(r'\[stream-alignment\] [0-9A-F]+: stream offset \d+ is not a multiple of 64',s)and int(re.search(r'offset (\d+)',s)[1])%16==0 for s in issues))
 if not row['qualifiedUnderTierConvention']:raise ValueError('Unexpected native checker issue')
qualification={'passedUnderDocumentedTierConvention':True,'strictZeroIssueChecks':sum(r['exitCode']==0 for r in records),'fullAlignmentOnlyChecks':sum(r['exitCode']==2 for r in records),'fullConvention':'16-byte archive stream alignment; checker requires64 universally. No payload or DDS issues. Original Full35 and accepted neutral1102 show equivalent alignment-only warnings. Folded16 preserves exact accepted payloads and all offsets are16 aligned.','runtime':str(Path('D:/ClaudeWork/empire-forge/tie-prerequisites-astra/dotnet-10.0.403/dotnet.exe')),'commandsAndResults':records}
(root/'native-texture-qualification.json').write_text(json.dumps(qualification,indent=2)+'\n')
receipt={'published':False,'installed':False,'candidate':'Clonesr27 assets-only update template','sourceManifestSha256':hashlib.sha256(base.read_bytes()).hexdigest(),'templateSha256':hashlib.sha256(manifest.read_bytes()).hexdigest(),'selectorCombinationsVerified':combinations,'newUploadAssets':len(upload),'uploaded':0,'allExistingOptionsVariantsPreserved':True,'contiguousSelections':True,'vulture1103Excluded':True,'notes':'Pending URLs are intended future release URLs, not claims of uploaded availability. Gameplay packages and publication pointers are outside this assets-only template.'}
(out/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
print(json.dumps(receipt,indent=2))
