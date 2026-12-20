#!/usr/bin/env python3
"""Offline check of the SEAF steering layout (src/steer/layout.h) against game build 25480438.

Reads game.dll and helldivers2.exe as files (never loads or runs them), checks their PE stamps, and resolves every
global the steering module reads with independent code patterns (RIP-relative operands in the game's own code).
Every pattern must match exactly once and every group must agree with the pinned RVA; otherwise exit 1.

    uv run --offline --no-project python -I verify_steer_layout.py <game.dll> <helldivers2.exe>

For the packed retail files, use --known-build <game.dll> <helldivers2.exe> <hellforge_globals.h> <seaf_data.c>, or
--known-build <HellForge folder> to take all four from an install (seaf_data.c is read out of the Smarter SEAF 1.1.0
archive in its mods folder, without extracting it). build-offline.ps1 runs the second form.
This separate check proves file and constant identity only. It cannot verify instruction patterns.

Use --captures <game.dll .text> <helldivers2.exe .text> to run all instruction checks on unpacked
build 25480438 sections starting at RVA 0x1000. Run this in addition to the packed-file check.

The patterns are the ones Smarter SEAF 1.1.0 (chef.smarter-seaf, HellForge portal 144) searches with on unknown
builds; here they are only used to prove the pinned numbers for the known build.
"""
import hashlib
from pathlib import Path
import re
import struct
import sys
import zipfile

GAME_STAMP = (1790161983, 74727424)   # game.dll TimeDateStamp / SizeOfImage
EXE_STAMP = (1790149348, 60719104)    # helldivers2.exe

# name -> (pinned RVA, [(pattern, displacement offset, instruction length)])
GLOBALS = {
    "mission":    (53634720, [("488b05????????488bd9837808000f84????????8b4040ffc883f8060f87????????488b05????????8378500075??33c0eb??8b80c80a000083f80275??488b4108", 3, 7),
                              ("4d488b05????????8378080074??8b4040", 4, 8),
                              ("488b05????????837808000f84????????8b4040ffc883f80677??488b05????????", 3, 7)]),
    "players":    (53634152, [("488b05????????488d542448488b88e8000000", 3, 7),
                              ("488b15????????0fb6e883ba8400000000", 3, 7),
                              ("488b05????????3998840000000f86????????488b80e8000000488d542438448b4008e8????????8b4424383b05????????0f84????????4c8b0d????????48896c2430", 3, 7)]),
    "owners":     (54968216, [("488b0d????????8b5008e8????????eb??488bcfe8????????ba5f218b6f488bcf", 3, 7),
                              ("488b0d????????8b5008e8????????bad8040000488bcbe8????????488b4308c74008ffffffff4883c4205bc3cccccc", 3, 7),
                              ("488b0d????????8b5008e8????????bad8040000488bcb4883c420", 3, 7)]),
    "targeting":  (53636400, [("488b05????????4533c048895c2410488974241848893c24448b8858010000448b9860010000", 3, 7),
                              ("488b2d????????8b400889442438488b06", 3, 7),
                              ("4c8b05????????33c94889742438458b8858010000", 3, 7)]),
    "behaviours": (53634880, [("488b0d????????c6442428008b5008f30f115c2420e8????????4883c4305bc3cccccccc40534883ec30", 3, 7),
                              ("488b0d????????c6442428008b5008f30f115c2420e8????????eb??ba50441555", 3, 7),
                              ("488b0d????????8b5008e9????????cccccccccccccccc40534883ec2048ba0936d1970ea21109", 3, 7)]),
    "perception": (53634376, [("4c8b15????????75??b8ffffffff8bc84869c1f813000049034250", 3, 7),
                              ("488b0d????????8bf04c69c6f8130000897424604c034150418b88200d000041038818080000410388100300004539b070120000", 3, 7),
                              ("488b0d????????8be84c69c5f8130000896c24244c034150", 3, 7)]),
    "registry":   (53636280, [("488b3d????????33d2448b8f58200100448b9760200100440fafd1458d71ff4585c974??4c8b9f502001008bb75c2001000f1f4000660f1f840000000000", 3, 7),
                              ("488b35????????33c9448b8658200100448b8e60200100440fafcb458d70ff4585c074??4c8b9650200100448b9e5c2001006690418bc6418d1409", 3, 7),
                              ("4c8b35????????33d2458b8e58200100458b9660200100440fafd1418d71ff4585c974??4d8b9e50200100418bbe5c2001000f1f4000660f1f840000000000", 3, 7)]),
    "clock":      (53633864, [("488b05????????483b481877??b801000000", 3, 7),
                              ("488b05????????488b481849898880010000817a10ff7f000074??8b520841b8000000014883c4205be9????????4883c420", 3, 7),
                              ("488b3d????????488bd9488b4908488b8180010000", 3, 7)]),
    "weapons":    (53636320, [("488b3d????????458bda8b77388b6f40", 3, 7),
                              ("4c8b1d????????4533f63b15????????", 3, 7),
                              ("488b3d????????413bd274??448b5738", 3, 7)]),
    "wielder":    (53634080, [("4c8b15????????75??b8ffffffff8bc84869c1d00100004903426048", 3, 7),
                              ("488b1d????????8b40083bc274??448b5b38448bd68b7b400faff845", 3, 7),
                              ("488b0d????????448bce448b59388b59400fafda458d73ff4585db74", 3, 7)]),
    "spotted":    (53634128, [("4c8b15????????75??b8ffffffff8bc8498b4240488d1449488d04d0", 3, 7),
                              ("488b0d????????33db448bc3448b4928448b5930440fafd8458d71ff", 3, 7),
                              ("4c8b05????????33d2458b4828458b5030440fafd1458d69ff4585c9", 3, 7)]),
}
EXE_UNITS = (27328752, [("488905????????488d95c801000041b858010000", 3, 7),
                        ("488b3d????????4c8b35????????4885ff", 3, 7),
                        ("48892d????????4885ff74??488b0733d2488b35????????", 3, 7)])
# immediates: (pinned value, pattern, offset of the u32, bias)
IMMEDIATES = {
    "behaviour record stride": (504, "8be84869dd????????48035f60393374??4533c94c8bc3488bcf", 5, 0),
    "owner network map":       (15871688, "458b93????????33d248895c241041????????????48896c2418410fafd8418d6aff488974242048893c244585d274??498bbb????????418bb3????????6666660f1f840000000000", 3, -8),
    "owner rows":              (15937304, "8b4104488d0c40488d85????????488d04c8eb??488d05????????", 10, -8),
}
# struct sizes the code multiplies by (found inside the patterns above): perception 0x13F8 = 5112, wielder 0x1D0 = 464


def code_section(path):
    data = open(path, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe:pe + 4] == b"PE\0\0", path
    count, optsize = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    stamp = (struct.unpack_from("<I", data, pe + 8)[0], struct.unpack_from("<I", data, pe + 24 + 56)[0])
    for i in range(count):
        s = pe + 24 + optsize + 40 * i
        vsize, rva, rawsize, raw, flags = struct.unpack_from("<IIII", data, s + 8) + (struct.unpack_from("<I", data, s + 36)[0],)
        if flags & 0x20000000 and vsize > 0x100000:
            return stamp, rva, data[raw:raw + min(vsize, rawsize)]
    raise SystemExit(f"{path}: no code section")


def compile_pattern(pattern):
    out = b""
    for k in range(0, len(pattern), 2):
        pair = pattern[k:k + 2]
        out += b"." if pair == "??" else re.escape(bytes([int(pair, 16)]))
    return re.compile(out, re.DOTALL)


def find_once(text, pattern):
    # overlapping matches cannot hide a second hit that starts inside the first for these patterns, but count honestly
    rx = compile_pattern(pattern)
    hits, at = [], 0
    while True:
        m = rx.search(text, at)
        if not m:
            break
        hits.append(m.start())
        at = m.start() + 1
    return hits


def check_group(text, rva, name, pinned, patterns):
    ok = True
    for n, (pattern, disp_at, size) in enumerate(patterns):
        hits = find_once(text, pattern)
        if len(hits) != 1:
            print(f"FAIL {name} pattern {n}: {len(hits)} matches")
            ok = False
            continue
        disp = struct.unpack_from("<i", text, hits[0] + disp_at)[0]
        value = rva + hits[0] + size + disp
        state = "ok" if value == pinned else "MISMATCH"
        print(f"{'PASS' if value == pinned else 'FAIL'} {name:<11} pattern {n} at code RVA {rva + hits[0]:#x} -> RVA {value} ({value:#x}) {state}")
        ok &= value == pinned
    return ok


def install_inputs(root):
    root = Path(root)
    with zipfile.ZipFile(root / "mods/SmarterSEAF-native-HF-1.1.0-portal144.zip") as archive:
        source = archive.read("smarter-seaf/src/seaf_data.c").decode("utf-8")
    return (root / "game/data/game/game.dll", root / "game/bin/helldivers2.exe",
            (root / "app/sdk/hellforge_globals.h").read_text(encoding="utf-8"), source)


def known_build(game, exe, globals_h, source):
    header = (Path(__file__).resolve().parents[1] / "src/steer/layout.h").read_text()
    known = source.split("const KnownBuild KNOWN = {", 1)[1].split("};", 1)[0]
    names = ["game_mode", "players", "entities", "targeting", "behaviours", "perception",
             "factions", "clock", "weapons", "wielder", "spotted", "exe_units"]
    managers = ["GameMode", "PlayerManager", "EntityManager", "WeaponTargeting", "BehaviourManager",
                "PerceptionManager", "FactionManager", "Clock", "WeaponDatas", "WielderManager", None, "UnitRegistry"]

    def check(label, match):
        if not match:
            raise SystemExit("FAIL " + label)
        print("PASS " + label)

    def constant(name):
        return int(re.search(r"\b" + name + r"\s*=\s*(0x[\da-fA-F]+|\d+)", header)[1], 0)

    for path, mod, stamp, digest in (
        (game, "game", GAME_STAMP, "2e2c3b7c2500646dadd5f2b4c6e0504dbb7e7896139f64cddc0d1813c718f51e"),
        (exe, "exe", EXE_STAMP, "f5fee03dcfdb2e553a4752c283590950ac13316b376d8196aa556ff0400d5f06"),
    ):
        check(mod + " SHA256", hashlib.sha256(Path(path).read_bytes()).hexdigest() == digest)
        check(mod + " PE", code_section(path)[0] == stamp == (constant(mod+"_stamp"), constant(mod+"_image"))
              and f'"{stamp[0]}/{stamp[1]}"' in known)
    pinned = [v for v, _ in GLOBALS.values()]
    upstream = [int(v) for v in re.findall(r"(\d+)u\b", known)]
    check("upstream built-in table", upstream == pinned + [15871688, 15937304, 504, EXE_UNITS[0]])
    for name, manager, value in zip(names, managers, pinned + [EXE_UNITS[0]], strict=True):
        check(f"{name} {value:#x} (upstream" + (" + SDK)" if manager else " only)"),
              constant(name) == value and (not manager or f"{manager} (" +
              ("helldivers2.exe" if name == "exe_units" else "game.dll") + f"+0x{value:X}," in globals_h))
    check("record layout", constant("em_network_map") == upstream[-4] and constant("bh_size") == upstream[-2]
          and constant("pc_size") == 0x13F8 and constant("wl_size") == 0x1D0 and constant("row_size") == 24)
    shared = Path(__file__).resolve().parents[2] / "shared/clonedivers_em_layout.h"
    check("inline EM fallback", f"0x{upstream[-3]:X}LL" in shared.read_text())
    print("KNOWN BUILD VERIFIED (packed files, no instruction scan)")
    return 0


def check_flight(text, rva):
    # Native controller writes the pad separately from argument 4, then
    # ActivateStratagemBeacon consumes the explicit forward and airborne XYZ.
    pins = {
        "1401 native spawner": (0x94dc20, "48895c240848897c241855488dac2470f7ffff4881ec90090000488b05cfe3ce01"),
        "116 terrain search": (0x6a8f00, "4055535657415441554156488d6c24804881ec80010000488b05f230f901"),
        "cleared pad +0x650": (0x6a9e2b, "f2440f11a35006000040b7014489bb58060000"),
        "separate approach result": (0x6aa128, "f2450f11650045897d08"),
        "116 dispatch": (0x6abdb0, "48895c24185556574154415541564157488dac24b0fcffff4881ec50040000488b053a02f901"),
        "explicit facing +0x3bd/+0x3c0": (0x6acfda, "4438bebd0300007429f20f10b6c00300008b86c8030000"),
        "entry X": (0x6ad645, "f3410f1045004c8d4580f30f5886c0070000"),
        "entry Y": (0x6ad670, "f3410f584d04"),
        "entry Z": (0x6ad68b, "f3410f584508"),
        "flight basis": (0x6ad6ad, "f20f108500010000f20f114560e8911a0901"),
        "BehaviourFace": (0x4c1530, "48895c240848896c241048897424185741544155415641574883ec304c8b2145"),
        "BehaviourFace XYZ": (0x4c1713, "f2410f104500418b450848c1e206f20f114411248944112c"),
        "SetVelocity": (0x4a7550, "48895c2418574883ec203b15c0c6fd02488b1df1efe70248896c2430"),
        "MarkReplicated": (0x8449b0, "41563b1568f2c302458bf04c8b0d7e1dae020f84d3000000458b51484533c048"),
        "MoveObject": (0x59fed0, "40555357415441564157488dac2458ffffff4881eca8010000440f299c244001"),
    }
    ok = True
    for name, (at, expected) in pins.items():
        match = at >= rva and text.startswith(bytes.fromhex(expected), at - rva)
        print(f"{'PASS' if match else 'FAIL'} {name} at game.dll+{at:#x}")
        ok &= match
    return ok


def main(argv):
    if len(argv) == 6 and argv[1] == "--known-build":
        return known_build(argv[2], argv[3], Path(argv[4]).read_text(encoding="utf-8"), Path(argv[5]).read_text(encoding="utf-8"))
    if len(argv) == 3 and argv[1] == "--known-build":
        return known_build(*install_inputs(argv[2]))
    captures = len(argv) == 4 and argv[1] == "--captures"
    if not captures and len(argv) != 3:
        raise SystemExit(__doc__)

    def read_code(path, name, expected):
        if captures:
            return True, 0x1000, Path(path).read_bytes()
        stamp, rva, text = code_section(path)
        print(f"{name} stamp {stamp[0]}/{stamp[1]} code RVA {rva:#x} size {len(text)}")
        if stamp != expected:
            print(f"FAIL {name} is not build 25480438's")
        return stamp == expected, rva, text

    ok, rva, text = read_code(argv[-2], "game.dll", GAME_STAMP)
    ok &= check_flight(text, rva)
    for name, (pinned, patterns) in GLOBALS.items():
        ok &= check_group(text, rva, name, pinned, patterns)
    for name, (pinned, pattern, at, bias) in IMMEDIATES.items():
        hits = find_once(text, pattern)
        value = struct.unpack_from("<I", text, hits[0] + at)[0] + bias if len(hits) == 1 else None
        print(f"{'PASS' if value == pinned else 'FAIL'} {name}: {value} (pinned {pinned}, {len(hits)} match)")
        ok &= value == pinned
    exe_ok, rva, text = read_code(argv[-1], "helldivers2.exe", EXE_STAMP)
    ok &= exe_ok
    ok &= check_group(text, rva, "exe units", *EXE_UNITS)
    print("LAYOUT VERIFIED" if ok else "LAYOUT NOT VERIFIED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
