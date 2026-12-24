#!/usr/bin/env python3
"""Prepare the private Lua archive and verify the Chaos Invasions ZIP artifact."""
from __future__ import annotations

import argparse
from collections.abc import Sequence
import hashlib
import json
import logging
from pathlib import Path
import re
import struct
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
VERSION = '0.5.105'
ZIP = ROOT / f'dist/chaos-invasions-{VERSION}.zip'
REFERENCE = ROOT.parent / 'heavy-seaf-presence'
ROW = struct.Struct('<7Q6I')
LUA_TYPE = 0xa14e8dfa2cd117e2
ARCHIVE = '9ba626afa44a3aa3.patch_910'


def pin(path: Path) -> dict[str, object]:
    return {'path': str(path), 'bytes': path.stat().st_size,
            'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}


def save(path: Path, value: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(path.suffix + '.partial')
    temp.write_text(json.dumps(value, indent=2, ensure_ascii=True) + '\n', encoding='utf-8')
    temp.replace(path)


def resource_hash(name: str) -> int:
    """Stingray MurmurHash64A, seed zero; checked against the base addon identity."""
    data = name.encode('utf-8')
    mask, multiplier, shift = (1 << 64) - 1, 0xc6a4a7935bd1e995, 47
    value = len(data) * multiplier & mask
    end = len(data) // 8 * 8
    for offset in range(0, end, 8):
        part = int.from_bytes(data[offset:offset + 8], 'little') * multiplier & mask
        part ^= part >> shift
        part = part * multiplier & mask
        value = (value ^ part) * multiplier & mask
    if end < len(data):
        value = (value ^ int.from_bytes(data[end:], 'little')) * multiplier & mask
    value ^= value >> shift
    value = value * multiplier & mask
    return value ^ (value >> shift)


def verify_hsp_template(template: bytes) -> int:
    """Validate base Heavy SEAF Lua identity across 1-row or multi-row (e.g. 3x3) archives."""
    if len(template) < 72:
        raise ValueError('Truncated Heavy SEAF archive header')
    magic, num_types, num_files = struct.unpack_from('<3I', template)
    dir_start = 72 + 32 * num_types
    dir_end = dir_start + 80 * num_files
    if magic != 0xf0000011 or num_types < 1 or num_files < 1 or dir_end > len(template):
        raise ValueError('Changed Heavy SEAF archive framing')
    expected_lua = resource_hash('mods/kohl/heavy_seaf_presence')
    lua_rows = []
    for idx in range(num_files):
        row = ROW.unpack_from(template, dir_start + 80 * idx)
        if row[1] == LUA_TYPE:
            if row[2] < dir_end or row[2] + row[7] > len(template):
                raise ValueError('Out-of-bounds Heavy SEAF Lua resource')
            old = template[row[2]:row[2] + row[7]]
            if len(old) < 8 or struct.unpack_from('<2I', old) != (len(old) - 8, 2):
                raise ValueError('Expected source-text Lua resource framing')
            lua_rows.append(row[0])
    if expected_lua not in lua_rows:
        raise ValueError('Base addon path/hash contract changed')
    return expected_lua


def build_single_lua_archive(resource: int, source: bytes) -> bytes:
    """Construct the standalone 192-byte-header single-Lua 0xF0000011 archive directly."""
    payload = struct.pack('<2I', len(source), 2) + source
    head = bytearray(192)
    struct.pack_into('<3I', head, 0, 0xf0000011, 1, 1)
    struct.pack_into('<2Q4I', head, 72, 0, LUA_TYPE, 1, 0, 16, 16)
    ROW.pack_into(head, 104, resource, LUA_TYPE, 192, 0, 0, 0, 0, len(payload), 0, 0, 16, 16, 0)
    raw = head + payload
    raw += bytes(-len(raw) % 16)
    struct.pack_into('<Q', raw, 32, len(raw))
    return bytes(raw)


def prepare() -> None:
    """Build the standalone single-Lua source archive for Chaos Invasions."""
    hsp_path = REFERENCE / 'data/9ba626afa44a3aa3.patch_900'
    template_lua = (
        verify_hsp_template(hsp_path.read_bytes())
        if hsp_path.is_file()
        else resource_hash('mods/kohl/heavy_seaf_presence')
    )
    resource = resource_hash('mods/clonedivers/chaos_invasions')
    if resource == template_lua:
        raise ValueError('Chaos Invasions Lua resource collides with Heavy SEAF')
    source = (ROOT / 'src/menu_bridge.lua').read_bytes()
    raw = build_single_lua_archive(resource, source)
    data = ROOT / 'data'
    data.mkdir(exist_ok=True)
    (data / ARCHIVE).write_bytes(raw)
    for suffix in ('.stream', '.gpu_resources'):
        (data / (ARCHIVE + suffix)).write_bytes(b'')
    save(ROOT / 'build/chaos-source-evidence.json', {
        'build': '25480438',
        'sdk': 20,
        'version': VERSION,
        'lua_resource': f'{resource:016x}',
        'lua_source_exact': True,
        'template_lua_resource': f'{template_lua:016x}',
    })
    print(f'Prepared unique Lua archive {ARCHIVE} ({len(raw)} bytes)')


def verify() -> None:
    if not ZIP.is_file():
        raise ValueError(f'Missing package ZIP: {ZIP}')
    count = 0
    shared_dir = ROOT.parent / 'shared'
    with zipfile.ZipFile(ZIP) as archive:
        files = [name for name in archive.namelist() if not name.endswith('/')]
        for name in files:
            relative = Path(name).relative_to('chaos-invasions')
            source = (
                shared_dir / relative.name
                if relative in (Path('src/clonedivers_host_options.h'), Path('src/clonedivers_em_layout.h'))
                else (ROOT / relative)
            )
            if not source.is_file() or archive.read(name) != source.read_bytes():
                raise ValueError(f'ZIP source mismatch: {name}')
            count += 1
        for required in ('hellforge-mod.json', 'options.ini', 'src/chaos_invasions.c',
                         'src/policy.h', 'src/chaos_bug_breach.h', 'src/chaos_carbon_abi.h',
                         'src/air_visual.h', 'src/chaos_wound_pool_guard.h',
                         'src/chaos_enemy_cache_guard.h', 'src/ultrakill_d12.h',
                         'src/d12_native_slot.h', 'src/clonedivers_host_options.h',
                         'src/clonedivers_em_layout.h', 'data/' + ARCHIVE, 'src/menu_bridge.lua',
                         'CREDITS.md'):
            if 'chaos-invasions/' + required not in files:
                raise ValueError(f'Missing artifact member {required}')

    manifest = json.loads((ROOT / 'hellforge-mod.json').read_text(encoding='utf-8'))
    if (manifest.get('id') != 'clonedivers.chaos-invasions' or
            manifest.get('name') != 'Chaos Invasions' or
            manifest.get('version') != VERSION or
            manifest.get('gameplay') is not True or
            manifest.get('code') != {'dll': 'chaos_invasions.dll', 'sdk': 20, 'game': '25480438'}):
        raise ValueError(f'Invalid hellforge-mod.json metadata: {manifest}')
    count += 1

    policy_src = (ROOT / 'src/policy.h').read_text(encoding='utf-8')
    m_ver = re.search(r'^\s*#\s*define\s+CHAOS_MOD_VERSION\s+"([^"]+)"', policy_src, re.MULTILINE)
    if not m_ver or m_ver.group(1) != manifest['version']:
        raise ValueError(
            f'CHAOS_MOD_VERSION mismatch: policy.h={m_ver.group(1) if m_ver else None} vs manifest={manifest["version"]}'
        )
    c_src = (ROOT / 'src/chaos_invasions.c').read_text(encoding='utf-8')
    if ('SetStatusOnce("Chaos Invasions " CHAOS_MOD_VERSION " ready")' not in c_src or
            '"CHAOS_INIT: version=" CHAOS_MOD_VERSION ' not in c_src or
            re.search(r'CHAOS_INIT:\s*version=0\.', c_src)):
        raise ValueError('chaos_invasions.c must emit CHAOS_MOD_VERSION in SetStatusOnce and CHAOS_INIT')
    lua_src = (ROOT / 'src/menu_bridge.lua').read_text(encoding='utf-8')
    if 'PILLAR_UNITS' in lua_src or 'spawn_stratagem_pillar' in lua_src:
        raise ValueError('menu_bridge.lua must not contain legacy fake cylinder pillar spawners')
    count += 2

    opts = (ROOT / 'options.ini').read_text(encoding='utf-8')
    for expected in ('enabled=1', 'cooldown_seconds=150', 'landing_grace_seconds=45',
                     'total_cap=12', 'faction_cap=6', 'squad_size=4', 'mission_budget=36',
                     'droid_weight=100', 'squid_weight=80', 'bug_weight=100'):
        if expected not in opts.splitlines():
            raise ValueError(f'Missing default in options.ini: {expected}')
    count += 1

    raw = (ROOT / 'data' / ARCHIVE).read_bytes()
    row = ROW.unpack_from(raw, 104)
    payload = raw[row[2]:row[2] + row[7]]
    if row[0] != resource_hash('mods/clonedivers/chaos_invasions'):
        raise ValueError('Lua path hash mismatch')
    if payload[8:] != (ROOT / 'src/menu_bridge.lua').read_bytes():
        raise ValueError('Lua source differs from packaged archive')
    if struct.unpack_from('<2I', payload) != (len(payload) - 8, 2):
        raise ValueError('Invalid Lua source wrapper')
    if raw != build_single_lua_archive(row[0], payload[8:]):
        raise ValueError('Direct single-Lua archive builder differs from packaged patch_910')

    # Prove prepare()/verify_hsp_template() succeeds against W1 3-type/3-row (0xF0000011, 3, 3) patch_900
    hsp_lua_hash = resource_hash('mods/kohl/heavy_seaf_presence')
    synth_lua = struct.pack('<2I', 11, 2) + b'return nil\n'
    synth_dir_off = 72 + 32 * 3
    synth_data_off = synth_dir_off + 80 * 3
    synth_900 = bytearray(synth_data_off + len(synth_lua) + 32)
    struct.pack_into('<3I', synth_900, 0, 0xf0000011, 3, 3)
    ROW.pack_into(synth_900, synth_dir_off + 0, 0x28569b6c8c641298, 0xad9c6d9ed1e5e77a, synth_data_off + len(synth_lua), 0, 0, 0, 0, 16, 0, 0, 16, 16, 0)
    ROW.pack_into(synth_900, synth_dir_off + 80, hsp_lua_hash, LUA_TYPE, synth_data_off, 0, 0, 0, 0, len(synth_lua), 0, 0, 16, 16, 0)
    ROW.pack_into(synth_900, synth_dir_off + 160, 0xbd55d16f66321399, 0x1111222233334444, synth_data_off + len(synth_lua) + 16, 0, 0, 0, 0, 16, 0, 0, 16, 16, 0)
    synth_900[synth_data_off:synth_data_off + len(synth_lua)] = synth_lua
    if verify_hsp_template(bytes(synth_900)) != hsp_lua_hash:
        raise ValueError('Failed 3-row patch_900 compatibility verification')
    bad_meta = bytearray(184)
    struct.pack_into('<3I', bad_meta, 0, 0xf0000011, 1, 1)
    struct.pack_into('<2I', bad_meta, 48, 128, 2)
    ROW.pack_into(bad_meta, 104, hsp_lua_hash, LUA_TYPE, 48, 0, 0, 0, 0, 136, 0, 0, 16, 16, 0)
    try:
        verify_hsp_template(bytes(bad_meta))
    except ValueError:
        pass
    else:
        raise ValueError('Metadata-overlapping Lua offset was not rejected')
    count += 6

    save(ROOT / 'build/chaos-delivery-verification.json', {
        'passed': True,
        'checks': count,
        'zip': pin(ZIP),
        'dll': pin(ROOT / 'chaos_invasions.dll'),
        'source_members_exact': files,
        'lua_exact': True,
    })
    print(f'PASS {count} delivery verification checks on {ZIP.name}')


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('prepare', 'verify'))
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.INFO, format='%(levelname)s: %(message)s')
    try:
        prepare() if args.command == 'prepare' else verify()
        return 0
    except KeyboardInterrupt:
        return 130
    except (OSError, ValueError, zipfile.BadZipFile):
        logging.exception('Offline delivery failed')
        return 1


if __name__ == '__main__':
    sys.exit(main())
