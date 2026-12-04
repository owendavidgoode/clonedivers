#!/usr/bin/env python3
"""Run forge-mods/cis-fleet/tests/fleet_test.lua on standalone lua51.dll (zero game launch)."""
from __future__ import annotations

import argparse
import ctypes
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
LAB_DLL = Path("D:/ClaudeWork/clonedivers-lab/hang-integration-reviewed-astra/inputs/lua-vm/lua51.dll")
DLL = LAB_DLL if LAB_DLL.exists() else Path("D:/HellForge/game/bin/lua51.dll")


def main() -> int:
    source_path = ROOT / "forge-mods/cis-fleet/src/cis_fleet.lua"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", type=Path, default=ROOT / "forge-mods/cis-fleet/tests/fleet_test.lua")
    args = parser.parse_args()
    test_path = args.test.resolve(strict=True)
    lib = ctypes.CDLL(str(DLL))
    lib.luaL_newstate.restype = ctypes.c_void_p
    lib.luaL_openlibs.argtypes = [ctypes.c_void_p]
    lib.luaL_loadstring.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.luaL_loadstring.restype = ctypes.c_int
    lib.lua_pcall.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int]
    lib.lua_pcall.restype = ctypes.c_int
    lib.lua_tolstring.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_size_t)]
    lib.lua_tolstring.restype = ctypes.c_char_p
    lib.lua_close.argtypes = [ctypes.c_void_p]

    L = lib.luaL_newstate()
    if not L:
        raise RuntimeError("luaL_newstate failed")
    try:
        lib.luaL_openlibs(L)
        bootstrap = (
            f"arg = {{ [1] = {str(source_path)!r} }}\n"
            + test_path.read_text(encoding="utf-8")
        ).encode("utf-8")
        rc = lib.luaL_loadstring(L, bootstrap)
        if rc != 0:
            err = lib.lua_tolstring(L, -1, None)
            print("LOAD ERROR:", err.decode("utf-8", "replace"), file=sys.stderr)
            return 1
        rc = lib.lua_pcall(L, 0, 0, 0)
        if rc != 0:
            err = lib.lua_tolstring(L, -1, None)
            print("LUA TEST FAILED:", err.decode("utf-8", "replace"), file=sys.stderr)
            return 1
    finally:
        lib.lua_close(L)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
