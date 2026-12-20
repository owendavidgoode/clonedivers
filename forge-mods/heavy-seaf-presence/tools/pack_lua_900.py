#!/usr/bin/env python3
"""Build the Lua bridge, private Republic bolt and vanilla package extension offline."""
from __future__ import annotations

import argparse
import ctypes
import hashlib
import os
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'data/9ba626afa44a3aa3.patch_900'
LUA_SRC = ROOT / 'src/menu_bridge.lua'
TYPE = struct.Struct('<QQQII')
ROW = struct.Struct('<7Q6I')
LUA_TYPE = 0xa14e8dfa2cd117e2
PARTICLES = 0xa8193123526fad64
SAI_PACKAGE = 0x28569b6c8c641298, 0xad9c6d9ed1e5e77a
EWEB_LOADOUT = 0x68e80476c1c602f5


def resource_hash(name: str) -> int:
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


LUA = resource_hash('mods/kohl/heavy_seaf_presence'), LUA_TYPE
REPUBLIC = resource_hash('content/clonedivers/seaf/laat/republic_green_bolt'), PARTICLES


def fixture(name: str, size: int, digest: str) -> bytearray:
    data = bytearray(Path(__file__).with_name(name).read_bytes())
    if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f'Changed template {name}')
    return data


def republic_particle() -> bytes:
    # Clones r52 patch_14. The two curves use different blues and resident materials.
    data = fixture('laat_clones.particles', 4320, 'd4004a31cb208aef507d3858104f9a1717957538c2013c97261332af16138870')
    for start, material, blue in ((1688, 0x910d04198ffa572a, (15, 111, 255)),
                                  (3552, 0x6d07a67b2581fe8a, (20, 114, 255))):
        if struct.unpack_from('<Q', data, start - 808)[0] != material:
            raise ValueError('Unexpected Clones material')
        for offset in range(start, start + 120, 12):
            if struct.unpack_from('<3f', data, offset) != blue:
                raise ValueError('Unexpected Clones color curve')
            struct.pack_into('<3f', data, offset, 15.3, 255, 20.4)
    return bytes(data)


def extended_package() -> bytes:
    # Heavy stages after Empire. Extend the stock SAI, leaving the E-Web loadout intact.
    data = fixture('sai_vanilla.package', 752, 'ed049d218ff2c7d0e6d1ae874166abb5299470415ef8927d75628cbcd945d053')
    version, _, count, _ = struct.unpack_from('<4I', data)
    entries = list(struct.iter_unpack('<QQ', data[16:]))
    if version != 1 or count != 46 or len(entries) != count or REPUBLIC[::-1] in entries:
        raise ValueError('Unexpected vanilla SAI package')
    struct.pack_into('<I', data, 8, count + 1)
    # Packages use (type, id), the opposite of the archive directory.
    entries = sorted(entries + [REPUBLIC[::-1]])
    return bytes(data[:16]) + b''.join(struct.pack('<QQ', *entry) for entry in entries)


def build_archive(resources: dict) -> bytes:
    # Same main-only layout as empire_port.write_archive, one row per type.
    keys = sorted(resources, key=lambda key: key[1])
    raw = bytearray(72)
    struct.pack_into('<3I', raw, 0, 0xf0000011, len(keys), len(keys))
    for _, kind in keys:
        raw += TYPE.pack(0, kind, 1, 16, 64)
    directory = len(raw)
    start = (directory + ROW.size * len(keys) + 8 + 255) // 256 * 256
    raw += bytes(start - directory)
    for i, key in enumerate(keys):
        payload = resources[key]
        raw += bytes(-len(raw) % 16)
        ROW.pack_into(raw, directory + ROW.size * i, *key, len(raw), 0, 0, 0, 0, len(payload), 0, 0, 16, 64, i)
        raw += payload
    return bytes(raw)


def verify_archive(raw: bytes, resources: dict) -> None:
    if struct.unpack_from('<3I', raw) != (0xf0000011, 3, 3) or any(raw[12:72]) or any(raw[408:512]):
        raise ValueError('Invalid patch_900 header or directory padding')
    end = 512
    for i, key in enumerate((LUA, REPUBLIC, SAI_PACKAGE)):
        entry = TYPE.unpack_from(raw, 72 + i * 32)
        row = ROW.unpack_from(raw, 168 + i * 80)
        offset, length = row[2], row[7]
        if row[0] == EWEB_LOADOUT:
            raise ValueError('patch_900 must not override the Empire E-Web loadout')
        data = raw[offset:offset+length]
        if (entry != (0, key[1], 1, 16, 64) or row[:2] != key or any(row[3:7])
                or row[8:] != (0, 0, 16, 64, i) or offset != (end + 15) // 16 * 16
                or any(raw[end:offset]) or length != len(resources[key])
                or data != resources[key]):
            raise ValueError(f'Invalid patch_900 directory or payload at row {i}')
        if key == SAI_PACKAGE:
            entries = list(struct.iter_unpack('<QQ', data[16:]))
            if (length != 768 or struct.unpack_from('<I4xI', data) != (1, 47)
                    or entries != sorted(entries) or entries.count(REPUBLIC[::-1]) != 1):
                raise ValueError('Invalid ordering or Republic bolt in extended SAI package')
        elif key == REPUBLIC:
            if key != (0xbd55d16f66321399, 0xa8193123526fad64) or length != 4320:
                raise ValueError('Unexpected Republic particle')
            for start, material in ((1688, 0x910d04198ffa572a), (3552, 0x6d07a67b2581fe8a)):
                if (struct.unpack_from('<Q', data, start - 808)[0] != material
                        or data[start:start+120] != struct.pack('<3f', 15.3, 255, 20.4) * 10):
                    raise ValueError('Changed Clones material or Republic color curve')
        end = offset + length
    if len(raw) != end:
        raise ValueError('Unexpected archive length')


def verify_lua(source_bytes: bytes, lua_dll: str) -> None:
    lib = ctypes.CDLL(lua_dll)
    lib.luaL_newstate.restype = ctypes.c_void_p
    lib.luaL_openlibs.argtypes = [ctypes.c_void_p]
    lib.luaL_loadstring.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.luaL_loadstring.restype = ctypes.c_int
    lib.lua_pcall.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int]
    lib.lua_pcall.restype = ctypes.c_int
    lib.lua_tolstring.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_size_t)]
    lib.lua_tolstring.restype = ctypes.c_char_p
    lib.lua_close.argtypes = [ctypes.c_void_p]

    harness = (
        "local os = {} -- Keep the offline menu away from the player's settings.\n"
        "local specs={}\n"
        "_G.ModOptionsMenu={\n"
        "  register_option=function(id,s) specs[id]=s; return true end,\n"
        "  get=function(id) return specs[id] and specs[id].default end,\n"
        "  set=function() end,\n"
        "  on_change=function() end,\n"
        "}\n"
        + source_bytes.decode('utf-8')
        + """
update()
local function check(id, label, default, min, max, step)
    local spec = assert(specs['heavy_seaf.' .. id], id)
    assert(spec.mod == 'Allied Squad Presence' and spec.mod_id == 'local.heavy-seaf-presence', id)
    assert(spec.label == label and spec.default == default, id)
    assert(not spec.description:find('SEAF', 1, true), id)
    assert(spec.type == (min and 'slider' or 'toggle'), id)
    assert(spec.min == min and spec.max == max and spec.step == step, id)
end
check('constant_drops', 'CONSTANT DROPS', false)
check('support_squads', 'CUSTOM SQUADS IN WAVES', false)
check('tank_hunters', 'TANK HUNTERS TARGET HEAVIES', false)
check('smarter_seaf', 'SMARTER ALLIES', true)
check('interval', 'SECONDS BETWEEN WAVES', 120, 10, 900, 5)
check('squads', 'SQUADS PER WAVE', 1, 1, 6, 1)
assert(#ROWS == 6)
return 'OK'
"""
    )
    state = lib.luaL_newstate()
    if not state:
        raise RuntimeError('LuaJIT state creation failed')
    try:
        lib.luaL_openlibs(state)
        rc = lib.luaL_loadstring(state, harness.encode('utf-8'))
        if rc == 0:
            rc = lib.lua_pcall(state, 0, 1, 0)
        if rc != 0:
            err = lib.lua_tolstring(state, -1, None)
            raise RuntimeError(err.decode('utf-8', errors='replace') if err else 'Lua check failed')
    finally:
        lib.lua_close(state)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--lua-dll', default=os.environ.get('HF_LUA51_DLL', 'lua51.dll'))
    args = parser.parse_args()
    source = LUA_SRC.read_bytes()
    resources = {LUA: struct.pack('<2I', len(source), 2) + source,
                 REPUBLIC: republic_particle(), SAI_PACKAGE: extended_package()}
    raw = build_archive(resources)
    verify_archive(raw, resources)
    verify_lua(source, args.lua_dll)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(raw)
    for suffix in ('.gpu_resources', '.stream'):
        OUT.with_name(OUT.name + suffix).write_bytes(b'')
    verify_archive(OUT.read_bytes(), resources)
    print(f'PASS patch_900 ({len(raw)} bytes, 3 types/rows), LuaJIT menu (6 rows), '
          f'Republic {REPUBLIC[0]:016x} (20 green stops, Clones materials), '
          f'SAI {SAI_PACKAGE[0]:016x} (47 sorted entries, 768 bytes), no E-Web override')
    return 0


if __name__ == '__main__':
    sys.exit(main())
