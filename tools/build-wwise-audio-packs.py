#!/usr/bin/env python3
"""Rebuild the local 25480438 Clones r30 and Empire r59 audio candidates from donor packs.

Use --help for the offline inputs. The output must be a fresh folder.
Run verify-wwise-audibility.py on the resulting catalogs and staged views.
"""
from __future__ import annotations

from collections import defaultdict
import argparse
import copy
import hashlib
import importlib
import itertools
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import wave
import tempfile
from typing import Any

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
sys.path.insert(0, str(REPO / "tools" / "empire-forge"))

A = importlib.import_module("rebase-player-audio")
B = importlib.import_module("hd2-bank-rebase")
PRE = importlib.import_module("slim-archive-preflight")
EP = importlib.import_module("empire_port")

ROW = struct.Struct("<7Q6I")
BANK = A.BANK
DEP = A.DEP
STREAM = A.STREAM
UNIT = 0xE0A48D0BE9A7453F
AIRCRAFT = {
    0x4E401CC877093220,
    0xF62538008A0EDC18,
    0x81787742B65C43F4,
    0x8BFC3E7B58CDA44B,
    0x686E5E936D3886FE,
}
STD_VO_ID = 0xB7CC016F2537E3D3
WEAPONS_SE_ID = 0x4D19345D84E25BEB
WEAPONS_BOTS_ID = 0x2F052F3AD5A1D42B
STREAM_WRAP_PREFIX = bytes.fromhex("D82F767800000000")

V = importlib.import_module("verify-wwise-audibility")


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def save_json(path: Path, obj: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(obj, indent=2) + "\n", encoding="utf-8", newline="\n")


murmur64 = V.murmur64


def parse_rows(data: bytes) -> list[tuple[int, ...]]:
    _, nt, nf = struct.unpack_from("<III", data, 0)
    return list(ROW.iter_unpack(data[72 + nt * 32 : 72 + nt * 32 + nf * 80]))


def parse_dir(path: Path) -> list[tuple[int, ...]]:
    with path.open("rb") as f:
        hdr = f.read(72)
        _, nt, nf = struct.unpack_from("<III", hdr, 0)
        return parse_rows(hdr + f.read(nt * 32 + nf * 80))


def repack_main_only(data: bytes, replacements: dict[tuple[int, int], bytes]) -> bytes:
    """Repack MAIN payload slices in-place while preserving exact directory order & companion offsets."""
    rs = parse_rows(data)
    _, nt, nf = struct.unpack_from("<III", data, 0)
    table = 72 + nt * 32
    end = table + nf * 80
    output = bytearray(data[:end])
    output.extend(bytes((end + 8 + 255) // 256 * 256 - end))
    for i, original in enumerate(rs):
        row = list(original)
        payload = replacements.get((row[0], row[1]), data[row[2] : row[2] + row[7]])
        output.extend(bytes(-len(output) % 16))
        row[2], row[7] = len(output), len(payload)
        output.extend(payload)
        if row[1] == STREAM:
            output.extend(bytes(max(0, 16 - len(payload))))
        ROW.pack_into(output, table + i * 80, *row)
    output.extend(bytes(-len(output) % 16))
    result = bytes(output)
    for before, after in zip(rs, parse_rows(result), strict=True):
        assert before[:2] == after[:2]
        assert before[3:7] == after[3:7] and before[8:] == after[8:]
        assert result[after[2] : after[2] + after[7]] == replacements.get(
            (before[0], before[1]), data[before[2] : before[2] + before[7]]
        )
    return result


def format_tag(raw: bytes) -> int | None:
    if len(raw) < 20 or raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
        return None
    at = 12
    while at + 8 <= len(raw):
        tag, size = struct.unpack_from("<4sI", raw, at)
        if tag == b"fmt ":
            return struct.unpack_from("<H", raw, at + 8)[0]
        at += 8 + size + (size % 2)
    return None


selected_entry = V.entry_selected


def decode_wem_duration_seconds(wem: bytes, cli: Path) -> float:
    with tempfile.TemporaryDirectory() as td:
        in_p = Path(td) / "in.wem"
        out_p = Path(td) / "out.wav"
        in_p.write_bytes(wem)
        p = subprocess.run([str(cli), "-i", "-o", str(out_p), str(in_p)], capture_output=True)
        if p.returncode != 0 or not out_p.is_file():
            raise ValueError("Could not decode donor sample duration")
        with wave.open(str(out_p), "rb") as wf:
            return wf.getnframes() / max(wf.getframerate(), 1)


def load_folder_banks_and_streams(folder: Path) -> tuple[dict[int, bytes], dict[int, bytes]]:
    banks: dict[int, bytes] = {}
    streams: dict[int, bytes] = {}
    mains = sorted(
        [p for p in folder.iterdir() if p.is_file() and re.fullmatch(r"[0-9a-f]{16}\.patch_\d+", p.name)],
        key=lambda p: int(p.name.split("patch_")[1]),
    )
    for mp in mains:
        d = mp.read_bytes()
        rows = parse_rows(d)
        for r in rows:
            if r[1] == BANK:
                banks[r[0]] = d[r[2] : r[2] + r[7]]
        sr = [r for r in rows if r[1] == STREAM and r[8] > 0]
        sp = mp.with_name(mp.name + ".stream")
        if sr and sp.is_file():
            with sp.open("rb") as f:
                for r in sr:
                    f.seek(r[3])
                    streams[r[0]] = f.read(r[8])
    return banks, streams


def selector_sig(e: dict[str, Any]) -> tuple[tuple[str, ...], str | None, str | None]:
    return (tuple(sorted(e["modes"])), e.get("option"), e.get("unlessOption"))


def stage_view(cat: dict, cat_sha: str, mode: str, tier: str, opts_dict: dict[str, bool], blob_paths: dict[str, Path],
               out_dir: Path, guid: str, title: str, *, launcher_names: bool = False) -> dict:
    out_dir.mkdir(parents=True)
    active_opts = {k for k, v in opts_dict.items() if v}
    selected = [e for e in cat["pack"]["files"] if selected_entry(e, tier, mode, active_opts)]
    if launcher_names:
        selected = V.selection_entries(cat["pack"], tier, mode, active_opts)
    assert len({e["name"] for e in selected}) == len(selected)

    export_files = []
    linked = 0
    empty_written = 0
    for e in selected:
        if not re.fullmatch(r"[0-9a-f]{16}\.patch_\d+(?:\.stream|\.gpu_resources)?", e["name"]):
            raise ValueError(f"Unexpected patch name: {e}")
        dst = out_dir / e["name"]
        if e["size"] == 0:
            dst.write_bytes(b"")
            empty_written += 1
        else:
            src = blob_paths[e["sha256"]].resolve()
            try:
                os.link(src, dst)
                linked += 1
            except OSError:
                shutil.copy2(src, dst)
        assert dst.stat().st_size == e["size"]
        export_files.append(
            {
                "Name": e["name"],
                "Url": e["url"],
                "Size": e["size"],
                "Sha256": e["sha256"],
                "Option": e.get("option"),
                "UnlessOption": e.get("unlessOption"),
                "Modes": e["modes"],
                "TextureProfiles": e.get("textureProfiles"),
            }
        )

    manifest = {
        "Version": 1,
        "Guid": guid,
        "Name": f"{title} {cat['pack']['version']} ({tier})",
        "Description": "Star Wars pack for HellForge. Choose difficulties 1\u201312 in game. In-game audio check pending.",
        "Options": [],
    }
    export_doc = {
        "Format": 1,
        "Selection": {
            "Mode": mode,
            "Texture": tier,
            "Version": cat["pack"]["version"],
            "GameBuild": "25480438",
            "ManifestSha256": cat_sha,
            "Options": opts_dict,
            "Files": export_files,
        },
        "RuntimeTested": False,
    }
    save_json(out_dir / "manifest.json", manifest)
    save_json(out_dir / "clonedivers-export.json", export_doc)

    manifest_sha = sha256_file(out_dir / "manifest.json")
    export_sha = sha256_file(out_dir / "clonedivers-export.json")
    # Canonical HellForge pack content hash over sorted files (pack.<guid>|<version>\n<file>|<SHA256>\n...)
    canonical_lines = [f"pack.{guid}|{cat['pack']['version']}\n"]
    canonical_lines.append(f"manifest.json|{manifest_sha.upper()}\n")
    canonical_lines.append(f"clonedivers-export.json|{export_sha.upper()}\n")
    for e in sorted(selected, key=lambda x: x["name"]):
        canonical_lines.append(f"{e['name']}|{e['sha256'].upper()}\n")
    canonical_content_hash = sha256_bytes("".join(canonical_lines).encode("utf-8"))

    return {
        "packId": f"pack.{guid}",
        "tier": tier,
        "mode": mode,
        "path": str(out_dir),
        "fileCount": len(selected),
        "totalBytes": sum(e["size"] for e in selected),
        "hardlinkedFiles": linked,
        "emptyFiles": empty_written,
        "catalogManifestSha256": cat_sha,
        "packManifestJsonSha256": manifest_sha,
        "clonediversExportJsonSha256": export_sha,
        "canonicalTreeContentHash": canonical_content_hash,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--packs", type=Path, required=True, help="Donor pack staging root")
    parser.add_argument("--r46", type=Path, required=True, help="Empire r46 folder with patch triplets")
    parser.add_argument("--native-data", type=Path, required=True)
    parser.add_argument("--native-index", type=Path, required=True)
    parser.add_argument("--blob-root", type=Path, action="append", default=[])
    parser.add_argument("--peak-cache", type=Path, help="Existing SHA256 to decoded 16-bit peak cache")
    parser.add_argument("--audit-routing", action="store_true",
                        help="Audit actual emitted launcher views and record ordered Wwise routes")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run without -O to retain pack invariant checks")
    cli = B.find_vgmstream_cli()
    if cli is None:
        parser.error("Set VGMSTREAM_CLI to the vgmstream-cli path")
    BASE = args.packs.resolve()
    output = args.out.resolve()
    output.mkdir(parents=True)
    PEAK_CACHE_PATH = output / "wem_peaks_cache.json"
    if args.peak_cache:
        shutil.copyfile(args.peak_cache, PEAK_CACHE_PATH)

    baseline = V.NativeAudioBaseline(args.native_data, args.native_index)
    stock = baseline.resource
    nat_idx = baseline.index
    bank_names = baseline.bank_names

    def refresh_prefetches(bank, streams):
        def resolve(src, localized, size):
            prefix = "content/audio/us/" if localized else "content/audio/"
            sid = murmur64(prefix + str(src))
            full = streams[sid][1] if sid in streams else stock(sid, STREAM, 1)
            return full[:size]
        return B.sync_stream_prefetches(A, bank, resolve)[0]

    print("1. Loading r46, Clones r28/r29, and Empire r57/r58 donor references...", flush=True)
    r46_banks, r46_streams = load_folder_banks_and_streams(args.r46)
    cln_r28_full_banks, _ = load_folder_banks_and_streams(BASE / "clones-r28-local03" / "full")

    c28_cat = json.loads((REPO / "Clonedivers/Resources/hellforge-clones-r28.json").read_text("utf-8"))
    c29_cat = json.loads((REPO / "Clonedivers/Resources/hellforge-clones-r29.json").read_text("utf-8"))
    e57_cat = json.loads((BASE / "empire-r57-local01/release-template/hellforge-empire-r57.json").read_text("utf-8"))
    e58_cat = json.loads((REPO / "Clonedivers/Resources/hellforge-empire-r58.json").read_text("utf-8"))

    c29_res = json.loads((BASE / "clones-r29-local01/source-resolution.json").read_text("utf-8"))["paths"]
    e58_res = json.loads((BASE / "empire-r58-audio-base/source-resolution.json").read_text("utf-8"))["paths"]

    # Build needed blob table across c28, c29, e57, e58 (all MAINs + full/shared streams + selected full/lighter views for staging)
    clones_stage_opts = {"commandos", "droids", "mixed-droids", "aimpoints", "covenant", "mixed-covenant"}
    empire_stage_opts = {"droids", "mixed-droids", "aimpoints", "covenant", "mixed-covenant", "empire"}
    needed_blobs: dict[str, int] = {}
    for cat in (c28_cat, e57_cat):
        for e in cat["pack"]["files"]:
            if not e["name"].endswith((".stream", ".gpu_resources")):
                needed_blobs[e["sha256"]] = e["size"]
    for is_emp, cat, mode, sopts in [
        (False, c29_cat, "commandos", clones_stage_opts),
        (True, e58_cat, "empire", empire_stage_opts),
    ]:
        for e in cat["pack"]["files"]:
            if not e["name"].endswith((".stream", ".gpu_resources")):
                needed_blobs[e["sha256"]] = e["size"]
            elif e["name"].endswith(".stream") and (not is_emp or "full" in e.get("textureProfiles", ["full"])):
                needed_blobs[e["sha256"]] = e["size"]
            elif any(selected_entry(e, t, mode, sopts) for t in ("full", "lighter")):
                needed_blobs[e["sha256"]] = e["size"]

    roots = [BASE / subdir for subdir in (
        "clones-r29-local01/rebased-blobs", "clones-r29-local01/source-blobs",
        "empire-r58-local01/blobs", "empire-r58-audio-base/rebased-blobs",
        "empire-r58-audio-base/source-blobs", "empire-r57-local01/repaired-blobs",
        "empire-r57-local01/source-blobs", "clones-r28-local03", "empire-r55/blobs", "blob-cache",
    )]
    known = {h: Path(p) for h, p in {**c29_res, **e58_res}.items()
             if h in needed_blobs and Path(p).is_file() and Path(p).stat().st_size == needed_blobs[h]}
    required = {h: n for h, n in needed_blobs.items() if n and h not in known}
    blob_paths = known | V.resolve_blob_index(required, args.blob_root + roots)
    missing = [h for h, n in needed_blobs.items() if n and h not in blob_paths]
    if missing:
        raise FileNotFoundError(f"Missing {len(missing)} donor blobs: {missing[:5]}")
    for h, n in needed_blobs.items():
        if n and sha256_file(blob_paths[h]) != h:
            raise ValueError(f"Missing or corrupted donor blob {h}")

    print(f"   Resolved {len(blob_paths)} local blobs across Clones + Empire.", flush=True)

    # Extract pre-wipe `old` bank bytes keyed by (is_empire, patch_name, selector_sig, bank_id) from r28 and r57!
    prewipe_old_banks: dict[tuple[bool, str, tuple[Any, ...], int], bytes] = {}
    for is_emp, src_cat in [(False, c28_cat), (True, e57_cat)]:
        seen_shas = set()
        for e in src_cat["pack"]["files"]:
            if e["name"].endswith((".stream", ".gpu_resources")):
                continue
            key_prefix = (is_emp, e["name"], selector_sig(e))
            if e["sha256"] in seen_shas and any(k[:3] == key_prefix for k in prewipe_old_banks):
                continue
            seen_shas.add(e["sha256"])
            raw_main = blob_paths[e["sha256"]].read_bytes()
            for r in parse_rows(raw_main):
                if r[1] == BANK:
                    prewipe_old_banks.setdefault((*key_prefix, r[0]), raw_main[r[2] : r[2] + r[7]])

    # Precompute WEM peak cache across all donor banks & streams
    whole_wems: list[bytes] = []
    for braw in itertools.chain(prewipe_old_banks.values(), r46_banks.values(), cln_r28_full_banks.values()):
        for w in A.media(A.chunks(braw)).values():
            if len(w) >= 12 and struct.unpack_from("<I", w, 4)[0] + 8 <= len(w):
                whole_wems.append(w)
    for bid in {k[3] for k in prewipe_old_banks} | set(r46_banks):
        for w in A.media(A.chunks(stock(bid, BANK, 0))).values():
            if len(w) >= 12 and struct.unpack_from("<I", w, 4)[0] + 8 <= len(w):
                whole_wems.append(w)

    peaks = B.precompute_wem_peaks(whole_wems, cache_path=PEAK_CACHE_PATH, workers=6, max_bytes=None)

    # =========================================================================
    # PART A: EMPIRE 2026.12.10-r59
    # =========================================================================
    print("\n=== BUILDING EMPIRE 2026.12.10-r59 ===", flush=True)
    emp_out = output / "empire-r59-local03"
    emp_blobs_dir = emp_out / "blobs"
    emp_rel_dir = emp_out / "release-template"
    emp_blobs_dir.mkdir(parents=True, exist_ok=True)
    emp_rel_dir.mkdir(parents=True, exist_ok=True)

    emp_version = "2026.12.10-r59"
    emp_tag = f"pack-{emp_version}-files"
    emp_cat = copy.deepcopy(e58_cat)
    emp_entries = emp_cat["pack"]["files"]

    # 1. Scan full-tier Empire r58 winning streams to find missing Helldiver_Standard_VO streams & any silent streams
    emp_full_opts = {"droids", "mixed-droids", "aimpoints", "covenant", "mixed-covenant", "empire"}
    emp_full_active = [e for e in emp_entries if selected_entry(e, "full", "empire", emp_full_opts)]
    emp_full_mains = sorted(
        [e for e in emp_full_active if not e["name"].endswith((".stream", ".gpu_resources"))],
        key=lambda e: int(e["name"].split("patch_")[1]),
    )
    emp_full_streams_by_name = {e["name"]: e for e in emp_full_active if e["name"].endswith(".stream")}

    emp_existing_streams: dict[int, tuple[str, bytes]] = {}
    for me in emp_full_mains:
        mp = blob_paths[me["sha256"]]
        sr = [r for r in parse_dir(mp) if r[1] == STREAM and r[8] > 0]
        if not sr:
            continue
        sp = blob_paths[emp_full_streams_by_name[me["name"] + ".stream"]["sha256"]]
        with sp.open("rb") as f:
            for r in sr:
                f.seek(r[3])
                raw = f.read(r[8])
                emp_existing_streams[r[0]] = (me["name"], raw)
                whole_wems.append(raw)

    peaks = B.precompute_wem_peaks(whole_wems, cache_path=PEAK_CACHE_PATH, workers=6, max_bytes=None)

    # Resolve both prefetched and external Standard VO streams by native ID.
    stk_std_graph = B.parse_hirc_v154(A.chunks(stock(STD_VO_ID, BANK, 0))[b"HIRC"])
    p1034_added_streams: dict[int, bytes] = {}
    std_vo_restored_from_r46 = 0
    for s in stk_std_graph["sounds_by_oid"].values():
        if s["stype"] in (1, 2) and (s["plugin"] & 0xF) == 1:
            sid = murmur64(f"content/audio/{s['src_id']}")
            if sid not in emp_existing_streams or B.is_silent_wem(emp_existing_streams[sid][1], peaks):
                assert sid in r46_streams, f"Missing Helldiver_Standard_VO stream {s['src_id']} in r46!"
                r46_w = r46_streams[sid]
                assert not B.is_silent_wem(r46_w, peaks)
                p1034_added_streams[sid] = r46_w
                std_vo_restored_from_r46 += 1

    # Also check all active Empire banks for any stype=1/2 sound resolving to a silent stream in patch_1000..1033!
    emp_silent_non_std_unmuted = 0
    for (is_emp, pname, _, bid), old_braw in prewipe_old_banks.items():
        if not is_emp:
            continue
        cur_g = B.parse_hirc_v154(A.chunks(stock(bid, BANK, 0)).get(b"HIRC", bytes(4)))
        for s in cur_g["sounds_by_oid"].values():
            if s["stype"] in (1, 2) and (s["plugin"] & 0xF) == 1:
                p_dir = "content/audio/us/" if (s["bits"] & 1) else "content/audio/"
                sid = murmur64(f"{p_dir}{s['src_id']}")
                if sid in p1034_added_streams:
                    continue
                if sid in emp_existing_streams and B.is_silent_wem(emp_existing_streams[sid][1], peaks):
                    stk_st = stock(sid, STREAM, 1)
                    if not B.is_silent_wem(stk_st, peaks):
                        p1034_added_streams[sid] = stk_st
                        emp_silent_non_std_unmuted += 1

    print(
        f"   Empire patch_1034.stream additions: {len(p1034_added_streams)} streams "
        f"(Helldiver_Standard_VO from r46: {std_vo_restored_from_r46}, silent non-VO unmuted: {emp_silent_non_std_unmuted})",
        flush=True,
    )

    # 2. Build Empire patch_1034 (110 rebased + donor-restored banks + paired deps + p1034_added_streams) FIRST
    # so patch_1034's new MAIN + .stream are active when computing selector stream codec maps!
    p1034_main_entry = next(e for e in emp_entries if e["name"] == "9ba626afa44a3aa3.patch_1034")
    p1034_stream_entry = next(e for e in emp_entries if e["name"] == "9ba626afa44a3aa3.patch_1034.stream")
    p1034_orig_path = blob_paths[p1034_main_entry["sha256"]]
    p1034_orig_bytes = p1034_orig_path.read_bytes()
    p1034_header = p1034_orig_bytes[:72]

    # Effective stream format map for patch_1034 banks (all universal across Empire selectors)
    emp_effective_fmt: dict[int, int | None] = {sid: format_tag(raw) for sid, (_, raw) in emp_existing_streams.items()}
    for sid, raw in p1034_added_streams.items():
        emp_effective_fmt[sid] = format_tag(raw)

    DONOR_OVERRIDES_P1034: dict[int, list[bytes]] = {
        0x160D95832337D914: [r46_banks[0x160D95832337D914]],  # wep_smg_laser_blaster: 9 -> 42
        0x0914072DBEC9D227: [r46_banks[0x0914072DBEC9D227]],  # wep_autocannon: 9 -> 15
        0x9FBB55F24F28CA7B: [r46_banks[0x9FBB55F24F28CA7B]],  # wep_heavy_machinegun: 34 -> 82
        0x9F67023D6191941C: [cln_r28_full_banks[0x9F67023D6191941C]],  # vehicle_combat_walker: 66 -> 97
    }

    p1034_resources: dict[tuple[int, int], Any] = {}
    emp_rebased_p1034_banks: dict[int, bytes] = {}
    emp_donor_restoration_metrics: dict[str, dict[str, int]] = {}

    for r in parse_rows(p1034_orig_bytes):
        rid, typ = r[0], r[1]
        raw_part0 = p1034_orig_bytes[r[2] : r[2] + r[7]]
        if typ == BANK:
            cur_bank = stock(rid, BANK, 0)
            old_r57 = prewipe_old_banks.get((True, "9ba626afa44a3aa3.patch_1034", (("empire",), None, None), rid), raw_part0)
            cur_g = B.parse_hirc_v154(A.chunks(cur_bank).get(b"HIRC", bytes(4)))
            old_g = B.parse_hirc_v154(A.chunks(old_r57).get(b"HIRC", bytes(4)))
            st_mids = {s["src_id"] for s in cur_g["sounds_by_oid"].values() if s["stype"] in (1, 2)} | {
                s["src_id"] for s in old_g["sounds_by_oid"].values() if s["stype"] in (1, 2)
            }
            pcm_set = {
                mid for mid in st_mids
                if any(emp_effective_fmt.get(murmur64(pref + str(mid))) == 0xFFFE for pref in ("content/audio/", "content/audio/us/"))
            }
            if rid in DONOR_OVERRIDES_P1034:
                before_m = A.media(A.chunks(raw_part0))
                stock_m = A.media(A.chunks(cur_bank))
                before_aud = sum(1 for k, w in before_m.items() if w != stock_m.get(k) and not B.is_silent_wem(w, peaks))
                rebuilt, mig, proof = A.rebase_multi_donor_bank(
                    DONOR_OVERRIDES_P1034[rid],
                    cur_bank,
                    stream_pcm_media=pcm_set,
                    silent_media_detector=peaks,
                )
                after_m = A.media(A.chunks(rebuilt))
                after_aud = sum(1 for k, w in after_m.items() if w != stock_m.get(k) and not B.is_silent_wem(w, peaks))
                emp_donor_restoration_metrics[bank_names.get(rid, f"{rid:016x}")] = {
                    "beforeAudibleCustomWems": before_aud,
                    "afterAudibleCustomWems": after_aud,
                    "collateralHealed": proof["collateralMutedSoundsHealed"],
                }
            else:
                rebuilt, mig, proof = B.rebase_bank(
                    A,
                    old_r57,
                    cur_bank,
                    stream_pcm_media=pcm_set,
                    silent_media_detector=peaks,
                )
            assert not mig, f"Unexpected migration in patch_1034 bank {rid:016x}"
            emp_rebased_p1034_banks[rid] = rebuilt
            p1034_resources[(rid, BANK)] = EP.Generated((rebuilt, b"", b""))
            if f"{rid:016x}.{DEP:016x}" in nat_idx:
                p1034_resources[(rid, DEP)] = EP.Generated((stock(rid, DEP, 0), b"", b""))
        elif typ == DEP:
            if (rid, DEP) not in p1034_resources:
                p1034_resources[(rid, DEP)] = EP.Generated((stock(rid, DEP, 0), b"", b""))
        else:
            p1034_resources[(rid, typ)] = EP.Generated((raw_part0, b"", b""))

    for sid, s_wem in sorted(p1034_added_streams.items()):
        wrap = STREAM_WRAP_PREFIX + struct.pack("<I", len(s_wem))
        p1034_resources[(sid, STREAM)] = EP.Generated((wrap, s_wem, b""))

    emp_tmp = emp_out / "work"
    emp_tmp.mkdir(parents=True, exist_ok=True)
    p1034_build_main = emp_tmp / "9ba626afa44a3aa3.patch_1034"
    EP.write_archive(p1034_build_main, p1034_header, p1034_resources)
    p1034_build_stream = p1034_build_main.with_name("9ba626afa44a3aa3.patch_1034.stream")
    p1034_build_gpu = p1034_build_main.with_name("9ba626afa44a3aa3.patch_1034.gpu_resources")
    assert p1034_build_gpu.stat().st_size == 0
    assert PRE.inspect_path(p1034_build_main, (p1034_build_stream.stat().st_size, 0))["passed"]

    emp_new_blobs: dict[str, dict[str, Any]] = {}

    def register_new_blob(blobs_dir: Path, registry: dict[str, dict[str, Any]], src_file: Path, logical_name: str) -> tuple[str, int, Path]:
        digest = sha256_file(src_file)
        sz = src_file.stat().st_size
        dst = blobs_dir / digest
        if not dst.is_file():
            shutil.copy2(src_file, dst)
        blob_paths[digest] = dst
        registry[digest] = {
            "sha256": digest,
            "size": sz,
            "path": str(dst),
            "assetName": digest,
            "name": logical_name,
        }
        return digest, sz, dst

    p1034_main_sha, p1034_main_sz, _ = register_new_blob(emp_blobs_dir, emp_new_blobs, p1034_build_main, "9ba626afa44a3aa3.patch_1034")
    p1034_st_sha, p1034_st_sz, _ = register_new_blob(emp_blobs_dir, emp_new_blobs, p1034_build_stream, "9ba626afa44a3aa3.patch_1034.stream")

    p1034_old_main_sha = p1034_main_entry["sha256"]
    p1034_main_entry.update(
        sha256=p1034_main_sha,
        size=p1034_main_sz,
        url=f"https://github.com/owendavidgoode/clonedivers/releases/download/{emp_tag}/{p1034_main_sha}",
    )
    p1034_stream_entry.update(
        sha256=p1034_st_sha,
        size=p1034_st_sz,
        url=f"https://github.com/owendavidgoode/clonedivers/releases/download/{emp_tag}/{p1034_st_sha}",
    )

    # 3. Rebase all remaining Empire MAIN blobs across all 5 tiers & options!
    emp_mains = {
        e["sha256"]: e
        for e in emp_entries
        if re.search(r"\.patch_\d+$", e["name"]) and e["name"] != "9ba626afa44a3aa3.patch_1034"
    }
    emp_dirs = {h: parse_dir(blob_paths[h]) for h in emp_mains}
    emp_dirs[p1034_main_sha] = parse_dir(blob_paths[p1034_main_sha])

    # Only audio-bearing archives need the reduced tier stream files. Each
    # selector still reads its exact stream, even when offsets happen to align.
    audio_streams = {
        e["sha256"]: e["size"] for e in emp_entries
        if e["name"].endswith(".stream") and e["size"] and e["sha256"] not in blob_paths
    }
    extra_paths = V.resolve_blob_index(audio_streams, args.blob_root + roots)
    for digest, path in extra_paths.items():
        if sha256_file(path) != digest:
            raise ValueError(f"Incorrect tier-specific stream hash: {path}")
    blob_paths.update(extra_paths)

    # Build selector stream format maps across all Empire options & tiers
    emp_options = sorted({e[k] for e in emp_entries for k in ("option", "unlessOption") if k in e})
    emp_tiers = [t["id"] for t in emp_cat["pack"]["textureProfiles"]]
    emp_stream_maps: dict[str, dict[int, int | None]] = {}
    emp_contexts_by_main: dict[str, set[str]] = defaultdict(set)

    for tier, flags in itertools.product(emp_tiers, itertools.product((False, True), repeat=len(emp_options))):
        opts = {o for o, fl in zip(emp_options, flags) if fl}
        active = [e for e in emp_entries if selected_entry(e, tier, "empire", opts)]
        act_mains = [e for e in active if re.search(r"\.patch_\d+$", e["name"])]
        if len({e["name"] for e in act_mains}) != len(act_mains):
            continue
        sts = {e["name"]: e for e in active if e["name"].endswith(".stream")}
        pairs = tuple(
            (e["sha256"], sts[e["name"] + ".stream"]["sha256"])
            for e in sorted(act_mains, key=lambda e: int(e["name"].split("patch_")[1]))
        )
        skey = sha256_bytes(repr(pairs).encode())
        if skey not in emp_stream_maps:
            winners: dict[int, int | None] = {}
            for mh, sh in pairs:
                sr = [r for r in emp_dirs[mh] if r[1] == STREAM and r[8] > 0]
                if not sr:
                    continue
                if sh not in blob_paths:
                    raise FileNotFoundError(f"Missing Empire {tier} audio stream {sh}")
                with blob_paths[sh].open("rb") as f:
                    for r in sr:
                        f.seek(r[3])
                        winners[r[0]] = format_tag(f.read(min(r[8], 256)))
            emp_stream_maps[skey] = winners
        for mh, _ in pairs:
            if mh in emp_mains:
                emp_contexts_by_main[mh].add(skey)

    emp_old_weapons_se = next(
        (b for (is_emp, _, _, bid), b in prewipe_old_banks.items() if is_emp and bid == WEAPONS_SE_ID),
        None,
    )
    emp_bank_cache: dict[tuple[int, str, tuple[int, ...]], tuple[bytes, dict[str, Any]]] = {}
    emp_main_replacements: dict[str, str] = {}
    emp_aircraft_verified = 0
    emp_total_remaps = 0
    emp_total_healed = 0
    emp_audible_remaps = 0

    for h, e in emp_mains.items():
        data = blob_paths[h].read_bytes()
        assert sha256_bytes(data) == h
        repl: dict[tuple[int, int], bytes] = {}
        sig = selector_sig(e)

        for r in emp_dirs[h]:
            rid, typ = r[0], r[1]
            cur_in_r58 = data[r[2] : r[2] + r[7]]
            if typ == UNIT and rid in AIRCRAFT:
                at = struct.unpack_from("<I", cur_in_r58, 48)[0]
                cnt = struct.unpack_from("<I", cur_in_r58, at)[0]
                assert cnt == 2
                vals = [
                    struct.unpack_from("<f", cur_in_r58, at + struct.unpack_from("<I", cur_in_r58, at + 4 + j * 4)[0] + struct.unpack_from("<I", cur_in_r58, at + struct.unpack_from("<I", cur_in_r58, at + 4 + j * 4)[0] + 20)[0])[0]
                    for j in range(cnt)
                ]
                assert vals == [100.0, 100.0]
                emp_aircraft_verified += 1
            if typ != BANK:
                continue

            old_bank = prewipe_old_banks.get((True, e["name"], sig, rid), cur_in_r58)
            cur_stock = stock(rid, BANK, 0)
            og = B.parse_hirc_v154(A.chunks(old_bank).get(b"HIRC", bytes(4)))
            cg = B.parse_hirc_v154(A.chunks(cur_stock).get(b"HIRC", bytes(4)))
            mids = {s["src_id"] for s in og["sounds_by_oid"].values() if s["stype"] in (1, 2)} | {
                s["src_id"] for s in cg["sounds_by_oid"].values() if s["stype"] in (1, 2)
            }
            pcm_sets = {
                frozenset(
                    mid for mid in mids
                    if any(emp_stream_maps[k].get(murmur64(pref + str(mid))) == 0xFFFE for pref in ("content/audio/", "content/audio/us/"))
                )
                for k in emp_contexts_by_main[h]
            }
            assert len(pcm_sets) == 1
            pcm_set = set(next(iter(pcm_sets)))
            ckey = (rid, sha256_bytes(old_bank), tuple(sorted(pcm_set)))
            if ckey not in emp_bank_cache:
                extra = [emp_old_weapons_se] if (rid == WEAPONS_BOTS_ID and emp_old_weapons_se is not None) else None
                rebuilt, mig, proof = B.rebase_bank(
                    A,
                    old_bank,
                    cur_stock,
                    stream_pcm_media=pcm_set,
                    silent_media_detector=peaks,
                    extra_old_banks=extra,
                )
                for mid, m_payload in mig.items():
                    matches = [
                        stock(murmur64(pref + str(mid)), STREAM, 1)
                        for pref in ("content/audio/", "content/audio/us/")
                        if f"{murmur64(pref + str(mid)):016x}.{STREAM:016x}" in nat_idx
                    ]
                    assert m_payload in matches, f"Custom migration needs sidecar: {rid:016x}/{mid}"
                emp_bank_cache[ckey] = (rebuilt, proof)
                emp_total_remaps += proof["remappedSoundsRestored"]
                emp_total_healed += proof["collateralMutedSoundsHealed"]
                emp_audible_remaps += proof["audibleDonorRemapsVerified"]

            rebuilt, _ = emp_bank_cache[ckey]
            if bank_names.get(rid) == "content/audio/foley_player":
                rebuilt = refresh_prefetches(rebuilt, emp_existing_streams)
            if rebuilt != cur_in_r58:
                repl[(rid, BANK)] = rebuilt
                if any(rr[:2] == (rid, DEP) for rr in emp_dirs[h]):
                    stk_dep = stock(rid, DEP, 0)
                    dep_row = next(rr for rr in emp_dirs[h] if rr[:2] == (rid, DEP))
                    if data[dep_row[2] : dep_row[2] + dep_row[7]] != stk_dep:
                        repl[(rid, DEP)] = stk_dep

        if repl:
            repacked = repack_main_only(data, repl)
            tmp_f = emp_tmp / f"repacked_{h}"
            tmp_f.write_bytes(repacked)
            assert PRE.inspect_path(tmp_f)["passed"]
            nh, nsz, _ = register_new_blob(emp_blobs_dir, emp_new_blobs, tmp_f, e["name"])
            emp_main_replacements[h] = nh

    assert emp_aircraft_verified == 25, f"Expected 25 Empire aircraft UNITs verified, got {emp_aircraft_verified}"

    emp_changed_entries = 2  # patch_1034 + patch_1034.stream already updated above
    for e in emp_entries:
        if e["sha256"] in emp_main_replacements:
            nh = emp_main_replacements[e["sha256"]]
            info = emp_new_blobs[nh]
            e.update(
                sha256=nh,
                size=info["size"],
                url=f"https://github.com/owendavidgoode/clonedivers/releases/download/{emp_tag}/{nh}",
            )
            emp_changed_entries += 1

    emp_cat["pack"]["version"] = emp_version
    emp_cat["pack"]["notes"] += (
        f" {emp_version} restores Imperial voices, droid and walker audio, and missing blaster sounds. "
        "Player movement sounds now use the matching stream prefixes. Visual assets are unchanged."
    )
    emp_cat["pack"]["statusNotes"] = "Local offline candidate. Stream prefetch corrections included. In-game playback pending."

    emp_json_path = emp_rel_dir / "hellforge-empire-r59.json"
    save_json(emp_json_path, emp_cat)

    emp_upload_plan = {
        "releaseTag": emp_tag,
        "published": False,
        "newBlobCount": len(emp_new_blobs),
        "newBlobBytes": sum(x["size"] for x in emp_new_blobs.values()),
        "reusedCatalogEntries": len(emp_entries) - emp_changed_entries,
        "totalCatalogEntries": len(emp_entries),
        "assets": list(emp_new_blobs.values()),
    }
    save_json(emp_rel_dir / "upload-plan.json", emp_upload_plan)
    print(
        f"   Empire r59 catalog written: {len(emp_new_blobs)} new delta blobs "
        f"({emp_upload_plan['newBlobBytes'] / 1e6:.2f} MB), reused {emp_upload_plan['reusedCatalogEntries']}/{len(emp_entries)} entries.",
        flush=True,
    )

    # =========================================================================
    # PART B: CLONES 2026.12.10-r30
    # =========================================================================
    print("\n=== BUILDING CLONES 2026.12.10-r30 ===", flush=True)
    cln_out = output / "clones-r30-local03"
    cln_blobs_dir = cln_out / "blobs"
    cln_rel_dir = cln_out / "release-template"
    cln_tmp = cln_out / "work"
    cln_blobs_dir.mkdir(parents=True, exist_ok=True)
    cln_rel_dir.mkdir(parents=True, exist_ok=True)
    cln_tmp.mkdir(parents=True, exist_ok=True)

    cln_version = "2026.12.10-r30"
    cln_tag = f"pack-{cln_version}-files"
    cln_cat = copy.deepcopy(c29_cat)
    cln_entries = cln_cat["pack"]["files"]
    cln_new_blobs: dict[str, dict[str, Any]] = {}

    # 1. Scan winning streams in BOTH `commandos` AND `clonedivers` modes across Clones r29!
    def scan_clones_mode_streams(mode: str, opts: set[str]) -> tuple[set[int], dict[int, tuple[str, bytes]]]:
        act = [e for e in cln_entries if selected_entry(e, "full", mode, opts)]
        ms = sorted([e for e in act if re.search(r"\.patch_\d+$", e["name"])], key=lambda e: int(e["name"].split("patch_")[1]))
        sts = {e["name"]: e for e in act if e["name"].endswith(".stream")}
        bset: set[int] = set()
        smap: dict[int, tuple[str, bytes]] = {}
        for me in ms:
            mp = blob_paths[me["sha256"]]
            rows = parse_dir(mp)
            for r in rows:
                if r[1] == BANK:
                    bset.add(r[0])
            sr = [r for r in rows if r[1] == STREAM and r[8] > 0]
            if sr:
                sp = blob_paths[sts[me["name"] + ".stream"]["sha256"]]
                with sp.open("rb") as f:
                    for r in sr:
                        f.seek(r[3])
                        raw = f.read(r[8])
                        smap[r[0]] = (me["name"], raw)
        return bset, smap

    cmd_bank_ids, cmd_streams = scan_clones_mode_streams(
        "commandos", {"commandos", "droids", "mixed-droids", "aimpoints", "covenant", "mixed-covenant"}
    )
    _, cln_mode_streams = scan_clones_mode_streams(
        "clonedivers", {"droids", "mixed-droids", "aimpoints", "covenant", "mixed-covenant"}
    )
    # Include all covenant/droids variant banks too
    all_clones_existing_bank_ids: set[int] = set()
    for (is_emp, _, _, bid) in prewipe_old_banks:
        if not is_emp:
            all_clones_existing_bank_ids.add(bid)

    cln_stream_wems = [
        raw for smap in (cmd_streams, cln_mode_streams) for _, raw in smap.values()
    ]
    peaks = B.precompute_wem_peaks(cln_stream_wems, cache_path=PEAK_CACHE_PATH, workers=6, max_bytes=None)

    # Port missing player, vehicle and orbital audio banks into the shared patch.
    missing_clones_bank_ids = sorted(set(emp_rebased_p1034_banks.keys()) - all_clones_existing_bank_ids)
    print(f"   Porting {len(missing_clones_bank_ids)} missing rebased weapon/orbital/vehicle banks to Clones patch_42...", flush=True)

    # Check for silent streams in existing and newly added banks.
    #   - shared_silent_sids: silent in BOTH commandos and clonedivers -> placed in patch_42!
    #   - clonedivers_only_silent_sids: silent in clonedivers (commandos=false) but audible Delta Squad PCM in commandos -> placed in clonedivers patch_38!
    all_clones_audit_banks = all_clones_existing_bank_ids | set(missing_clones_bank_ids)

    # Build pool of audible custom Clone Vorbis exertion streams in Helldiver_Standard_VO sorted by duration
    # so the 25 silent Helldiver_Standard_VO stype=2 streams get 100% custom Clone audio (0 stock rollbacks, 0 silent mutes)!
    std_vo_audible_clone_pool: list[tuple[float, int, bytes]] = []
    std_vo_silent_sids: list[tuple[int, int]] = []  # (sid, mid)
    for s in stk_std_graph["sounds_by_oid"].values():
        if s["stype"] in (1, 2) and (s["plugin"] & 0xF) == 1:
            mid = s["src_id"]
            sid = murmur64(f"content/audio/{mid}")
            assert sid in cmd_streams
            raw = cmd_streams[sid][1]
            if B.is_silent_wem(raw, peaks):
                std_vo_silent_sids.append((sid, mid))
            elif s["stype"] == 2:
                std_vo_audible_clone_pool.append((0.0, mid, raw))

    # Sample the donor pool deterministically and match by duration.
    step_stride = max(1, len(std_vo_audible_clone_pool) // 60)
    sampled_pool: list[tuple[float, int, bytes]] = []
    for _, mid, raw in std_vo_audible_clone_pool[::step_stride]:
        sampled_pool.append((decode_wem_duration_seconds(raw, cli), mid, raw))

    p42_stream_overrides: dict[int, bytes] = {}
    p38_clonedivers_stream_overrides: dict[int, bytes] = {}

    for idx, (sid, mid) in enumerate(sorted(std_vo_silent_sids)):
        stk_dur = decode_wem_duration_seconds(stock(sid, STREAM, 1), cli)
        # Choose among the three closest available Clone exertions by duration.
        ranked = sorted(sampled_pool, key=lambda x: (abs(x[0] - stk_dur), x[1]))
        chosen = ranked[idx % min(3, len(ranked))][2]
        assert format_tag(chosen) == 0xFFFF and not B.is_silent_wem(chosen, peaks)
        p42_stream_overrides[sid] = chosen

    # Scan all remaining streamed sounds across all Clones banks
    for bid in sorted(all_clones_audit_banks):
        cg = B.parse_hirc_v154(A.chunks(stock(bid, BANK, 0)).get(b"HIRC", bytes(4)))
        for s in cg["sounds_by_oid"].values():
            if s["stype"] not in (1, 2) or (s["plugin"] & 0xF) != 1:
                continue
            p_dir = "content/audio/us/" if (s["bits"] & 1) else "content/audio/"
            sid = murmur64(f"{p_dir}{s['src_id']}")
            if sid in p42_stream_overrides or sid in p38_clonedivers_stream_overrides:
                continue
            cmd_sil = sid in cmd_streams and B.is_silent_wem(cmd_streams[sid][1], peaks)
            cln_sil = sid in cln_mode_streams and B.is_silent_wem(cln_mode_streams[sid][1], peaks)
            if not cmd_sil and not cln_sil:
                continue
            stk_wem = stock(sid, STREAM, 1)
            if B.is_silent_wem(stk_wem, peaks):
                continue
            if cmd_sil:
                # Silent in commandos (and clonedivers): emit native 25480438 stream into shared patch_42!
                p42_stream_overrides[sid] = stk_wem
            elif cln_sil:
                # Audible Delta Squad PCM in commandos, silent mute in clonedivers: emit native 25480438 stream ONLY into clonedivers patch_38!
                p38_clonedivers_stream_overrides[sid] = stk_wem

    print(
        f"   Clones stream overrides: patch_42={len(p42_stream_overrides)} "
        f"(incl. {len(std_vo_silent_sids)} custom Clone Helldiver_Standard_VO exertions), "
        f"clonedivers-only patch_38={len(p38_clonedivers_stream_overrides)}",
        flush=True,
    )

    # 2. Build updated Clones patch_42 (49 existing GAR TTS streams + p42_stream_overrides + 38 missing weapon/orbital/vehicle banks & deps)
    p42_main_entry = next(e for e in cln_entries if e["name"] == "9ba626afa44a3aa3.patch_42")
    p42_stream_entry = next(e for e in cln_entries if e["name"] == "9ba626afa44a3aa3.patch_42.stream")
    p42_orig_main = blob_paths[p42_main_entry["sha256"]]
    p42_orig_stream = blob_paths[p42_stream_entry["sha256"]]
    p42_header = p42_orig_main.read_bytes()[:72]

    p42_resources: dict[tuple[int, int], Any] = {}
    # Keep all 49 existing GAR Clone PCM TTS streams in patch_42!
    for r in parse_dir(p42_orig_main):
        res = EP.Resource(p42_orig_main, r, (p42_orig_main, p42_orig_stream, None))
        p42_resources[(r[0], r[1])] = EP.Generated(res.parts())

    for sid, s_wem in sorted(p42_stream_overrides.items()):
        assert (sid, STREAM) not in p42_resources, f"Unexpected collision with existing patch_42 TTS stream {sid:016x}"
        wrap = STREAM_WRAP_PREFIX + struct.pack("<I", len(s_wem))
        p42_resources[(sid, STREAM)] = EP.Generated((wrap, s_wem, b""))

    for bid in missing_clones_bank_ids:
        b_bytes = emp_rebased_p1034_banks[bid]
        p42_resources[(bid, BANK)] = EP.Generated((b_bytes, b"", b""))
        p42_resources[(bid, DEP)] = EP.Generated((stock(bid, DEP, 0), b"", b""))

    # Also rebase any soundbanks inside protected visual patches (patch_16, patch_35, patch_40) into patch_42
    # so protected visual MAIN blobs remain 100% byte-identical to r28/r29 while winning banks at patch_42 are healed!
    for (is_emp, pname, _, bid), old_braw in sorted(prewipe_old_banks.items(), key=lambda x: x[0][3]):
        if is_emp or int(pname.split("patch_")[1]) not in (16, 35, 40):
            continue
        cur_stock = stock(bid, BANK, 0)
        rebuilt_prot, mig_prot, _ = B.rebase_bank(A, old_braw, cur_stock, silent_media_detector=peaks)
        assert not mig_prot
        if rebuilt_prot != old_braw:
            p42_resources[(bid, BANK)] = EP.Generated((rebuilt_prot, b"", b""))
            if f"{bid:016x}.{DEP:016x}" in nat_idx:
                p42_resources[(bid, DEP)] = EP.Generated((stock(bid, DEP, 0), b"", b""))

    p42_build_main = cln_tmp / "9ba626afa44a3aa3.patch_42"
    EP.write_archive(p42_build_main, p42_header, p42_resources)
    p42_build_stream = p42_build_main.with_name("9ba626afa44a3aa3.patch_42.stream")
    p42_build_gpu = p42_build_main.with_name("9ba626afa44a3aa3.patch_42.gpu_resources")
    assert p42_build_gpu.stat().st_size == 0
    assert PRE.inspect_path(p42_build_main, (p42_build_stream.stat().st_size, 0))["passed"]

    p42_m_sha, p42_m_sz, _ = register_new_blob(cln_blobs_dir, cln_new_blobs, p42_build_main, "9ba626afa44a3aa3.patch_42")
    p42_s_sha, p42_s_sz, _ = register_new_blob(cln_blobs_dir, cln_new_blobs, p42_build_stream, "9ba626afa44a3aa3.patch_42.stream")

    p42_main_entry.update(
        sha256=p42_m_sha,
        size=p42_m_sz,
        url=f"https://github.com/owendavidgoode/clonedivers/releases/download/{cln_tag}/{p42_m_sha}",
    )
    p42_stream_entry.update(
        sha256=p42_s_sha,
        size=p42_s_sz,
        url=f"https://github.com/owendavidgoode/clonedivers/releases/download/{cln_tag}/{p42_s_sha}",
    )

    # 3. Build updated `clonedivers`-only (`unlessOption: "commandos"`) patch_38 + patch_38.stream
    p38_cln_main_entry = next(
        e for e in cln_entries
        if e["name"] == "9ba626afa44a3aa3.patch_38" and e.get("unlessOption") == "commandos"
    )
    p38_cln_stream_entry = next(
        e for e in cln_entries
        if e["name"] == "9ba626afa44a3aa3.patch_38.stream" and e.get("unlessOption") == "commandos"
    )
    p38_orig_main = blob_paths[p38_cln_main_entry["sha256"]]
    p38_orig_bytes = p38_orig_main.read_bytes()
    p38_resources: dict[tuple[int, int], Any] = {}
    for r in parse_rows(p38_orig_bytes):
        p38_resources[(r[0], r[1])] = EP.Generated((p38_orig_bytes[r[2] : r[2] + r[7]], b"", b""))
    for sid, s_wem in sorted(p38_clonedivers_stream_overrides.items()):
        wrap = STREAM_WRAP_PREFIX + struct.pack("<I", len(s_wem))
        p38_resources[(sid, STREAM)] = EP.Generated((wrap, s_wem, b""))

    p38_build_main = cln_tmp / "9ba626afa44a3aa3.patch_38"
    EP.write_archive(p38_build_main, p38_orig_bytes[:72], p38_resources)
    p38_build_stream = p38_build_main.with_name("9ba626afa44a3aa3.patch_38.stream")
    p38_build_gpu = p38_build_main.with_name("9ba626afa44a3aa3.patch_38.gpu_resources")
    assert p38_build_gpu.stat().st_size == 0
    assert PRE.inspect_path(p38_build_main, (p38_build_stream.stat().st_size, 0))["passed"]

    p38_m_sha, p38_m_sz, _ = register_new_blob(cln_blobs_dir, cln_new_blobs, p38_build_main, "9ba626afa44a3aa3.patch_38")
    p38_s_sha, p38_s_sz, _ = register_new_blob(cln_blobs_dir, cln_new_blobs, p38_build_stream, "9ba626afa44a3aa3.patch_38.stream")

    p38_cln_main_entry.update(
        sha256=p38_m_sha,
        size=p38_m_sz,
        url=f"https://github.com/owendavidgoode/clonedivers/releases/download/{cln_tag}/{p38_m_sha}",
    )
    p38_cln_stream_entry.update(
        sha256=p38_s_sha,
        size=p38_s_sz,
        url=f"https://github.com/owendavidgoode/clonedivers/releases/download/{cln_tag}/{p38_s_sha}",
    )

    # 4. Rebase all remaining Clones MAIN blobs across all 5 tiers & selectors!
    # Also inject the self-contained 4-node `clonedivers_lego_yoda_death` subgraph into Clones patch_19 Helldiver_Standard_VO
    # so both Empire r59 and Clones r30 have full 73/73 custom DIDX entries (72 stype=1 + 1 stype=0 Yoda Death)!
    r46_yoda_donor = r46_banks[STD_VO_ID]
    cln_old_weapons_se = next(
        (b for (is_emp, _, _, bid), b in prewipe_old_banks.items() if (not is_emp) and bid == WEAPONS_SE_ID),
        None,
    )

    cln_mains = {
        e["sha256"]: e
        for e in cln_entries
        if re.search(r"\.patch_\d+$", e["name"]) and e["sha256"] not in (p42_m_sha, p38_m_sha)
    }
    cln_dirs = {h: parse_dir(blob_paths[h]) for h in cln_mains}
    cln_dirs[p42_m_sha] = parse_dir(blob_paths[p42_m_sha])
    cln_dirs[p38_m_sha] = parse_dir(blob_paths[p38_m_sha])

    cln_modes = sorted({m for e in cln_entries for m in e["modes"]})
    cln_options = sorted({e[k] for e in cln_entries for k in ("option", "unlessOption") if k in e})
    cln_tiers = [t["id"] for t in cln_cat["pack"]["textureProfiles"]]
    cln_stream_maps: dict[str, dict[int, int | None]] = {}
    cln_contexts_by_main: dict[str, set[str]] = defaultdict(set)

    for tier, mode, flags in itertools.product(cln_tiers, cln_modes, itertools.product((False, True), repeat=len(cln_options))):
        opts = {o for o, fl in zip(cln_options, flags) if fl}
        active = [e for e in cln_entries if selected_entry(e, tier, mode, opts)]
        act_mains = [e for e in active if re.search(r"\.patch_\d+$", e["name"])]
        if len({e["name"] for e in act_mains}) != len(act_mains):
            continue
        sts = {e["name"]: e for e in active if e["name"].endswith(".stream")}
        pairs = tuple(
            (e["sha256"], sts[e["name"] + ".stream"]["sha256"])
            for e in sorted(act_mains, key=lambda e: int(e["name"].split("patch_")[1]))
        )
        skey = sha256_bytes(repr(pairs).encode())
        if skey not in cln_stream_maps:
            winners = {}
            for mh, sh in pairs:
                sr = [r for r in cln_dirs[mh] if r[1] == STREAM and r[8] > 0]
                if not sr:
                    continue
                with blob_paths[sh].open("rb") as f:
                    for r in sr:
                        f.seek(r[3])
                        winners[r[0]] = format_tag(f.read(min(r[8], 256)))
            cln_stream_maps[skey] = winners
        for mh, _ in pairs:
            if mh in cln_mains:
                cln_contexts_by_main[mh].add(skey)

    cln_bank_cache: dict[tuple[int, str, tuple[int, ...]], tuple[bytes, dict[str, Any]]] = {}
    cln_main_replacements: dict[str, str] = {}
    cln_total_remaps = 0
    cln_total_healed = 0
    cln_audible_remaps = 0

    for h, e in cln_mains.items():
        data = blob_paths[h].read_bytes()
        assert sha256_bytes(data) == h
        repl = {}
        sig = selector_sig(e)

        if int(e["name"].split("patch_")[1]) in (16, 35, 40):
            # Protected Clones visual blobs stay 100% untouched (any bank inside them is overridden cleanly by patch_42 above).
            continue

        for r in cln_dirs[h]:
            rid, typ = r[0], r[1]
            if typ != BANK:
                continue
            cur_in_r29 = data[r[2] : r[2] + r[7]]
            old_bank = prewipe_old_banks.get((False, e["name"], sig, rid), cur_in_r29)

            # Attach Yoda Death 4-node subgraph + 1 PCM DIDX WEM to Clones Helldiver_Standard_VO donor if absent
            if rid == STD_VO_ID:
                og_chk = B.parse_hirc_v154(A.chunks(old_bank).get(b"HIRC", bytes(4)))
                if B.YODA_DEATH_EVENT_ID not in og_chk["events"]:
                    # Splice the 4 Yoda Death nodes + 1 DIDX WEM from r46_yoda_donor onto old_bank cleanly
                    yg = B.parse_hirc_v154(A.chunks(r46_yoda_donor)[b"HIRC"])
                    ym = A.media(A.chunks(r46_yoda_donor))
                    y_acts = yg["events"][B.YODA_DEATH_EVENT_ID]
                    y_snd = yg["play_actions"][y_acts[0]]
                    y_mix = yg["parent_of"][y_snd]
                    y_ids = {y_mix, y_snd, y_acts[0], B.YODA_DEATH_EVENT_ID}
                    y_mid = yg["sounds_by_oid"][y_snd]["src_id"]
                    och = dict(A.chunks(old_bank))
                    om_mut = A.media(och)
                    om_mut[y_mid] = ym[y_mid]
                    oh_mut = bytearray(och[b"HIRC"])
                    struct.pack_into("<I", oh_mut, 0, struct.unpack_from("<I", oh_mut, 0)[0] + 4)
                    for _, ok, ooid, opay in yg["objects_list"]:
                        if ooid in y_ids:
                            oh_mut.extend(struct.pack("<BII", ok, len(opay) + 4, ooid) + opay)
                    och[b"HIRC"] = bytes(oh_mut)
                    didx_b, data_b = bytearray(), bytearray()
                    for k_m, v_m in om_mut.items():
                        data_b.extend(bytes(-len(data_b) % 16))
                        didx_b.extend(struct.pack("<III", k_m, len(data_b), len(v_m)))
                        data_b.extend(v_m)
                    och[b"DIDX"], och[b"DATA"] = bytes(didx_b), bytes(data_b)
                    body_b = b"".join(struct.pack("<4sI", t, len(p)) + p for t, p in och.items())
                    wrap_b = bytearray(old_bank[:16])
                    struct.pack_into("<I", wrap_b, 4, len(body_b))
                    old_bank = bytes(wrap_b) + body_b

            cur_stock = stock(rid, BANK, 0)
            og = B.parse_hirc_v154(A.chunks(old_bank).get(b"HIRC", bytes(4)))
            cg = B.parse_hirc_v154(A.chunks(cur_stock).get(b"HIRC", bytes(4)))
            mids = {s["src_id"] for s in og["sounds_by_oid"].values() if s["stype"] in (1, 2)} | {
                s["src_id"] for s in cg["sounds_by_oid"].values() if s["stype"] in (1, 2)
            }
            pcm_sets = {
                frozenset(
                    mid for mid in mids
                    if any(cln_stream_maps[k].get(murmur64(pref + str(mid))) == 0xFFFE for pref in ("content/audio/", "content/audio/us/"))
                )
                for k in cln_contexts_by_main[h]
            }
            assert len(pcm_sets) == 1, f"Conflicting PCM stream sets on Clones {e['name']} {rid:016x}"
            pcm_set = set(next(iter(pcm_sets)))
            ckey = (rid, sha256_bytes(old_bank), tuple(sorted(pcm_set)))
            if ckey not in cln_bank_cache:
                extra = [cln_old_weapons_se] if (rid == WEAPONS_BOTS_ID and cln_old_weapons_se is not None) else None
                rebuilt, mig, proof = B.rebase_bank(
                    A,
                    old_bank,
                    cur_stock,
                    stream_pcm_media=pcm_set,
                    silent_media_detector=peaks,
                    extra_old_banks=extra,
                )
                for mid, m_payload in mig.items():
                    matches = [
                        stock(murmur64(pref + str(mid)), STREAM, 1)
                        for pref in ("content/audio/", "content/audio/us/")
                        if f"{murmur64(pref + str(mid)):016x}.{STREAM:016x}" in nat_idx
                    ]
                    assert m_payload in matches, f"Custom Clones migration needs sidecar: {rid:016x}/{mid}"
                cln_bank_cache[ckey] = (rebuilt, proof)
                cln_total_remaps += proof["remappedSoundsRestored"]
                cln_total_healed += proof["collateralMutedSoundsHealed"]
                cln_audible_remaps += proof["audibleDonorRemapsVerified"]

            rebuilt, _ = cln_bank_cache[ckey]
            if bank_names.get(rid) == "content/audio/cutscenes_sfx":
                rebuilt = refresh_prefetches(rebuilt, cmd_streams)
            if rebuilt != cur_in_r29:
                repl[(rid, BANK)] = rebuilt
                if any(rr[:2] == (rid, DEP) for rr in cln_dirs[h]):
                    stk_dep = stock(rid, DEP, 0)
                    dep_row = next(rr for rr in cln_dirs[h] if rr[:2] == (rid, DEP))
                    if data[dep_row[2] : dep_row[2] + dep_row[7]] != stk_dep:
                        repl[(rid, DEP)] = stk_dep

        if int(e["name"].split("patch_")[1]) in (16, 35, 40):
            assert not repl, f"Protected Clones visual patch modified: {e['name']}"

        if repl:
            repacked = repack_main_only(data, repl)
            tmp_f = cln_tmp / f"repacked_{h}"
            tmp_f.write_bytes(repacked)
            assert PRE.inspect_path(tmp_f)["passed"]
            nh, nsz, _ = register_new_blob(cln_blobs_dir, cln_new_blobs, tmp_f, e["name"])
            cln_main_replacements[h] = nh

    cln_changed_entries = 4  # patch_42, patch_42.stream, clonedivers patch_38, clonedivers patch_38.stream
    for e in cln_entries:
        if e["sha256"] in cln_main_replacements:
            nh = cln_main_replacements[e["sha256"]]
            info = cln_new_blobs[nh]
            e.update(
                sha256=nh,
                size=info["size"],
                url=f"https://github.com/owendavidgoode/clonedivers/releases/download/{cln_tag}/{nh}",
            )
            cln_changed_entries += 1

    cln_cat["pack"]["version"] = cln_version
    cln_cat["pack"]["notes"] += (
        f" {cln_version} restores missing voice, exertion, droid, sentry and vehicle audio. "
        "Silent voice lines use original game recordings where Clone recordings are unavailable. "
        "Cutscenes now use matching stream prefixes. Visual assets are unchanged."
    )
    cln_cat["pack"]["totalSize"] = sum(entry["size"] for entry in cln_entries)
    cln_cat["pack"]["statusNotes"] = "Local offline candidate. Stream prefetch corrections included. In-game playback pending."

    cln_json_path = cln_rel_dir / "hellforge-clones-r30.json"
    save_json(cln_json_path, cln_cat)

    cln_upload_plan = {
        "releaseTag": cln_tag,
        "published": False,
        "newBlobCount": len(cln_new_blobs),
        "newBlobBytes": sum(x["size"] for x in cln_new_blobs.values()),
        "reusedCatalogEntries": len(cln_entries) - cln_changed_entries,
        "totalCatalogEntries": len(cln_entries),
        "assets": list(cln_new_blobs.values()),
    }
    save_json(cln_rel_dir / "upload-plan.json", cln_upload_plan)
    print(
        f"   Clones r30 catalog written: {len(cln_new_blobs)} new delta blobs "
        f"({cln_upload_plan['newBlobBytes'] / 1e6:.2f} MB), reused {cln_upload_plan['reusedCatalogEntries']}/{len(cln_entries)} entries.",
        flush=True,
    )

    save_json(output / "audio-repair-summary.json", {
        "gameBuild": "25480438", "runtimeTested": False, "published": False,
        "empire": {"donorRestoration": emp_donor_restoration_metrics,
                   "audibleDonorRemapsVerified": emp_audible_remaps,
                   "standardVoiceStreamsRestored": std_vo_restored_from_r46,
                   "otherStreamsRestored": emp_silent_non_std_unmuted,
                   "baseBankRemaps": emp_total_remaps, "baseMutedSoundsHealed": emp_total_healed},
        "clones": {"sharedStreamOverrides": len(p42_stream_overrides),
                   "audibleDonorRemapsVerified": cln_audible_remaps,
                   "clonesOnlyStreamOverrides": len(p38_clonedivers_stream_overrides),
                   "standardCloneExertionReplacements": len(std_vo_silent_sids),
                   "additionalBanks": len(missing_clones_bank_ids),
                   "baseBankRemaps": cln_total_remaps, "baseMutedSoundsHealed": cln_total_healed},
    })
    for folder, catalog, plan, path, guid, title, mode, options in (
        (cln_out, cln_cat, cln_upload_plan, cln_json_path, "b7b312b3-d764-4c7e-a287-3ce7e6b65851",
         "Clonedivers", "commandos", clones_stage_opts),
        (emp_out, emp_cat, emp_upload_plan, emp_json_path, "ef3458f5-f409-4f24-8933-05fdc10a0061",
         "EmpireDivers", "empire", empire_stage_opts),
    ):
        digest = sha256_file(path)
        flags = {key: key in options for key in
                 ("commandos", "droids", "mixed-droids", "aimpoints", "covenant", "mixed-covenant", "empire")}
        views = [stage_view(catalog, digest, mode, tier, flags, blob_paths, folder / tier, guid, title)
                 for tier in ("full", "lighter")]
        if mode == "empire":
            launcher_views = [
                stage_view(catalog, digest, mode, tier, flags, blob_paths, folder / "launcher" / tier,
                           guid, title, launcher_names=True)
                for tier in ("full", "lighter")
            ]
            save_json(folder / "launcher" / "views.json", launcher_views)
        if args.audit_routing:
            reports = []
            for tier in ("full", "lighter"):
                view = (folder / "launcher" if mode == "empire" else folder) / tier
                receipt = V.R.verify_launcher_export(path, view, V.selection_entries)
                audit = V.verify_staged_folder(view, baseline, PEAK_CACHE_PATH, output / "routes")
                reports.append({"selection": receipt, "audit": audit})
            save_json(folder / "staged-routing.json", reports)
            if not all(row["audit"]["passed"] for row in reports):
                raise ValueError(f"Invalid audio routing in {folder}")
        save_json(folder / "summary.json", {
            "version": catalog["pack"]["version"], "releaseTag": plan["releaseTag"],
            "catalogPath": str(path), "catalogSha256": digest, "newDeltaBlobCount": plan["newBlobCount"],
            "newDeltaBlobBytes": plan["newBlobBytes"], "reusedCatalogEntries": plan["reusedCatalogEntries"],
            "totalCatalogEntries": plan["totalCatalogEntries"], "stagedViews": views,
        })
        print(path, digest)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
