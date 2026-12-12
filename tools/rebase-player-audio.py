#!/usr/bin/env python3
"""Stage current-game sound banks while retaining replacement audio samples.

Keeps current event/routing/property bytes, preserves custom embedded media and
CAkSound.uSourceID remaps via hd2-bank-rebase, enforces non-silent donor
precedence so silent mute WEMs from later donor archives never overwrite audible
custom Star Wars WEMs from earlier donors, and heals collateral mute damage.
Does not install or publish.
"""
from __future__ import annotations

import argparse
from collections.abc import Callable, Sequence
import copy
import importlib.util
import json
import logging
import re
import struct
import sys
import zipfile
from pathlib import Path
from types import ModuleType
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
BANK = 0x535A7BD3E650D799
DEP = 0xAF32095C82F2B070
STREAM = 0x504B55235D21440E
LOG = logging.getLogger(__name__)


def module(name: str, path: Path) -> ModuleType:
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec is not None and spec.loader is not None
    result = importlib.util.module_from_spec(spec)
    sys.modules[name] = result
    spec.loader.exec_module(result)
    return result


V = module('audio_archive', ROOT / 'tools/build-player-visuals.py')
RC = module('rc_bank', ROOT / 'tools/build-rc-voices.py')


def _bank_rebase_module() -> ModuleType:
    if 'hd2-bank-rebase' in sys.modules:
        return sys.modules['hd2-bank-rebase']
    return module('hd2-bank-rebase', ROOT / 'tools/hd2-bank-rebase.py')


def chunks(bank: bytes) -> dict[bytes, bytes]:
    if bank[16:20] != b'BKHD' or struct.unpack_from('<I', bank, 4)[0] != len(bank) - 16:
        raise ValueError('Invalid bank wrapper')
    result = {}
    position = 16
    while position < len(bank):
        tag, size = struct.unpack_from('<4sI', bank, position)
        end = position + 8 + size
        if tag in result or end > len(bank):
            raise ValueError('Duplicate or truncated bank chunk')
        result[tag] = bank[position + 8 : end]
        position = end
    if position != len(bank) or struct.unpack_from('<I', result[b'BKHD'])[0] ^ 0x9211BCAC != 154:
        raise ValueError('Unsupported bank version')
    return result


def sounds(hirc: bytes) -> dict[int, tuple[int, bytes]]:
    result = {}
    position = 4
    for _ in range(struct.unpack_from('<I', hirc)[0]):
        kind, size, identity = struct.unpack_from('<BII', hirc, position)
        end = position + 5 + size
        if size < 4 or end > len(hirc):
            raise ValueError('Truncated hierarchy object')
        if kind == 2:
            payload = hirc[position + 9 : end]
            media_id = struct.unpack_from('<I', payload, 5)[0]
            # Multiple Sounds may share media; their source settings must agree.
            if media_id in result and result[media_id][1][:18] != payload[:18]:
                raise ValueError(f'Inconsistent shared media source: {media_id}')
            result[media_id] = identity, payload
        position = end
    if position != len(hirc):
        raise ValueError('Hierarchy count mismatch')
    return result


def media(chunks_: dict[bytes, bytes]) -> dict[int, bytes]:
    result = {}
    if b'DIDX' not in chunks_:
        return result
    for identity, offset, size in struct.iter_unpack('<III', chunks_[b'DIDX']):
        payload_bytes = chunks_[b'DATA'][offset : offset + size]
        if len(payload_bytes) != size or (identity in result and result[identity] != payload_bytes):
            raise ValueError(f'Invalid or conflicting media index: {identity}')
        result[identity] = payload_bytes
    return result


def merge_donor_media_maps(
    donor_media_list: Sequence[dict[int, bytes]],
    stock_media: dict[int, bytes],
    *,
    silent_media_detector: Callable[[bytes], bool] | set[str] | frozenset[str] | dict[str, int] | None = None,
    prefer_later_audible: bool = False,
) -> dict[int, bytes]:
    """Merge multiple donor DIDX media maps without ever letting silent/stock WEMs overwrite audible custom WEMs.

    Priority tiers per media_id:
      2 = Audible custom WEM (wem != stock_wem and not is_silent_wem(wem))
      1 = Intentional silent mute WEM (wem != stock_wem and is_silent_wem(wem))
      0 = Stock vanilla WEM (wem == stock_wem)
    A higher-tier WEM always wins over a lower-tier WEM regardless of donor order.
    Within the same tier, earlier donors win by default unless prefer_later_audible=True.
    """
    hbr = _bank_rebase_module()
    merged_media: dict[int, bytes] = {}
    merged_tier: dict[int, int] = {}

    for d_map in donor_media_list:
        for mid, wem in d_map.items():
            stock_w = stock_media.get(mid)
            if stock_w is not None and wem == stock_w:
                tier = 0
            elif hbr.is_silent_wem(wem, silent_media_detector):
                tier = 1
            else:
                tier = 2

            prev_tier = merged_tier.get(mid, -1)
            if tier > prev_tier or (tier == prev_tier and prefer_later_audible):
                merged_media[mid] = wem
                merged_tier[mid] = tier

    return merged_media


def synthesize_composite_donor_bank(
    donors: Sequence[bytes],
    current: bytes,
    *,
    silent_media_detector: Callable[[bytes], bool] | set[str] | frozenset[str] | dict[str, int] | None = None,
    prefer_later_audible: bool = False,
) -> bytes:
    """Combine an ordered sequence of donor banks into a single composite donor bank honoring non-silent precedence.

    Preserves the highest-tier custom WEM for every DIDX media_id AND every HIRC
    CAkSound (by sound_id `oid`, including custom uSourceID remaps), so silent or
    stock WEMs in one donor never clobber audible custom Star Wars WEMs in another.
    """
    if not donors:
        return current
    if len(donors) == 1:
        return donors[0]

    hbr = _bank_rebase_module()
    cur_chunks = chunks(current)
    stock_media = media(cur_chunks)
    cur_graph = hbr.parse_hirc_v154(cur_chunks.get(b'HIRC', bytes(4)))

    donor_parsed = []
    donor_media_list = []
    for raw in donors:
        d_ch = chunks(raw)
        d_m = media(d_ch)
        d_g = hbr.parse_hirc_v154(d_ch.get(b'HIRC', bytes(4)))
        donor_parsed.append((d_ch, d_m, d_g))
        donor_media_list.append(d_m)

    comp_media = merge_donor_media_maps(
        donor_media_list,
        stock_media,
        silent_media_detector=silent_media_detector,
        prefer_later_audible=prefer_later_audible,
    )

    # Start from donors[0]'s HIRC (or current's HIRC if donors[0] lacks HIRC) and upgrade CAkSound nodes
    # whenever a secondary donor has a higher-tier (audible custom > mute > vanilla) sound for that oid!
    base_ch, _, base_g = donor_parsed[0]
    if b'HIRC' in base_ch and base_g['sounds_by_oid']:
        comp_hirc = bytearray(base_ch[b'HIRC'])
        target_g = base_g
    elif b'HIRC' in cur_chunks:
        comp_hirc = bytearray(cur_chunks[b'HIRC'])
        target_g = cur_graph
    else:
        comp_hirc = bytearray()
        target_g = base_g

    def _sound_tier(s_info: dict[str, int], d_m: dict[int, bytes], oid: int) -> tuple[int, bytes | None, int]:
        if s_info['stype'] != 0 or (s_info['plugin'] & 0xF) != 1:
            return -1, None, s_info['src_id']
        ek = s_info['cache_id'] if (s_info['cache_id'] != 0 and s_info['cache_id'] in d_m) else s_info['src_id']
        if ek not in d_m:
            return -1, None, ek
        w = d_m[ek]
        cur_s = cur_graph['sounds_by_oid'].get(oid)
        cur_ek = (
            (cur_s['cache_id'] if (cur_s['cache_id'] != 0 and cur_s['cache_id'] in stock_media) else cur_s['src_id'])
            if cur_s
            else ek
        )
        stk_w = stock_media.get(cur_ek)
        if stk_w is not None and w == stk_w:
            return 0, w, ek
        if hbr.is_silent_wem(w, silent_media_detector):
            return 1, w, ek
        return 2, w, ek

    if comp_hirc:
        for oid, t_s in target_g['sounds_by_oid'].items():
            best_tier = -1
            best_src = t_s['src_id']
            best_key = best_src
            for _, d_m, d_g in donor_parsed:
                cand_s = d_g['sounds_by_oid'].get(oid)
                if cand_s is None:
                    continue
                tier, _, ek = _sound_tier(cand_s, d_m, oid)
                if tier > best_tier or (tier == best_tier and tier >= 0 and prefer_later_audible):
                    best_tier = tier
                    best_src = cand_s['src_id']
                    best_key = ek
            if best_tier >= 1:
                # Another sound can share this DIDX key. Preserve the global
                # media winner even when this sound only had muted donors.
                best_wem = comp_media[best_key]
                at = t_s['offset']
                plg = hbr.wem_plugin_for_payload(best_wem)
                struct.pack_into('<I', comp_hirc, at + 9, plg)
                comp_hirc[at + 13] = 0
                struct.pack_into('<III', comp_hirc, at + 14, best_src, best_key, len(best_wem))

    out_chunks = dict(base_ch)
    if comp_hirc:
        out_chunks[b'HIRC'] = bytes(comp_hirc)
    if comp_media:
        didx, data_buf = bytearray(), bytearray()
        for mid, w in comp_media.items():
            data_buf.extend(bytes(-len(data_buf) % 16))
            didx.extend(struct.pack('<III', mid, len(data_buf), len(w)))
            data_buf.extend(w)
        out_chunks[b'DIDX'] = bytes(didx)
        out_chunks[b'DATA'] = bytes(data_buf)

    body = b''.join(struct.pack('<4sI', tag, len(p)) + p for tag, p in out_chunks.items())
    wrapper = bytearray(donors[0][:16])
    struct.pack_into('<I', wrapper, 4, len(body))
    return bytes(wrapper) + body


def rebase_multi_donor_bank(
    donors: Sequence[bytes],
    current: bytes,
    *,
    stream_pcm_media: set[int] | None = None,
    silent_media_detector: Callable[[bytes], bool] | set[str] | frozenset[str] | dict[str, int] | None = None,
    extra_old_banks: list[bytes] | None = None,
    prefer_later_audible: bool = False,
) -> tuple[bytes, dict[int, bytes], dict[str, Any]]:
    """Merge multiple donor banks with non-silent audible precedence and rebase onto Build 25480438."""
    hbr = _bank_rebase_module()
    composite = synthesize_composite_donor_bank(
        donors,
        current,
        silent_media_detector=silent_media_detector,
        prefer_later_audible=prefer_later_audible,
    )
    all_extras = list(extra_old_banks or []) + list(donors[1:])
    return hbr.rebase_bank(
        sys.modules[__name__],
        composite,
        current,
        stream_pcm_media=stream_pcm_media,
        silent_media_detector=silent_media_detector,
        extra_old_banks=all_extras if all_extras else None,
    )


def rebase(old: bytes, current: bytes) -> tuple[bytes, dict[int, bytes], dict[str, Any]]:
    hbr = _bank_rebase_module()
    result, external, proof = hbr.rebase_bank(sys.modules[__name__], old, current)
    old_chunks, current_chunks, check = chunks(old), chunks(current), chunks(result)
    old_media, current_media, new_media = media(old_chunks), media(current_chunks), media(check)
    report = {
        'currentSha256': V.sha(current),
        'oldSha256': V.sha(old),
        'rebasedSha256': V.sha(result),
        'hircSha256': V.sha(check.get(b'HIRC', b'')),
        'currentHierarchyPreserved': proof['currentHierarchyPreservedExceptDeclaredSourceMetadata'],
        'oldEmbeddedSamplesRetained': len(old_media.keys() & new_media.keys()),
        'newEmbeddedSamplesPreserved': len(new_media.keys() - old_media.keys()),
        'changedEmbeddedSamples': sum(new_media.get(key) != current_media.get(key) for key in new_media),
        'embeddedMovedToStream': sorted(external),
        'obsoleteMediaNotCarried': proof['obsoleteOldMedia'],
        'remappedSoundsRestored': proof['remappedSoundsRestored'],
        'collateralMutedSoundsHealed': proof['collateralMutedSoundsHealed'],
    }
    return result, external, report


def payload(resource: Any, data: bytes) -> Any:
    result = copy.deepcopy(resource)
    result.payloads = (data, b'', b'')
    result.row[7:10] = [len(data), 0, 0]
    return result


def write_json(path: Path, value: object) -> None:
    path.write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def build(current_index: Path, output: Path) -> None:
    if output.exists():
        raise ValueError('Choose a fresh output directory')
    output.mkdir(parents=True)
    index = json.loads(current_index.read_text(encoding='utf-8'))
    current = {int(key, 16): ROOT / path for key, path in index.items()}
    ownership = json.loads((ROOT / 'build-inputs/r8/deploy-report.json').read_text(encoding='utf-8'))
    reports, bundles, generic_banks = [], [], {}
    donor_history_by_bank: dict[int, list[bytes]] = {}
    sys.path.insert(0, str(ROOT / 'dist/rc-upgrade/hd2-audio-modder'))
    from util import murmur64_hash
    selections = [
        ('PEW-PEW Republic', None),
        ('Full Clone Voice Conversion', None),
        ('RiqCrow - Republic cruiser + LAAT audio', {0x0914072dbec9d227}),
        ('RiqCrow - Probe droid Guard Dog', {0xd1549e61c0ba6864}),
        ('AT-TE exosuits + LAAT/c', {0x9f67023d6191941c}),
    ]
    for label, selected_banks in selections:
        archive_path = ROOT / 'dist/mods' / f'recovered - {label.replace("/", "_")}.zip'
        archive_sha = V.sha(archive_path.read_bytes())
        with zipfile.ZipFile(archive_path) as archive:
            for name in archive.namelist():
                if not re.search(r'\.patch_\d+$', name):
                    continue
                main_bytes = archive.read(name)
                entries = RC.archive_entries(main_bytes)
                if selected_banks is not None and not any(key[1] == BANK and key[0] in selected_banks for key in entries):
                    continue
                folder = Path(name).parent.as_posix()
                folder = '' if folder == '.' else folder
                owners = [row for row in ownership if row['mod'] == label and row['folder'] == folder]
                if len(owners) != 1:
                    raise ValueError(f'Ownership ambiguity: {name}')
                target_name = owners[0]['file']
                data, original = V.read_zip_bundle(archive, name)
                resources = copy.deepcopy(original)
                for key, resource in original.items():
                    if key[1] != BANK or (selected_banks is not None and key[0] not in selected_banks):
                        continue
                    current_path = current[key[0]]
                    cur_bytes = current_path.read_bytes()
                    prior_donors = donor_history_by_bank.setdefault(key[0], [])
                    # Later audible donors override earlier audible donors, while silent mutes NEVER overwrite earlier audible custom WEMs!
                    rebased, external, proof = rebase_multi_donor_bank(
                        [*prior_donors, resource.payloads[0]],
                        cur_bytes,
                        prefer_later_audible=True,
                    )
                    prior_donors.append(resource.payloads[0])
                    resources[key] = payload(resource, rebased)
                    dep_key = key[0], DEP
                    dep_path = current_path.with_name(current_path.name.replace('.wwise_bank.main', '.wwise_dep.main'))
                    resources[dep_key] = payload(resources[dep_key], dep_path.read_bytes())
                    is_us = '/us/' in current_path.as_posix()
                    prefix = 'content/audio/us/' if is_us else 'content/audio/'
                    for identity, audio_bytes in external.items():
                        stream_id = murmur64_hash(f'{prefix}{identity}'.encode())
                        stream_key = stream_id, STREAM
                        template = next(value for item, value in original.items() if item[1] == STREAM)
                        replacement = copy.deepcopy(template)
                        replacement.row[:2] = stream_key
                        replacement.row[7:10] = [12, len(audio_bytes), 0]
                        replacement.payloads = (
                            bytes.fromhex('D82F767800000000') + struct.pack('<I', len(audio_bytes)),
                            audio_bytes,
                            b'',
                        )
                        resources[stream_key] = replacement
                    reports.append(
                        {
                            'bank': f'{key[0]:016x}',
                            'name': current_path.stem,
                            'mod': label,
                            'patch': target_name,
                            'currentSha256': V.sha(cur_bytes),
                            'oldSha256': V.sha(resource.payloads[0]),
                            'rebasedSha256': V.sha(rebased),
                            'remappedSoundsRestored': proof['remappedSoundsRestored'],
                            'collateralMutedSoundsHealed': proof['collateralMutedSoundsHealed'],
                        }
                    )
                    if label == 'Full Clone Voice Conversion':
                        generic_banks[key] = resources[key]
                        generic_banks[dep_key] = resources[dep_key]
                for key, resource in original.items():
                    if key[1] not in (BANK, DEP) and resources[key].payloads != resource.payloads:
                        raise ValueError(f'Unrelated resource modified: {name}/{key}')
                files = V.write_bundle(output / 'base' / target_name, data[0], resources)
                bundles.append({'name': target_name, 'source': name, 'sourceZipSha256': archive_sha, 'files': files})
    expansion = ROOT / 'dist/rc-voice-expansion-2026-09-23/patch/9ba626afa44a3aa3.patch_0'
    data = tuple(
        expansion.with_name(expansion.name + suffix).read_bytes()
        if expansion.with_name(expansion.name + suffix).exists()
        else b''
        for suffix in V.SUFFIXES
    )
    original = V.read_bundle(data, str(expansion))
    resources = copy.deepcopy(original)
    mapping_path = ROOT / 'dist/rc-voice-expansion-2026-09-23/mapping.json'
    mapping = json.loads(mapping_path.read_text(encoding='utf-8'))
    rc_reports = []
    for slot in mapping['slots']:
        identity = RC.BANK_IDS[int(slot['slot'])]
        key = identity, BANK
        current_bank = generic_banks[key].payloads[0]
        targets = {int(row['hd2_media_id']) for row in slot['rows']}
        edited, changes = RC.patch_bank(current_bank[16:], targets)
        resources[key] = payload(generic_banks[key], current_bank[:16] + edited)
        resources[identity, DEP] = generic_banks[identity, DEP]
        rc_reports.append(
            {
                'character': slot['character'],
                'mediaCount': len(targets),
                'changes': changes,
                'currentBankSha256': V.sha(current_bank),
                'editedBankSha256': V.sha(resources[key].payloads[0]),
            }
        )
    if any(resources[key].payloads != value.payloads for key, value in original.items() if key[1] == STREAM):
        raise ValueError('RC recording payload changed')
    rc_files = V.write_bundle(output / 'rc/9ba626afa44a3aa3.patch_0', data[0], resources)
    write_json(
        output / 'report.json',
        {
            'gameBuild': '25480438',
            'runtimeTested': False,
            'published': False,
            'banks': reports,
            'bundles': bundles,
            'rc': rc_reports,
            'rcFiles': rc_files,
            'mappingSha256': V.sha(mapping_path.read_bytes()),
            'samplePolicy': 'Non-silent donor precedence + sound_id uSourceID remap preservation + collateral silence healing.',
        },
    )
    LOG.info('Rebased %s source banks in %s bundles plus all 4 Delta banks; RC samples unchanged.', len(reports), len(bundles))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--current-index', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format='%(message)s')
    try:
        build(args.current_index, args.out)
        return 0
    except (OSError, ValueError, KeyError, struct.error):
        LOG.exception('Audio rebase failed')
        return 1


if __name__ == '__main__':
    sys.exit(main())
