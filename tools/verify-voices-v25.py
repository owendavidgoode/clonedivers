#!/usr/bin/env python3
"""Shared r47/r65 archive I/O and standalone verification of Track 7 overlays."""
from __future__ import annotations

import hashlib
import importlib
import json
import math
import struct
import sys
from collections import Counter, defaultdict
from functools import cache
from pathlib import Path

import numpy as np
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]
QA = Path(r'C:\Users\goode\Clonedivers-QA')
OUT = QA / 'v25-work/staging/track7-voices'
MODS = QA / 'qa/r22-24/HellForge/mods'
LIB = Path(r'C:\Users\goode\OneDrive\Desktop\clonedivers\dist\empire-voices-2026-11-01')
CACHE = Path(r'D:\Clonedivers-HellForge-cache\exports')
RB = importlib.import_module('rebase-player-audio')
RC, V = RB.RC, RB.V
AU = importlib.import_module('verify-wwise-audibility')
SLIM = importlib.import_module('slim-archive-preflight')
BANK, STREAM = RB.BANK, RB.STREAM
SEAF = AU.murmur64('content/audio/us/Mission_SEAF_VO')
EFFORT = AU.murmur64('content/audio/Mission_SEAF_Exertions')
STANDARD = AU.murmur64('content/audio/Helldiver_Standard_VO')
AUDIO_FINAL = Path(r'D:\ClaudeWork\swarm-packs\audio-final-03')
MODES = {'empire': ('empire-r65', 'empire_v2', 1052),
         'commandos': ('clones-r47', 'clones_v2/commandos', 48),
         'clonedivers': ('clones-r47', 'clones_v2/clonedivers', 48)}
MUTES = {'08e93e3bd7aa7c957364cff348fa2d9794abcefd675d708adacb0fa61288a698',
         '9b6d28aa742ab8f39a0048e09b36a4b79a1039e2ffaa5d0b9ee739cf88d51bcc'}


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read(path: Path) -> dict:
    return json.loads(path.read_text(encoding='utf-8-sig'))


def save(path: Path, data: object) -> None:
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + '\n', encoding='utf8')


PEAK_SHA = 'fb74397451aa5e43eb414c7b41124a6ce33149ed78dfe6c52fb65e4bbc402999'


@cache
def decoded_peaks() -> dict:
    data = (AUDIO_FINAL / 'wem_peaks_cache.json').read_bytes()
    require(sha(data)==PEAK_SHA, 'Decoded peak cache drift')
    return json.loads(data)


@cache
def targets() -> dict:
    data = (LIB / 'mapping/v2/current-native-targets.json').read_bytes()
    require(sha(data) == 'bd04530f770e87d1212b7f948e733196d0b0e4c0eee61eec0d2ddbbcb2c56056', 'Target map drift')
    return {t['mediaId']: t for t in json.loads(data)['targets'] if t['bankFamily'] == 'player_spoken'}


def stream(m: int, bid: int) -> tuple[int, int]:
    prefix = 'content/audio/' if bid in (EFFORT, STANDARD) else 'content/audio/us/'
    return AU.murmur64(prefix+str(m)), STREAM


def pcm(samples: np.ndarray) -> bytes:
    raw = np.rint(samples * 32768).clip(-32767, 32767).astype('<i2').tobytes()
    return (struct.pack('<4sI8sIHHIIHHHHI', b'RIFF', len(raw)+56, b'WAVEfmt ', 24,
                        0xfffe, 1, 48000, 96000, 2, 16, 6, 0, 0x4101)
            + struct.pack('<4sII4sI', b'JUNK', 4, 0, b'data', len(raw)) + raw)


def wem(data: bytes, plugin: int) -> tuple[int, np.ndarray | None]:
    require(data[:4] == b'RIFF' and data[8:12] == b'WAVE' and
            int.from_bytes(data[4:8], 'little') == len(data)-8, 'Invalid RIFF size')
    chunks = {}
    pos = 12
    while pos < len(data):
        tag, n = struct.unpack_from('<4sI', data, pos)
        pos += 8
        require(tag not in chunks and pos+n <= len(data), 'Bad RIFF chunk')
        chunks[tag] = data[pos:pos+n]
        pos += n + (n % 2)
    fmt, raw = chunks[b'fmt '], chunks[b'data']
    codec, channels, rate, byte_rate, align, bits = struct.unpack_from('<HHIIHH', fmt)
    require(raw and rate and channels, 'Empty media')
    if codec == 0xffff:
        require(plugin == 0x40001 and len(fmt) == 66, 'Vorbis mismatch')
        frames = struct.unpack_from('<I', fmt, 24)[0]
        pos = struct.unpack_from('<I', fmt, 44)[0]
        require(frames > 0 and 0 < pos < len(raw), 'Invalid Vorbis setup')
        while pos < len(raw):
            n = struct.unpack_from('<H', raw, pos)[0]
            pos += n+2
            require(n and pos <= len(raw), 'Truncated Vorbis packet')
        return rate, None
    require(plugin == 0x10001 and codec in (1, 0xfffe), 'PCM mismatch')
    require(bits == 16 and align == channels*2 and byte_rate == rate*align and
            len(raw) % align == 0 and channels == 1, 'Invalid voice PCM format')
    return rate, np.frombuffer(raw, '<i2').astype(float)/32768


@cache
def meter():
    wheel = LIB / 'analysis-tools/pyloudnorm-0.2.0-py3-none-any.whl'
    require(sha(wheel.read_bytes()) == '9bb69afb904f59d007a7f9ba3d75d16fb8aeef35c44d6df822a9f192d69cf13f',
            'Loudness wheel drift')
    sys.path.insert(0, str(wheel))
    return importlib.import_module('pyloudnorm').Meter(48000, filter_class='DeMan')


def loudness(x: np.ndarray) -> float:
    return float(meter().integrated_loudness(np.pad(x, (0, max(0, 19200-len(x))))))


def render(x: np.ndarray, rate: int, dsp: str = 'preserve') -> bytes:
    require(len(x) >= rate*0.12 and np.max(abs(x)) > .01, 'Silent or short source')
    if rate != 48000:
        x = signal.resample_poly(x, 48000, rate)
    if dsp != 'preserve':
        helmet = dsp == 'stormtrooper_helmet_comm'
        require(helmet or dsp == 'orbital_comm', 'Unknown filter')
        band = [310, 3450] if helmet else [250, 3950]
        x = signal.sosfiltfilt(signal.butter(4, band, 'bandpass', fs=48000, output='sos'), x)
        if helmet:
            x += .35 * signal.lfilter(*signal.iirpeak(1850, 1.6, fs=48000), x)
        scale = (3 if helmet else 3.2)*np.sqrt(np.mean(x*x))
        x = np.tanh((1.55 if helmet else 1.3)*x/scale)
    for _ in range(6):
        level = loudness(x)
        require(math.isfinite(level), 'Silent recording')
        x = x * 10**((-19-level)/20)
        if np.max(abs(x)) <= .96:
            return pcm(x)
        x = .95*np.tanh(x/.95)
    raise ValueError('Unstable normalization')


def objects(hirc: bytes):
    pos = 4
    for _ in range(struct.unpack_from('<I', hirc)[0]):
        kind, size, identity = struct.unpack_from('<BII', hirc, pos)
        end = pos+5+size
        require(size >= 4 and end <= len(hirc), 'Truncated HIRC')
        yield kind, identity, hirc[pos+9:end]
        pos = end
    require(pos == len(hirc), 'HIRC count')


def routes(bank: bytes, bid: int = 0) -> tuple[dict, int, int]:
    chunks = RB.chunks(bank)
    AU.R.check_media_ranges(chunks)
    embedded = RB.media(chunks)
    events, sounds = 0, {}
    actions, direct = {}, defaultdict(list)
    for kind, identity, data in objects(chunks[b'HIRC']):
        if kind == 2:
            plugin, mode, media = struct.unpack_from('<IBI', data)
            require(len(data) >= 18 and (mode == 2 or bid == STANDARD and mode in (0,1)), 'Voice mode')
            if mode != 2:
                require(media in embedded and len(embedded[media]) == struct.unpack_from('<I', data, 13)[0],
                        'Missing or truncated embedded media')
            sounds[identity] = (media, plugin)
        elif kind == 3:
            actions[identity] = struct.unpack_from('<I', data, 2)[0]
        elif kind == 4:
            events += 1
            require(len(data) == 1+4*data[0], 'Unexpected event layout')
            for action, in struct.iter_unpack('<I', data[1:]):
                direct[action].append(identity)
    if bid == STANDARD:
        require(len(embedded) == 336, 'Standard DIDX count')
    else:
        require(not embedded and not chunks.get(b'DATA'), 'Unexpected DIDX in stream-only voice bank')
    result = {}
    for sound, (media, plugin) in sounds.items():
        row = result.setdefault(media, dict(plugin=plugin, sounds=[], events=[]))
        require(plugin == row['plugin'], 'Shared codec conflict')
        row['sounds'].append(sound)
    for action, ids in direct.items():
        sound = actions.get(action)
        if sound in sounds:
            result[sounds[sound][0]]['events'].extend(ids)
    return result, events, len(sounds)


def rebase(bank: bytes, changed: set[int]) -> bytes:
    sounds = RB.sounds(RB.chunks(bank)[b'HIRC'])
    convert = {m for m in changed if struct.unpack_from('<I', sounds[m][1])[0] == 0x40001}
    return bank[:16] + RC.patch_bank(bank[16:], convert)[0]


def output(mode: str) -> Path:
    _, folder, patch = MODES[mode]
    return OUT / folder / f'{RC.ARCHIVE}.patch_{patch}'


def source(mode: str, number: int) -> tuple[bytes, dict, dict]:
    pack = read(ROOT / f'Clonedivers/Resources/hellforge-{MODES[mode][0]}.json')['pack']
    name = f'{RC.ARCHIVE}.patch_{number}'
    files = {r['name']: r for r in pack['files'] if 'full' in r.get('textureProfiles',['full']) and mode in r['modes'] and r['name'] in (name, name+'.stream')}
    paths = sorted(MODS.glob(('empire-*' if mode=='empire' else 'commandos-*')+'/'+name))
    if mode == 'clonedivers' and number == 32:
        paths = sorted(CACHE.glob('*/'+name))
    for path in paths:
        main = path.read_bytes()
        if mode == 'clonedivers' and number == 32 and len(main) == 989792:
            main = recover(main, next(MODS.glob('commandos-*/'+name)).read_bytes())
        if sha(main) != files[name]['sha256']:
            continue
        audio = Path(str(path)+'.stream').read_bytes()
        if sha(audio) != files[name+'.stream']['sha256']:
            continue
        entries = RC.archive_entries(main)
        resources = {}
        for key, row in entries.items():
            if key[1] == STREAM or key[1] == BANK and key[0] in {*RC.BANK_IDS.values(), SEAF, EFFORT, STANDARD}:
                blobs = main[row[2]:row[2]+row[7]], audio[row[3]:row[3]+row[8]], b''
                require(list(map(len, blobs)) == row[7:10], 'Source bounds')
                resources[key] = V.Resource(row, blobs, name)
        return main[:72], resources, {k:r['sha256'] for k,r in files.items()}
    raise FileNotFoundError(f'No manifest-matched {mode} {name}')


class Stack:
    def __init__(self, mode: str) -> None:
        self.mode = mode
        self.pins, self.resources, self.banks, self.audio = {}, {}, {}, {}
        for number in ([*range(1000,1035)] if mode == 'empire' else [32, 42]):
            self.head, resources, pins = source(mode, number)
            self.resources.update(resources)
            self.pins.update(pins)
        for bid in [*RC.BANK_IDS.values()] + ([SEAF, EFFORT, STANDARD] if mode == 'empire' else []):
            bank = self.resources[bid, BANK].payloads[0]
            self.banks[bid] = bank
            rows = routes(bank,bid)[0]
            if bid == STANDARD:
                require(sha(bank)=='fa02d76b5af1f17f68ce3de6b7c127eb4fdcc7cde5e04e05da068eb5f4754b8c',
                        'Standard voice drift')
                chunks = RB.chunks(bank)
                embedded = RB.media(chunks)
                sounds = RB.sounds(chunks[b'HIRC'])
                for m in embedded.keys()-sounds.keys():
                    wem(embedded[m],0x40001)
                for m,(_,contract) in sounds.items():
                    if contract[4]==0:
                        self.audio[m] = embedded[m]
                    elif contract[4]==1:
                        require(self.resources[stream(m,bid)].payloads[1].startswith(embedded[m]),
                                'Prefetch prefix mismatch')
            require(len(rows) == {SEAF:2040, EFFORT:640, STANDARD:645}.get(bid,785), 'Unexpected coverage')
            for m, row in rows.items():
                if bid == STANDARD and sounds[m][1][4]==0:
                    continue
                meta, data, _ = self.resources[stream(m,bid)].payloads
                require(len(meta)==12 and int.from_bytes(meta[8:], 'little') == len(data), 'Stream header')
                require(m not in self.audio, 'Cross-bank media collision')
                self.audio[m] = data
                if bid not in (SEAF, EFFORT, STANDARD):
                    require(targets()[m]['bankId'] == f'{bid:016x}', 'Bank mismatch')

    def stage(self, changes: dict, audit: list, evidence: dict) -> None:
        path = output(self.mode)
        result, captions = {}, []
        for bid, bank in self.banks.items():
            rows = routes(bank,bid)[0]
            selected = changes.keys() & rows.keys()
            require(selected, f'Empty bank {bid:x}')
            edited = rebase(bank, selected)
            result[bid, BANK] = V.Resource(self.resources[bid, BANK].row.copy(), (edited,b'',b''), 'v25')
            for m in sorted(selected):
                data, info = changes[m]
                original = self.resources[stream(m,bid)]
                row = original.row.copy()
                row[8] = len(data)
                header = original.payloads[0][:8] + struct.pack('<I', len(data))
                result[stream(m,bid)] = V.Resource(row, (header,data,b''), 'v25')
                captions.append(dict(bank=f'{bid:016x}', media=m, events=rows[m]['events'],
                                     sounds=rows[m]['sounds'], stream=f'{stream(m,bid)[0]:016x}',
                                     startMs=0, endMs=math.ceil((len(data)-64)/96),
                                     sha256=sha(data), beforeSha256=sha(self.audio[m]), **info))
        require(len(captions)==len(changes), 'Unknown targets')
        files = V.write_bundle(path, self.head, result)
        save(path.parent/'subtitle_updates.json', captions)
        save(path.parent/'audit.json', dict(mode=self.mode, pins=self.pins, files=files,
                                           evidence=evidence, rows=audit))
        print(self.mode, len(changes), Counter(x['persona'] for x in captions), flush=True)



def recover(old: bytes, cmd: bytes) -> bytes:
    """Reconstruct the r47 standard directory using its older voice rows and current intro.

    The caller requires an exact match to the shipped main and stream hashes.
    """
    result = bytearray(cmd)
    rows = RC.archive_entries(old)
    for k,r in RC.archive_entries(cmd).items():
        before = rows[k]
        if k[1] == STREAM:
            r[3],r[8] = before[3],before[8]
            result[r[2]:r[2]+12] = old[before[2]:before[2]+12]
        else:
            r[3] = before[3]
            if k[0] in RC.BANK_IDS.values():
                result[r[2]:r[2]+r[7]] = old[before[2]:before[2]+before[7]]
        RC.ENTRY.pack_into(result,168+80*r[12],*r)
    return bytes(result)


def distribution(values: list[float]) -> dict:
    return dict(zip(('min','p05','median','p95','max'),
                    np.percentile(values,[0,5,50,95,100]).round(6).tolist()))


def measure(waveform: np.ndarray, rate: int) -> dict:
    require(rate==48000 and len(waveform)>=5760, 'Short replacement')
    rms = float(np.sqrt(np.mean(waveform**2)))
    require(rms > .001 and max(abs(waveform)) < 1, 'Silent or clipped replacement')
    level = loudness(waveform)
    require(abs(level+19) <= .1, 'LUFS out of tolerance')
    return dict(rmsDbfs=20*math.log10(rms), lufs=level, frames=len(waveform))


def check_sources(stack: Stack, audit: dict, lines: dict) -> dict:
    """Re-render each unique donor to catch truncation, wrong takes and stale captions."""
    rows = {r['media']:r for r in audit['rows']}
    require(len(rows)==len(audit['rows']) and rows.keys()==stack.audio.keys(), 'Incomplete audit')
    rendered = {}
    proof = {}
    if stack.mode=='empire':
        builder = importlib.import_module('build-empire-voices-v25')
        catalog = read(LIB/'library/catalog.json')['records']
        allowed = {p['candidateNativeSlot']:p for p in
                   read(LIB/'voice-choice-plan.json')['fourConsistentCombatPersonaCandidates']}
        native = {t['mediaId']:t for t in read(LIB/'mapping/v2/current-native-targets.json')['targets']
                  if t['bankFamily']=='player_nonverbal_shared'}
        cast = {i:text for group in builder.CAST.values() for i,text in group.items()}
        require({m for m,r in rows.items() if r['decision'] not in ('retain','timing')}==lines.keys(),
                'Empire selection differs')
        for m,line in lines.items():
            index = line['sourceIndex']
            record = catalog[index]
            src = record['sources'][0]
            bid = int(line['bank'],16)
            require(record['id']==line['source'] and not record['audio']['digitalSilence']
                    and src['persona']==line['persona'] and rows[m]['decision']==line['category'],
                    'Source mismatch')
            if bid==STANDARD or m in targets():
                target = native[m] if bid==STANDARD else targets()[m]
                candidate = allowed[target['voiceSlot']]
                require(line['persona']==candidate['sourcePersona'] and record['id'] in candidate['canonicalIds'],
                        'Player persona drift')
                if bid==STANDARD:
                    require(line['slot']==target['voiceSlot'] and line['group']==target['authorGroup'],
                            'Player effort group drift')
                else:
                    require(record['audio']['durationSeconds']<=rows[m]['budget'], 'Overlong player cue')
            if bid in (STANDARD,EFFORT):
                groups = builder.PLAYER_EFFORT if bid==STANDARD else builder.SEAF_EFFORT
                kind = groups[line['group']]
                require(line['category']=='effort_'+kind and
                        src['contexts'][0].rsplit('_',2)[0][7:] in builder.EFFORTS[kind], 'Wrong effort type')
                expected = builder.effort_caption(kind)
            else:
                expected = cast.get(index) or src['subtitle'].strip()
            require(expected==line['text'], f'Wrong Empire caption {m}')
            if index not in rendered:
                require(sha(Path(record['canonical']['path']).read_bytes())==record['canonical']['sha256'],
                        'Donor hash drift')
                rendered[index] = sha(render(*builder.samples(record),line['dsp']))
            require(rendered[index]==line['sha256'], 'Rendered Empire media differs')
        require(len(rendered)==audit['evidence']['distinctRecordings'], 'Incorrect source count')
        proof['corpusPercent'] = round(100*len(rendered)/len(catalog),3)
    else:
        fill = importlib.import_module('build-voice-fill')
        donor = stack if stack.mode=='commandos' else Stack('commandos')
        peaks = decoded_peaks()
        require(audit['evidence']['peakCacheSha256']==PEAK_SHA, 'Peak evidence drift')
        require({m for m,r in rows.items() if 'donor' in r}==lines.keys(), 'RC selection differs')
        for m,row in rows.items():
            digest = sha(stack.audio[m])
            require(row['sha256']==digest and row['decodedPeak']==peaks[digest], 'RC baseline drift')
            require(peaks[digest]>2 or m in lines, 'Unfilled quiet RC line')
        for m,line in lines.items():
            i = line['sourceMedia']
            require(i==rows[m]['donor'] and line['source']==sha(donor.audio[i]) and
                    line['text']==fill.DONORS[i] and line['category']==rows[m]['category'] and
                    line['persona']==rows[m]['after'] and line['dsp']=='preserve', 'RC donor or caption drift')
            slot = targets()[i]['voiceSlot']
            require(slot==4 or stack.mode=='commandos' and slot==targets()[m]['voiceSlot'], 'Wrong RC slot')
            if i not in rendered:
                rate,x = wem(donor.audio[i],0x10001)
                rendered[i] = sha(render(x,rate))
            require(rendered[i]==line['sha256'], 'Rendered RC media differs')
        proof.update(peakRows=len(rows), quietBaselineFilled=sum(r['decodedPeak']<=2 for r in rows.values()),
                     retainedPeakMin=min(r['decodedPeak'] for m,r in rows.items() if m not in lines))
    proof['reproducedStreams'] = len(lines)
    return proof


def verify(mode: str) -> dict:
    path = output(mode)
    audit = read(path.parent/'audit.json')
    captions = read(path.parent/'subtitle_updates.json')
    lines = {r['media']:r for r in captions}
    require(len(lines)==len(captions) and lines, 'Missing or duplicate subtitles')
    blobs = tuple(Path(str(path)+s).read_bytes() for s in V.SUFFIXES)
    SLIM.validate_directory(blobs[0], len(blobs[0]), (len(blobs[1]),len(blobs[2])))
    files = {path.name+s:sha(data) for s,data in zip(V.SUFFIXES,blobs)}
    require(files == {x['name']:x['sha256'] for x in audit['files']}, 'Archive hash mismatch')
    result = V.read_bundle(blobs, mode)
    stack = Stack(mode)
    require(stack.pins == audit['pins'], 'Source drift')
    banks, seen, checks = [], set(), {}
    for bid, original in stack.banks.items():
        bank = result[bid,BANK].payloads[0]
        rows, events, count = routes(bank,bid)
        old_rows = routes(original,bid)[0]
        embedded = RB.media(RB.chunks(bank))
        selected = lines.keys() & rows.keys()
        require(selected and bank == rebase(original, selected), 'Non-codec bank edit')
        values, changed_events, codecs = [], set(), Counter()
        edits = 0
        for m, route in rows.items():
            if old_rows[m]['plugin'] != route['plugin']:
                require(m in selected and old_rows[m]['plugin']==0x40001 and
                        route['plugin']==0x10001, 'Unplanned codec conversion')
                edits += len(route['sounds'])
            require(route['events']==old_rows[m]['events'] and route['sounds']==old_rows[m]['sounds'],
                    'Event routing changed')
            key = stream(m,bid)
            if m in embedded:
                require(m not in selected, 'Changed an embedded or prefetched Sound')
                if key not in stack.resources:
                    rate, samples = wem(embedded[m], route['plugin'])
                    require(samples is not None and np.max(abs(samples))>.01, 'Silent embedded media')
                    codecs['PCM'] += 1
                    continue
            resource = result[key] if m in selected else stack.resources[key]
            header, data, gpu = resource.payloads
            require(header==stack.resources[key].payloads[0][:8]+struct.pack('<I',len(data)) and not gpu,
                    f'Stream header mismatch {m}')
            rate, samples = wem(data, route['plugin'])
            codecs['PCM' if samples is not None else 'Vorbis'] += 1
            if samples is None:
                require(m not in selected and sha(data)==targets()[m]['nativeWemSha256'],
                        f'Unverified Vorbis {m}')
                continue
            require(len(samples) and np.max(abs(samples))>.01, f'Quiet PCM {m}')
            if m not in selected:
                continue
            line = lines[m]
            seen.add(m)
            digest = sha(data)
            require(digest == line['sha256'] and digest != line['beforeSha256'] and
                    line['beforeSha256']==sha(stack.audio[m]), f'Unexpected payload {m}')
            require(line['stream']==f'{key[0]:016x}' and line['bank']==f'{bid:016x}' and
                    line['events']==route['events'] and line['sounds']==route['sounds'] and
                    route['events'] and line['text'].strip() and line['startMs']==0 and
                    line['endMs']==math.ceil(len(samples)/48), f'Caption route mismatch {m}')
            if digest not in checks:
                checks[digest] = measure(samples,rate)
            values.append(checks[digest])
            changed_events.update(route['events'])
        banks.append(dict(bank=f'{bid:016x}', distinctRecordings=len({lines[m]['source'] for m in selected}), role={SEAF:'Mission_SEAF_VO',EFFORT:'Mission_SEAF_Exertions',STANDARD:'Helldiver_Standard_VO'}.get(
            bid, 'slot '+str(next((i for i,k in RC.BANK_IDS.items() if k==bid),0))),
            sha256=sha(bank), events=events, sounds=count, streams=len(rows)-(bid==STANDARD), embedded=len(embedded),
            codecs=codecs, codecEdits=edits, changedEvents=len(changed_events), replaced=len(selected),
            personas=Counter(lines[m]['persona'] for m in sorted(selected)),
            rmsDbfs=distribution([x['rmsDbfs'] for x in values]), lufs=distribution([x['lufs'] for x in values])))
    require(seen==lines.keys() and len(result)==len(seen)+len(banks), 'Orphan resources')
    for name in ['audit.json','subtitle_updates.json']:
        files[name]=sha((path.parent/name).read_bytes())
    audit_rows = audit['rows']
    proof = check_sources(stack,audit,lines)
    if mode=='empire':
        proof.update(verifiedSources=audit['evidence']['verifiedSources'],
                     **audit['evidence']['sourceFamilies'])
        proof['uniquePurgeEfforts'] = sum(n for role,n in audit['evidence']['seafEffortPersonas'].items()
                                          if role.startswith('Purge Trooper'))
        files['source-subtitles.json'] = sha((path.parent/'source-subtitles.json').read_bytes())
    else:
        proof['correctedMismatches'] = audit['evidence']['correctedMismatches']
    return dict(mode=mode, path=str(path), inputs=stack.pins, files=files, banks=banks,
                replaced=len(lines), distinctAudio=len(checks), proof=proof,
                dsp=Counter(r['dsp'] for r in captions),
                personas=Counter(r['persona'] for r in captions),
                categories=Counter(r['category'] for r in captions),
                before=Counter(r['before'] for r in audit_rows if 'before' in r),
                after=Counter(r['after'] for r in audit_rows if 'after' in r),
                evidence=audit['evidence'], measurements=checks)


def main() -> None:
    report = OUT/'VOICE-VERIFICATION-REPORT-V2'
    status = dict(status='FAILED', tier='static checks only', modes=[])
    try:
        for mode in MODES:
            status['modes'].append(verify(mode))
        status.update(status='PASS', slimPreflight='PASS', codecMismatches=0, missingMedia=0, silentReplacements=0,
                      truncatedReplacements=0, loudnessTarget=-19, toleranceLU=.1,
                      notes=['Full r65 and mode-specific r47 voice stacks. Standard VO retains 72 prefetch prefixes, 1 embedded sound and 263 unreferenced DIDX rows.',
                             'Every replacement decoded as PCM and compared with a fresh render from its donor.',
                             'Retained Vorbis checked by packet bounds and SHA-256. RC peaks use a pinned decode cache.',
                             'SEAF intent is inferred from r65 mixer groups and sampled dialogue. Localization still needs playtesting.',
                             'The four player IDs refer to Fallen Order personas. The seal does not establish a Death Trooper identity.',
                             'Current ship and radio dialogue retained. Only matching command barks were used in SEAF.',
                             'Caption times are relative to stream start. Sidecars require localization integration.',
                             'Standard Clones and Commandos are mutually exclusive. Load only the matching delta after the pinned release.',
                             'RC classification uses shared winner hashes, pinned placeholders and source sample rates. It does not establish actors.',
                             'No in-game, final mix, performer identity or runtime caption verification.'])
    except Exception as error:
        status['error'] = str(error)
        raise
    finally:
        save(report.with_suffix('.json'), status)
        md = ['# Track 7 voice verification V2', '', status['status']+' — '+status['tier'], '']
        if 'error' in status:
            md.append(status['error'])
        else:
            md += ['Zero codec mismatches, missing media, silent or truncated replacements.',
                   'Replacements target −19 LUFS within 0.1 LU. Measurements use BS.1770 DeMan filters.',
                   'Audio under 400 ms is zero-padded to one metering block.', '', *status['notes']]
        md += ['', '## Offline reproduction', '',
               'Run from the assigned worktree with the pinned source archives present.',
               'Set TEMP, TMP and TMPDIR to the staging `_tmp` directory.',
               '', '```powershell',
               *['uv run --offline --no-project --python 3.13 python tools/'+job for job in
                 ('build-empire-voices-v25.py','build-voice-fill.py --r47','test-voices-v25.py','verify-voices-v25.py')],
               '```']
        for item in status['modes']:
            md += ['', '## '+item['mode'], '', str(item['replaced'])+' replacements from '+
                   str(item['distinctAudio'])+' unique rendered recordings.', '', '\x60'+item['path']+'\x60','',
                   '|Bank|Role|Events|Sounds|PCM|Vorbis|DIDX|Changed events|Replaced|Distinct sources|RMS dBFS min / median / max|LUFS min / median / max|Bank SHA-256|',
                   '|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|---|---|']
            for b in item['banks']:
                fields = [b['bank'], b['role'], b['events'], b['sounds'], b['codecs']['PCM'],
                          b['codecs']['Vorbis'], b['embedded'], b['changedEvents'], b['replaced'], b['distinctRecordings']]
                for unit in ('rmsDbfs','lufs'):
                    fields.append(' / '.join(f'{b[unit][key]:.4f}' for key in ('min','median','max')))
                md.append('|'.join(map(str, ['',*fields,b['sha256'],''])))
            for key in ['proof','personas','dsp','categories','before','after','files','inputs']:
                if item[key]:
                    md += ['', '### '+key.capitalize(), '']
                    md.extend(f'- {k}  \x60{v}\x60' for k,v in item[key].items())
        report.with_suffix('.md').write_text('\n'.join(md)+'\n', encoding='utf8')
    print(status['status'],report)


if __name__ == '__main__':
    main()
