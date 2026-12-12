"""C06 offline selector, skinning and draw-dependency checks for build 25480438."""
import argparse
import itertools
import json
import math
from pathlib import Path
import re
import struct

from visual_asset_audit import ENTRY, HELMETS, ROOT, UNIT, digest, garments, table, u32, unit
from visual_kit_dependencies import MAT, TEX, q, unit_references

WRITER = ROOT / 'forge-mods/lego-compact-leaf-writer'
CAMERA = ROOT / 'forge-mods/empire-camera-pullback/src/pullback_pins.h'
TORSOS = {0x8e6194f5100219c1, 0xca0c5a7994e97dac}
CHEST = 0x602931f75369a56e
HELMET = 0x748fd144e22d74f4
OPTIC = 0x96e81fc26d6d5e04
LENS_TEXTURE = 0x6530e6c286c6b7aa
PARENT = 0x87da288c087e87e2
# High words of Stingray murmur64 hashes, in the project's material schema.
EMISSION = {3047689023: 'emissive_power', 2444158241: 'basecoloremissive_intensity',
            2416380936: 'emissive_color_contrast', 353846863: 'emissive_color_power'}


def require(test, message):
    if not test:
        raise ValueError(message)


def pins():
    spec = garments()
    src = (WRITER/'src/pinned_data.c').read_text('utf8')
    offsets = re.search(r'cm_baked_mesh_bases\[7\] = \{(.*?)\}', src)[1]
    bases = [int(i) for i in re.findall(r'(\d+)u', offsets)]
    for key, row in spec.items():
        if row['name'].startswith('fixed_'):
            i = int(row['name'].split('_')[1])
            body = re.search(r'aliases_'+str(i)+r'\[\] = (.*?);', src)[1]
            row['aliases'] = [dict(source=int(a), node=int(b)) for a,b in re.findall(r'\{(\d+),(\d+)\}', body)]
            row['meshes'] = []
    header = (WRITER/'src/leaf_asset_pins.h').read_text('utf8')
    for i, ordinal, key, raw in re.findall(r'lp_pin_(\d+)_(\d+) = \{0x([0-9A-F]+)ull,(.*?)\};', header):
        parts = json.loads('['+raw.replace('u','').replace('{','[').replace('}',']')+']')
        row = spec[key.lower()]
        require(row['name']=='fixed_'+i and int(ordinal)==parts[0], 'baked resource')
        fields = ['ordinal','bones','groups','map','bind_bits','counts','palette']
        row['meshes'].append(dict(zip(fields, parts, strict=True), mesh_node=bases[int(i)]+int(ordinal)-1))
    for r in json.loads((WRITER/'lego-garments.json').read_bytes())['garments']:
        spec[r['resource'].lower()].update(r)
    camera = re.findall(r'\{0x([0-9A-F]{16})ULL, (\d+)u\}', CAMERA.read_text('utf8').split('kEcpLegoGarments[')[1].split('};')[0])
    require(len(camera)==79 and {k.lower():int(v) for k,v in camera}==
            {k:r['node_count'] for k,r in spec.items()}, 'camera registry disagreement')
    baked = re.search(r'cm_baked_ids\[7\] = \{([^}]+)', src)[1]
    require(re.findall(r'0x([0-9a-f]{16})ull',baked.lower())==list(spec)[:7], 'writer identity order')
    return spec


def rest_error(spec):
    src = (WRITER/'src/pinned_data.c').read_text('utf8').split('cm_source_rest[65] = {')[1].split('};')[0]
    rest = [[float(x) for x in row.split(',')] for row in re.findall(r'\{\{(.*?)\}\}',src)]
    require(len(rest)==65 and all(len(m)==16 for m in rest), 'rest table')
    maximum = 0.0
    for row in spec.values():
        aliases = {a['node']:a['source'] for a in row['aliases']}
        for mesh in row['meshes']:
            for j,node in enumerate(mesh['map']):
                world = rest[aliases[node]]
                bits = mesh['bind_bits'][12*j:12*(j+1)]
                inverse = struct.unpack('<12f',struct.pack('<12I',*bits))+(0.,0.,0.,1.)
                for r,c in itertools.product(range(4), repeat=2):
                    actual = sum(world[4*r+i]*inverse[4*i+c] for i in range(4))
                    error = abs(actual-float(r==c))
                    require(error<1e-6, 'alias rest closure '+row['name'])
                    maximum = max(maximum,error)
    return maximum


def skin(blob, start):
    bones, matrix, remap, directory = struct.unpack_from('<4I', blob, start)
    require(0 < bones <= 128, 'bone count')
    bind = []
    for j in range(bones):
        at = start + matrix + 64*j
        values = struct.unpack_from('<16I', blob, at)
        require(all(map(math.isfinite, struct.unpack_from('<16f', blob, at))), 'nonfinite bind')
        require(values[3::4] == (0,0,0,0x3f800000), 'nonaffine bind')
        # Renderer reads three rows of four floats. Preserve exact IEEE bits.
        bind.extend(values[4*c+r] for r in range(3) for c in range(4))
    d = start + directory
    groups = u32(blob,d)
    require(0 < groups <= 256, 'group count')
    palette = []
    for i in range(groups):
        ptr, count = struct.unpack_from('<2I', blob, d+4+8*i)
        require(0 < count <= bones, 'palette count')
        ids = list(struct.unpack_from(f'<{count}I', blob, d+ptr))
        require(max(ids) < bones, 'out-of-range palette')
        palette.append(ids)
    return dict(bones=bones, groups=groups, bind_bits=bind, counts=list(map(len,palette)),
                palette=palette, map=list(struct.unpack_from(f'<{bones}I', blob, start+remap)))


def compact(blob, spec):
    info = unit(blob)
    require(not info['errors'] and info['nodes']==spec['node_count'], 'graph')
    graph = u32(blob,52)
    for i in range(2*info['nodes']):
        require(all(map(math.isfinite, struct.unpack_from('<16f',blob,graph+16+64*i))), 'nonfinite graph')
    nodes = [a['node'] for a in spec['aliases']]
    sources = [a['source'] for a in spec['aliases']]
    require(len(set(nodes))==len(nodes)==spec['alias_count'] and max(nodes)<info['nodes'], 'alias nodes')
    require(len(set(sources))==len(nodes) and min(sources)>=0 and max(sources)<65, 'alias sources')
    skins, meshes = table(blob,88), table(blob,100)
    require(len(meshes)==5 and [m['ordinal'] for m in spec['meshes']]==[1,2,3,4], 'LOD ordinals')
    for expected in spec['meshes']:
        ordinal = expected['ordinal']
        row = meshes[ordinal]
        ix = u32(blob,row+56)
        require(ix < len(skins) and u32(blob,row+48)==expected['mesh_node'], 'skin or mesh node')
        require(expected.get('skin_mode','pinned')=='pinned', 'unpinned mesh')
        values = skin(blob, skins[ix])
        for field,value in values.items():
            require(value==expected[field], f'LOD {ordinal} {field} differs')
        require(set(values['map'])==set(nodes), 'alias coverage')
    return info['sha256']


def optics(blob, mid):
    nt,nv,size = (u32(blob,pos) for pos in (64,104,120))
    directory = 136+12*nt
    base = directory+20*nv
    require(base+size<=len(blob), 'optical material bounds')
    if mid!=PARENT:
        require(q(blob,24)==PARENT, 'optical parent')
        textures = [q(blob,136+4*nt+8*i) for i in range(nt) if u32(blob,136+4*i)==0xc985395a]
        require(textures==[LENS_TEXTURE if mid==OPTIC else 0xfc6b5d1edcf6db47], 'emissive texture')
    settings = {}
    for i in range(nv):
        kind,_,key,offset,_ = struct.unpack_from('<5I',blob,directory+20*i)
        if key in EMISSION:
            require(kind==0 and offset+4<=size and EMISSION[key] not in settings, 'emission scalar')
            val = struct.unpack_from('<f',blob,base+offset)[0]
            require(math.isfinite(val) and val>0, 'unpowered emission')
            settings[EMISSION[key]] = val
    require(len(settings)==len(EMISSION), 'missing emission')
    return settings


TEXT = 0x0d972bab10b40fd3
PARADE = 0xa270ca6e


def parade(blob):
    count, lang = struct.unpack_from('<II',blob,8)
    if lang!=0x03f97b57:
        return None
    require(16+8*count<=len(blob), 'TEXT table')
    keys = struct.unpack_from(f'<{count}I',blob,16)
    if PARADE in keys:
        pos = u32(blob,16+4*(count+keys.index(PARADE)))
        require(keys.count(PARADE)==1 and 16+8*count<=pos<len(blob), 'parade label')
        return blob[pos:blob.index(0,pos)].decode('utf8')


def archive(data, wanted):
    magic,types,count = struct.unpack_from('<3I',data)
    base = 72+32*types
    require(magic==0xf0000011 and base+80*count<=len(data), 'archive header')
    result = {}
    for i in range(count):
        r = ENTRY.unpack_from(data,base+80*i)
        key = r[:2]
        start, size = r[2],r[7]
        require(key not in result and start+size<=len(data), 'duplicate or truncated entry')
        value = None
        if r[1]==MAT or r[1]==UNIT and r[0] in wanted:
            value = data[start:start+size]
        elif r[1]==TEXT:
            value = parade(data[start:start+size])
        result[key] = value
    return result


def choose(files, mode, tier, droids, covenant):
    options = {k for k,state in [('droids',droids),('covenant',covenant)] if state!='stock'}
    options.update('mixed-'+k for k,state in [('droids',droids),('covenant',covenant)] if state=='mixed')
    if mode=='commandos':
        options.add('commandos')
    selected = [e for e in files if mode in e['modes'] and tier in e.get('textureProfiles',[tier])
                and (not e.get('option') or e['option'] in options) and e.get('unlessOption') not in options]
    require(len({e['name'] for e in selected})==len(selected), 'conflicting selection')
    return sorted(selected,key=lambda e:int(e['name'].split('_')[-1]))


def load(pack, index, cache, wanted):
    files = []
    for e in pack['files']:
        if not re.fullmatch(r'[a-f0-9]{16}\.patch_\d+',e['name']):
            continue
        files.append(e)
        key = e['sha256']
        if key not in cache:
            data = Path(index[key]).read_bytes()
            require(digest(data)==key and len(data)==e['size'], 'unverified archive '+key)
            cache[key] = archive(data,wanted)
    return files


def references(uid, blob):
    # The DS-10 descriptor 0 uses an unmapped 24-vertex helper, also present in
    # stock 25480438. Permit only this exact recorded helper in the two reviewed
    # MAIN variants. Keep all four skinned draw descriptors under inspection.
    if uid==0x513acf8722c75a53 and digest(blob) in {
            'd5194cf7aacfdef8faee03158215204ba55800e4473bb3d0e8b23725bbc17d26',
            '0cddfd89ddcb2114be20bd2759b86d1a61d283f6e4db35e8226c6294750c022d'}:
        mesh = table(blob,100)[0]
        require(u32(blob,mesh+u32(blob,mesh+108))==0x093fc934 and
                struct.unpack_from('<6I',blob,mesh+u32(blob,mesh+124))==(0,0,24,0,36,0), 'stock helper')
        blob = blob[:mesh+36]+bytes(4)+blob[mesh+40:]
    return list(unit_references(blob))


def closure(uid, blob, selected, native):
    todo = references(uid, blob)
    seen = set()
    while todo:
        key = todo.pop()
        uid, typ = key
        if not uid or key in seen:
            continue
        seen.add(key)
        if key not in selected:
            require(key in native, 'unresolved '+label(key))
        elif typ==MAT:
            data = selected[key][1]
            count = u32(data,64)
            require(136+count*12<=len(data), 'material bounds')
            todo.extend((q(data,136+count*4+j*8),TEX) for j in range(count))
            todo.append((q(data,24),MAT))
    return seen


def label(key):
    return '%016x.%016x'%key


def supplied(root):
    inventory = (root/'clones/inventory.json').read_bytes()
    native = (root/'clones/verification/native-index-25480438.json').read_bytes()
    capes = (root/'triage-r45/cape-contracts.json').read_bytes()
    require(digest(inventory)=='c212f410145208bf4e00261d538a27bcc66f22949bfebce44ef9e649f053f022'
            and digest(native)=='90caaa9aa45972254b23b0cc320c83d44c975b86d18bc11900dafd09641d1dbe'
            and digest(capes)=='c39ebf5c949fca34de53fe9da9833b6090d158912ffa34066fca54c7938c18da',
            'expected 25480438 provider index, historical occupancy and cape contracts')
    return (json.loads(inventory), {tuple(int(n,16) for n in k.split('.')) for k,v in json.loads(native).items() if v},
            {int(c['key'].split('.')[0],16) for c in json.loads(capes)})


def effective(files, cache):
    return {key:(e['sha256'], val) for e in files for key,val in cache[e['sha256']].items()}


def verify(mode, tier, files, cache, specs, native, targets, capes, baseline):
    def select(d,c):
        selected = choose(files,mode,tier,d,c)
        return effective(selected,cache), {e['sha256']:e['name'] for e in selected}

    selected,names = select('mixed','mixed')
    side = 'empire' if mode=='empire' else 'clonedivers'
    compact_rows = {int(k,16):r for k,r in specs.items() if r['faction']==side}
    providers = {}
    items = {}
    for uid in sorted(targets):
        ident = f'{uid:016x}'
        key = uid,UNIT
        if key not in selected:
            require(uid in capes and mode=='empire' and key in native, 'missing garment '+ident)
            deps = {(uid,0x18dead01056b72e9)}
            require(deps<=native,'stock cape BONES absent')
            record = dict(origin='stock-index')
        else:
            sha,blob = selected[key]
            info = unit(blob)
            require(not info['errors'], 'invalid skeleton '+ident)
            if uid in compact_rows:
                try:
                    compact(blob, compact_rows[uid])
                except ValueError as exc:
                    raise ValueError(f'{mode}/{tier} {ident} {exc}') from exc
            if mode=='empire' and uid in TORSOS|{HELMET}:
                require((OPTIC if uid==HELMET else CHEST,MAT) in references(uid,blob),'lost optical draw')
            deps = closure(uid,blob,selected,native)
            record = dict(origin=names[sha], sha256=info['sha256'], nodes=info['nodes'], skeleton=info['skeleton'])
            record['nonEmptyDraws'] = sum(1 for m in table(blob,100) if u32(blob,m+36)
                and any(u32(blob,m+u32(blob,m+124)+24*j+16) for j in range(u32(blob,m+120))))
            invariant = info['skeleton'],info['maps'],info['meshes']
            require(baseline.setdefault((mode,uid),invariant)==invariant,'tier skeleton drift '+ident)
        record['references'] = sorted(map(label,deps))
        items[ident] = record
        for ref in deps|{key}:
            providers[ref] = selected[ref][0] if ref in selected else None

    texts = {k:v for k,v in selected.items() if k[1]==TEXT and v[1]}
    expected = 'ISB Tactical Officer' if mode=='empire' else '501st Standard-Bearer - Parade Commander'
    require([v for sha,v in texts.values()]==[expected],'parade label')
    emission = {}
    if mode=='empire':
        for mid in (OPTIC,CHEST,PARENT):
            emission[f'{mid:016x}'] = optics(selected[mid,MAT][1],mid)
    if mode=='empire':
        # Empire deliberately leaves the common Foesmasher unmasked while
        # preserving the Gilded Quill override. Both depend on stock cape UNITs.
        common,quill = (0xd1114c147542963a,TEX),(0x0a49e4e5d784b2be,TEX)
        require(common in native and common not in selected and quill in selected, 'cape mask selection')
        providers[common] = None
        providers[quill] = selected[quill][0]
    variants = []
    for d,c in itertools.product(('stock','replacement','mixed'),repeat=2):
        alt,_ = select(d,c)
        require({k:v for k,v in alt.items() if k[1]==TEXT and v[1]}==texts, 'roster changed parade')
        for ref,sha in providers.items():
            other = alt.get(ref,(None,None))[0]
            require(other==sha,f'{mode}/{tier}/{d}/{c} roster changed {label(ref)}')
        variants.append(dict(droids=d,covenant=c))
    return dict(mode=mode, tier=tier, compact=len(compact_rows), items=items, paradeLabel=expected,
                emitted=emission, rosterCases=variants, mains={v:k for k,v in names.items()},
                providers={label(k):names.get(v,'stock-index') for k,v in sorted(providers.items())})


def selector_map(lab):
    source = (lab/'results/lab-20261109-r2/full-kit-map.json').read_bytes()
    require(digest(source)=='f5f7c21e9d6f86cbdb59ffc7c4b9da119125e3552874d1444ed7f740e09fc498',
            'full kit map digest')
    entries = {row['id']:row for row in json.loads(source)}
    probe = json.loads((lab/'kit-probe.json').read_bytes())['values'][0]['kits']
    require(len(entries)==len(probe)==411 and {f'{r[0]:08x}' for r in probe}==entries.keys(),
            'selector identity coverage')
    for raw in probe:
        row = entries[f'{raw[0]:08x}']
        require((row['kind'],row['archive'],row['name_cased'])==
                (raw[10],f'{raw[9]:08x}{raw[8]:08x}',raw[4]),'kit-probe disagreement')
    return entries


def validate_selectors(items,entries):
    for key,row in entries.items():
        if row['kind']==0:
            for body in (0,1):
                choices = [p for p in row['pieces'] if p['slot'] in range(2,8)
                           and p['body_type'] in (body,3) and items[p['unit']]['nonEmptyDraws']]
                slots = {p['slot'] for p in choices}
                if key=='ec4638af' and {4,5}.isdisjoint(slots):
                    # Empire RS-20 uses a combined slot-3 skinned lower body.
                    lower = ['37585311aea1d12e','d65c59dc9054c59c'][body]
                    require(any(p['unit']==lower and p['slot']==3 for p in choices), 'missing RS-20 legs')
                    slots.update((4,5))
                require(slots==set(range(2,8)),f'empty armor {key} body {body}')
        if row['kind']==1:
            choices = [p for p in row['pieces'] if p['slot']==0]
            for body in (0,1):
                require(any(items[p['unit']]['nonEmptyDraws']>=4 for p in choices
                            if p['body_type'] in (body,3)),f'empty helmet {key} body {body}')


# Menu helmet, selected UNIT, donor UNIT, expected use of the donor.
# The DP-11 body and helmet share a name key, not a model. Preserve the
# authored DP-11 exception from tools/test_clones_r26.py.
MENU_HELMETS = {
    'affb955b': ('697d6a57971da101', 'c96cb2e72d7a0525', True),   # CE-35 Scorch
    'b18b6c66': ('6c5bacf02c5aa0f0', '7b23e3c0ab4cf618', True),   # CM-10 Fixer
    '5aaf5d66': ('651ccf16ab84901a', 'de118ad3932e0a23', True),   # SC-30 Sev
    'ef6d2ad3': ('48e63f84996be394', '781134771dd69fbe', False),  # DP-11
}


def menu_routes(selectors):
    for kit, (unit_id, donor, _) in MENU_HELMETS.items():
        require(selectors.get(kit)==[unit_id] and donor in HELMETS, 'helmet route '+kit)
    require(selectors.get('7fa29b61')==selectors['5aaf5d66'], 'SC-30 alternate selector')


def audit(index, root, lab, clones, empire):
    inv,native,capes = supplied(root)
    specs = pins()
    occupied = {row['id']:[k.split('.')[0] for k in row['occupiedKeys']] for row in inv}
    entries = selector_map(lab)
    selectors = {k:sorted({p['unit'] for p in v['pieces'] if p['slot']!=1}) for k,v in entries.items()}
    menu_routes(selectors)
    targets = {int(p['unit'],16) for row in entries.values() for p in row['pieces']} - {0}
    require(all(set(keys)<=set(selectors[k]) for k,keys in occupied.items()), 'historical selector mismatch')
    require(set(specs)<={f'{k:016x}' for k in targets}, 'unrouted compact garment')
    require(len(targets)==1941 and TORSOS<=targets and len(occupied['d2c578e1'])==22
            and occupied['d11da85b']==['748fd144e22d74f4'],'selector coverage')
    require([HELMETS[occupied[k][0]] for k in ('c25abb74','45d80a38','b4027b70','df8e4ada')]==
            ['Sev','Fixer','Scorch','Boss'],
            'Commando selectors')
    cache,baseline,checks = {},{},[]
    for catalog,modes in [(clones,['clonedivers','commandos']),(empire,['empire'])]:
        pack = json.loads(catalog.read_bytes())['pack']
        require(str(pack['gameBuild'])=='25480438','game build')
        options = {o['id'] for o in pack['options'] if o['default']}
        require({'droids','mixed-droids','covenant','mixed-covenant'}<=options,'mixed defaults')
        files = load(pack,index,cache,targets)
        tiers = [t['id'] for t in pack['textureProfiles']]
        require(len(tiers)==5 and len(set(tiers))==5,'texture tiers')
        for mode,tier in itertools.product(modes, tiers):
            result = verify(mode,tier,files,cache,specs,native,targets,capes,baseline)
            validate_selectors(result['items'],entries)
            result.update(catalog=pack['version'], manifestSha256=digest(catalog.read_bytes()))
            checks.append(result)
    return dict(scope='offline MAIN and prior stock index, no live verification', archives=len(cache),
                compact=len(specs), restMaxError=rest_error(specs), selectors=selectors,
                pieces={k:row['pieces'] for k,row in entries.items()}, checks=checks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('index','source','lab','clones','empire','out'):
        parser.add_argument('--'+name,type=Path,required=True)
    args = parser.parse_args()
    result = audit(json.loads(args.index.read_bytes()),args.source,args.lab,args.clones,args.empire)
    args.out.write_text(json.dumps(result,indent=2)+'\n',encoding='utf8')
    print(result['archives'],'MAIN hashes,',result['compact'],'compact garments,',
          len(result['checks']),'mode x tier rows,',sum(len(r['rosterCases']) for r in result['checks']),'roster cases')


if __name__=='__main__':
    main()
