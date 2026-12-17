#!/usr/bin/env python3
"""Automated Wwise v154 DSAR / HIRC / DIDX / Stream Audibility Verification Gate.

Verifies across all 180 catalog selector x texture-tier combinations (and/or
staged installable mod pack folders):
  1. slim-archive-preflight.py: 0 DSAR header, row, alignment, or companion bounds issues,
     and valid 12-byte stream wrappers for either supported magic value.
  2. 0 CAkSound codec (0x40001 Vorbis vs 0x10001 PCM), uInMemoryMediaSize,
     stype=1 prefetch byte-prefix, or content/audio[/us]/ language-path mismatches.
  3. 0 DEAD CAkEvents (vgmstream/PCM decoding, 16-bit peak <= 2).
  4. 0 PARTIAL_MUTED_VAN CAkEvents (0 silent mute WEMs on any event with 0 custom
     audible leaves).
  5. No newly muted VO or exertion events, and custom audio on every media
     sound in Helldiver_Standard_VO (b7cc016f2537e3d3).
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from functools import cache
import hashlib
import importlib
import json
from pathlib import Path
import re
import struct
import sys
import time
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))

import wwise_routes as R

A = importlib.import_module("rebase-player-audio")
B = importlib.import_module("hd2-bank-rebase")
N = importlib.import_module("hd2-native-archives")
P = importlib.import_module("slim-archive-preflight")

ROW = struct.Struct("<7Q6I")
BANK = A.BANK
DEP = A.DEP
STREAM = A.STREAM
VALID_STREAM_WRAPPER_MAGICS = (0x78A3F4A5, 0x78762FD8)
HELLDIVER_STANDARD_VO_ID = 0xB7CC016F2537E3D3
PROFILES = ("full", "lighter", "reduced1024", "reduced512", "potato256")

def murmur64(text: str) -> int:
    data = text.encode("utf-8")
    m = 0xC6A4A7935BD1E995
    mask = (1 << 64) - 1
    h = (len(data) * m) & mask
    end = len(data) // 8 * 8
    for (k,) in struct.iter_unpack("<Q", data[:end]):
        k = (k * m) & mask
        k ^= k >> 47
        k = (k * m) & mask
        h ^= k
        h = (h * m) & mask
    if end != len(data):
        h ^= int.from_bytes(data[end:], "little")
        h = (h * m) & mask
    h ^= h >> 47
    h = (h * m) & mask
    h ^= h >> 47
    return h


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def parse_directory(path: Path) -> list[tuple[int, ...]]:
    with path.open("rb") as f:
        hdr = f.read(72)
        _, nt, nf = struct.unpack_from("<III", hdr, 0)
        body = f.read(nt * 32 + nf * 80)
    return list(ROW.iter_unpack(body[nt * 32 : nt * 32 + nf * 80]))


def is_vo_or_exertion_bank(bank_name: str, bank_id: int) -> bool:
    low = bank_name.lower()
    return (
        bank_id == HELLDIVER_STANDARD_VO_ID
        or "/us/" in low
        or low.endswith("_vo")
        or "exertion" in low
        or "ship_hub" in low
    )


def recording_sha256(wem: bytes) -> str | None:
    """Identify a complete WEM independently of its Wwise hash and zero padding.

    Keep the format, gain, cue, loop and unknown chunks in order. This identity
    supplements the raw SHA for stock classification only. Never normalize a
    prefetch or the short header used for codec inspection.
    """
    if (wem[:4] != b"RIFF" or wem[8:16] != b"WAVEfmt "
            or int.from_bytes(wem[4:8], "little") != len(wem) - 8):
        return None
    view = memoryview(wem)
    digest = hashlib.sha256()
    seen = set()
    pos = 12
    while pos + 8 <= len(wem):
        tag, size = struct.unpack_from("<4sI", wem, pos)
        start = pos + 8
        end = start + size
        key = b"JUNK" if tag == b"junk" else tag
        if end > len(wem) or key in seen:
            return None
        # Only skip a real, zero-valued alignment byte. An odd-sized chunk
        # cannot borrow a byte from the next header or from beyond the extent.
        if size & 1 and (end == len(wem) or view[end] != 0):
            return None
        seen.add(key)
        if tag == b"fmt ":
            if size < 16:
                return None
            codec, channels, rate = struct.unpack_from("<HHI", wem, start)
            if not channels or not rate:
                return None
            if not (codec == 0xFFFF and size == 66 or B.is_valid_wwise_pcm_fmt(codec, view[start:end])):
                return None
        if tag == b"data" and not size:
            return None
        metadata = tag == b"hash" and size == 16
        padding = key == b"JUNK" and size <= 16 and not any(view[start:end])
        if not metadata and not padding:
            digest.update(view[pos:end])
        pos = end + (size & 1)
    return digest.hexdigest() if pos == len(wem) and b"data" in seen else None


def same_embedded_recording(current: bytes, original: bytes) -> bool:
    # Both inputs are whole, independently checked embedded media extents.
    if current == original:
        return True
    key = recording_sha256(current)
    return key is not None and key == recording_sha256(original)


def voice_seconds(header: bytes) -> float | None:
    """Read duration only for supported Wwise Vorbis and PCM formats, without decoding a partial WEM."""
    if len(header) < 48 or header[:4] != b"RIFF" or header[8:16] != b"WAVEfmt ":
        return None
    size, tag, channels, rate = struct.unpack_from("<IHHI", header, 16)
    if not channels or not rate:
        return None
    if tag == 0xFFFF and size == 66:
        return struct.unpack_from("<I", header, 44)[0] / rate
    if tag in (1, 0xFFFE):
        width = struct.unpack_from("<H", header, 32)[0]
        offset = 20 + size + (size % 2)
        while width and offset + 8 <= len(header):
            chunk, length = struct.unpack_from("<4sI", header, offset)
            if chunk == b"data":
                return length / width / rate
            offset += 8 + length + (length % 2)
    return None


def voice_placeholder(header: bytes, peak: int, original: bytes | None) -> bool:
    """A quiet click cannot substitute for a substantially longer spoken line."""
    if original is None or not 0 <= peak <= 512:
        return False
    seconds = voice_seconds(header)
    return seconds is not None and seconds <= 0.02 and (voice_seconds(original) or 0) >= 0.35


class NativeAudioBaseline:
    def __init__(self, native_data: Path, native_index_path: Path) -> None:
        self.native = N.NativeSlim(native_data)
        self.index: dict[str, list[dict[str, Any]]] = json.loads(native_index_path.read_text(encoding="utf-8"))
        self._res_cache: dict[tuple[int, int, int], bytes] = {}
        self.bank_names: dict[int, str] = {}
        self.external_media: dict[int, dict[int, bytes]] = {}

        for k_str in self.index:
            rid_s, typ_s = k_str.split(".")
            if int(typ_s, 16) == DEP:
                rid = int(rid_s, 16)
                raw = self.resource(rid, DEP, 0)
                txt = "".join(chr(b) if 32 <= b < 127 else "\n" for b in raw)
                for line in txt.splitlines():
                    if "content/audio/" in line:
                        self.bank_names[rid] = line.strip()
                        break

    def has_resource(self, rid: int, typ: int) -> bool:
        return f"{rid:016x}.{typ:016x}" in self.index

    def resource(self, rid: int, typ: int, part: int = 0) -> bytes:
        ck = (rid, typ, part)
        if ck in self._res_cache:
            return self._res_cache[ck]
        lbl = f"{rid:016x}.{typ:016x}"
        prov = self.index[lbl][0]
        row = prov["row"]
        suffix = ("", ".stream", ".gpu_resources")[part]
        raw = self.native.read(prov["archive"] + suffix, row[2 + part], row[7 + part])
        if typ in (BANK, DEP):
            self._res_cache[ck] = raw
        return raw

    def external_owners(self, ids: set[int]) -> None:
        """Only index referenced DIDX entries. A shadowed native bank cannot supply media."""
        missing = ids - self.external_media.keys()
        if not missing:
            return
        self.external_media.update({mid: {} for mid in missing})
        for key in self.index:
            rid, kind = (int(k, 16) for k in key.split("."))
            if kind != BANK:
                continue
            chunks = A.chunks(self.resource(rid, BANK))
            for mid, off, count in struct.iter_unpack("<III", chunks.get(b"DIDX", b"")):
                if mid in missing:
                    raw = chunks[b"DATA"][off:off + count]
                    if len(raw) != count or not count:
                        raise ValueError(f"Invalid native media range: {mid}")
                    self.external_media[mid][rid] = raw



def enumerate_180_selectors(is_empire: bool) -> list[tuple[str, str, set[str]]]:
    combos: list[tuple[str, str, set[str]]] = []
    for prof in PROFILES:
        for cmd in (False, True):
            for dr_mode in ("none", "droids", "mixed"):
                for aim in (False, True):
                    for cov_mode in ("none", "covenant", "mixed"):
                        opts: set[str] = set()
                        if is_empire:
                            opts.add("empire")
                            mode = "empire"
                        else:
                            mode = "commandos" if cmd else "clonedivers"
                        if cmd:
                            opts.add("commandos")
                        if dr_mode == "droids":
                            opts.add("droids")
                        elif dr_mode == "mixed":
                            opts.update(("droids", "mixed-droids"))
                        if aim:
                            opts.add("aimpoints")
                        if cov_mode == "covenant":
                            opts.add("covenant")
                        elif cov_mode == "mixed":
                            opts.update(("covenant", "mixed-covenant"))
                        combos.append((prof, mode, opts))
    return combos


def entry_selected(entry: dict[str, Any], tier: str, mode: str, opts: set[str]) -> bool:
    if mode not in entry["modes"]:
        return False
    if tier not in entry.get("textureProfiles", [tier]):
        return False
    if "option" in entry and entry["option"] not in opts:
        return False
    if "unlessOption" in entry and entry["unlessOption"] in opts:
        return False
    return True


def effective_entries(active: list[dict[str, Any]], *, empire: bool = False) -> list[dict[str, Any]]:
    """Mirror Pack.EffectiveFiles for the selected archive, including companions."""
    pattern = re.compile(r"(9ba626afa44a3aa3\.patch_)(\d+)(\.stream|\.gpu_resources)?")
    parsed = []
    for entry in active:
        match = pattern.fullmatch(entry["name"])
        if not match:
            raise ValueError(f"Unexpected catalog entry {entry['name']}")
        parsed.append((entry, int(match[2]), match[3] or ""))
    # ResolveSelectionFromFeeds pre-prunes the Empire manifest. EffectiveFiles
    # sees every remaining entry selected and returns the original slot names.
    if empire:
        return [dict(entry) for entry in active]
    ranks = {original: rank for rank, original in enumerate(sorted({x[1] for x in parsed}))}
    return [dict(entry, name=f"9ba626afa44a3aa3.patch_{ranks[number]}{suffix}")
            for entry, number, suffix in parsed]


def selection_entries(pack, tier, mode, opts):
    enabled = set(opts)
    if mode != "commandos":
        enabled.discard("commandos")
    if pack.get("combinedRoster") and mode != "empire":
        enabled.add("aimpoints")
    selected = [f for f in pack["files"] if entry_selected(f, tier, mode, enabled)]
    return effective_entries(selected, empire=mode == "empire")


def selection_digest(files):
    return sha256_bytes("".join(f"{f['name']}\t{f['size']}\t{f['sha256']}\n"
                                for f in sorted(files, key=lambda row: row["name"])).encode())


def resolve_blob_index(needed: dict[str, int], blob_roots: list[Path]) -> dict[str, Path]:
    resolved: dict[str, Path] = {}
    by_size: dict[int, list[str]] = defaultdict(list)
    for sha, sz in needed.items():
        if sz == 0 and sha == hashlib.sha256(b"").hexdigest():
            continue
        by_size[sz].append(sha)

    # First pass: exact sha filename match
    for root in blob_roots:
        if not root.exists():
            continue
        for sha in list(needed.keys()):
            if sha in resolved:
                continue
            cand = root / sha
            if cand.is_file() and cand.stat().st_size == needed[sha]:
                resolved[sha] = cand

    remaining_sizes = {sz for sha, sz in needed.items() if sha not in resolved and sz > 0}
    if remaining_sizes:
        for root in blob_roots:
            if not root.exists() or not remaining_sizes:
                continue
            for p in root.rglob("*"):
                if not p.is_file():
                    continue
                sz = p.stat().st_size
                if sz not in remaining_sizes:
                    continue
                cands = [h for h in by_size[sz] if h not in resolved]
                if not cands:
                    remaining_sizes.discard(sz)
                    continue
                if p.name in cands:
                    resolved[p.name] = p
                    continue
                with p.open("rb") as f:
                    digest = hashlib.file_digest(f, "sha256").hexdigest()
                if digest in cands:
                    resolved[digest] = p
    return resolved


def event_routes(graph, event):
    """Retain each Play action, typed branch chain, and opaque Play branch in one linear pass."""
    paths = defaultdict(set)
    unresolved = {}
    kinds = graph["kinds"]
    payloads = graph["payloads"]
    play_actions = graph["play_actions"]
    sounds_by_oid = graph["sounds_by_oid"]
    children_of = graph["children_of"]
    for action in graph["events"].get(event, ()):
        target = play_actions.get(action)
        if target is None:
            if action not in kinds:
                unresolved[action] = tuple(
                    (key, kinds.get(key), payloads.get(key)) for key in (event, action, target)
                )
            continue
        # v154 children have one direct parent. Guard cycles per action,
        # never across actions that independently reach the same sound.
        seen = set()
        trail = []
        stack = [(target, 0)]
        found_media = False
        while stack:
            node, depth = stack.pop()
            if node in seen:
                continue
            seen.add(node)
            del trail[depth:]
            trail.append((node, kinds.get(node)))
            sound = sounds_by_oid.get(node)
            if sound is None:
                next_depth = depth + 1
                stack.extend((child, next_depth) for child in reversed(children_of.get(node, ())))
            elif sound["plugin"] & 15 == 1:
                found_media = True
                paths[node].add((action, tuple(trail)))
        if not found_media:
            unresolved[action] = tuple(
                (key, kinds.get(key), payloads.get(key)) for key in (event, action, target)
            )
    return paths, unresolved


def event_media_paths(graph, event):
    """Retain each Play action and typed branch chain, even for a shared leaf."""
    return event_routes(graph, event)[0]


def unresolved_plays(graph, event):
    """Keep opaque Play branches visible even alongside resolved siblings."""
    return event_routes(graph, event)[1]


def audit_audio_stack(
    label: str,
    patch_triplets: list[tuple[str, Path, Path | None, int, int | None]],
    baseline: NativeAudioBaseline,
    peak_cache_path: Path | None,
    require_helldiver_standard_vo_custom: bool = True,
    route_dir: Path | None = None,
) -> dict[str, Any]:
    """Audit one complete ordered patch stack of (patch_name, main_path, stream_path_or_None, gpu_size, stream_size_override)."""
    routing = R.Routing()
    dsar_errors: list[dict[str, Any]] = []
    stream_wrapper_errors: list[dict[str, Any]] = []
    codec_or_size_errors: list[dict[str, Any]] = []
    dead_events: list[dict[str, Any]] = []
    partial_muted_van_events: list[dict[str, Any]] = []
    muted_branches: list[dict[str, Any]] = []
    unresolved_errors = []
    native_opaque = []
    silent_vo_events: list[dict[str, Any]] = []
    std_vo_issues: list[dict[str, Any]] = []

    winning_banks: dict[int, tuple[str, bytes]] = {}
    winning_deps: dict[int, tuple[str, bytes]] = {}
    # stream_id -> (patch_name, stream_path, offset, length)
    winning_streams: dict[int, tuple[str, Path, int, int]] = {}

    for pname, main_path, stream_path, gpu_size, stream_size_override in patch_triplets:
        stream_size = (
            stream_size_override
            if stream_size_override is not None
            else (stream_path.stat().st_size if (stream_path is not None and stream_path.is_file()) else 0)
        )
        pf = P.inspect_path(main_path, (stream_size, gpu_size))
        if not pf["passed"]:
            dsar_errors.append({"patch": pname, "main": str(main_path), "issues": pf["issues"]})
            continue

        main_bytes = main_path.read_bytes()
        _, nt, nf = struct.unpack_from("<III", main_bytes, 0)
        rows = list(ROW.iter_unpack(main_bytes[72 + nt * 32 : 72 + nt * 32 + nf * 80]))
        for r in rows:
            rid, typ = r[0], r[1]
            if typ in (DEP, BANK, STREAM):
                routing.owner({BANK: "bank", DEP: "dependency", STREAM: "stream"}[typ], rid, pname,
                              main_bytes[r[2]:r[2] + r[7]])
            if typ == BANK:
                if r[8] != 0 or r[9] != 0:
                    dsar_errors.append({"patch": pname, "bank": f"{rid:016x}", "issue": "non-zero bank companion size"})
                winning_banks[rid] = (pname, main_bytes[r[2] : r[2] + r[7]])
            elif typ == DEP:
                winning_deps[rid] = (pname, main_bytes[r[2] : r[2] + r[7]])
            elif typ == STREAM:
                if r[7] != 12:
                    stream_wrapper_errors.append({"patch": pname, "stream": f"{rid:016x}", "issue": f"main_size={r[7]}!=12"})
                    continue
                wrapper = main_bytes[r[2] : r[2] + 12]
                magic, _, decl_len = struct.unpack_from("<III", wrapper, 0)
                if magic not in VALID_STREAM_WRAPPER_MAGICS or decl_len != r[8] or r[8] == 0:
                    stream_wrapper_errors.append(
                        {"patch": pname, "stream": f"{rid:016x}", "magic": f"{magic:08x}", "decl": decl_len, "rowLen": r[8]}
                    )
                    continue
                if stream_path is None or not stream_path.is_file() or r[3] + r[8] > stream_size:
                    stream_wrapper_errors.append({"patch": pname, "stream": f"{rid:016x}", "issue": "stream companion OOB"})
                    continue
                winning_streams[rid] = (pname, stream_path, r[3], r[8])

    # Decode complete WEMs only. DIDX entries for prefetched streams are partial
    # files and must be checked against their winning stream, never on their own.
    whole_wems: list[bytes] = []
    stream_hashes: dict[int, str] = {}
    stream_headers: dict[int, bytes] = {}
    stream_recordings: dict[int, str | None] = {}
    by_stream_file: dict[Path, list[tuple[int, int, int]]] = defaultdict(list)
    for sid, (_, sp, off, ln) in winning_streams.items():
        by_stream_file[sp].append((sid, off, ln))

    for sp, items in by_stream_file.items():
        # Two different entries must not partially alias a stream extent.
        prev = None
        for sid, off, ln in sorted(items, key=lambda x: x[1]):
            if prev and off < prev[1] and (off, off + ln) != prev:
                raise ValueError(f"Overlapping Wwise stream {sid:016x}")
            prev = (off, off + ln)
        with sp.open("rb") as f:
            for sid, off, ln in sorted(items, key=lambda x: x[1]):
                f.seek(off)
                raw = f.read(ln)
                if len(raw) != ln:
                    raise ValueError(f"Truncated winning stream {sid:016x}")
                stream_hashes[sid] = sha256_bytes(raw)
                routing.owners[f"stream/{sid:016x}"][-1].append(stream_hashes[sid])
                stream_headers[sid] = raw[:256]
                stream_recordings[sid] = recording_sha256(raw)
                whole_wems.append(raw)

    def include_embedded(media, graph):
        for sound in graph["sounds_by_oid"].values():
            if sound["stype"] == 0 and (sound["plugin"] & 15) == 1:
                cid = sound["cache_id"]
                key = cid if cid and cid in media else sound["src_id"]
                if key in media:
                    whole_wems.append(media[key])

    parsed_banks: dict[int, tuple[str, dict[bytes, bytes], dict[int, bytes], dict[str, Any]]] = {}
    stock_parsed: dict[int, tuple[dict[bytes, bytes], dict[int, bytes], dict[str, Any]]] = {}

    for bid, (pname, braw) in winning_banks.items():
        if bid in winning_deps or hasattr(baseline, "has_resource") and baseline.has_resource(bid, DEP):
            dep = winning_deps[bid][1] if bid in winning_deps else baseline.resource(bid, DEP)
            dep_name = dep[8:].rstrip(b"\0").decode("utf-8")
            if (len(dep) < 9 or struct.unpack_from("<I", dep, 4)[0] != len(dep) - 8
                    or murmur64(dep_name) != bid or struct.unpack_from("<Q", braw, 8)[0] != bid):
                raise ValueError(f"Invalid bank identity or dependency for {bid:016x} in {pname}")
        elif isinstance(baseline, NativeAudioBaseline):
            raise ValueError(f"No dependency for {bid:016x}")
        ch = A.chunks(braw)
        R.check_media_ranges(ch)
        nm = A.media(ch)
        ng = B.parse_hirc_v154(ch.get(b"HIRC", bytes(4)))
        if len({(kind, oid) for _, kind, oid, _ in ng["objects_list"]}) != len(ng["objects_list"]):
            raise ValueError(f"Duplicate hierarchy object in {bid:016x}")
        parsed_banks[bid] = (pname, ch, nm, ng)
        include_embedded(nm, ng)

        sraw = baseline.resource(bid, BANK, 0)
        sch = A.chunks(sraw)
        sm = A.media(sch)
        sg = B.parse_hirc_v154(sch.get(b"HIRC", bytes(4)))
        stock_parsed[bid] = (sch, sm, sg)
        include_embedded(sm, sg)

    external_ids = set()
    fallback = {}
    for bid, (_, _, media, graph) in parsed_banks.items():
        for sound in graph["sounds_by_oid"].values():
            if sound["plugin"] & 15 != 1:
                continue
            src = sound["src_id"]
            if sound["stype"] == 0:
                if src not in media and sound["cache_id"] not in media:
                    external_ids.add(src)
            elif sound["stype"] in (1, 2):
                sid = murmur64(("content/audio/us/" if sound["bits"] & 1 else "content/audio/") + str(src))
                if sid not in winning_streams and sid not in fallback and baseline.has_resource(sid, STREAM):
                    fallback[sid] = baseline.resource(sid, STREAM, 1)
                    whole_wems.append(fallback[sid])
    if external_ids:
        baseline.external_owners(external_ids)
    externals = {}
    for mid in external_ids:
        owners = {bid: raw for bid, raw in baseline.external_media[mid].items() if bid not in parsed_banks}
        owners.update({bid: media[mid] for bid, (_, _, media, _) in parsed_banks.items() if mid in media})
        externals[mid] = owners
        whole_wems.extend(owners.values())
    peaks = B.precompute_wem_peaks(whole_wems, cache_path=peak_cache_path, workers=6, max_bytes=None)
    missing_peaks = {sha256_bytes(raw) for raw in whole_wems} - peaks.keys()
    whole_wems.clear()
    if missing_peaks:
        raise ValueError(f"{len(missing_peaks)} undecodable WEMs, check VGMSTREAM_CLI: {sorted(missing_peaks)[:4]}")

    def _stream_header_and_len(sid: int) -> tuple[bytes | None, int, bool]:
        if sid in winning_streams:
            return stream_headers[sid], winning_streams[sid][3], True
        if sid in fallback:
            raw = fallback[sid]
            return raw, len(raw), False
        return None, 0, False

    def _read_mod_stream_prefix(sid: int, nbytes: int) -> bytes:
        _, sp, off, ln = winning_streams[sid]
        with sp.open("rb") as f:
            f.seek(off)
            return f.read(min(ln, nbytes))

    # Audit every winning bank
    for bid, (pname, ch, nm, ng) in sorted(parsed_banks.items(), key=lambda x: baseline.bank_names.get(x[0], "")):
        bname = baseline.bank_names.get(bid, f"{bid:016x}")
        sch, sm, sg = stock_parsed[bid]
        vo_bank = is_vo_or_exertion_bank(bname, bid)

        # Verify every CAkSound codec, size, prefetch prefix, and stream resolution
        sound_state: dict[int, str] = {}  # oid -> CUST_AUD | VAN_AUD | SILENT_MUTE | NON_MEDIA
        sound_routes = {}
        for oid, s in ng["sounds_by_oid"].items():
            route = sound_routes[oid] = {"source": s["src_id"], "cache": s["cache_id"], "type": s["stype"]}
            plg = s["plugin"]
            if (plg & 0xF) != 1:
                sound_state[oid] = "NON_MEDIA"
                continue
            if plg not in B.ALLOWED_MEDIA_PLUGINS:
                codec_or_size_errors.append({"bank": bname, "patch": pname, "sound": oid, "issue": f"unsupported plugin {plg:#x}"})
                sound_state[oid] = "NON_MEDIA"
                continue

            st = s["stype"]
            src_id = s["src_id"]
            cid = s["cache_id"]
            ek = cid if (cid != 0 and cid in nm) else src_id
            # A native media ID can be silent without being the original route
            # of this sound. Check event membership separately below.
            cs = sg["sounds_by_oid"].get(oid)
            same_source = (cs is not None and cs["plugin"] == plg and cs["stype"] == st
                           and cs["src_id"] == src_id and (cs["bits"] & 1) == (s["bits"] & 1))

            if st == 0:
                cek = ek
                if cs:
                    cek = cs["cache_id"] if cs["cache_id"] and cs["cache_id"] in sm else cs["src_id"]
                if ek in nm:
                    w = nm[ek]
                    route.update(embedded=ek, sha256=sha256_bytes(w))
                    if s["mem_size"] != len(w):
                        codec_or_size_errors.append(
                            {"bank": bname, "patch": pname, "sound": oid, "issue": f"stype0 size {s['mem_size']}!={len(w)}"}
                        )
                    w_plg = B.wem_plugin_for_payload(w)
                    if w_plg != plg:
                        codec_or_size_errors.append(
                            {"bank": bname, "patch": pname, "sound": oid, "issue": f"stype0 codec {plg:#x}!={w_plg:#x}"}
                        )
                    stk_w = sm.get(cek)
                    if B.is_silent_wem(w, peaks) or (vo_bank and voice_placeholder(w, peaks[sha256_bytes(w)], stk_w)):
                        if same_source and ek == cek and stk_w is not None and B.is_silent_wem(stk_w, peaks):
                            sound_state[oid] = "STOCK_SILENT"
                        else:
                            sound_state[oid] = "SILENT_MUTE"
                    elif stk_w is not None and same_embedded_recording(w, stk_w):
                        sound_state[oid] = "VAN_AUD"
                    else:
                        sound_state[oid] = "CUST_AUD"
                else:
                    # Cross-bank embedded reference (e.g. foley_player_surface_media_*)
                    owners = externals.get(src_id, {})
                    payloads = {sha256_bytes(w) for w in owners.values()}
                    if len(payloads) != 1:
                        codec_or_size_errors.append({"bank": bname, "patch": pname, "sound": oid,
                                                     "issue": f"missing or competing external embedded media {src_id}"})
                        sound_state[oid] = "SILENT_MUTE"
                        continue
                    w = next(iter(owners.values()))
                    if B.wem_plugin_for_payload(w) != plg:
                        codec_or_size_errors.append({"bank": bname, "sound": oid, "issue": "external media codec"})
                    route.update(externalBanks=sorted(f"{k:016x}" for k in owners), sha256=sha256_bytes(w))
                    original = any(same_embedded_recording(w, candidate)
                                   for candidate in baseline.external_media[src_id].values())
                    placeholder = vo_bank and not original and any(
                        voice_placeholder(w, peaks[sha256_bytes(w)], candidate)
                        for candidate in baseline.external_media[src_id].values()
                    )
                    if B.is_silent_wem(w, peaks) or placeholder:
                        native_silence = (same_source and cek not in sm and original and
                                          all(B.is_silent_wem(raw, peaks)
                                              for raw in baseline.external_media[src_id].values()))
                        sound_state[oid] = "STOCK_SILENT" if native_silence else "SILENT_MUTE"
                    else:
                        sound_state[oid] = "VAN_AUD" if original else "CUST_AUD"

            elif st in (1, 2):
                prefix_dir = "content/audio/us/" if (s["bits"] & 1) else "content/audio/"
                sid = murmur64(f"{prefix_dir}{src_id}")
                hdr_or_raw, ext_len, is_mod_st = _stream_header_and_len(sid)
                if hdr_or_raw is None:
                    codec_or_size_errors.append(
                        {"bank": bname, "patch": pname, "sound": oid, "issue": f"missing external stream {prefix_dir}{src_id}"}
                    )
                    sound_state[oid] = "SILENT_MUTE"
                    continue
                ext_plg = B.wem_plugin_for_payload(hdr_or_raw)
                if ext_plg != plg:
                    codec_or_size_errors.append(
                        {
                            "bank": bname,
                            "patch": pname,
                            "sound": oid,
                            "media": src_id,
                            "issue": f"stype{st} plugin {plg:#x} != stream codec {ext_plg:#x}",
                        }
                    )
                if st == 1:
                    if ek not in nm:
                        codec_or_size_errors.append(
                            {"bank": bname, "patch": pname, "sound": oid, "issue": f"missing stype1 prefetch {ek}"}
                        )
                    else:
                        pref = nm[ek]
                        if s["mem_size"] != len(pref):
                            codec_or_size_errors.append(
                                {"bank": bname, "patch": pname, "sound": oid, "issue": f"stype1 size {s['mem_size']}!={len(pref)}"}
                            )
                        ext_pref = _read_mod_stream_prefix(sid, len(pref)) if is_mod_st else hdr_or_raw[: len(pref)]
                        if ext_pref != pref:
                            codec_or_size_errors.append(
                                {"bank": bname, "patch": pname, "sound": oid, "media": src_id, "issue": "stype1 prefetch != stream prefix"}
                            )

                route.update(stream=f"{sid:016x}", owner=winning_streams[sid][0] if is_mod_st else "native",
                             sha256=stream_hashes[sid] if is_mod_st else sha256_bytes(hdr_or_raw))
                digest = route["sha256"]
                if is_mod_st:
                    stk_raw = baseline.resource(sid, STREAM, 1) if baseline.has_resource(sid, STREAM) else None
                    recording = stream_recordings[sid]
                    original = stk_raw is not None and (
                        (len(stk_raw) == ext_len and sha256_bytes(stk_raw) == digest)
                        or (recording is not None and recording == recording_sha256(stk_raw))
                    )
                else:
                    stk_raw = hdr_or_raw
                    original = True
                if (peaks[digest] <= B.SILENT_PEAK_THRESHOLD
                        or not original and vo_bank and voice_placeholder(hdr_or_raw, peaks[digest], stk_raw)):
                    silent_in_stock = same_source and stk_raw is not None and B.is_silent_wem(stk_raw, peaks)
                    sound_state[oid] = "STOCK_SILENT" if silent_in_stock else "SILENT_MUTE"
                else:
                    sound_state[oid] = "VAN_AUD" if original else "CUST_AUD"

            else:
                raise ValueError(f"Unknown sound type {st} for {bname}/{oid}")

        # Helldiver_Standard_VO strict 100% custom audible check
        if require_helldiver_standard_vo_custom and bid == HELLDIVER_STANDARD_VO_ID:
            for oid, s in ng["sounds_by_oid"].items():
                if (s["plugin"] & 0xF) != 1:
                    continue
                if sound_state.get(oid) != "CUST_AUD":
                    std_vo_issues.append(
                        {"sound": oid, "stype": s["stype"], "media": s["src_id"], "state": sound_state.get(oid)}
                    )

        # Silence belongs to a route, not globally to a sound. A direct Play
        # can coexist with a newly silent random choice on the same event.
        event_rows = {}
        moved_choices = set()
        for ev_id in sorted(ng["events"].keys() | sg["events"].keys()):
            current, opaque = event_routes(ng, ev_id)
            stock, previous = event_routes(sg, ev_id)
            lvs = event_rows[ev_id] = list(current)
            moved_silence = set()
            for leaf, paths in current.items():
                if sound_state[leaf] != "STOCK_SILENT":
                    continue
                for _, path in paths.difference(stock.get(leaf, ())):
                    moved_silence.add(leaf)
                    for (parent, kind), (child, _) in zip(path, path[1:]):
                        if kind in (5, 6):
                            moved_choices.add((parent, child))

            if opaque or previous:
                record = dict(bank=bname, event=f"{ev_id:08x}", actions=sorted(opaque.keys() | previous.keys()))
                if opaque != previous:
                    unresolved_errors.append(record)
                else:
                    native_opaque.append(record)
            # Native silence is exempt only on the original event routes.
            n_sil = len(moved_silence) + sum(sound_state[x] == "SILENT_MUTE" for x in lvs)
            if ev_id in sg["events"]:
                stk_audible = False
                for cs_oid in stock:
                    if sound_state.get(cs_oid) == "STOCK_SILENT":
                        continue  # The original media was silent. Changed paths count in n_sil.
                    cs = sg["sounds_by_oid"][cs_oid]
                    if cs["stype"] != 0:
                        stk_audible = True
                        break
                    cek = cs["cache_id"] if (cs["cache_id"] != 0 and cs["cache_id"] in sm) else cs["src_id"]
                    if cek not in sm or not B.is_silent_wem(sm[cek], peaks):
                        stk_audible = True
                        break
                if not stk_audible and stock.keys() >= current.keys() and not n_sil:
                    continue
            elif not lvs:
                continue

            n_cust = sum(1 for x in lvs if sound_state.get(x) == "CUST_AUD")
            n_van = sum(1 for x in lvs if sound_state.get(x) == "VAN_AUD")

            if n_cust + n_van == 0:
                rec = {"bank": bname, "patch": pname, "event": f"0x{ev_id:08x}", "leaves": len(lvs), "silent": n_sil}
                dead_events.append(rec)
                if vo_bank:
                    silent_vo_events.append(rec)
            else:
                if n_cust == 0 and n_sil > 0:
                    partial_muted_van_events.append(
                        {"bank": bname, "patch": pname, "event": f"0x{ev_id:08x}", "leaves": len(lvs), "silent": n_sil, "vanilla": n_van}
                    )
                if vo_bank and n_sil > 0:
                    silent_vo_events.append(
                        {"bank": bname, "patch": pname, "event": f"0x{ev_id:08x}", "leaves": len(lvs), "silent": n_sil}
                    )

        # A healthy sibling must not hide a dead choice inside an active
        # random/switch container. Entire parallel layers may be muted.
        for parent, children in ng["children_of"].items():
            if ng["kinds"].get(parent) not in (5, 6):
                continue
            branches = {
                child: {sound_state[leaf] for leaf in B.subtree_media_sounds(
                    child, ng["children_of"], ng["sounds_by_oid"]
                )}
                for child in children
            }
            audible = any(states & {"CUST_AUD", "VAN_AUD"} for states in branches.values())
            for child, states in branches.items():
                if ((parent, child) in moved_choices or
                        (audible and "SILENT_MUTE" in states and "CUST_AUD" not in states)):
                    muted_branches.append({"bank": bname, "patch": pname, "container": parent, "child": child})

        routing.bank(bid, bname, pname, ng, sound_routes, sound_state, event_rows)

    differences = R.competing_hirc(parsed_banks, stock_parsed)
    competing = [row for row in differences if not row["nativePlayAlias"]]
    passed = not (
        competing
        or dsar_errors
        or stream_wrapper_errors
        or codec_or_size_errors
        or dead_events
        or partial_muted_van_events
        or muted_branches
        or unresolved_errors
        or silent_vo_events
        or std_vo_issues
    )
    return {
        "label": label,
        "routing": routing.report(route_dir),
        "nativeOpaquePlays": native_opaque,
        "nativeStreamsDecoded": len(fallback),
        "crossBankMediaDecoded": len(externals),
        "nativePlayAliases": [row["id"] for row in differences if row["nativePlayAlias"]],
        "passed": passed,
        "patchesAudited": len(patch_triplets),
        "winningBanksAudited": len(parsed_banks),
        "winningStreamsAudited": len(winning_streams),
        "uniqueWemsDecodedIncludingBaseline": len(peaks),
        "counts": {
            "competingHirc": len(competing),
            "dsarErrors": len(dsar_errors),
            "streamWrapperErrors": len(stream_wrapper_errors),
            "codecOrSizeErrors": len(codec_or_size_errors),
            "unresolvedPlays": len(unresolved_errors),
            "deadEvents": len(dead_events),
            "partialMutedVanEvents": len(partial_muted_van_events),
            "mutedBranches": len(muted_branches),
            "silentVoEvents": len(silent_vo_events),
            "helldiverStandardVoNonCustom": len(std_vo_issues),
        },
        "samples": {
            "competingHirc": competing[:10],
            "dsarErrors": dsar_errors[:10],
            "streamWrapperErrors": stream_wrapper_errors[:10],
            "codecOrSizeErrors": codec_or_size_errors[:10],
            "unresolvedPlays": unresolved_errors[:10],
            "deadEvents": dead_events[:10],
            "partialMutedVanEvents": partial_muted_van_events[:10],
            "mutedBranches": muted_branches[:10],
            "silentVoEvents": silent_vo_events[:10],
            "helldiverStandardVoNonCustom": std_vo_issues[:10],
        },
    }


def verify_catalog(
    catalog_path: Path,
    blob_roots: list[Path],
    baseline: NativeAudioBaseline,
    peak_cache_path: Path | None,
    route_dir: Path | None = None,
) -> dict[str, Any]:
    t0 = time.time()
    doc = json.loads(catalog_path.read_text(encoding="utf-8"))
    if doc["pack"]["gameBuild"] != "25480438":
        raise ValueError("Wrong native game build")
    entries = doc["pack"]["files"]
    selection_hashes = {}
    is_empire = any("empire" in e["modes"] for e in entries)
    base_patch_num = 1000 if is_empire else 0

    # The exact winning stream bytes are required for every tier.
    needed: dict[str, int] = {}
    for e in entries:
        if not e["name"].endswith(".gpu_resources"):
            needed[e["sha256"]] = e["size"]

    blob_map = resolve_blob_index(needed, blob_roots)
    @cache
    def checked_rows(sha: str) -> list[tuple[int, ...]]:
        path = blob_map[sha]
        with path.open("rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != sha:
                raise ValueError(f"MAIN hash mismatch: {path}")
        return parse_directory(path)

    @cache
    def checked_stream(sha: str) -> Path:
        path = blob_map[sha]
        with path.open("rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != sha:
                raise ValueError(f"Stream hash mismatch: {path}")
        return path

    @cache
    def audio_hash(main_sha: str, stream_sha: str) -> str:
        """Group texture tiers only after hashing all actual audio payloads."""
        digest = hashlib.sha256()
        with blob_map[main_sha].open("rb") as main:
            stream = checked_stream(stream_sha).open("rb") if stream_sha != "NONE" else None
            try:
                for row in checked_rows(main_sha):
                    if row[1] not in (BANK, DEP, STREAM):
                        continue
                    digest.update(struct.pack("<QQIII", row[0], row[1], *row[7:10]))
                    main.seek(row[2])
                    digest.update(main.read(row[7]))
                    if row[1] == STREAM and row[8]:
                        if stream is None:
                            raise ValueError(f"Missing Wwise stream for {main_sha}")
                        stream.seek(row[3])
                        raw = stream.read(row[8])
                        if len(raw) != row[8]:
                            raise ValueError(f"Truncated Wwise stream for {main_sha}")
                        digest.update(raw)
            finally:
                if stream is not None:
                    stream.close()
        return digest.hexdigest()

    selectors = enumerate_180_selectors(is_empire)
    contiguity_errors: list[str] = []
    all_slots = sorted({int(e["name"].split("patch_")[1].split(".")[0]) for e in entries})
    if not all_slots or all_slots != list(range(base_patch_num, all_slots[-1] + 1)):
        contiguity_errors.append("Catalog has missing authored slots before option filtering")
    preflight_checked_triplets: set[tuple[str, int, int]] = set()
    preflight_errors: list[dict[str, Any]] = []

    # Order remains significant because the highest active patch wins.
    unique_stacks: dict[tuple[tuple[str, str], ...], tuple[str, list[tuple[str, Path, Path | None, int, int | None]]]] = {}

    selectors_by_stack = defaultdict(list)
    for prof, mode, opts in selectors:
        selector = f"{prof}/{mode}/{','.join(sorted(opts))}"
        active = selection_entries(doc["pack"], prof, mode, opts)
        selection_hashes[selector] = selection_digest(active)
        by_name: dict[str, dict[str, Any]] = {}
        for e in active:
            if e["name"] in by_name:
                contiguity_errors.append(f"Duplicate {e['name']} for {prof}/{mode}/{sorted(opts)}")
            by_name[e["name"]] = e

        patch_nums = sorted(
            int(nm.split("patch_")[1])
            for nm in by_name
            if re.fullmatch(r"9ba626afa44a3aa3\.patch_\d+", nm)
        )
        expected = patch_nums if is_empire else list(range(len(patch_nums)))
        if not patch_nums or patch_nums != expected or len(by_name) != 3 * len(patch_nums):
            contiguity_errors.append(f"Non-contiguous patches for {prof}/{mode}/{sorted(opts)}: {patch_nums[:3]}..{patch_nums[-3:]}")
            continue

        stack_sig_items: list[tuple[str, str]] = []
        stack_triplets: list[tuple[str, Path, Path | None, int, int | None]] = []

        for pnum in expected:
            stem = f"9ba626afa44a3aa3.patch_{pnum}"
            for suf in ("", ".stream", ".gpu_resources"):
                if stem + suf not in by_name:
                    contiguity_errors.append(f"Missing {stem + suf} for {prof}/{mode}/{sorted(opts)}")
            if any(stem + suf not in by_name for suf in ("", ".stream", ".gpu_resources")):
                continue
            me = by_name[stem]
            se = by_name[stem + ".stream"]
            ge = by_name[stem + ".gpu_resources"]

            if me["sha256"] not in blob_map:
                raise FileNotFoundError(f"Missing MAIN blob {me['sha256']} ({stem}) in local blob roots")
            m_path = blob_map[me["sha256"]]

            # Preflight MAIN with exact declared companion byte sizes!
            pf_key = (me["sha256"], se["size"], ge["size"])
            if pf_key not in preflight_checked_triplets:
                preflight_checked_triplets.add(pf_key)
                pf_rep = P.inspect_path(m_path, (se["size"], ge["size"]))
                if not pf_rep["passed"]:
                    preflight_errors.append({"patch": stem, "mainSha": me["sha256"], "issues": pf_rep["issues"]})

            # Resolve .stream path if archive actually contains wwise_stream rows!
            m_rows = checked_rows(me["sha256"])
            has_wwise_streams = any(r[1] == STREAM and r[8] > 0 for r in m_rows)
            s_path: Path | None = None
            eff_stream_id = "NONE"
            if has_wwise_streams:
                if se["sha256"] not in blob_map:
                    raise FileNotFoundError(f"Missing Wwise .stream blob {se['sha256']} ({stem}, {prof})")
                s_path = checked_stream(se["sha256"])
                eff_stream_id = se["sha256"]

            if has_wwise_streams or any(r[1] in (BANK, DEP) for r in m_rows):
                stack_sig_items.append((stem, audio_hash(me["sha256"], eff_stream_id)))
                stack_triplets.append((stem, m_path, s_path, ge["size"], se["size"]))

        sig = tuple(stack_sig_items)
        selectors_by_stack[sig].append(f"{prof}/{mode}/{','.join(sorted(opts))}")
        if sig not in unique_stacks:
            unique_stacks[sig] = (f"{prof}/{mode}/opts={len(opts)}", stack_triplets)

    stack_reports = []
    for sig, (sample_label, stack_triplets) in unique_stacks.items():
        rep = audit_audio_stack(
            label=f"{catalog_path.name}:{sample_label}",
            patch_triplets=stack_triplets,
            baseline=baseline,
            peak_cache_path=peak_cache_path,
            route_dir=route_dir,
        )
        rep["selectors"] = selectors_by_stack[sig]
        stack_reports.append(rep)

    agg_counts = Counter()
    for rep in stack_reports:
        for k, v in rep["counts"].items():
            agg_counts[k] += v

    passed = (
        not contiguity_errors
        and not preflight_errors
        and all(rep["passed"] for rep in stack_reports)
    )
    return {
        "catalog": str(catalog_path),
        "catalogSha256": sha256_bytes(catalog_path.read_bytes()),
        "selectionHashes": selection_hashes,
        "version": doc["pack"]["version"],
        "passed": passed,
        "selectorTierCombinationsChecked": len(selectors),
        "exactStreamCoverage": True,
        "uniqueStreamBlobsHashed": checked_stream.cache_info().currsize,
        "uniqueMainTripletsPreflightChecked": len(preflight_checked_triplets),
        "uniqueAudioStacksAudited": len(stack_reports),
        "contiguityErrors": contiguity_errors,
        "preflightErrors": preflight_errors,
        "aggregateIssueCounts": dict(agg_counts),
        "stackReports": stack_reports,
        "elapsedSeconds": round(time.time() - t0, 2),
    }


def verify_staged_folder(
    staged_dir: Path,
    baseline: NativeAudioBaseline,
    peak_cache_path: Path | None,
    route_dir: Path | None = None,
) -> dict[str, Any]:
    mains = sorted(
        [
            p for p in staged_dir.iterdir()
            if p.is_file() and re.fullmatch(r"[0-9a-f]{16}\.patch_\d+", p.name)
        ],
        key=lambda p: int(p.name.split("patch_")[1]),
    )
    if not mains:
        raise ValueError(f"No .patch_N archives found in {staged_dir}")
    triplets: list[tuple[str, Path, Path | None, int, int | None]] = []
    for mp in mains:
        sp = mp.with_name(mp.name + ".stream")
        gp = mp.with_name(mp.name + ".gpu_resources")
        triplets.append((mp.name, mp, sp if sp.is_file() else None, gp.stat().st_size if gp.is_file() else 0, None))
    return audit_audio_stack(
        label=str(staged_dir),
        patch_triplets=triplets,
        baseline=baseline,
        peak_cache_path=peak_cache_path,
        route_dir=route_dir,
    )


def compare_allowlist(raw, catalog_reports, actual):
    selectors = {
        faction: {f"{tier}/{mode}/{','.join(sorted(opts))}"
                  for tier, mode, opts in enumerate_180_selectors(faction == "empire")}
        for faction in ("clones", "empire")
    }
    expected = R.expected_routes(raw, [r["catalogSha256"] for r in catalog_reports], selectors)
    return R.compare_routes(expected, actual)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--catalog", type=Path, action="append", default=[], help="Catalog JSON(s) to verify across all 180 selector x tier combos")
    ap.add_argument("--staged-dir", type=Path, action="append", default=[], help="Staged mod pack directory(s) to verify")
    ap.add_argument("--blob-root", type=Path, action="append", default=[], help="Local blob cache directory(s)")
    ap.add_argument("--native-data", type=Path, required=True)
    ap.add_argument("--native-index", type=Path, required=True)
    ap.add_argument("--peak-cache", type=Path, default=None)
    ap.add_argument("--launcher-dir", type=Path, action="append", default=[],
                    help="Verify an actual launcher export including its pinned catalog and attached streams")
    ap.add_argument("--witness", type=Path, help="Exact PinnedSelection witnesses from AudioSelectionWitness.cs")
    ap.add_argument("--allowlist", type=Path, help="Reviewed catalog and selector routes (format 2)")
    ap.add_argument("--route-dir", type=Path, help="Write compressed routing evidence keyed by content")
    ap.add_argument("--out", type=Path, help="Optional JSON report path")
    args = ap.parse_args()

    if not args.catalog and not args.staged_dir:
        ap.error("Specify at least one --catalog or --staged-dir")

    blob_roots = list(args.blob_root)
    for cat in args.catalog:
        blob_roots.append(cat.parent.parent / "blobs")
    baseline = NativeAudioBaseline(args.native_data, args.native_index)

    catalog_reports = [verify_catalog(cat, blob_roots, baseline, args.peak_cache, args.route_dir) for cat in args.catalog]
    staged_reports = [verify_staged_folder(sd, baseline, args.peak_cache, args.route_dir) for sd in args.staged_dir]
    if (args.launcher_dir or args.witness or args.allowlist) and not catalog_reports:
        ap.error("--launcher-dir/--witness/--allowlist require --catalog")
    launchers = []
    errors = []
    actual = {}
    selectors = {}
    for report in catalog_reports:
        for stack in report["stackReports"]:
            for key in stack["selectors"]:
                if key in actual:
                    raise ValueError(f"Duplicate selector {key}")
                actual[key] = stack["routing"]["sha256"]
        for key, digest in report["selectionHashes"].items():
            selectors[key] = [report["catalogSha256"], digest]
    for folder in args.launcher_dir:
        try:
            manifest_sha = json.loads((folder / "clonedivers-export.json").read_bytes())["Selection"]["ManifestSha256"]
            catalog = next((Path(r["catalog"]) for r in catalog_reports if r["catalogSha256"] == manifest_sha), None)
            if catalog is None:
                raise ValueError("Export is not from one of the pinned catalogs")
            launcher = R.verify_launcher_export(catalog, folder, selection_entries)
            audited = verify_staged_folder(folder, baseline, args.peak_cache, args.route_dir)
            key = f"{launcher['texture']}/{launcher['mode']}/" + ",".join(sorted(k for k, v in launcher["options"].items() if v))
            if not audited["passed"] or actual.get(key) != audited["routing"]["sha256"]:
                raise ValueError(f"Unexpected launcher audio providers for {key}")
            launchers.append(dict(launcher, audit=audited))
        except (OSError, ValueError, KeyError) as exc:
            errors.append({"folder": str(folder), "issue": str(exc)})
    if args.witness:
        rows = json.loads(args.witness.read_bytes())
        expected = {row["selector"]: [row["ManifestSha256"], row["sha256"]] for row in rows}
        if len(rows) != len(expected):
            raise ValueError("Duplicate selector in C# witness")
        errors.extend(R.compare_routes(expected, selectors))
    allowlist_sha = None
    if args.allowlist:
        raw = args.allowlist.read_bytes()
        allowlist_sha = sha256_bytes(raw)
        errors.extend(compare_allowlist(raw, catalog_reports, actual))
    overall_passed = not errors and all(r["passed"] for r in catalog_reports + staged_reports)

    full_report = {
        "passed": overall_passed,
        "gameBuild": "25480438",
        "catalogs": catalog_reports,
        "launcherExports": launchers,
        "selectionCompared": bool(args.witness),
        "routesCompared": bool(args.allowlist),
        "routingClassifier": R.ROUTING_CLASSIFIER,
        "routeAllowlistSha256": allowlist_sha,
        "comparisonIssues": errors,
        "runtimeAudioAccepted": False,
        "stagedFolders": staged_reports,
    }
    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(full_report, indent=2) + "\n", encoding="utf-8")

    summary_view = {
        "comparisonIssues": errors[:3],
        "launcherExports": len(launchers),
        "passed": overall_passed,
        "catalogs": [
            {
                "version": r["version"],
                "passed": r["passed"],
                "combos": r["selectorTierCombinationsChecked"],
                "preflightTriplets": r["uniqueMainTripletsPreflightChecked"],
                "audioStacks": r["uniqueAudioStacksAudited"],
                "issues": r["aggregateIssueCounts"],
                "elapsedSeconds": r["elapsedSeconds"],
            }
            for r in catalog_reports
        ],
        "stagedFolders": [
            {"label": r["label"], "passed": r["passed"], "counts": r["counts"]}
            for r in staged_reports
        ],
    }
    print(json.dumps(summary_view, indent=2), flush=True)
    return 0 if overall_passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
