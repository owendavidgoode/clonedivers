#!/usr/bin/env python3
"""Build candidate Clonedivers full pack `clones-full-v8` from `clones-full-v7`.

Deliverables assembled into `C:/Users/goode/Clonedivers-QA/exports/clones-full-v8`:
  1. `patch_35`: Procedural Star Wars `Acclamator` (`0x1d3164c519d7b0c1`),
     `Lucrehulk` (`0x552a186dd607b6a8`), `bolt_blue` (`0x75b8932f980dd39c`),
     `bolt_red` (`0x07e40fd5ccb24748`), and `hull_flash` (`0xe455b055ad9dcf33`)
     Stingray skybox `UNIT`s (`unit_safe == True`, `r = 2600 m` `@48`/`@100` bounds),
     private PBR/HDR emissive `MATERIAL`s + `1x1` `TEXTURE`s, extended resident
     orbital skybox `.package` `0xd7c2e611770fa32f` (covering ship bridge + mission
     surface skyboxes), and upgraded `cis_fleet.lua` v0.3.1 addon.
  2. `patch_47`: CIS HMP Gunship (`0x282eb766c1ffa6a1`) `UNIT` + complete
     `MATERIAL`/`TEXTURE` surface closure (`0x4fbfbcd0e9c1a374`,
     `0xa2457ee84b17a603`, `0x2526083a55b9c776`, `0x68858cf60115206a`) from
     `clones-r26` `all-droids` `patch_43..46`.
  3. `patch_22`: Shield Generator Relay (`FX-12`, `0xe8a04c9d4ec99f36`) Wwise v154
     soundbank + `wwise_dep` rebased onto native build `25480438` (`fe0db34ac2b9ac61`),
     upgrading stale `19,606 B` `HIRC` -> current `22,530 B` `HIRC` while keeping all
     `102` authored embedded `.wem` samples and preserving `patch_22` sidecar offsets.

`clones-full-v7` is NEVER modified in place and is verified byte-intact across all 144 files.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import struct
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
from slim_lua_addon import embed as embed_lua_addon  # noqa: E402
from clonewars_v23.build_skybox_units import (  # noqa: E402
    SKYBOX_PACKAGE_ID,
    TEMPLATE_1X1_TEX,
    TEMPLATE_EMIS_MAT,
    TEMPLATE_SKYBOX_UNIT,
    build_all_skybox_assets,
    murmur64a,
)


def _load_mod(name: str, rel_path: str) -> Any:
    spec = importlib.util.spec_from_file_location(name, TOOLS_DIR / rel_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Cannot load {rel_path}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


PREFLIGHT = _load_mod("cw_v23_preflight", "slim-archive-preflight.py")
NATIVE_ARCH = _load_mod("cw_v23_native", "hd2-native-archives.py")
RPA = _load_mod("cw_v23_rpa", "rebase-player-audio.py")
HBR = _load_mod("cw_v23_hbr", "hd2-bank-rebase.py")

UNIT_T = P.UNIT
MAT_T = VC.MATERIAL
TEX_T = VC.TEXTURE
BANK_T = P.BANK
DEP_T = 0xAF32095C82F2B070
BONES_T = 0x18DEAD01056B72E9
SM_T = 0xA486D4045106165C
PACKAGE_T = 0xAD9C6D9ED1E5E77A
WWISE_STREAM_T = 0x504B55235D21440E
LUA_T = P.LUA
CIS_FLEET_LUA_ID = murmur64a("mods/clonedivers/cis_fleet")

FX12_BANK_ID = 0xE8A04C9D4EC99F36
HMP_GUNSHIP_UNIT = 0x282EB766C1FFA6A1
HMP_GUNSHIP_CLOSURE_SPECS = (
    (44, HMP_GUNSHIP_UNIT, UNIT_T),
    (43, 0x4FBFBCD0E9C1A374, MAT_T),
    (46, 0xA2457EE84B17A603, TEX_T),
    (45, 0x2526083A55B9C776, TEX_T),
    (45, 0x68858CF60115206A, TEX_T),
)

EXISTING_SKYBOX_SHIP_UNITS = (
    0x7DCB6F44AF36ADA1,  # Republic Venator
    0x0C6567F9E37920E1,  # Republic Venator alt
    0x0F3F333C23700D53,  # CIS Providence #1
    0x8632D5A8DED8CE5B,  # CIS Providence #2
    0xBC33D5D03DF85297,  # CIS Providence #3
    0x99CB7F36F9A951F9,  # CIS Providence #4
    0xCA136DAE685558C3,  # Republic ARC-170 skybox
    0xBB81AC6ECEB5273A,  # CIS Vulture skybox
)


def sha256_file(path: Path) -> str:
    with path.open("rb") as fh:
        return hashlib.file_digest(fh, "sha256").hexdigest()


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _inode_key(path: Path) -> tuple[int, int]:
    st = path.stat()
    return (st.st_dev, st.st_ino)


def _assert_disjoint_paths(a: Path, b: Path, label_a: str, label_b: str) -> None:
    ra, rb = a.resolve(), b.resolve()
    if ra == rb or ra.is_relative_to(rb) or rb.is_relative_to(ra):
        raise ValueError(f"Unsafe overlapping paths between {label_a} ({ra}) and {label_b} ({rb})")


def verify_v7_baseline_full(v7_dir: Path, *, check_all_hashes: bool = False) -> set[tuple[int, int]]:
    """Verify clones-full-v7 matches its clonedivers-export.json across all 144 files."""
    exp_path = v7_dir / "clonedivers-export.json"
    man_path = v7_dir / "manifest.json"
    if not exp_path.is_file() or not man_path.is_file():
        raise FileNotFoundError(f"Baseline metadata missing in {v7_dir}")
    exp = json.loads(exp_path.read_text(encoding="utf-8-sig"))
    files = exp["Selection"]["Files"]
    if len(files) != 144:
        raise ValueError(f"Expected 144 baseline files in {exp_path}, got {len(files)}")
    inodes: set[tuple[int, int]] = {_inode_key(exp_path), _inode_key(man_path)}
    for row in files:
        p = v7_dir / row["Name"]
        if not p.is_file():
            raise FileNotFoundError(f"Baseline v7 missing {p}")
        sz = p.stat().st_size
        if sz != row["Size"]:
            raise ValueError(f"Baseline v7 size mismatch on {p.name}: {sz} != {row['Size']}")
        if check_all_hashes and sha256_file(p) != row["Sha256"]:
            raise ValueError(f"Baseline v7 SHA mismatch on {p.name}")
        inodes.add(_inode_key(p))
    return inodes


def rewrite_main_only(
    src_main_bytes: bytes,
    companion_sizes: tuple[int, int],
    replacements: dict[tuple[int, int], bytes],
) -> bytes:
    """Replace targeted CPU-only MAIN resources while preserving every `.stream`/`.gpu_resources` offset."""
    magic, nt, nf = struct.unpack_from("<III", src_main_bytes, 0)
    if magic != 0xF0000011:
        raise ValueError(f"Invalid SLIM magic 0x{magic:08x}")
    header = src_main_bytes[:72]
    type_table = src_main_bytes[72 : 72 + 32 * nt]
    toc_end = 72 + 32 * nt + 80 * nf
    rows = list(P.ROW.iter_unpack(src_main_bytes[72 + 32 * nt : toc_end]))

    seen: set[tuple[int, int]] = set()
    payloads: list[bytes] = []
    for row in rows:
        key = (row[0], row[1])
        if key in replacements:
            if row[8] != 0 or row[9] != 0:
                raise ValueError(f"Resource {key[0]:016x}.{key[1]:016x} has sidecars; cannot rewrite MAIN-only")
            payloads.append(replacements[key])
            seen.add(key)
        else:
            payloads.append(src_main_bytes[row[2] : row[2] + row[7]] if row[7] else b"")
    if seen != set(replacements.keys()):
        raise KeyError(f"Missing target keys in MAIN archive: {set(replacements.keys()) - seen}")

    min_start = (toc_end + 8 + 255) // 256 * 256
    body = bytearray(header + type_table + bytes(min_start - 72 - len(type_table)))
    new_rows: list[bytes] = []
    for row, payload in zip(rows, payloads, strict=True):
        body.extend(bytes(-len(body) % 16))
        off = len(body)
        body.extend(payload)
        if row[1] == WWISE_STREAM_T and len(payload) < 16:
            body.extend(bytes(16 - len(payload)))
        new_rows.append(
            P.ROW.pack(
                row[0], row[1], off, row[3], row[4], row[5], row[6],
                len(payload), row[8], row[9], row[10], row[11], row[12]
            )
        )
    if len(body) < min_start:
        body.extend(bytes(min_start - len(body)))
    struct.pack_into("<Q", body, 32, len(body))
    body[72 + len(type_table) : toc_end] = b"".join(new_rows)
    final_main = bytes(body)
    PREFLIGHT.validate_directory(final_main[:toc_end], len(final_main), companion_sizes)
    return final_main


def collect_existing_skybox_closure(
    v7_wins: dict[tuple[int, int], P.Resource],
    native_index: dict[str, Any],
    nat: Any,
) -> set[tuple[int, int]]:
    """Return transitive (id, type) set for all 8 existing skybox ships so package `0xd7c2e611770fa32f` closes 100%."""
    def _main_bytes(key: tuple[int, int]) -> bytes | None:
        if key in v7_wins:
            return v7_wins[key].parts()[0]
        lbl = f"{key[0]:016x}.{key[1]:016x}"
        if lbl in native_index:
            pr = native_index[lbl][0]
            return nat.read(pr["archive"], pr["row"][2], pr["row"][7])
        return None

    closure: set[tuple[int, int]] = set()
    for uid in EXISTING_SKYBOX_SHIP_UNITS:
        uk = (uid, UNIT_T)
        raw = _main_bytes(uk)
        if raw is None:
            raise RuntimeError(f"Missing skybox ship 0x{uid:016x}")
        if struct.unpack_from("<Q", raw, 16)[0] != 0:
            raise RuntimeError(f"Expected inline geometry (UNIT+0x10 == 0) on skybox ship 0x{uid:016x}")
        closure.add(uk)
        bones = struct.unpack_from("<Q", raw, 8)[0]
        sm = struct.unpack_from("<Q", raw, 32)[0]
        if bones:
            if _main_bytes((bones, BONES_T)) is None:
                raise RuntimeError(f"Missing skybox ship bones 0x{bones:016x}")
            closure.add((bones, BONES_T))
        if sm:
            if _main_bytes((sm, SM_T)) is None:
                raise RuntimeError(f"Missing skybox ship state_machine 0x{sm:016x}")
            closure.add((sm, SM_T))
        for _, mid in VC.material_map(raw).items():
            visited_mats: set[int] = set()
            cur_mid = mid
            while cur_mid and cur_mid not in visited_mats:
                visited_mats.add(cur_mid)
                mk = (cur_mid, MAT_T)
                mraw = _main_bytes(mk)
                if mraw is None:
                    raise RuntimeError(f"Missing skybox ship material/shader 0x{cur_mid:016x}")
                closure.add(mk)
                if len(mraw) >= 136:
                    tcnt = struct.unpack_from("<I", mraw, 64)[0]
                    if tcnt <= 256 and 136 + 12 * tcnt <= len(mraw):
                        for i in range(tcnt):
                            tid = struct.unpack_from("<Q", mraw, 136 + 4 * tcnt + 8 * i)[0]
                            if tid:
                                if _main_bytes((tid, TEX_T)) is None:
                                    raise RuntimeError(f"Missing skybox ship texture 0x{tid:016x}")
                                closure.add((tid, TEX_T))
                    cur_mid = struct.unpack_from("<Q", mraw, 24)[0]
                else:
                    cur_mid = 0
    return closure


def build_clones_v8(
    *,
    v7_dir: Path,
    v8_dir: Path,
    all_droids_dir: Path,
    native_data_dir: Path,
    native_index_path: Path,
    lua_source_path: Path,
    receipt_out: Path | None = None,
    stream_alignment: int = 16,
) -> dict[str, Any]:
    v7_r = v7_dir.resolve()
    v8_r = v8_dir.resolve()
    stage_r = v8_r.with_name(v8_r.name + ".staging_tmp")
    _assert_disjoint_paths(v7_r, v8_r, "v7_dir", "v8_dir")
    _assert_disjoint_paths(v7_r, stage_r, "v7_dir", "stage_dir")
    _assert_disjoint_paths(v8_r, stage_r, "v8_dir", "stage_dir")
    if receipt_out is not None:
        rec_r = receipt_out.resolve()
        _assert_disjoint_paths(v7_r, rec_r, "v7_dir", "receipt_out")
        _assert_disjoint_paths(v8_r, rec_r, "v8_dir", "receipt_out")
        _assert_disjoint_paths(stage_r, rec_r, "stage_dir", "receipt_out")
    else:
        rec_r = None

    v7_exp_sha_before = sha256_file(v7_r / "clonedivers-export.json")
    v7_man_sha_before = sha256_file(v7_r / "manifest.json")
    v7_inodes = verify_v7_baseline_full(v7_r, check_all_hashes=False)
    if rec_r is not None and rec_r.exists() and _inode_key(rec_r) in v7_inodes:
        raise ValueError(f"receipt_out ({rec_r}) collides with a clones-full-v7 inode")

    touched_names = (
        "9ba626afa44a3aa3.patch_22",
        "9ba626afa44a3aa3.patch_35",
        "9ba626afa44a3aa3.patch_35.stream",
        "9ba626afa44a3aa3.patch_35.gpu_resources",
        "9ba626afa44a3aa3.patch_47",
        "9ba626afa44a3aa3.patch_47.stream",
        "9ba626afa44a3aa3.patch_47.gpu_resources",
    )
    touched_set = set(touched_names)

    exp_doc = json.loads((v7_r / "clonedivers-export.json").read_text(encoding="utf-8-sig"))
    for row in exp_doc["Selection"]["Files"]:
        if row["Name"] in touched_set:
            if sha256_file(v7_r / row["Name"]) != row["Sha256"]:
                raise ValueError(f"Pre-build v7 SHA mismatch on {row['Name']}")

    nat = NATIVE_ARCH.NativeSlim(native_data_dir)
    native_index = json.loads(native_index_path.read_text(encoding="utf-8"))

    v7_wins: dict[tuple[int, int], P.Resource] = {}
    for pnum in range(48):
        mp = v7_r / f"9ba626afa44a3aa3.patch_{pnum}"
        comps = tuple(mp.with_name(mp.name + s) for s in P.SUFFIXES)
        for r in P.directory(mp):
            v7_wins[(r[0], r[1])] = P.Resource(mp, r, comps)

    header_72 = (v7_r / "9ba626afa44a3aa3.patch_0").read_bytes()[:72]

    if stage_r.exists():
        shutil.rmtree(stage_r)
    stage_r.mkdir(parents=True, exist_ok=True)

    try:
        # Link ONLY explicit unchanged files declared in clonedivers-export.json (144 entries total)
        linked_count = 0
        for row in exp_doc["Selection"]["Files"]:
            fname = row["Name"]
            if fname in touched_set:
                continue
            src_p = v7_r / fname
            dst_p = stage_r / fname
            if row["Size"] == 0:
                dst_p.write_bytes(b"")
            else:
                os.link(src_p, dst_p)
            linked_count += 1

        # --- 1. Deliverable #4: Rebase FX-12 Shield Generator Relay audio in patch_22 MAIN ---
        mp22_v7 = v7_r / "9ba626afa44a3aa3.patch_22"
        comps22_v7 = tuple(mp22_v7.with_name(mp22_v7.name + s) for s in P.SUFFIXES)
        rows22 = P.directory(mp22_v7)
        old_fx12_bank = next(
            P.Resource(mp22_v7, r, comps22_v7).parts()[0]
            for r in rows22
            if r[:2] == (FX12_BANK_ID, BANK_T)
        )

        bk_pr = native_index[f"{FX12_BANK_ID:016x}.{BANK_T:016x}"][0]
        nat_fx12_bank = nat.read(bk_pr["archive"], bk_pr["row"][2], bk_pr["row"][7])
        dep_pr = native_index[f"{FX12_BANK_ID:016x}.{DEP_T:016x}"][0]
        nat_fx12_dep = nat.read(dep_pr["archive"], dep_pr["row"][2], dep_pr["row"][7])

        rebased_fx12_bank, fx12_migs, fx12_report = HBR.rebase_bank(RPA, old_fx12_bank, nat_fx12_bank)
        if fx12_migs or fx12_report["authoredEmbeddedSamplesRetained"] != 102:
            raise RuntimeError(f"Unexpected FX-12 rebase result: migs={len(fx12_migs)} report={fx12_report}")
        fx12_chunks = RPA.chunks(rebased_fx12_bank)
        if len(fx12_chunks[b"HIRC"]) != 22530:
            raise RuntimeError(f"Expected 22,530-byte HIRC on rebased FX-12 bank, got {len(fx12_chunks[b'HIRC'])}")

        p22_comp_sizes = (comps22_v7[1].stat().st_size, comps22_v7[2].stat().st_size)
        new_p22_main = rewrite_main_only(
            mp22_v7.read_bytes(),
            p22_comp_sizes,
            {
                (FX12_BANK_ID, BANK_T): rebased_fx12_bank,
                (FX12_BANK_ID, DEP_T): nat_fx12_dep,
            },
        )
        dst_p22 = stage_r / "9ba626afa44a3aa3.patch_22"
        dst_p22.write_bytes(new_p22_main)
        pf22 = PREFLIGHT.inspect_path(dst_p22, p22_comp_sizes)
        if not pf22["passed"]:
            raise RuntimeError(f"patch_22 preflight failed: {pf22['issues']}")

        # --- 2. Deliverable #1 & #2: Build Acclamator, Lucrehulk, VFX UNITs + skybox package + cis_fleet.lua ---
        mp35_v7 = v7_r / "9ba626afa44a3aa3.patch_35"
        comps35_v7 = tuple(mp35_v7.with_name(mp35_v7.name + s) for s in P.SUFFIXES)
        p35_resources: dict[tuple[int, int], Any] = {}
        for r in P.directory(mp35_v7):
            if (r[0], r[1]) == (CIS_FLEET_LUA_ID, LUA_T):
                continue  # Replaced specifically via embed_lua_addon below
            p35_resources[(r[0], r[1])] = P.Generated(P.Resource(mp35_v7, r, comps35_v7).parts())

        prov_pr = native_index[f"{TEMPLATE_SKYBOX_UNIT:016x}.{UNIT_T:016x}"][0]
        stk_prov_main = nat.read(prov_pr["archive"], prov_pr["row"][2], prov_pr["row"][7])
        v7_prov_main, _, v7_prov_gpu = p35_resources[(TEMPLATE_SKYBOX_UNIT, UNIT_T)].parts()
        tmpl_emis_mat = p35_resources[(TEMPLATE_EMIS_MAT, MAT_T)].parts()[0]
        tmpl_1x1_tex = p35_resources[(TEMPLATE_1X1_TEX, TEX_T)].parts()[0]

        sky_new_res, sky_native_deps, sky_report = build_all_skybox_assets(
            stk_prov_main,
            v7_prov_main,
            v7_prov_gpu,
            tmpl_emis_mat,
            tmpl_1x1_tex,
            native_index,
            set(v7_wins.keys()),
        )
        p35_resources.update(sky_new_res)

        # Start from v7 override of 0xd7c2e611770fa32f if present, else native 25480438
        if (SKYBOX_PACKAGE_ID, PACKAGE_T) in v7_wins:
            stk_sky_pkg = v7_wins[(SKYBOX_PACKAGE_ID, PACKAGE_T)].parts()[0]
        else:
            pkg_pr = native_index[f"{SKYBOX_PACKAGE_ID:016x}.{PACKAGE_T:016x}"][0]
            stk_sky_pkg = nat.read(pkg_pr["archive"], pkg_pr["row"][2], pkg_pr["row"][7])
        stk_pkg_cnt = struct.unpack_from("<I", stk_sky_pkg, 8)[0]
        existing_pkg_entries = {(rid, kind) for kind, rid in struct.iter_unpack("<QQ", stk_sky_pkg[16:])}
        existing_ship_closure = collect_existing_skybox_closure(v7_wins, native_index, nat)

        wanted_pkg_entries = (
            set(p35_resources.keys())
            | sky_native_deps
            | existing_ship_closure
        ) - existing_pkg_entries - {(SKYBOX_PACKAGE_ID, PACKAGE_T)}
        added_pkg_sorted = sorted(wanted_pkg_entries, key=lambda k: (k[1], k[0]))
        ext_pkg_buf = bytearray(stk_sky_pkg)
        ext_pkg_buf.extend(b"".join(struct.pack("<QQ", kind, rid) for rid, kind in added_pkg_sorted))
        struct.pack_into("<I", ext_pkg_buf, 8, stk_pkg_cnt + len(added_pkg_sorted))
        p35_resources[(SKYBOX_PACKAGE_ID, PACKAGE_T)] = P.Generated((bytes(ext_pkg_buf), b"", b""))

        dst_p35 = stage_r / "9ba626afa44a3aa3.patch_35"
        P.write_archive(dst_p35, header_72, p35_resources, stream_alignment=stream_alignment)

        lua_bytes = lua_source_path.read_bytes()
        embedded_p35_main = embed_lua_addon(dst_p35.read_bytes(), lua_bytes)
        dst_p35.write_bytes(embedded_p35_main)
        p35_stm = dst_p35.with_name(dst_p35.name + ".stream")
        p35_gpu = dst_p35.with_name(dst_p35.name + ".gpu_resources")
        pf35 = PREFLIGHT.inspect_path(dst_p35, (p35_stm.stat().st_size, p35_gpu.stat().st_size))
        if not pf35["passed"]:
            raise RuntimeError(f"patch_35 preflight failed: {pf35['issues']}")

        # --- 3. Deliverable #3: Add CIS HMP Gunship (`0x282eb766c1ffa6a1`) + surface closure to patch_47 ---
        mp47_v7 = v7_r / "9ba626afa44a3aa3.patch_47"
        comps47_v7 = tuple(mp47_v7.with_name(mp47_v7.name + s) for s in P.SUFFIXES)
        p47_resources: dict[tuple[int, int], Any] = {
            (r[0], r[1]): P.Generated(P.Resource(mp47_v7, r, comps47_v7).parts())
            for r in P.directory(mp47_v7)
        }

        gunship_added: list[dict[str, Any]] = []
        for src_pnum, rid, rkind in HMP_GUNSHIP_CLOSURE_SPECS:
            ad_mp = all_droids_dir / f"9ba626afa44a3aa3.patch_{src_pnum}"
            ad_comps = tuple(ad_mp.with_name(ad_mp.name + s) for s in P.SUFFIXES)
            ad_row = next(r for r in P.directory(ad_mp) if r[:2] == (rid, rkind))
            parts = P.Resource(ad_mp, ad_row, ad_comps).parts()
            p47_resources[(rid, rkind)] = P.Generated(parts)
            gunship_added.append({
                "sourcePatch": src_pnum,
                "id": f"0x{rid:016x}",
                "type": f"0x{rkind:016x}",
                "sizes": [len(b) for b in parts],
            })

        dst_p47 = stage_r / "9ba626afa44a3aa3.patch_47"
        P.write_archive(dst_p47, header_72, p47_resources, stream_alignment=stream_alignment)
        p47_stm = dst_p47.with_name(dst_p47.name + ".stream")
        p47_gpu = dst_p47.with_name(dst_p47.name + ".gpu_resources")
        pf47 = PREFLIGHT.inspect_path(dst_p47, (p47_stm.stat().st_size, p47_gpu.stat().st_size))
        if not pf47["passed"]:
            raise RuntimeError(f"patch_47 preflight failed: {pf47['issues']}")

        # --- 4. Update clonedivers-export.json & manifest.json in stage_r ---
        exp_v8 = copy.deepcopy(exp_doc)
        exp_v8["Selection"]["Version"] = "2026.12.02-v8"
        updated_file_hashes: dict[str, dict[str, Any]] = {}
        for row in exp_v8["Selection"]["Files"]:
            fname = row["Name"]
            fpath = stage_r / fname
            if not fpath.is_file():
                raise FileNotFoundError(f"Missing expected staged v8 file {fpath}")
            if fname in touched_set:
                new_sz = fpath.stat().st_size
                new_sha = sha256_file(fpath)
                old_sha = row["Sha256"]
                row["Size"] = new_sz
                row["Sha256"] = new_sha
                if row.get("Url") and old_sha in row["Url"]:
                    row["Url"] = row["Url"].replace(old_sha, new_sha)
                updated_file_hashes[fname] = {
                    "size": new_sz,
                    "sha256": new_sha,
                    "previousSha256": old_sha,
                }

        (stage_r / "clonedivers-export.json").write_text(
            json.dumps(exp_v8, indent=2) + "\n", encoding="utf-8"
        )
        man_doc = json.loads((v7_r / "manifest.json").read_text(encoding="utf-8-sig"))
        man_doc["Name"] = "Clonedivers 2026.12.02-v8 (full)"
        (stage_r / "manifest.json").write_text(
            json.dumps(man_doc, indent=2) + "\n", encoding="utf-8"
        )

        # Promote staged directory into final v8_r
        if v8_r.exists():
            shutil.rmtree(v8_r)
        stage_r.replace(v8_r)
    except Exception:
        if stage_r.exists():
            shutil.rmtree(stage_r, ignore_errors=True)
        raise

    receipt = {
        "pack": str(v8_r),
        "baselineUntouched": str(v7_r),
        "gameBuild": "25480438",
        "linkedUnchangedFiles": linked_count,
        "updatedFiles": updated_file_hashes,
        "skyboxAssets": sky_report,
        "skyboxPackage": {
            "id": f"0x{SKYBOX_PACKAGE_ID:016x}",
            "nativeEntryCount": stk_pkg_cnt,
            "addedEntryCount": len(added_pkg_sorted),
            "finalEntryCount": stk_pkg_cnt + len(added_pkg_sorted),
        },
        "cisFleetLua": {
            "path": str(lua_source_path),
            "sha256": sha256_bytes(lua_bytes),
            "bytes": len(lua_bytes),
        },
        "hmpGunshipClosure": gunship_added,
        "fx12ShieldRelayRebase": {
            "bankId": f"0x{FX12_BANK_ID:016x}",
            "oldBytes": len(old_fx12_bank),
            "rebasedBytes": len(rebased_fx12_bank),
            "rebasedSha256": sha256_bytes(rebased_fx12_bank),
            "hircBytes": len(fx12_chunks[b"HIRC"]),
            "depBytes": len(nat_fx12_dep),
            "depSha256": sha256_bytes(nat_fx12_dep),
            "report": fx12_report,
        },
        "exportJsonSha256": sha256_file(v8_r / "clonedivers-export.json"),
        "manifestJsonSha256": sha256_file(v8_r / "manifest.json"),
    }

    if rec_r is not None:
        v8_inodes = {_inode_key(p) for p in v8_r.iterdir() if p.is_file()}
        if rec_r.exists() and (_inode_key(rec_r) in v7_inodes or _inode_key(rec_r) in v8_inodes):
            raise ValueError(f"receipt_out ({rec_r}) collides with a pack file inode")
        rec_r.parent.mkdir(parents=True, exist_ok=True)
        tmp_rec = rec_r.with_name(rec_r.name + ".tmp")
        tmp_rec.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
        tmp_rec.replace(rec_r)

    # Full 144-file SHA-256 + metadata check on clones-full-v7 AFTER all writes complete
    verify_v7_baseline_full(v7_r, check_all_hashes=True)
    if sha256_file(v7_r / "clonedivers-export.json") != v7_exp_sha_before:
        raise RuntimeError("clones-full-v7 clonedivers-export.json changed!")
    if sha256_file(v7_r / "manifest.json") != v7_man_sha_before:
        raise RuntimeError("clones-full-v7 manifest.json changed!")

    return receipt


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--v7-dir",
        type=Path,
        default=Path("C:/Users/goode/Clonedivers-QA/exports/clones-full-v7"),
    )
    parser.add_argument(
        "--v8-dir",
        type=Path,
        default=Path("C:/Users/goode/Clonedivers-QA/exports/clones-full-v8"),
    )
    parser.add_argument(
        "--all-droids-dir",
        type=Path,
        default=Path("D:/ClaudeWork/swarm-packs/clones-r26/staged/all-droids/full"),
    )
    parser.add_argument(
        "--native-data",
        type=Path,
        default=Path("D:/HellForge/game/data"),
    )
    parser.add_argument(
        "--native-index",
        type=Path,
        default=Path("D:/ClaudeWork/empire-forge/native-index-25480438.json"),
    )
    parser.add_argument(
        "--lua-source",
        type=Path,
        default=REPO_ROOT / "forge-mods/cis-fleet/src/cis_fleet.lua",
    )
    parser.add_argument(
        "--receipt-out",
        type=Path,
        default=None,
    )
    args = parser.parse_args(argv)
    receipt = build_clones_v8(
        v7_dir=args.v7_dir,
        v8_dir=args.v8_dir,
        all_droids_dir=args.all_droids_dir,
        native_data_dir=args.native_data,
        native_index_path=args.native_index,
        lua_source_path=args.lua_source,
        receipt_out=args.receipt_out,
    )
    print(json.dumps(receipt, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
