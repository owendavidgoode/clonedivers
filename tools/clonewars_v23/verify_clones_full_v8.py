#!/usr/bin/env python3
"""Read-only `python -O`-safe binary, Stingray UNIT, Lua, and Wwise verifier for `clones-full-v8`."""
from __future__ import annotations

import hashlib
import importlib.util
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
from typing import Any

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR / "empire-forge") not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR / "empire-forge"))
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import empire_port as P  # noqa: E402
import verify_candidate as VC  # noqa: E402
from clonewars_v23.build_clones_full_v8 import HMP_GUNSHIP_CLOSURE_SPECS  # noqa: E402
from clonewars_v23.build_skybox_units import (  # noqa: E402
    SKYBOX_PACKAGE_ID,
    SKYBOX_UNIT_NAMES,
    TEMPLATE_SKYBOX_UNIT,
    unpack_oct_normal,
)


def check(cond: bool, msg: str) -> None:
    if not cond:
        raise RuntimeError(msg)


def _load_mod(name: str, rel_path: str) -> Any:
    spec = importlib.util.spec_from_file_location(name, TOOLS_DIR / rel_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Cannot load {rel_path}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


PREFLIGHT = _load_mod("cw_v23_ver_pf", "slim-archive-preflight.py")
NATIVE_ARCH = _load_mod("cw_v23_ver_na", "hd2-native-archives.py")
RPA = _load_mod("cw_v23_ver_rpa", "rebase-player-audio.py")

UNIT_T = P.UNIT
MAT_T = VC.MATERIAL
TEX_T = VC.TEXTURE
BANK_T = P.BANK
DEP_T = 0xAF32095C82F2B070
BONES_T = 0x18DEAD01056B72E9
SM_T = 0xA486D4045106165C
PACKAGE_T = 0xAD9C6D9ED1E5E77A
LUA_T = P.LUA

FX12_BANK_ID = 0xE8A04C9D4EC99F36
HMP_GUNSHIP_UNIT = 0x282EB766C1FFA6A1


def sha256_file(path: Path) -> str:
    with path.open("rb") as fh:
        return hashlib.file_digest(fh, "sha256").hexdigest()


def _inode_key(path: Path) -> tuple[int, int]:
    st = path.stat()
    return (st.st_dev, st.st_ino)


def main() -> int:
    v7_dir = Path("C:/Users/goode/Clonedivers-QA/exports/clones-full-v7")
    v8_dir = Path("C:/Users/goode/Clonedivers-QA/exports/clones-full-v8")
    all_droids_dir = Path("D:/ClaudeWork/swarm-packs/clones-r26/staged/all-droids/full")
    nat_data = Path("D:/HellForge/game/data")
    nat_idx_path = Path("D:/ClaudeWork/empire-forge/native-index-25480438.json")

    nat = NATIVE_ARCH.NativeSlim(nat_data)
    idx = json.loads(nat_idx_path.read_text(encoding="utf-8"))

    # 1. Verify all 144 clones-full-v7 files byte-intact (sizes + SHA-256) & collect v7 inodes
    v7_exp = json.loads((v7_dir / "clonedivers-export.json").read_text(encoding="utf-8-sig"))
    check(len(v7_exp["Selection"]["Files"]) == 144, "Expected 144 v7 manifest entries")
    v7_inodes: set[tuple[int, int]] = {
        _inode_key(v7_dir / "clonedivers-export.json"),
        _inode_key(v7_dir / "manifest.json"),
    }
    for row in v7_exp["Selection"]["Files"]:
        p = v7_dir / row["Name"]
        check(p.is_file() and p.stat().st_size == row["Size"], f"v7 size mismatch: {p}")
        check(sha256_file(p) == row["Sha256"], f"v7 SHA-256 mismatch: {p}")
        v7_inodes.add(_inode_key(p))

    # 2. Verify zero st_ino overlap between modified/metadata v8 files and v7
    modified_v8_names = (
        "9ba626afa44a3aa3.patch_22",
        "9ba626afa44a3aa3.patch_35",
        "9ba626afa44a3aa3.patch_35.stream",
        "9ba626afa44a3aa3.patch_35.gpu_resources",
        "9ba626afa44a3aa3.patch_47",
        "9ba626afa44a3aa3.patch_47.stream",
        "9ba626afa44a3aa3.patch_47.gpu_resources",
        "clonedivers-export.json",
        "manifest.json",
    )
    for fn in modified_v8_names:
        vp = v8_dir / fn
        check(vp.is_file(), f"Missing modified v8 file {vp}")
        check(_inode_key(vp) not in v7_inodes, f"Modified v8 file shares inode with v7: {fn}")

    # 3. Preflight every patch_0..47 in clones-full-v8 & verify SHA-256 across all 144 v8 manifest entries
    v8_exp = json.loads((v8_dir / "clonedivers-export.json").read_text(encoding="utf-8-sig"))
    v8_exp_by_name = {r["Name"]: r for r in v8_exp["Selection"]["Files"]}
    check(len(v8_exp_by_name) == 144, f"Expected 144 v8 manifest entries, got {len(v8_exp_by_name)}")
    actual_v8_files = {p.name for p in v8_dir.iterdir() if p.is_file()}
    check(
        actual_v8_files == set(v8_exp_by_name.keys()) | {"clonedivers-export.json", "manifest.json"},
        "Stray or missing files in clones-full-v8 directory",
    )

    v8_wins: dict[tuple[int, int], tuple[int, P.Resource]] = {}
    for pnum in range(48):
        mp = v8_dir / f"9ba626afa44a3aa3.patch_{pnum}"
        comps = tuple(mp.with_name(mp.name + s) for s in P.SUFFIXES)
        for cp in comps:
            check(cp.is_file(), f"Missing {cp}")
            check(cp.stat().st_size == v8_exp_by_name[cp.name]["Size"], f"v8 size mismatch on {cp.name}")
            check(sha256_file(cp) == v8_exp_by_name[cp.name]["Sha256"], f"v8 SHA mismatch on {cp.name}")
        pf = PREFLIGHT.inspect_path(mp, (comps[1].stat().st_size, comps[2].stat().st_size))
        check(bool(pf["passed"]), f"Preflight failed on patch_{pnum}: {pf['issues']}")
        for r in P.directory(mp):
            v8_wins[(r[0], r[1])] = (pnum, P.Resource(mp, r, comps))

    for sfx in P.SUFFIXES:
        fn = f"9ba626afa44a3aa3.patch_40{sfx}"
        check(sha256_file(v8_dir / fn) == sha256_file(v7_dir / fn), f"{fn} changed!")

    def resolve_main(key: tuple[int, int]) -> bytes | None:
        if key in v8_wins:
            return v8_wins[key][1].parts()[0]
        lbl = f"{key[0]:016x}.{key[1]:016x}"
        if lbl in idx:
            pr = idx[lbl][0]
            return nat.read(pr["archive"], pr["row"][2], pr["row"][7])
        return None

    # 4. Verify resident skybox package 0xd7c2e611770fa32f & all 5 procedural skybox UNITs
    pkg_pnum, pkg_res = v8_wins[(SKYBOX_PACKAGE_ID, PACKAGE_T)]
    check(pkg_pnum == 35, f"Expected skybox package in patch_35, got patch_{pkg_pnum}")
    pkg_raw = pkg_res.parts()[0]
    pkg_cnt = struct.unpack_from("<I", pkg_raw, 8)[0]
    pkg_pairs = [(rid, kind) for kind, rid in struct.iter_unpack("<QQ", pkg_raw[16:])]
    check(len(pkg_pairs) == pkg_cnt, "Package entry count header mismatch")

    nat_pkg_pr = idx[f"{SKYBOX_PACKAGE_ID:016x}.{PACKAGE_T:016x}"][0]
    nat_pkg_raw = nat.read(nat_pkg_pr["archive"], nat_pkg_pr["row"][2], nat_pkg_pr["row"][7])
    nat_pkg_cnt = struct.unpack_from("<I", nat_pkg_raw, 8)[0]
    check(
        pkg_raw[:8] == nat_pkg_raw[:8]
        and pkg_raw[12 : 16 + 16 * nat_pkg_cnt] == nat_pkg_raw[12 : 16 + 16 * nat_pkg_cnt],
        "Native skybox package prefix altered",
    )
    pkg_set = set(pkg_pairs)

    prov_pr = idx[f"{TEMPLATE_SKYBOX_UNIT:016x}.{UNIT_T:016x}"][0]
    stk_prov_main = nat.read(prov_pr["archive"], prov_pr["row"][2], prov_pr["row"][7])

    verified_skybox_units: dict[str, Any] = {}
    for label, (_, uid) in SKYBOX_UNIT_NAMES.items():
        uk = (uid, UNIT_T)
        check(uk in v8_wins and v8_wins[uk][0] == 35, f"{label} missing from patch_35")
        check(uk in pkg_set, f"{label} missing from skybox package 0xd7c2e611770fa32f")
        um, us, ug = v8_wins[uk][1].parts()
        check(us == b"" and len(ug) > 0, f"{label} unexpected stream/gpu parts")
        check(struct.unpack_from("<Q", um, 8)[0] == 0, f"{label} UNIT+0x08 != 0")
        check(struct.unpack_from("<Q", um, 16)[0] == 0, f"{label} UNIT+0x10 != 0")
        check(struct.unpack_from("<Q", um, 32)[0] == 0, f"{label} UNIT+0x20 != 0")
        check(P.unit_safe((um, b"", ug), stk_prov_main), f"{label} failed unit_safe")
        lods = VC.lod_descriptors(um)
        check(lods == [[1]], f"{label} unexpected lods {lods}")

        for lp in VC.pointers(um, 48):
            fc, lv = struct.unpack_from("<II", um, lp + 12)
            for fi in range(fc):
                frel = struct.unpack_from("<I", um, lp + 20 + 4 * lv + 4 * fi)[0]
                b7 = struct.unpack_from("<7f", um, lp + frel)
                check(b7[6] >= 2500.0 and all(math.isfinite(x) for x in b7), f"{label} @48 bounds {b7}")

        lps = VC.pointers(um, 92)
        mps = VC.pointers(um, 100)
        check(len(lps) == 2 and len(mps) == 2, f"{label} layout/mesh count != 2")

        # Validate BOTH layout[0] and layout[1] VB/IB bounds & alignments
        for li, lp in enumerate(lps):
            vc_l, st_l = struct.unpack_from("<II", um, lp + 352)
            ic_l, im_l = struct.unpack_from("<II", um, lp + 392)
            vo_l, vb_l, io_l, ib_l = struct.unpack_from("<4I", um, lp + 416)
            check(
                st_l == 32 and im_l == 0 and vb_l == vc_l * 32 and ib_l == ic_l * 2,
                f"{label} layout[{li}] stride/size mismatch",
            )
            check(
                vo_l % 64 == 0 and io_l % 64 == 0 and vo_l + vb_l <= len(ug) and io_l + ib_l <= len(ug),
                f"{label} layout[{li}] GPU slice out of bounds or unaligned",
            )
            idxs_l = struct.unpack_from(f"<{ic_l}H", ug, io_l)
            check(all(ix < vc_l for ix in idxs_l), f"{label} layout[{li}] index >= vc")

        # Decode layout[1] positions, octahedral normals, and triangle winding
        vc1, _ = struct.unpack_from("<II", um, lps[1] + 352)
        ic1, _ = struct.unpack_from("<II", um, lps[1] + 392)
        vo1, _, io1, _ = struct.unpack_from("<4I", um, lps[1] + 416)
        pos1 = [struct.unpack_from("<3f", ug, vo1 + v * 32 + 4) for v in range(vc1)]
        nrm1 = [unpack_oct_normal(struct.unpack_from("<I", ug, vo1 + v * 32 + 16)[0]) for v in range(vc1)]
        check(all(math.isfinite(c) for p in pos1 for c in p), f"{label} non-finite vertex position")
        idxs1 = struct.unpack_from(f"<{ic1}H", ug, io1)
        min_oct_dot = 1.0
        for t in range(0, ic1, 3):
            p0, p1, p2 = pos1[idxs1[t]], pos1[idxs1[t + 1]], pos1[idxs1[t + 2]]
            e1 = (p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2])
            e2 = (p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2])
            cx = e1[1] * e2[2] - e1[2] * e2[1]
            cy = e1[2] * e2[0] - e1[0] * e2[2]
            cz = e1[0] * e2[1] - e1[1] * e2[0]
            clen = math.sqrt(cx * cx + cy * cy + cz * cz)
            check(clen > 1e-8, f"{label} degenerate triangle at {t}")
            tn = (cx / clen, cy / clen, cz / clen)
            for vi in (idxs1[t], idxs1[t + 1], idxs1[t + 2]):
                dn = nrm1[vi]
                dot = tn[0] * dn[0] + tn[1] * dn[1] + tn[2] * dn[2]
                check(dot > 0.95, f"{label} unpacked octahedral normal dot {dot:.4f} <= 0.95 at tri {t}")
                if dot < min_oct_dot:
                    min_oct_dot = dot

        b7_m1 = struct.unpack_from("<7f", um, mps[1] + 8)
        check(b7_m1[6] >= 2500.0, f"{label} @100 bounds {b7_m1}")

        mm = VC.material_map(um)
        nm, mo = struct.unpack_from("<2I", um, mps[1] + 104)
        mkeys = struct.unpack_from(f"<{nm}I", um, mps[1] + mo)
        ng, go = struct.unpack_from("<2I", um, mps[1] + 120)
        total_grp_ic = 0
        for gi in range(ng):
            mi_g, vb_g, vc_g, is_g, ic_g, _ = struct.unpack_from("<6I", um, mps[1] + go + 24 * gi)
            check(mi_g < nm and vb_g == 0 and vc_g == vc1 and is_g + ic_g <= ic1, f"{label} bad group {gi}")
            total_grp_ic += ic_g
        check(total_grp_ic == ic1, f"{label} group index sum != ic1")

        for tk in mkeys:
            mid = mm[tk]
            mk = (mid, MAT_T)
            check(mk in pkg_set, f"{label} material {mid:016x} not in skybox package")
            mraw = resolve_main(mk)
            if mraw is None:
                raise RuntimeError(f"{label} material {mid:016x} missing")
            parent = struct.unpack_from("<Q", mraw, 24)[0]
            if parent:
                check((parent, MAT_T) in pkg_set and resolve_main((parent, MAT_T)) is not None, "Missing shader parent")
            tcnt = struct.unpack_from("<I", mraw, 64)[0]
            for ti in range(tcnt):
                tid = struct.unpack_from("<Q", mraw, 136 + 4 * tcnt + 8 * ti)[0]
                if tid:
                    check((tid, TEX_T) in pkg_set and resolve_main((tid, TEX_T)) is not None, f"Missing tex {tid:016x}")

        verified_skybox_units[label] = {
            "id": f"0x{uid:016x}",
            "vertices": vc1,
            "triangles": ic1 // 3,
            "minOctNormalDot": round(min_oct_dot, 6),
            "cullRadiusM": b7_m1[6],
            "unitSafe": True,
        }

    # 5. Verify embedded cis_fleet.lua matches source & run fleet_test.lua
    lua_src = (REPO_ROOT / "forge-mods/cis-fleet/src/cis_fleet.lua").read_bytes()
    mp35 = v8_dir / "9ba626afa44a3aa3.patch_35"
    lua_rows = [r for r in P.directory(mp35) if r[1] == LUA_T]
    check(len(lua_rows) == 1, f"Expected 1 Lua row in patch_35, got {len(lua_rows)}")
    lua_payload = mp35.read_bytes()[lua_rows[0][2] : lua_rows[0][2] + lua_rows[0][7]]
    check(lua_payload[8:] == lua_src, "Embedded cis_fleet.lua differs from source")
    subprocess.run([sys.executable, str(TOOLS_DIR / "clonewars_v23/run_fleet_test.py")], check=True)

    # 6. Verify all 5 HMP_GUNSHIP_CLOSURE_SPECS in patch_47 match all-droids donors byte-for-byte
    for src_pnum, rid, rkind in HMP_GUNSHIP_CLOSURE_SPECS:
        key = (rid, rkind)
        check(key in v8_wins and v8_wins[key][0] == 47, f"HMP closure {rid:016x}.{rkind:016x} not owned by patch_47")
        ad_mp = all_droids_dir / f"9ba626afa44a3aa3.patch_{src_pnum}"
        ad_comps = tuple(ad_mp.with_name(ad_mp.name + s) for s in P.SUFFIXES)
        ad_row = next(r for r in P.directory(ad_mp) if r[:2] == key)
        donor_parts = P.Resource(ad_mp, ad_row, ad_comps).parts()
        check(v8_wins[key][1].parts() == donor_parts, f"HMP closure {rid:016x} payload differs from all-droids donor")

    gun_m, _, gun_g = v8_wins[(HMP_GUNSHIP_UNIT, UNIT_T)][1].parts()
    check(len(gun_m) == 52044 and len(gun_g) == 39369680, "Gunship main/gpu byte size mismatch")
    check(struct.unpack_from("<Q", gun_m, 16)[0] == 0, "Gunship UNIT+0x10 != 0")
    VC.lod_descriptors(gun_m)
    check(resolve_main((struct.unpack_from("<Q", gun_m, 8)[0], BONES_T)) is not None, "Gunship bones unresolved")
    check(resolve_main((struct.unpack_from("<Q", gun_m, 32)[0], SM_T)) is not None, "Gunship sm unresolved")
    for _, mid in VC.material_map(gun_m).items():
        mraw = resolve_main((mid, MAT_T))
        if mraw is None:
            raise RuntimeError(f"Gunship missing material 0x{mid:016x}")
        if len(mraw) >= 136:
            parent = struct.unpack_from("<Q", mraw, 24)[0]
            if parent:
                check(resolve_main((parent, MAT_T)) is not None, f"Gunship missing parent 0x{parent:016x}")
            tcnt = struct.unpack_from("<I", mraw, 64)[0]
            for ti in range(tcnt):
                tid = struct.unpack_from("<Q", mraw, 136 + 4 * tcnt + 8 * ti)[0]
                if tid:
                    check(resolve_main((tid, TEX_T)) is not None, f"Gunship missing texture 0x{tid:016x}")

    # 7. Verify FX-12 Shield Generator Relay Wwise audio (`0xe8a04c9d4ec99f36`) in patch_22 vs v7 & native
    check(v8_wins[(FX12_BANK_ID, BANK_T)][0] == 22, "FX-12 bank not in patch_22")
    fx_bank = v8_wins[(FX12_BANK_ID, BANK_T)][1].parts()[0]
    fx_dep = v8_wins[(FX12_BANK_ID, DEP_T)][1].parts()[0]

    mp22_v7 = v7_dir / "9ba626afa44a3aa3.patch_22"
    comps22_v7 = tuple(mp22_v7.with_name(mp22_v7.name + s) for s in P.SUFFIXES)
    v7_fx_row = next(r for r in P.directory(mp22_v7) if r[:2] == (FX12_BANK_ID, BANK_T))
    v7_fx_bank = P.Resource(mp22_v7, v7_fx_row, comps22_v7).parts()[0]
    v7_fx_media = RPA.media(RPA.chunks(v7_fx_bank))

    nat_bk_pr = idx[f"{FX12_BANK_ID:016x}.{BANK_T:016x}"][0]
    nat_fx_bank = nat.read(nat_bk_pr["archive"], nat_bk_pr["row"][2], nat_bk_pr["row"][7])
    nat_dep_pr = idx[f"{FX12_BANK_ID:016x}.{DEP_T:016x}"][0]
    nat_fx_dep = nat.read(nat_dep_pr["archive"], nat_dep_pr["row"][2], nat_dep_pr["row"][7])

    fx_chunks = RPA.chunks(fx_bank)
    nat_chunks = RPA.chunks(nat_fx_bank)
    check((struct.unpack_from("<I", fx_chunks[b"BKHD"])[0] ^ 0x9211BCAC) == 154, "BKHD version != 154")
    check(fx_chunks[b"HIRC"] == nat_chunks[b"HIRC"] and len(fx_chunks[b"HIRC"]) == 22530, "HIRC != native 22,530 B")
    fx_media = RPA.media(fx_chunks)
    check(len(fx_media) == 102 and fx_media == v7_fx_media, "FX-12 102 authored WEM media payloads differ from v7!")
    for mid, off, sz in struct.iter_unpack("<III", fx_chunks[b"DIDX"]):
        check(off % 16 == 0, f"Unaligned DIDX entry {mid} at {off}")
        wem = fx_chunks[b"DATA"][off : off + sz]
        check(len(wem) == sz and wem[:4] == b"RIFF" and wem[8:12] == b"WAVE", f"Invalid RIFF WAVE on {mid}")
    check(fx_dep == nat_fx_dep and fx_dep[8:] == b"content/audio/stratagems_shield_generator_relay\x00", "Bad wwise_dep")

    summary = {
        "passed": True,
        "v7All144Sha256Intact": True,
        "v8All144Sha256Verified": True,
        "modifiedInodeOverlapWithV7": 0,
        "v8ArchivesVerified": 48,
        "skyboxPackageEntries": pkg_cnt,
        "skyboxUnits": verified_skybox_units,
        "hmpGunshipDonorExact": True,
        "fx12AudioVerified": {
            "bankBytes": len(fx_bank),
            "hircBytes": len(fx_chunks[b"HIRC"]),
            "embeddedWems": len(fx_media),
            "all102WemsExactToV7": True,
            "depString": fx_dep[8:-1].decode("ascii"),
        },
        "fleetLuaTestsPassed": True,
    }
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
