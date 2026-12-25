#!/usr/bin/env python3
"""Run the cis-fleet Lua fixtures on standalone lua51.dll (zero game launch).

With no --test, runs fleet_test.lua, bridge_lifecycle_test.lua, and empire_fleet_test.lua and fails if any fails.
"""
from __future__ import annotations

import argparse
import ctypes
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
LAB_DLL = Path("D:/ClaudeWork/clonedivers-lab/hang-integration-reviewed-astra/inputs/lua-vm/lua51.dll")
DLL = LAB_DLL if LAB_DLL.exists() else Path("D:/HellForge/game/bin/lua51.dll")
FLEET = ROOT / "forge-mods/cis-fleet"
DEFAULT_TESTS = (
    FLEET / "tests/fleet_test.lua",
    FLEET / "tests/bridge_lifecycle_test.lua",
    FLEET / "tests/empire_fleet_test.lua",
)


def run(lib: ctypes.CDLL, test_path: Path) -> bool:
    """Run one fixture in its own Lua state."""
    source_path = FLEET / "src/cis_fleet.lua"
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
            print(f"LOAD ERROR ({test_path.name}):", err.decode("utf-8", "replace"), file=sys.stderr)
            return False
        rc = lib.lua_pcall(L, 0, 0, 0)
        if rc != 0:
            err = lib.lua_tolstring(L, -1, None)
            print(f"LUA TEST FAILED ({test_path.name}):", err.decode("utf-8", "replace"), file=sys.stderr)
            return False
    finally:
        lib.lua_close(L)
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", type=Path, help="run one fixture instead of both")
    args = parser.parse_args()
    tests = [path.resolve(strict=True) for path in ([args.test] if args.test else DEFAULT_TESTS)]
    lib = ctypes.CDLL(str(DLL))
    # Run every fixture even after a failure, so one report shows them all.
    results = [run(lib, path) for path in tests]
    return 0 if all(results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
