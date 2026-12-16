#!/usr/bin/env python3
"""Use --r47 for Track 7 or --out for the historical r12 Delta build.

Each of the four voice banks has ~785 transcribed lines. After r12 each slot still has lines
that play silence (the Full Clone Voice mod mutes lines it could not match) or a Battlefront
clone actor. This adds, per character:

1. Curated Republic Commando recordings for callout categories the RC expansion skipped
   (target and walker pings, "strategy selected", pickups, finds, compliments, supplies).
   Only lines that are currently silent or clone-voiced change; RC-mapped lines and Boss's
   Temuera lines are never replaced. Recordings are chosen by exact transcript from the
   audited RC catalog and must pass its recognition gates.
2. For lines still silent: the Temuera Morrison recording that the Temuera Voice Overhaul
   assigned to the identical line text in another voice slot.

RC fills are PCM (the bank's codec field changes to PCM for exactly those Sounds); Temuera
fills are Vorbis and need no bank change. Also relabels voice 4 "Boss/Clone". Every other
byte of the published Delta bundle and label bank is preserved. Fresh output folder only;
never installs or publishes.
"""

import argparse
import copy
import hashlib
import importlib.util
import json
import re
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAME = Path(r'C:\Program Files (x86)\Steam\steamapps\common\Helldivers 2\data')
ARCHIVE = '9ba626afa44a3aa3'
BANK, DEP, STREAM = 0x535A7BD3E650D799, 0xAF32095C82F2B070, 0x504B55235D21440E
BASE = ROOT / 'dist/boss-temuera-2026-09-24/v1/rc/9ba626afa44a3aa3.patch_0'   # r12 manifest patch_251
BASE_SHA = 'b9f77af19ceff3e3710cd42b93b731cfcc489804829041f4a4fd420daf4daaf9'
LABELS_SHA = 'e9905cc405f61aa4c9b6cbe919c79d26c23730f317f49754115177233f7f23c9'  # r12 manifest patch_252
SLOT4_LABELS = {3149181118: ('Boss', 'Boss/Clone'), 534138438: ('BOSS', 'BOSS/CLONE')}
MAPPING = ROOT / 'dist/rc-voice-expansion-2026-09-23/mapping.json'
CATALOG = ROOT / 'dist/rc-audio-review-2026-09-22/clips.jsonl'
BOSS_TEMUERA = ROOT / 'dist/boss-temuera-2026-09-24/v1/report.json'
TEMUERA, CLONE = f'{ARCHIVE}.patch_159', f'{ARCHIVE}.patch_160'

# Curated callout categories: normalized game text -> exact RC transcripts per character.
RULES = [
    ('target_ping', r'^(that one|first one|second one|third one|fourth one|fifth one|6th one|sixth one)$',
     {'Sev': ["I'll take this one."],
      'Fixer': ['Enemy spotted.', 'Unknown target ahead.', "I'll take this one, sir."],
      'Scorch': ['Enemy spotted.', 'Got one right here.'],
      'Boss': ['Eliminate target.']}),
    ('walker_ping', r'^walker$',
     {'Sev': ['Spider Droid.', 'We got a spider droid here!'],
      'Fixer': ['Another spider droid!', 'Spider Droid, watch for missiles!'],
      'Scorch': ['Spider Droid!'],
      'Boss': ["How'd they get that spider droid in here?"]}),
    ('ready', r'^(strategy selected|strategies selected|stratagem selected|load out confirmed|loadout confirmed)$',
     {'Sev': ['Ready sir.', 'Ready for action.', 'Set for combat.'],
      'Fixer': ['Ready, sir.', 'Weapon ready.', 'Ready for battle.'],
      'Scorch': ['Ready, sir.', 'Weapon ready!', 'Ready as always.'],
      'Boss': ['Ready to engage.']}),
    ('pickup', r'(acquired|collected|e710|e7 10|uranium|legendari|saffron|biosample|biological sample|sample (will|should|container)|'
               r'sample container|bit of technology|scrap of technology|galaxys greatest energy)',
     {'Sev': ['Got it.', 'Got it, sir.'], 'Fixer': ['Got it.', 'Got it sir.'],
      'Scorch': ['Got it!', 'Got it.', 'Got it, sir.'], 'Boss': ['Got it.']}),
    ('found_something', r'^(i )?found something$|^theres something here$',
     {'Sev': ["There's something here."], 'Fixer': ["Don't move. There's something here.", 'Got a visual on... something.'],
      'Scorch': [], 'Boss': []}),
    ('nice', r'^nice$',
     {'Sev': ['Nice one.'], 'Fixer': ['Nice shot.', 'Good one, sir.'], 'Scorch': ['Nice.'], 'Boss': []}),
    ('supplies_ping', r'^supplies$',
     {'Sev': ['Ah, fresh ammo.'], 'Fixer': ["Look, there's the anti-armor supplies, sir."], 'Scorch': [],
      'Boss': ['Ammo crates, we need that ordnance.', 'More separatist supplies.']}),
    ('equipment_ping', r'^(weve got equipment|objective equipment|support weapon)$',
     {'Sev': [], 'Fixer': ['Found their weapons cache, sir.'], 'Scorch': [], 'Boss': []}),
    ('item_ping', r'^(critical item|high value item|package|sample|intel|objective equipment)$',
     {'Sev': ["There's something here."], 'Fixer': ['Got a visual on... something.'], 'Scorch': [], 'Boss': []}),
    ('wildlife', r'(wildlife|fauna|faun |animal)',
     {'Sev': ["Something's moving."], 'Fixer': [], 'Scorch': ['Something must have spooked those crits.'], 'Boss': []}),
    ('low_visibility', r'^decreased visibility',
     {'Sev': [], 'Fixer': [], 'Scorch': [], 'Boss': ["It's getting a little dark here."]}),
    ('fortifications', r'^fortifications$',
     {'Sev': [], 'Fixer': [], 'Scorch': [], 'Boss': ["They've set up a barricade on the bridge."]}),
]
MAX_SECONDS = 2.8
SILENCE_REPEATS = 100
CHARACTERS = {1: 'Sev', 2: 'Fixer', 3: 'Scorch', 4: 'Boss'}


def module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    result = importlib.util.module_from_spec(spec)
    sys.modules[name] = result
    spec.loader.exec_module(result)
    return result


V = module('audio_archive', ROOT / 'tools/build-player-visuals.py')
RC = module('rc_bank', ROOT / 'tools/build-rc-voices.py')
RB = module('rebase_audio', ROOT / 'tools/rebase-player-audio.py')
LBL = module('voice_labels', ROOT / 'tools/rc-voice-labels.py')


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def murmur64(text: str) -> int:
    m, mask = 0xc6a4a7935bd1e995, (1 << 64) - 1
    data = text.encode()
    h = (len(data) * m) & mask
    for i in range(0, len(data) - len(data) % 8, 8):
        k = int.from_bytes(data[i:i + 8], 'little') * m & mask
        k ^= k >> 47
        h = (h ^ (k * m & mask)) * m & mask
    if tail := data[len(data) - len(data) % 8:]:
        h = (h ^ int.from_bytes(tail, 'little')) * m & mask
    h = (h ^ (h >> 47)) * m & mask
    return h ^ (h >> 47)


def stream_key(media: int) -> tuple[int, int]:
    return murmur64(f'content/audio/us/{media}'), STREAM


def norm(text: str) -> str:
    return re.sub(r'[^a-z0-9 ]', '', text.lower()).strip()


def load(path: Path):
    data = tuple(Path(str(path) + s).read_bytes() if Path(str(path) + s).exists() else b'' for s in V.SUFFIXES)
    return data, V.read_bundle(data, str(path))


def quiet(bundle: dict) -> set[str]:
    counts = Counter(sha(r.payloads[1]) for k, r in bundle.items() if k[1] == STREAM)
    return {d for d, n in counts.items() if n >= SILENCE_REPEATS}


def build(out: Path) -> None:
    sys.path.insert(0, str(ROOT / 'dist/rc-upgrade/wwav'))
    from wwav import convert
    if out.exists():
        raise ValueError('Choose a fresh output directory')
    data, base = load(BASE)
    if sha(data[0]) != BASE_SHA:
        raise ValueError('Base is not the published r12 Delta bundle')
    (_, temuera), (_, clone) = load(GAME / TEMUERA), load(GAME / CLONE)
    q_t, q_c = quiet(temuera), quiet(clone)
    mapping = json.loads(MAPPING.read_text(encoding='utf-8'))
    boss_temuera = {a['media'] for a in json.loads(BOSS_TEMUERA.read_text(encoding='utf-8'))['added']}
    catalog = [json.loads(line) for line in CATALOG.read_text(encoding='utf-8').splitlines()]

    def state(character: str, media: int) -> str:
        if character == 'Boss' and media in boss_temuera:
            return 'temuera'
        c = clone.get(stream_key(media))
        return 'none' if c is None else 'silent' if sha(c.payloads[1]) in q_c else 'clone'

    # Candidate RC recordings per (rule, character), by exact transcript and recognition gates.
    pools = {}
    for rule, _, lines in RULES:
        for character, wanted in lines.items():
            clips = []
            for text in wanted:
                found = [c for c in catalog if c['character'] == character and c['transcript'].strip() == text
                         and c['duration_seconds'] <= MAX_SECONDS and (c.get('subtitle_word_similarity') or 0) >= 0.8
                         and not any('uncertain' in f or 'no_speech' in f for f in c.get('flags', []))]
                if not found:
                    raise ValueError(f'No eligible {character} recording for {text!r} ({rule})')
                clips.extend(sorted(found, key=lambda c: c['sha256']))
            pools[rule, character] = clips

    # Classify every unmapped line and assign fills.
    entries = [(u['slot'], u['character'], u['hd2_media_id'], u['hd2_text']) for u in mapping['unmapped']]
    by_text = defaultdict(list)
    for slot in mapping['slots']:
        for r in slot['rows']:
            by_text[norm(r['hd2_text'])].append((slot['character'], r['hd2_media_id']))
    for _, character, media, text in entries:
        by_text[norm(text)].append((character, media))
    fills, rows, usage = {}, [], Counter()
    for slot, character, media, text in sorted(entries):
        now = state(character, media)
        if now not in ('silent', 'clone'):
            rows.append({'character': character, 'media': media, 'text': text, 'before': now, 'after': now})
            continue
        choice = None
        for rule, pattern, _ in RULES:
            if re.search(pattern, norm(text)) and pools.get((rule, character)):
                pool = pools[rule, character]
                clip = min(pool, key=lambda c: (usage[c['sha256']], c['sha256']))  # spread variety
                usage[clip['sha256']] += 1
                choice = ('rc', rule, clip)
                break
        if choice is None and now == 'silent':
            for other, other_media in by_text[norm(text)]:
                t = temuera.get(stream_key(other_media))
                if other_media != media and t is not None and sha(t.payloads[1]) not in q_t:
                    choice = ('temuera', f'{other}:{other_media}', t)
                    break
        if choice is None:
            rows.append({'character': character, 'media': media, 'text': text, 'before': now, 'after': now})
            continue
        fills[slot, media] = choice
        rows.append({'character': character, 'media': media, 'text': text, 'before': now,
                     'after': choice[0], 'source': choice[1] if choice[0] == 'temuera' else choice[2]['transcript'],
                     'rule': choice[1] if choice[0] == 'rc' else 'temuera-cross-slot'})

    # Serialize: new stream resources plus PCM codec edits in each affected bank.
    resources = dict(base)
    pcm_template = next(r for k, r in base.items() if k[1] == STREAM and r.payloads[1][20:22] == b'\xfe\xff')
    wem_dir = out / 'wem'
    wem_dir.mkdir(parents=True)
    pcm_targets = defaultdict(set)
    for (slot, media), (kind, _, source) in fills.items():
        key = stream_key(media)
        if key in base:
            raise ValueError(f'Fill target {media} is already in the Delta bundle')
        if kind == 'temuera':
            resources[key] = copy.deepcopy(source)
            resources[key].row[:2] = list(key)
            continue
        wem = wem_dir / f'{source["sha256"]}.wem'
        if not wem.exists():
            convert(source['file'], str(wem), codec='pcm', quiet=True)
        audio = wem.read_bytes()
        if audio[:4] != b'RIFF' or struct.unpack_from('<H', audio, 20)[0] != 0xFFFE:
            raise ValueError('Invalid PCM WEM')
        resource = copy.deepcopy(pcm_template)
        resource.row[:2] = list(key)
        resource.row[7:10] = [12, len(audio), 0]
        resource.payloads = (bytes.fromhex('D82F767800000000') + struct.pack('<I', len(audio)), audio, b'')
        resources[key] = resource
        pcm_targets[slot].add(media)
    bank_reports = []
    for slot, targets in sorted(pcm_targets.items()):
        bank_key = RC.BANK_IDS[slot], BANK
        payload = base[bank_key].payloads[0]
        edited, changes = RC.patch_bank(payload[16:], targets)
        resources[bank_key] = copy.deepcopy(base[bank_key])
        resources[bank_key].payloads = (payload[:16] + edited,) + base[bank_key].payloads[1:]
        bank_reports.append({'character': CHARACTERS[slot], 'pcmCodecEdits': len(changes)})
    files = V.write_bundle(out / 'rc' / f'{ARCHIVE}.patch_0', data[0], resources)
    check = V.read_bundle(tuple((out / 'rc' / f'{ARCHIVE}.patch_0{s}').read_bytes() for s in V.SUFFIXES), 'check')
    for key, resource in base.items():
        if key[1] != BANK and check[key].payloads != resource.payloads:
            raise ValueError(f'Base resource changed: {key}')
    for slot, targets in pcm_targets.items():  # restoring the new codec fields gives the base bank back
        bank_key = RC.BANK_IDS[slot], BANK
        restored = bytearray(check[bank_key].payloads[0])
        for change in RC.patch_bank(base[bank_key].payloads[0][16:], targets)[1]:
            struct.pack_into('<I', restored, 16 + change['codec_offset'], 0x40001)
        if bytes(restored) != base[bank_key].payloads[0]:
            raise ValueError('Bank bytes beyond codec fields changed')

    # Voice 4 label: "Boss/Clone".
    label_path = next(p for p in GAME.glob(f'{ARCHIVE}.patch_*')
                      if p.suffix not in ('.stream', '.gpu_resources') and p.stat().st_size == 172832 and sha(p.read_bytes()) == LABELS_SHA)
    blob = label_path.read_bytes()
    entry, type_row, text = LBL.extract_resource(blob)
    before, fields = LBL.parse_strings(text)
    edited = bytearray(text)
    for key, (old, new) in SLOT4_LABELS.items():
        if before[key] != old:
            raise ValueError(f'Label {key} is {before[key]!r}, expected {old!r}')
        struct.pack_into('<I', edited, fields[key], len(edited))
        edited.extend(new.encode('utf-8') + b'\0')
    after, _ = LBL.parse_strings(bytes(edited))
    if {k for k in before if before[k] != after[k]} != set(SLOT4_LABELS) or after.keys() != before.keys():
        raise ValueError('Label edit touched other keys')
    head, table, row = bytearray(blob[:72]), bytearray(type_row), entry.copy()
    struct.pack_into('<II', head, 4, 1, 1)
    struct.pack_into('<Q', table, 16, 1)
    row[2:5], row[7:10], row[12] = [192, 0, 0], [len(edited), 0, 0], 0
    label_blob = bytes(head) + bytes(table) + LBL.ENTRY.pack(*row) + bytes(8) + bytes(edited)
    label_blob += bytes(-len(label_blob) % 16)
    if LBL.parse_strings(LBL.extract_resource(label_blob)[2])[0] != after:
        raise ValueError('Label serialization failed')
    (out / 'labels').mkdir()
    (out / 'labels' / f'{ARCHIVE}.patch_0').write_bytes(label_blob)

    summary = {}
    for character in CHARACTERS.values():
        mine = [r for r in rows if r['character'] == character]
        summary[character] = {'before': dict(Counter(r['before'] for r in mine)), 'after': dict(Counter(r['after'] for r in mine)),
                              'byRule': dict(Counter(r.get('rule') for r in mine if r.get('rule'))),
                              'stillSilent': sorted({norm(r['text']) for r in mine if r['after'] == 'silent'})}
    report = {'base': BASE_SHA, 'filled': len(fills), 'distinctRcRecordings': len(usage), 'banks': bank_reports,
              'summary': summary, 'labels': {str(k): v[1] for k, v in SLOT4_LABELS.items()},
              'files': files + [{'name': 'labels/' + f'{ARCHIVE}.patch_0', 'size': len(label_blob), 'sha256': sha(label_blob)}],
              'rows': rows, 'installed': False, 'published': False, 'gameplayVerified': False}
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    for character, s in summary.items():
        print(f"{character}: before {s['before']} -> after {s['after']}")
        print(f"   rules {s['byRule']}")



# Auditioned media IDs in the manifest-pinned Commandos winner. The r12
# transcript for a given donor ID is often NOT the line spoken in r47.
DONORS = {
    965979552:"Got it.", 31826015:"Got it.", 909997836:"Deltas, let's get out of here!",
    623619198:"Need backup!", 1052705848:"[chuckle]", 853639378:"[grunt]",
    593047623:"I'll take this one.", 625339444:"Unknown target ahead.",
    781356905:"Enemy spotted.", 392760972:"Eliminate target.",
    357083466:"Set for combat.", 919455688:"Good to go, sir.",
    894523833:"Weapon ready.", 15148264:"Ready to engage.",
    1059102246:"Got it.", 278862586:"You got it.", 424020209:"Got it!", 338647079:"Got it.",
    293057089:"There's something here.", 531740347:"Don't move. There's something here.",
    945755180:"Picking up signals.", 903230648:"Oh yeah!", 42167965:"Nice one.",
    279035541:"Good one, sir.", 436482544:"Nice.", 887603815:"Ah, fresh ammo.",
    636482206:"Ordnance.", 41043613:"Found their weapons cache, sir.",
    170504975:"Something must have spooked those crits.", 1022972233:"Keep your eyes open.",
    17756087:"Reloading.", 464767540:"Reloading.", 727123970:"I'm out. Reloading.",
    790731728:"Cover me!", 225839537:"Grenade!", 709859380:"Grenade!",
    648416041:"Fire in the hole!", 690827065:"Grenade!",
    814373099:"I need backup!", 828314385:"I need backup!", 921045689:"I need backup!",
    922893601:"I need backup!", 962961642:"Requesting vehicle.", 416342814:"Requesting support.",
    654902621:"Requesting turret.", 710300897:"I've got something.", 366408766:"Here.",
    461584948:"There!", 387143961:"Over here.", 870028389:"We've got hostiles.",
    589805222:"Enemy forces ahead.", 12416129:"Objective.", 249958212:"Objective located.",
    229414120:"Secondary objective located.", 749425775:"Heavy weapon.",
    679422479:"I need ammo!", 691607700:"I'm sorry.", 637098182:"Negative.",
    212245407:"Break out the heavy weapon.", 394195490:"Lock and load!",
    845735405:"Confirmed.", 809892580:"We need to get out of here fast!",
    901136409:"Cancel that order.", 1020868768:"Get out of there!", 555591475:"I need bacta!",
    884249496:"[grunt]", 257601833:"Let's do this.", 911416699:"Take that!",
    465847820:"Thanks for the help, Delta.", 750158348:"Look out!", 1070134571:"Enemies within visual range.",
    937482353:"Hostile detected.", 435168685:"Enemy detected.", 266189929:"Enemy sighted.",
}
# Slot-specific RC takes first. Single IDs are shared Morrison/Boss fallbacks.
TACTICAL = [
    ('extraction', r'additional extraction point located', 909997836),
    ('pickup', r'another sample collected for democracy', 965979552),
    ('loss', r'you win', 853639378),
    ('tie', r'time|tie television', 1052705848),
    ('reinforce', r'im so ash', 623619198),
    ('ready', r'mode out confirmed', (357083466,919455688,894523833,15148264)),
    ('reload', r'(were loading|change your guys|gotta swap guys|this (canister|cat astra) will see me through)', (17756087,464767540,727123970,790731728)),
    ('pin', r'well drop in here well drop in here|what about here|on my position', 461584948),
    ('empty', r'(tack|tech|tac|attack) ?(packs?|paks|pax|back|package|tax).*empty.*|packs out|outta ammo', 679422479),
    ('target_ping', r'((that|first|second|third|fourth|fifth|6th|sixth|six|6|3rd) one|5th 1|fit 1)', (593047623,625339444,781356905,392760972)),
    ('walker_ping', r'walker|vehicle', 461584948),
    ('ready', r'(strateg(y|ies|um|y them)|stratagem) selected|load ?out confirmed|weapons ready', (357083466,919455688,894523833,15148264)),
    ('pickup', r'.*(acquired|collected|harvested|saffron|safron|south front|legendari.*|legendary.*|sample container|bio.?sample.*|biological samples? .*|uranium.*|sample should.*|bit of technology.*|scrap of technology.*|galaxys greatest.*|fuel our future.*|safe enough.*|got a sample|got the package|pack it required|saffron.*)', (1059102246,278862586,424020209,338647079)),
    ('found_something', r'(i )?found something|theres something here|about something', (293057089,531740347,945755180,945755180)),
    ('nice', r'nice|noise', (42167965,279035541,436482544,903230648)),
    ('supplies_ping', r'supplies', (887603815,636482206,636482206,636482206)),
    ('equipment_ping', r'support weapon', (749425775,41043613,749425775,749425775)),
    ('equipment_ping', r'(weve got equipment ?)+|objective equipment|century|sentry', 387143961),
    ('item_ping', r'critical item|(?:high|i) value item|package|sample|intel', (293057089,461584948,461584948,461584948)),
    ('wildlife', r'dangerous wildlife', 750158348),
    ('wildlife', r'.*(animal|wildlife|fauna|local fon|local faun).*', (461584948,461584948,170504975,461584948)),
    ('low_visibility', r'(decrease.*visibility|visibility decreasing|this ability decreasing).*', 1022972233),
    ('visibility', r'(visibility improving|increased visibility).*', 1022972233),
    ('fortifications', r'fortifications', 461584948),
    ('objective', r'sub ?objective', 229414120),
    ('objective', r'objective located', 249958212),
    ('objective', r'primary objective', 12416129),
    ('reload', r'((max|next|mag|new canister|catastrous|catastrys) empty|no mag|mag them tea|new candister|gotta swap guys|need freshized|stopping internal cooling element|real loud eh|reloading|gotta reload)', (17756087,464767540,727123970,790731728)),
    ('grenade', r'(throw in|throwing|growing) grenade|grenade|fire in the hole', (225839537,709859380,648416041,690827065)),
    ('reinforce', r'.*(reinforc.*|deploying sos.*|sending out an sos|sos)', (814373099,828314385,921045689,922893601)),
    ('hostile', r'(bug|but|squid|enemy) out ?post( spotted)?|bugger post spotted|but our post spotted|squid warp gate|bot fabricator|but fabricator|contact|enemy (elite|emplacement|spotted)|bugs', (1070134571,937482353,435168685,266189929)),
    ('pin', r'(tagging|marking) location|dropping a pin|drop in a pin|well drop in here|here|there', 461584948),
    ('drop', r'(dropping|drop in|chopping) ((high value )?item|package)|dropping idem', 366408766),
    ('vehicle_request', r'.*(down|requesting) (a )?(walker|vehicle)', 962961642),
    ('sentry_request', r'.*(down|requesting) (a )?(sentry|century)', 654902621),
    ('support_weapon', r'.*(down|requesting) (a )?(support weapon|advanced weaponry)', 212245407),
    ('support_request', r'.*(down|requesting) (a )?(equipment|objective equipment|fortifications|tac pac|tap pac|tech pack)', 416342814),
    ('resupply', r'i need supplies|requesting supplies', 679422479),
    ('resupply', r'.*(down supplies|supply beacon)', 394195490),
    ('apology', r'im sorry', 691607700),
    ('affirmative', r'affirmative|yes', 845735405),
    ('negative', r'negative|no|not engaging', 637098182),
    ('cancel', r'cancel that|never mind', 901136409),
    ('retreat', r'fall back', 809892580),
    ('warning', r'steering clear', 1020868768),
    ('health', r'out of stems|outta stems|out of stumps', 555591475),
    ('injury', r'ouch', 884249496),
    ('rally', r'lets do this|lets play|liberty', 257601833),
    ('attack', r'freedom fire', 911416699),
    ('win', r'i win', 903230648),
    ('thanks', r'thank you', 465847820),
]


def select_take(text: str, slot: int) -> tuple[str, int | None]:
    for category, pattern, pool in TACTICAL:
        if re.fullmatch(pattern, norm(text or '')):
            return category, pool[slot-1] if isinstance(pool,tuple) else pool
    return '', None


def build_r47() -> None:
    g = module('v25', ROOT/'tools/verify-voices-v25.py')
    delta, standard = g.Stack('commandos'), g.Stack('clonedivers')
    owners = {m:i for i,bid in RC.BANK_IDS.items() for m in g.routes(delta.banks[bid])[0]}
    rendered = {}
    for stack in (delta, standard):
        changes, audit = {}, []
        for m, slot in sorted(owners.items()):
            data = stack.audio[m]
            digest = sha(data)
            target = g.targets()[m]
            text = target['retainedNativeText']
            rate, samples = g.wem(data, 0x40001 if data[20:22]==b'\xff\xff' else 0x10001)
            if digest in g.MUTES:
                state = 'placeholder'
            elif samples is None:
                g.require(digest == target['nativeWemSha256'], f'Unrecognized Vorbis {m}')
                state = 'native'
            elif abs(samples).max() < .01:
                state = 'quiet'
            elif stack is standard:
                state = 'standard'
            elif data == standard.audio[m]:
                state = 'shared_clone'
            elif rate in (11025,22050):
                state = 'rc'
            else:
                state = 'distinct_pcm'
            rule, donor = select_take(text, slot if stack is delta else 4)
            row = dict(slot=slot, media=m, native=text, before=state, sha256=digest,
                       category=rule, after=state, rate=rate)
            if samples is not None:
                row['rms'] = float((samples@samples/len(samples))**.5)
            audit.append(row)
            if donor is None or state not in ('native','shared_clone','placeholder','quiet'):
                continue
            if rule == 'pickup' and donor == 338647079:
                donor = (965979552,31826015,338647079,710300897)[m % 4]
            if rule == 'vehicle_request' and data == delta.audio[174928212]:
                row['after'] = 'retain_specific_walker'
                continue
            if rule in ('pin','item_ping','fortifications') and donor == 461584948 and m % 2:
                donor = 387143961
            if donor not in rendered:
                hz, x = g.wem(delta.audio[donor],0x10001)
                rendered[donor] = g.render(x,hz)
            data = rendered[donor]
            g.require(len(data)-64 <= 2.8*96000, 'Overlong RC line')
            who = CHARACTERS[owners[donor]]
            if owners[donor]==4 and int.from_bytes(delta.audio[donor][24:28],'little') >= 44100:
                who = 'Boss/Clone'
            row.update(after=who, donor=donor)
            changes[m] = data, dict(persona=who, category=rule, text=DONORS[donor],
                sourceMedia=donor, source=sha(delta.audio[donor]), dsp='preserve')
        stack.stage(changes, audit, dict(donorPins=delta.pins, comparisonPins=standard.pins))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--out', type=Path)
    mode.add_argument('--r47', action='store_true')
    args = parser.parse_args()
    try:
        if args.r47:
            build_r47()
        else:
            build(args.out)
        return 0
    except (OSError, ValueError, KeyError, StopIteration, struct.error) as exc:
        print(f'Voice fill failed: {exc}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
