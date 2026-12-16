"""Build an isolated FRV repulsorlift-loop candidate from the current native bank.

Original procedural audio, not a claimed film recording. Only the twelve
embedded propulsion loops are replaced. Horn, skids, voices, impacts and weapon
audio remain byte-identical. Startup/shutdown and live playback need separate QA.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import sys
import wave

import numpy as np

NATIVE_SHA = '08c06c943f52aa1c956027ebaab22ed0c5fc3602a201426a2622ed5c4b495954'
WWAV_SHA = 'ec4feb6168f5b120b09cf7b83eafe1b484c00f09ac565a832ff3e1f03dc34be7'
DEFAULT_NATIVE_DATA = Path('D:/HellForge/game/data')
SUPPORTED_BUNDLES_SHA = '6e3a4e8c89be8d376f34b8118fafe3048756b96b7bdf3f3110306193b7b0945f'
# Audited CAkSound Loop properties, descending from the vehicle_rpm /
# vehicle_throttle layer containers. The horn (716697306) and skid loop
# (1049131206), and all random/sequence collision sounds, are excluded.
PROPULSION = (40899660, 69661906, 173207359, 263624954, 377817490, 447860390,
              547043200, 594529375, 692967122, 863724401, 962564955, 1040024704)


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def chunks(bank: bytes) -> dict[bytes, bytes]:
    if len(bank) < 24 or bank[16:20] != b'BKHD' or struct.unpack_from('<I', bank, 4)[0] != len(bank)-16:
        raise ValueError('Invalid game bank wrapper')
    result = {}
    at = 16
    while at < len(bank):
        tag, size = struct.unpack_from('<4sI', bank, at)
        end = at+8+size
        if tag in result or end > len(bank):
            raise ValueError('Duplicate or truncated bank chunk')
        result[tag] = bank[at+8:end]
        at = end
    return result


def embedded(parts: dict[bytes, bytes]) -> dict[int, bytes]:
    result = {}
    for identity, start, size in struct.iter_unpack('<III', parts[b'DIDX']):
        data = parts[b'DATA'][start:start+size]
        if len(data) != size or identity in result:
            raise ValueError('Invalid embedded media index')
        result[identity] = data
    return result


V25_BANKS = {"ae848130b9238e6013a5b37e7e2c6013b3666bfc468cdec28113f39725b1061b",
             "f842efa0b32af8c17c00cbd1bf6e932583d233a87e6f756ce8116992a77e9cfa"}
START = (944246381, 502508924)
STOP = (614745747, 489003809)


def replace(bank: bytes, replacements: dict[int, bytes], *, v25: bool = False) -> tuple[bytes, list[dict]]:
    allowed = V25_BANKS if v25 else {NATIVE_SHA}
    expected = PROPULSION + START + STOP if v25 else PROPULSION
    if sha(bank) not in allowed or set(replacements) != set(expected):
        raise ValueError('Expected the pinned native bank and exact propulsion set')
    parts = chunks(bank)
    old = embedded(parts)
    if not set(replacements) <= old.keys():
        raise ValueError('A propulsion sample is absent')
    media = old | replacements
    index, data = bytearray(), bytearray()
    for identity, sample in media.items():
        data.extend(bytes(-len(data) % 16))
        index.extend(struct.pack('<III', identity, len(data), len(sample)))
        data.extend(sample)
    hierarchy = bytearray(parts[b'HIRC'])
    at, changes, seen = 4, [], set()
    for _ in range(struct.unpack_from('<I', hierarchy)[0]):
        kind, size, identity = struct.unpack_from('<BII', hierarchy, at)
        if size < 4 or at+5+size > len(hierarchy):
            raise ValueError('Invalid hierarchy object')
        if kind == 2:
            codec, stream, source = struct.unpack_from('<IBI', hierarchy, at+9)
            if source in replacements:
                if (codec, stream) != (0x40001, 0):
                    raise ValueError('Propulsion source is not embedded Vorbis')
                seen.add(source)
                for offset, value in ((at+9, 0x10001), (at+22, len(replacements[source]))):
                    changes.append({'sound': identity, 'source': source, 'offset': offset,
                                    'before': struct.unpack_from('<I', hierarchy, offset)[0], 'after': value})
                    struct.pack_into('<I', hierarchy, offset, value)
        at += size+5
    if at != len(hierarchy) or seen != set(replacements):
        raise ValueError('Hierarchy source/count mismatch')
    restored = bytearray(hierarchy)
    for edit in changes:
        struct.pack_into('<I', restored, edit['offset'], edit['before'])
    if restored != parts[b'HIRC']:
        raise ValueError('Unrelated routing or property changed')
    new = parts | {b'DIDX': bytes(index), b'DATA': bytes(data), b'HIRC': bytes(hierarchy)}
    body = b''.join(struct.pack('<4sI', tag, len(value))+value for tag, value in new.items())
    wrapper = bytearray(bank[:16]); struct.pack_into('<I', wrapper, 4, len(body))
    output = bytes(wrapper)+body
    verified = embedded(chunks(output))
    if verified != media or any(verified[k] != v for k, v in old.items() if k not in replacements):
        raise ValueError('Unrelated audio changed during serialization')
    return output, changes


def synthesize(path: Path, variant: int) -> dict:
    """Eight-second periodic FM hum: no engine exhaust or combustion samples."""
    rate, seconds = 24000, 8
    t = np.arange(rate*seconds, dtype=np.float64)/rate
    phase = variant*np.pi/6
    # Frequencies and modulators complete integral cycles across the boundary.
    base = 55+variant*4
    wobble = .24*np.sin(2*np.pi*1.25*t+phase)
    body = np.sin(2*np.pi*base*t+wobble)
    body += .32*np.sin(2*np.pi*base*2*t+1.1*np.sin(2*np.pi*3*t+phase))
    body += .18*np.sin(2*np.pi*(base*4+11)*t+.7*np.sin(2*np.pi*18*t))
    body += .10*np.sin(2*np.pi*(420+variant*31)*t+2*np.sin(2*np.pi*6*t+phase))
    body *= .94+.06*np.sin(2*np.pi*.5*t)
    body *= .095/np.sqrt(np.mean(body*body))
    samples = np.round(np.clip(body, -.8, .8)*32767).astype('<i2')
    with wave.open(str(path), 'wb') as stream:
        stream.setparams((1, 2, rate, len(samples), 'NONE', 'not compressed'))
        stream.writeframes(samples.tobytes())
    return {'sampleRate': rate, 'frames': len(samples), 'rms': float(np.sqrt(np.mean(body*body))),
            'peak': float(np.max(np.abs(body))), 'seamDelta': abs(int(samples[-1])-int(samples[0]))}


def package(candidate: Path, native_data: Path = DEFAULT_NATIVE_DATA) -> list[dict]:
    """Wrap the edited bank with its untouched current-build dependency record."""
    # The shared builder's moving Steam default is not this candidate's source.
    # Validate before loading it or creating/writing any bundle files.
    with (native_data/'bundles.nxa').open('rb') as source:
        catalogue_sha = hashlib.file_digest(source, 'sha256').hexdigest()
    if catalogue_sha != SUPPORTED_BUNDLES_SHA:
        raise ValueError(f'Unsupported FRV native catalogue: {catalogue_sha}')
    import build_clones_r26 as native
    visuals = native._load_tool_module('frv_visuals', 'build-player-visuals.py')
    builder = native.ClonesR26Builder(steam_data=native_data)
    identity, bank_type, dep_type = 0x7eddc17721735229, 0x535a7bd3e650d799, 0xaf32095c82f2b070
    resources, header = {}, None
    for resource_type in (bank_type, dep_type):
        key = (identity, resource_type)
        label = f'{identity:016x}.{resource_type:016x}'
        parts = builder.stock_parts(key)
        if parts is None:
            raise ValueError(f'Missing current-build FRV resource {label}')
        if resource_type == bank_type:
            if sha(parts[0]) != NATIVE_SHA:
                raise ValueError('Installed native bank differs from pinned input')
            parts = ((candidate/'7eddc17721735229.wwise_bank.main').read_bytes(), *parts[1:])
        for source in builder.nat_idx.get(label, []) + builder.full_idx.get(label, []):
            toc = builder._archive_toc(source['archive'])
            if key in toc:
                row = list(toc[key]); row[7:10] = list(map(len, parts))
                resources[key] = visuals.Resource(row, parts, source['archive'])
                header = builder.native.read(source['archive'], 0, 72)
                break
        if key not in resources:
            raise ValueError(f'Missing archive record {label}')
    return visuals.write_bundle(candidate/'bundle/9ba626afa44a3aa3.patch_1048', header, resources)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--native-bank', type=Path, required=True)
    parser.add_argument('--wwav', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    bank = args.native_bank.read_bytes()
    if sha(bank) != NATIVE_SHA or sha(args.wwav.read_bytes()) != WWAV_SHA:
        raise ValueError('Input/tool pin mismatch')
    if args.out.exists():
        raise ValueError('Use a new candidate directory')
    args.out.mkdir(parents=True)
    spec = importlib.util.spec_from_file_location('frv_wwav', args.wwav)
    converter = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = converter; spec.loader.exec_module(converter)
    replacements, samples = {}, []
    for variant, identity in enumerate(PROPULSION):
        wav, wem = args.out/f'{identity}.wav', args.out/f'{identity}.wem'
        info = synthesize(wav, variant)
        converter.convert(str(wav), str(wem), codec='pcm', quiet=True)
        replacements[identity] = wem.read_bytes()
        samples.append({'id': identity, 'wavSha256': sha(wav.read_bytes()),
                        'wemSha256': sha(replacements[identity]), **info})
    output, edits = replace(bank, replacements)
    (args.out/'7eddc17721735229.wwise_bank.main').write_bytes(output)
    report = {'nativeSha256': NATIVE_SHA, 'outputSha256': sha(output), 'size': len(output),
              'samples': samples, 'hircEdits': edits, 'unchangedSamples': len(embedded(chunks(bank)))-len(samples),
              'provenance': 'Original procedural repulsorlift synthesis; not a film recording',
              'wwavCommit': '340aa3535109612cd0b9552e1355fbd836363735', 'wwavSha256': WWAV_SHA,
              'routing': 'Native events, stops, loops, RPM/throttle curves and spatial settings preserved',
              'runtimeAccepted': False, 'remaining': ['startup/shutdown classification', 'live FRV audio sweep']}
    (args.out/'report.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
    print(json.dumps({k: report[k] for k in ('outputSha256', 'size', 'unchangedSamples', 'runtimeAccepted')}))


if __name__ == '__main__':
    main()
