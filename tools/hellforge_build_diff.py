#!/usr/bin/env python3
"""Offline HellForge / Helldivers 2 Build Delta & Pin-Rebase Analyzer.

Compares a baseline Helldivers 2 / HellForge build (defaulting to build 25480438,
HellForge 0.5.0-beta / Engine 0.1.58 / SDK 20) against a candidate HellForge
game/SDK build directory or manifest. Runs 100% offline with zero external
dependencies, never loads or executes binaries, and never mutates game or repo
directories.

Scans four domains:
  1. PE / Native Mod Code Pins & RVAs across all 13 `hellforge-mod.json` native
     Forge mods (+ `vpm-compat`, `shared`, and `cis-fleet` Lua gate):
       - Verifies PE TimeDateStamp, SizeOfImage, and SHA-256.
       - Supports full unpacked PE images, packed retail PE detection, and raw
         `.text` section captures (base RVA 0x1000).
       - Evaluates exact & masked byte pins at pinned RVAs, searches `.text`
         for unique relocations, resolves RIP-relative globals (including
         `clonedivers_em_layout.h`, `sigs.json`, and `verify_steer_layout.py`
         multi-witness groups), and classifies each mod as:
           `READY_BUILD_ID_BUMP_ONLY`, `AUTO_RELOCATABLE`,
           `MANUAL_RE_REQUIRED`, or `UNVERIFIABLE_PACKED`.
  2. Stingray Archive & Incoming Content Deltas:
       - Reads SLIM `DSAR`/`DSAA` `bundles.nxa` (raw codec 0 & LZ4 codec 3),
         loose `0xF0000011` Stingray archives (`.patch_*` / 16-hex logical IDs),
         `native-index-*.json`, and `title-fields-*.json` / `references.json`.
       - Detects newly added vanilla archive IDs and classifies incoming
         Warbonds, guard dogs (`AX/*` drones), ships/Eagles/Pelicans/stratagems,
         vehicles/walkers, and weapons.
  3. DX12 Root Occlusion Proxy & GPU Shader Versions (`0xEAC0B497876ADEDF`):
       - Inspects GPU-backed DX12 root shaders (`gpu_size > 0` and
         `u32(main, 16) == gpu_size`), checks `u32(main, 0)` against baseline
         `0x0120` (including root occlusion proxy `0xA27D943B47749D46`), and
         flags shader version bumps requiring pack shader re-rooting.
  4. Wwise v154 SoundBank (`0x535A7BD3E650D799`) & Stream (`0x504B55235D21440E`)
     HIRC Deltas:
       - Parses `BKHD`, `DIDX`, and `HIRC` v154 (`CAkSound` kind 2,
         `CAkAction` kind 3, `CAkEvent` kind 4, `CAkRanSeqCntr` kind 5).
       - Detects `BKHD` version bumps, added/removed `CAkEvent`s, rotated
         `uSourceID`s, embedded-to-stream (`stype 0 -> 1/2`) migrations, codec
         changes (`0x00040001` Vorbis <-> `0x00010001` PCM), custom event ID
         collisions (`0xF1BC14BA` Yoda death), and drift in pinned Clonedivers
         pilot/intro/relay/HMG/guard-dog/watcher/FRV banks.
"""

from __future__ import annotations

import argparse
import ast
import bisect
from collections import Counter, defaultdict
from dataclasses import asdict, dataclass, field
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
from typing import Any, Iterable, Sequence

# ---------------------------------------------------------------------------
# Baseline Build 25480438 Constants
# ---------------------------------------------------------------------------

BASELINE_BUILD_ID = "25480438"
BASELINE_HELLFORGE_VERSION = "0.5.0-beta"
BASELINE_ENGINE_VERSION = "0.1.58"
BASELINE_SDK_VERSION = 20

GAME_DLL_BASELINE = {
    "module": "game.dll",
    "timestamp": 1790161983,       # 0x6AB3B43F
    "size_of_image": 74727424,     # 0x04744000
    "packed_retail_sha256": "2e2c3b7c2500646dadd5f2b4c6e0504dbb7e7896139f64cddc0d1813c718f51e",
    "text_rva": 0x1000,
    "text_size": 34667155,         # 0x0210FC93
}

EXE_BASELINE = {
    "module": "helldivers2.exe",
    "timestamp": 1790149348,       # 0x6AB382E4
    "size_of_image": 60719104,     # 0x039E8000
    "packed_retail_sha256": "f5fee03dcfdb2e553a4752c283590950ac13316b376d8196aa556ff0400d5f06",
    "text_rva": 0x1000,
}

STINGRAY_ARCHIVE_MAGIC = 0xF0000011
STINGRAY_ROW_STRUCT = struct.Struct("<QQQQQQQIIIIII")
DSAR_CHUNK_STRUCT = struct.Struct("<QQIIBB6x")

TYPE_UNIT = 0xE0A48D0BE9A7453F
TYPE_MATERIAL = 0xEAC0B497876ADEDF      # Also GPU-backed DX12 root shader
TYPE_TEXTURE = 0xCD4238C6A0C69E32
TYPE_BANK = 0x535A7BD3E650D799
TYPE_DEP = 0xAF32095C82F2B070
TYPE_STREAM = 0x504B55235D21440E
TYPE_TEXT = 0x0D972BAB10B40FD3
TYPE_LUA = 0xA14E8DFA2CD117E2
TYPE_PARTICLES = 0xA8193123526FAD64
TYPE_PACKAGE = 0xAD9C6D9ED1E5E77A
TYPE_MOVIE = 0x5EE65304478F8DB5
TYPE_BONES = 0x18DEAD01056B72E9
TYPE_STATE_MACHINE = 0xA486D4045106165C
TYPE_ANIMATION = 0x5F7203C8F280DAB8
TYPE_PHYSICS = 0xC4F0F4BE7FB0C8D6

STINGRAY_TYPE_NAMES: dict[int, str] = {
    TYPE_UNIT: "UNIT",
    TYPE_MATERIAL: "MATERIAL",
    TYPE_TEXTURE: "TEXTURE",
    TYPE_BANK: "BANK",
    TYPE_DEP: "DEP",
    TYPE_STREAM: "STREAM",
    TYPE_TEXT: "TEXT",
    TYPE_LUA: "LUA",
    TYPE_PARTICLES: "PARTICLES",
    TYPE_PACKAGE: "PACKAGE",
    TYPE_MOVIE: "MOVIE",
    TYPE_BONES: "BONES",
    TYPE_STATE_MACHINE: "STATE_MACHINE",
    TYPE_ANIMATION: "ANIMATION",
    TYPE_PHYSICS: "PHYSICS",
}

BASELINE_DX12_SHADER_VERSION = 0x0120
ROOT_OCCLUSION_PROXY_SHADER_ID = 0xA27D943B47749D46

WWISE_BASELINE_BKHD_VERSION = 154
WWISE_PLUGIN_VORBIS = 0x00040001
WWISE_PLUGIN_PCM = 0x00010001
YODA_DEATH_EVENT_ID = 0xF1BC14BA  # fnv1("clonedivers_lego_yoda_death")

PINNED_WWISE_BANKS: dict[int, dict[str, Any]] = {
    0xD367351049E23B33: {
        "name": "us_extraction_pilot_vo_a",
        "consumer": "starwars-localization/src/pilot_captions.h",
        "expected_size": 4138,
        "expected_sha256": "377dcc1983a24c671ee329d9846085fe03df2a960052e6d9dbc0e2c837346211",
    },
    0x25A020F2C2A31A89: {
        "name": "us_shuttle_pilot_vo_b",
        "consumer": "starwars-localization/src/pilot_captions.h",
        "expected_size": 4138,
        "expected_sha256": "1dd84b0bdb314387d2150738f66c6d6442fdbe3c64ffb2514dc9870591a2bba6",
    },
    0xE8C7DA3561BEE799: {
        "name": "intro_movie_bank",
        "consumer": "tools/forge-lab/audit_pack_audio_content.py",
        "pack_override_sha256": "1121100ad0ee7c49ce4bbb3f8e5dcba916d96bc54d76ae8770d7007b5512abf8",
    },
    0xE8A04C9D4EC99F36: {
        "name": "relay_fx12_bank",
        "consumer": "tools/forge-lab/audit_pack_audio_content.py",
        "pack_override_sha256": "f2aec2edce8c9f35cc02a8dc053d58080d236820fecb1a742a01e183cd37c4de",
    },
    0x9FBB55F24F28CA7B: {
        "name": "hmg_emplacement_bank",
        "consumer": "tools/forge-lab/audit_pack_audio_content.py",
        "pinned_events": [0x825E6711, 0x91CFE70A],
    },
    0xD1549E61C0BA6864: {
        "name": "stratagems_guard_dog",
        "consumer": "tools/rebase-player-audio.py & tools/verify-empire-audio-v255.py",
    },
    0xD8B809D8749C06C0: {
        "name": "watcher_probe_loop_bank",
        "consumer": "tools/build-watcher-probe-audio.py",
        "pinned_media": [591126644],
        "pinned_hirc_objects": [87182188, 454711494, 884380033],
    },
    0x7EDDC17721735229: {
        "name": "frv_hover_engine_bank",
        "consumer": "tools/build-frv-v25.py",
    },
}

PINNED_WWISE_STREAMS: dict[int, str] = {
    0x8C954FAFE2E27435: "pilot_departure_20s (pilot_captions.h)",
    0xD7F3656FAB013E27: "pilot_abort_slot7_media_940432235 (pilot_captions.h)",
    0xD994832667085E8F: "pilot_abort_slot15_media_704616667 (pilot_captions.h)",
    0x3A56B668257659FC: "pilot_abort_slot28_media_364682190 (pilot_captions.h)",
    0x27D6E984491581B2: "intro_movie_audio_stream (audit_pack_audio_content.py)",
}

ARCHIVE_HEX_RE = re.compile(r"^([0-9a-f]{16})(?:\.patch_(\d+))?$", re.IGNORECASE)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


# ---------------------------------------------------------------------------
# Pattern Parsing & Matching Helpers
# ---------------------------------------------------------------------------

def parse_hex_pattern(pattern_str: str) -> tuple[bytes, bytes]:
    """Parse hex bytes with `??` or `?` wildcards into `(value_bytes, mask_bytes)`.

    Accepts space-separated (`"48 8B 05 ?? ?? ?? ??"`) or compact hex
    (`"488b05????????"`). Each masked byte has `0xFF` for exact match or `0x00`
    for wildcard (and nibble masks like `0xF0`/`0x0F` for single-nibble `?`).
    """
    cleaned = re.sub(r"\s+", "", pattern_str.strip())
    if not cleaned:
        raise ValueError("Empty hex pattern")
    if len(cleaned) % 2 != 0:
        raise ValueError(f"Odd-length hex pattern: {pattern_str!r}")
    vals = bytearray()
    masks = bytearray()
    for i in range(0, len(cleaned), 2):
        hi, lo = cleaned[i], cleaned[i + 1]
        v = 0
        m = 0
        if hi != "?":
            v |= int(hi, 16) << 4
            m |= 0xF0
        if lo != "?":
            v |= int(lo, 16)
            m |= 0x0F
        vals.append(v)
        masks.append(m)
    return bytes(vals), bytes(masks)


def format_hex_pattern(vals: bytes, masks: bytes | None = None) -> str:
    if masks is None or all(b == 0xFF for b in masks):
        return " ".join(f"{b:02X}" for b in vals)
    tokens: list[str] = []
    for v, m in zip(vals, masks):
        if m == 0xFF:
            tokens.append(f"{v:02X}")
        elif m == 0x00:
            tokens.append("??")
        else:
            hi = f"{(v >> 4) & 0xF:X}" if (m & 0xF0) == 0xF0 else "?"
            lo = f"{v & 0xF:X}" if (m & 0x0F) == 0x0F else "?"
            tokens.append(hi + lo)
    return " ".join(tokens)


def bytes_match_masked(buf: bytes, vals: bytes, masks: bytes | None = None) -> bool:
    if len(buf) != len(vals):
        return False
    if masks is None or all(m == 0xFF for m in masks):
        return buf == vals
    for b, v, m in zip(buf, vals, masks):
        if (b & m) != (v & m):
            return False
    return True


def compile_masked_regex(vals: bytes, masks: bytes | None = None) -> re.Pattern[bytes]:
    parts: list[bytes] = []
    if masks is None:
        return re.compile(re.escape(vals), re.DOTALL)
    for v, m in zip(vals, masks):
        if m == 0xFF:
            parts.append(re.escape(bytes([v])))
        elif m == 0x00:
            parts.append(b".")
        else:
            matching = bytes(b for b in range(256) if (b & m) == (v & m))
            parts.append(b"[" + re.escape(matching) + b"]")
    return re.compile(b"".join(parts), re.DOTALL)


def find_all_masked(haystack: bytes, vals: bytes, masks: bytes | None = None, max_hits: int = 16) -> list[int]:
    if not vals or len(vals) > len(haystack):
        return []
    if masks is None or all(m == 0xFF for m in masks):
        hits: list[int] = []
        pos = 0
        while len(hits) < max_hits:
            idx = haystack.find(vals, pos)
            if idx < 0:
                break
            hits.append(idx)
            pos = idx + 1
        return hits
    rx = compile_masked_regex(vals, masks)
    hits = []
    pos = 0
    while len(hits) < max_hits:
        m = rx.search(haystack, pos)
        if not m:
            break
        hits.append(m.start())
        pos = m.start() + 1
    return hits


# ---------------------------------------------------------------------------
# Data Models for Pins & Native Mods
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class CodePin:
    name: str
    module: str                    # "game.dll", "helldivers2.exe", or "vanilla_plus_megapack.dll"
    rva: int | None                # None for signature-only scans (e.g. sigs.json)
    pattern: bytes
    mask: bytes | None = None
    source_file: str = ""
    rip_disp_offset: int | None = None
    rip_instr_len: int | None = None
    expected_target_rva: int | None = None
    imm32_offset: int | None = None
    imm32_bias: int = 0
    expected_imm32: int | None = None

    def is_exact_mask(self) -> bool:
        return self.mask is None or all(m == 0xFF for m in self.mask)


@dataclass
class GlobalDataRva:
    name: str
    module: str
    rva: int
    source_file: str = ""


@dataclass
class ModAuditSpec:
    folder: str
    mod_id: str
    version: str
    is_hellforge_manifest_mod: bool  # True for the 13 hellforge-mod.json native mods
    language: str                    # "C11", "C++17", or "Lua"
    sdk_target: int
    has_hardcoded_build_gate: bool
    build_gate_locations: list[str] = field(default_factory=list)
    uses_shared_em_layout: bool = False
    uses_shared_host_options: bool = False
    code_pins: list[CodePin] = field(default_factory=list)
    global_rvas: list[GlobalDataRva] = field(default_factory=list)
    struct_offsets: dict[str, int] = field(default_factory=dict)
    wwise_dependencies: list[str] = field(default_factory=list)
    notes: str = ""


# ---------------------------------------------------------------------------
# PE32+ & Raw `.text` Capture Reader
# ---------------------------------------------------------------------------

@dataclass
class PeSection:
    name: str
    virtual_size: int
    virtual_address: int
    raw_size: int
    raw_ptr: int
    characteristics: int

    @property
    def is_executable(self) -> bool:
        return bool(self.characteristics & 0x20000000)


class BinaryImage:
    """Offline reader for a PE32+ image or raw unpacked `.text` section capture."""

    def __init__(
        self,
        module_name: str,
        data: bytes,
        *,
        is_raw_capture: bool = False,
        capture_base_rva: int = 0x1000,
        source_path: str = "",
    ) -> None:
        self.module_name = module_name
        self.data = data
        self.source_path = source_path
        self.sha256 = sha256_bytes(data)
        self.file_size = len(data)
        self.is_pe = False
        self.is_raw_capture = is_raw_capture
        self.timestamp: int | None = None
        self.size_of_image: int | None = None
        self.sections: list[PeSection] = []
        self.code_rva: int = capture_base_rva
        self.code_bytes: bytes = b""
        self.appears_packed: bool = False

        if not is_raw_capture and len(data) >= 0x100 and data[:2] == b"MZ":
            pe_off = struct.unpack_from("<I", data, 0x3C)[0]
            if pe_off + 24 <= len(data) and data[pe_off : pe_off + 4] == b"PE\x00\x00":
                self._parse_pe(pe_off)
                return

        # Treat as raw unpacked `.text` capture
        self.is_raw_capture = True
        self.code_rva = capture_base_rva
        self.code_bytes = data
        self.size_of_image = capture_base_rva + len(data)

    def _parse_pe(self, pe_off: int) -> None:
        self.is_pe = True
        num_sections = struct.unpack_from("<H", self.data, pe_off + 6)[0]
        self.timestamp = struct.unpack_from("<I", self.data, pe_off + 8)[0]
        opt_size = struct.unpack_from("<H", self.data, pe_off + 20)[0]
        opt_off = pe_off + 24
        if opt_off + 60 <= len(self.data):
            self.size_of_image = struct.unpack_from("<I", self.data, opt_off + 56)[0]

        sec_base = opt_off + opt_size
        best_exec: PeSection | None = None
        for i in range(num_sections):
            s_off = sec_base + 40 * i
            if s_off + 40 > len(self.data):
                break
            raw_name = self.data[s_off : s_off + 8].split(b"\x00", 1)[0].decode("ascii", errors="replace")
            vsize, vrva, rsize, rptr = struct.unpack_from("<IIII", self.data, s_off + 8)
            flags = struct.unpack_from("<I", self.data, s_off + 36)[0]
            sec = PeSection(raw_name, vsize, vrva, rsize, rptr, flags)
            self.sections.append(sec)
            if sec.is_executable:
                if best_exec is None or sec.virtual_size > best_exec.virtual_size:
                    best_exec = sec

        if best_exec is not None:
            self.code_rva = best_exec.virtual_address
            avail = max(0, min(best_exec.virtual_size, best_exec.raw_size, len(self.data) - best_exec.raw_ptr))
            if best_exec.raw_ptr <= len(self.data) and avail > 0:
                self.code_bytes = self.data[best_exec.raw_ptr : best_exec.raw_ptr + avail]
            # Detect packed retail PE where `.text` has huge virtual_size but 0/tiny raw_size,
            # or matches known packed retail SHA-256 / zeroed disk `.text` stub.
            if (
                best_exec.virtual_size > 0x100000
                and (best_exec.raw_size < 0x1000 or len(self.code_bytes) < 0x1000 or self.code_bytes[:64] == bytes(64))
            ):
                self.appears_packed = True
        else:
            self.appears_packed = True

        if self.sha256 in (
            GAME_DLL_BASELINE["packed_retail_sha256"],
            EXE_BASELINE["packed_retail_sha256"],
        ):
            self.appears_packed = True

    def read_rva(self, rva: int, size: int) -> bytes | None:
        if size < 0:
            return None
        if self.is_raw_capture:
            off = rva - self.code_rva
            if 0 <= off and off + size <= len(self.code_bytes):
                return self.code_bytes[off : off + size]
            return None
        for sec in self.sections:
            span = max(sec.virtual_size, sec.raw_size)
            if sec.virtual_address <= rva and (rva - sec.virtual_address) + size <= span:
                rel = rva - sec.virtual_address
                if rel + size <= sec.raw_size and sec.raw_ptr + rel + size <= len(self.data):
                    return self.data[sec.raw_ptr + rel : sec.raw_ptr + rel + size]
                return None
        return None


# ---------------------------------------------------------------------------
# Built-in Canonical Pin Catalog + Live `wt-v28` Full Pin Extractor
# ---------------------------------------------------------------------------

def _mk_pin(
    name: str,
    module: str,
    rva: int | None,
    hex_str: str,
    source_file: str,
    *,
    rip_disp_offset: int | None = None,
    rip_instr_len: int | None = None,
    expected_target_rva: int | None = None,
    imm32_offset: int | None = None,
    imm32_bias: int = 0,
    expected_imm32: int | None = None,
) -> CodePin:
    vals, mask = parse_hex_pattern(hex_str)
    if all(m == 0xFF for m in mask):
        mask_opt: bytes | None = None
    else:
        mask_opt = mask
    return CodePin(
        name=name,
        module=module,
        rva=rva,
        pattern=vals,
        mask=mask_opt,
        source_file=source_file,
        rip_disp_offset=rip_disp_offset,
        rip_instr_len=rip_instr_len,
        expected_target_rva=expected_target_rva,
        imm32_offset=imm32_offset,
        imm32_bias=imm32_bias,
        expected_imm32=expected_imm32,
    )


def shared_em_layout_pins() -> list[CodePin]:
    """4 witness sites in `forge-mods/shared/clonedivers_em_layout.h`."""
    src = "shared/clonedivers_em_layout.h"
    return [
        _mk_pin("CD_EM_SITE_REC8", "game.dll", 0xFD9DDB, "48 8D 80 ?? ?? ?? ??", src),
        _mk_pin("CD_EM_SITE_REC1", "game.dll", 0x6F41F4, "49 8D 85 ?? ?? ?? ??", src),
        _mk_pin("CD_EM_SITE_CNT1", "game.dll", 0xFDA1C2, "8B D0 BA ?? ?? ?? ??", src),
        _mk_pin("CD_EM_SITE_CNT2", "game.dll", 0xFDC06C, "F3 00 3D ?? ?? ?? ??", src),
    ]


def build_builtin_mod_catalog() -> dict[str, ModAuditSpec]:
    """Return canonical baseline specs for all 13 `hellforge-mod.json` native mods + `vpm-compat` + `cis-fleet`."""
    em_pins = shared_em_layout_pins()
    specs: list[ModAuditSpec] = [
        ModAuditSpec(
            folder="chaos-invasions",
            mod_id="clonedivers.chaos-invasions",
            version="0.5.107",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/chaos_invasions.c", "src/d12_native_slot.h"],
            uses_shared_host_options=True,
            code_pins=[
                _mk_pin("SelectRosterIndex", "game.dll", 0x953150, "48 89 5C 24 10 44 88 4C 24 20 55 56 57 41 54 41", "chaos-invasions/src/policy.h"),
                _mk_pin("SpawnRosterRow", "game.dll", 0x953580, "40 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC", "chaos-invasions/src/policy.h"),
                _mk_pin("RefcountedPackageRequest", "game.dll", 0x12FE350, "45 85 C0 0F 84 75 01 00 00 41 56 41 57 48 83 EC", "chaos-invasions/src/policy.h"),
                _mk_pin("RemoveEntity", "game.dll", 0xFDC310, "48 89 5C 24 08 57 48 83 EC 30 3B 15 4C 82 4A 02", "chaos-invasions/src/policy.h"),
                _mk_pin("RequestEntitySpawn", "game.dll", 0xFD9710, "4C 8B DC 49 89 5B 10 49 89 73 20 57 48 81 EC A0", "chaos-invasions/src/policy.h"),
                _mk_pin("RayQueryExe", "helldivers2.exe", 0x77DEC0, "48 8B C4 48 89 58 10 48 89 70 18 57 48 83 EC 70 8B D9", "chaos-invasions/src/ray_query_guard.h"),
            ],
            global_rvas=[
                GlobalDataRva("CHAOS_DIRECTOR_RVA", "game.dll", 0x3326D10, "chaos-invasions/src/chaos_invasions.c"),
                GlobalDataRva("CHAOS_ENTITIES_RVA", "game.dll", 0x346BF98, "chaos-invasions/src/chaos_invasions.c"),
                GlobalDataRva("CHAOS_PLAYERS_RVA", "game.dll", 0x3326468, "chaos-invasions/src/chaos_invasions.c"),
                GlobalDataRva("CHAOS_PKG_SYSTEM_RVA", "game.dll", 0x347CEB0, "chaos-invasions/src/chaos_invasions.c"),
                GlobalDataRva("D12_MISSIONS_RVA", "game.dll", 0x3773420, "chaos-invasions/src/d12_native_slot.h"),
                GlobalDataRva("CHAOS_EXE_ENGINE_RVA", "helldivers2.exe", 0x1A10208, "chaos-invasions/src/chaos_invasions.c"),
            ],
            struct_offsets={"CHAOS_ROSTER_ROW_STRIDE": 0x80, "CHAOS_PERCEPTION_STRIDE": 0x13F8, "CHAOS_SEATS_STRIDE": 0x3D8, "D12_OPERATION_STRIDE": 0x490, "D12_MISSION_STRIDE": 0x380},
        ),
        ModAuditSpec(
            folder="clean-exit",
            mod_id="clonedivers.clean-exit",
            version="0.3.9",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/clean_exit.c:4643"],
            code_pins=[
                _mk_pin("Bikeshed_CreateTasks", "helldivers2.exe", 0x623E50, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57", "clean-exit/src/bikeshed_guard.h"),
                _mk_pin("TaskManager::create_tasks", "helldivers2.exe", 0x626020, "40 55 57 41 54 41 55 41 57 48 8D AC 24 30 E0 FF FF B8 D0 20", "clean-exit/src/bikeshed_guard.h"),
                _mk_pin("Bikeshed_AddDependencies", "helldivers2.exe", 0x624650, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 54 41 55", "clean-exit/src/bikeshed_guard.h"),
                _mk_pin("Bikeshed_ReadyTasks", "helldivers2.exe", 0x6249D0, "40 57 41 54 41 55 48 83 EC 30 4D 8B E8 44 8B E2 48 8B", "clean-exit/src/bikeshed_guard.h"),
                _mk_pin("TaskManager::is_task_complete", "helldivers2.exe", 0x626860, "48 83 EC 28 4C 8B 81 F8 00 00 00 4D 85 C0 75 2C", "clean-exit/src/bikeshed_guard.h"),
                _mk_pin("TaskManager::wake_all_workers", "helldivers2.exe", 0x625F80, "40 53 48 83 EC 20 8B 81 E8 00 00 00 48 8B D9 48", "clean-exit/src/bikeshed_guard.h"),
                _mk_pin("Bikeshed_ExecuteOne", "helldivers2.exe", 0x624D00, "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC", "clean-exit/src/bikeshed_guard.h"),
                _mk_pin("g_TaskManagerSingleton_witness", "helldivers2.exe", 0x6255EA, "48 89 35 07 B7 D8 01", "clean-exit/src/bikeshed_guard.h", rip_disp_offset=3, rip_instr_len=7, expected_target_rva=0x23B0CF8),
            ],
            global_rvas=[
                GlobalDataRva("BIKESHED_RVA_TM_SINGLETON", "helldivers2.exe", 0x23B0CF8, "clean-exit/src/bikeshed_guard.h"),
                GlobalDataRva("UNIT_VTABLE_RVA", "helldivers2.exe", 0x1676D80, "clean-exit/src/clean_exit.c"),
                GlobalDataRva("CLOTH_RVA_MGR_SINGLETON", "helldivers2.exe", 0x27C6080, "clean-exit/src/clean_exit.c"),
            ],
            struct_offsets={"BikeshedTask_sizeof": 0x28, "TaskSpec_sizeof": 0x18, "UNIT_INLINE_SG_OFFSET": 0x70, "UNIT_PARENT_OFFSET": 0x1D0, "CLOTH_CFG_CAPS_OFFSET": 0x70},
        ),
        ModAuditSpec(
            folder="dedicated-melee-slot",
            mod_id="vibeslacker.dedicated-melee-slot",
            version="1.5.2-clonedivers.18",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/melee_slot.c"],
            uses_shared_em_layout=True,
            code_pins=[
                *em_pins,
                _mk_pin("RequestEntitySpawn", "game.dll", 0xFD9710, "4C 8B DC 49 89 5B 10 49 89 73 20 57 48 81 EC A0 00 00 00", "dedicated-melee-slot/src/melee_slot.c"),
                _mk_pin("AttachWeapon", "game.dll", 0x8BF870, "4C 8B DC 55 53 41 56 49 8D 6B A8 48 81 EC 40 01 00 00", "dedicated-melee-slot/src/melee_slot.c"),
                _mk_pin("RefcountedPackageRequest", "game.dll", 0x12FE350, "45 85 C0 0F 84 75 01 00 00 41 56 41 57 48 83 EC 38", "dedicated-melee-slot/src/melee_slot.c"),
                _mk_pin("sigs.ui_manager", "game.dll", None, "38512974474c8b05????????33c0885129413980703a00007632660f1f4400008bc84803c94181bcc8803a000023010000", "dedicated-melee-slot/picker/data/sigs.json", rip_disp_offset=8, rip_instr_len=12, expected_target_rva=0x3326E68),
                _mk_pin("sigs.ui_material", "game.dll", None, "488bcbe8????????baa1e743d1488bcbe8????????488b15????????4533c0488bcb488b5228e8????????f30f1005????????", "dedicated-melee-slot/picker/data/sigs.json", rip_disp_offset=24, rip_instr_len=28, expected_target_rva=0x37C5478),
                _mk_pin("sigs.ui_font", "game.dll", None, "c74424780000803f41ff9238010000488b05????????488d15????????488b1d????????410f28dc488b4e084c8bc3", "dedicated-melee-slot/picker/data/sigs.json", rip_disp_offset=32, rip_instr_len=36, expected_target_rva=0x3772268),
                _mk_pin("sigs.ui_atlas", "game.dll", None, "f3440f5925????????488b3d????????f3450f108e24010000488b35????????410f28cc450f28dcf30f590d????????", "dedicated-melee-slot/picker/data/sigs.json", rip_disp_offset=28, rip_instr_len=32, expected_target_rva=0x3772EE8),
                _mk_pin("sigs.input_consume_call", "game.dll", None, "0f85????????f30f1015????????48ba0200000014000000488b0d????????e8????????488b2d????????448bde8b3d????????41ba03000000", "dedicated-melee-slot/picker/data/sigs.json", rip_disp_offset=32, rip_instr_len=36, expected_target_rva=0x12FDE90),
            ],
            global_rvas=[
                GlobalDataRva("ENTITIES_RVA", "game.dll", 0x346BF98, "dedicated-melee-slot/src/melee_slot.c"),
                GlobalDataRva("PLAYERS_RVA", "game.dll", 0x3326468, "dedicated-melee-slot/src/melee_slot.c"),
                GlobalDataRva("INVENTORY_RVA", "game.dll", 0x3326738, "dedicated-melee-slot/src/melee_slot.c"),
                GlobalDataRva("WIELDER_RVA", "game.dll", 0x3326DC0, "dedicated-melee-slot/src/melee_slot.c"),
            ],
        ),
        ModAuditSpec(
            folder="doubled-stratagems",
            mod_id="clonedivers.doubled-stratagems",
            version="0.2.1",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/doubled_stratagems.c"],
            code_pins=[
                _mk_pin("BUILD_LIST", "game.dll", 0x6AE1F0, "40 53 57 41 57 48 81 EC C0 02 00 00 48 8B 05 0D DE F8 01", "doubled-stratagems/src/build_pins.h"),
                _mk_pin("USES", "game.dll", 0x879550, "40 53 55 56 57 41 56 48 81 EC 40 0A 00 00", "doubled-stratagems/src/build_pins.h"),
                _mk_pin("HUD", "game.dll", 0x1834A10, "40 53 55 56 57 41 56 48 81 EC C0 00 00 00", "doubled-stratagems/src/build_pins.h"),
                _mk_pin("BIND", "game.dll", 0x1895A20, "40 55 56 41 54 41 55 48 8D AC 24 78 F0 FF FF", "doubled-stratagems/src/build_pins.h"),
            ],
            global_rvas=[
                GlobalDataRva("DROP_PREP_CTX_A", "game.dll", 0x347CEE8, "doubled-stratagems/src/drop_prep.h"),
                GlobalDataRva("DROP_PREP_CTX_B", "game.dll", 0x347CF18, "doubled-stratagems/src/drop_prep.h"),
            ],
        ),
        ModAuditSpec(
            folder="empire-atst-writer",
            mod_id="clonedivers.empire-atst-writer",
            version="0.2.14",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/atst_code_pins.h:8"],
            code_pins=[
                _mk_pin("LOOKUP_UNIT", "helldivers2.exe", 0x09D8C0, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20", "empire-atst-writer/src/atst_code_pins.h"),
                _mk_pin("LEAF_SKIN", "helldivers2.exe", 0x5B2990, "48 8B C4 48 89 58 18 48 89 70 20 57 48 83 EC 40", "empire-atst-writer/src/atst_code_pins.h"),
                _mk_pin("SKIN_JOB", "helldivers2.exe", 0x512B80, "40 55 57 48 8D 6C 24 A8 48 81 EC 58 01 00 00 48 83 79 70 00 48 8B F9 75 0F B8 FF FF FF FF 48 81", "empire-atst-writer/src/atst_code_pins.h"),
                _mk_pin("CAMERA_STEP", "helldivers2.exe", 0x689BC0, "48 83 EC 58 33 C0 4C 8D 05 EB 71 00 01 48 89 44 24 30 48 8D 54 24 40 89 44 24 38 48 81 C1 90 01", "empire-atst-writer/src/atst_code_pins.h"),
            ],
            global_rvas=[
                GlobalDataRva("AT_RVA_UNIT_MANAGER", "helldivers2.exe", 0x1A100F0, "empire-atst-writer/src/atst_code_pins.h"),
                GlobalDataRva("AT_RVA_UNIT_VTABLE", "helldivers2.exe", 0x1676D80, "empire-atst-writer/src/atst_code_pins.h"),
            ],
            struct_offsets={"AT_UNIT_VTABLE_GRAPH": 0xE8, "AT_JOINTS": 198, "AT_S2C_NODES": 106},
        ),
        ModAuditSpec(
            folder="empire-camera-pullback",
            mod_id="clonedivers.empire-camera-pullback",
            version="0.1.16",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/pullback_pins.h:9"],
            code_pins=[
                _mk_pin("kEcpPinCameraStep", "helldivers2.exe", 0x689BC0, "48 83 EC 58 33 C0 4C 8D 05 EB 71 00 01 48 89 44 24 30 48 8D 54 24 40 89 44 24 38 48 81 C1 90 01", "empire-camera-pullback/src/pullback_pins.h"),
                _mk_pin("kEcpPinCameraSubStep", "helldivers2.exe", 0x1C6900, "48 89 5C 24 08 48 89 6C 24 10 44 89 4C 24 20 56 57 41 56 48 83 EC 40 4D 8B F0 48 8B EA 48 8B F1 E8", "empire-camera-pullback/src/pullback_pins.h"),
                _mk_pin("kEcpPinSetLocalPose", "helldivers2.exe", 0x1FCAD0, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 49 8B D8 48 63 FA E8 D6 0D EA FF 48 8B C8 48 8B F0", "empire-camera-pullback/src/pullback_pins.h"),
                _mk_pin("kEcpPinUpdateUnit", "helldivers2.exe", 0x1B2DC0, "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 54 41 55 41 56 41 57 48 8D AC 24 30 F8 FF FF", "empire-camera-pullback/src/pullback_pins.h"),
                _mk_pin("kEcpPinLookupUnit", "helldivers2.exe", 0x09D8C0, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 35 1A 28 97 01 8B D9 48 8D 8E D0 00 00 00 FF", "empire-camera-pullback/src/pullback_pins.h"),
                _mk_pin("kEcpPinMainWorld", "helldivers2.exe", 0x317DE0, "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 48 8B 05 12 84 6F 01 33 C9 0F 57 C0 8B D1 8B D9 44", "empire-camera-pullback/src/pullback_pins.h"),
                _mk_pin("kEcpPinRaycast", "helldivers2.exe", 0x77DEC0, "48 8B C4 48 89 58 10 48 89 70 18 57 48 83 EC 70 8B D9", "empire-camera-pullback/src/pullback_pins.h"),
            ],
            global_rvas=[
                GlobalDataRva("ECP_GAME_PHYSICS_GLOBAL", "game.dll", 0x3326328, "empire-camera-pullback/src/pullback_pins.h"),
                GlobalDataRva("ECP_GAME_PLAYERS_GLOBAL", "game.dll", 0x3326468, "empire-camera-pullback/src/pullback_pins.h"),
                GlobalDataRva("ECP_GAME_LOCALUSER_GLOBAL", "game.dll", 0x347CEF0, "empire-camera-pullback/src/pullback_pins.h"),
                GlobalDataRva("ECP_GAME_ENTITIES_GLOBAL", "game.dll", 0x346BF98, "empire-camera-pullback/src/pullback_pins.h"),
                GlobalDataRva("ECP_EXE_RAYCAST_QUERIES", "helldivers2.exe", 0x27B9440, "empire-camera-pullback/src/pullback_pins.h"),
            ],
            struct_offsets={"ECP_WORLD_UNITS_COUNT": 0x2305B8, "ECP_WORLD_UNITS_ARRAY": 0x2305C0, "ECP_EM_DESCRIPTORS": 0xF32F18, "ECP_HM_RECORD_STRIDE": 0x1B8},
        ),
        ModAuditSpec(
            folder="empire-lego-yoda",
            mod_id="clonedivers.empire-lego-yoda",
            version="0.3.3",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=16,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/empire_lego_yoda.c"],
            uses_shared_em_layout=True,
            code_pins=[
                *em_pins,
                _mk_pin("kPassivePins_0_zero", "game.dll", 0x54060E, "0F 11 84 18 6C 09 00 00", "empire-lego-yoda/src/passive_pins.h"),
                _mk_pin("kPassivePins_2_mgr_store", "game.dll", 0x568EC1, "48 89 05 30 D6 DB 02", "empire-lego-yoda/src/passive_pins.h", rip_disp_offset=3, rip_instr_len=7, expected_target_rva=0x33264F8),
            ],
            global_rvas=[
                GlobalDataRva("CUSTOMIZATION_MGR_RVA", "game.dll", 0x33264F8, "empire-lego-yoda/src/empire_lego_yoda.c"),
                GlobalDataRva("SALUTE_EM_RVA", "game.dll", 0x346BF98, "empire-lego-yoda/src/empire_lego_yoda.c"),
                GlobalDataRva("SALUTE_INVENTORY_RVA", "game.dll", 0x3326738, "empire-lego-yoda/src/empire_lego_yoda.c"),
                GlobalDataRva("SALUTE_EXE_UNITS_RVA", "helldivers2.exe", 0x1A100F0, "empire-lego-yoda/src/empire_lego_yoda.c"),
            ],
            wwise_dependencies=["Helldiver_Standard_VO event 0xF1BC14BA (clonedivers_lego_yoda_death)"],
        ),
        ModAuditSpec(
            folder="empire-tie-switch",
            mod_id="clonedivers.empire-tie-switch",
            version="0.4.9",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=16,
            has_hardcoded_build_gate=True,
            build_gate_locations=["hellforge-mod.json (game=25480438)", "src/package_pin.h"],
            code_pins=[
                _mk_pin("kTiePkgRequestPin", "game.dll", 0x12FE350, "45 85 C0 0F 84 75 01 00 00 41 56 41 57 48 83 EC 38 48 89 5C 24 50 4C 8B FA 48 89 6C 24 58 4C 8B", "empire-tie-switch/src/package_pin.h"),
                _mk_pin("kTiePkgReleasePin", "game.dll", 0x12FE4E0, "45 85 C0 0F 84 60 01 00 00 41 56 41 57 48 83 EC 38 48 89 5C 24 50 4C 8B FA 48 89 6C 24 58 4C 8B", "empire-tie-switch/src/package_pin.h"),
                _mk_pin("kTiePkgIdlePin", "game.dll", 0x12FE680, "48 83 EC 28 48 8B 05 7D 7C 02 02 48 8B 48 10 FF 91 40 03 00 00 85 C0 0F 94 C0 48 83 C4 28 C3 CC", "empire-tie-switch/src/package_pin.h"),
                _mk_pin("kTieExeHasLoadedPin", "helldivers2.exe", 0x321330, "48 83 EC 28 48 8B 05 CD EE 6E 01 48 8B D1 48 8B 88 00 04 00 00 48 8B 89 08 02 00 00 E8 2F C7 2E", "empire-tie-switch/src/package_pin.h", rip_disp_offset=7, rip_instr_len=11, expected_target_rva=0x1A10208),
                _mk_pin("kTieExeFindPin", "helldivers2.exe", 0x60DA80, "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 8B B9 80 00 00 00 45 33 D2 85 FF 74 40 48 8B B1 88", "empire-tie-switch/src/package_pin.h"),
            ],
            global_rvas=[
                GlobalDataRva("TIE_PKG_SYSTEM_RVA", "game.dll", 0x347CEB0, "empire-tie-switch/src/package_pin.h"),
                GlobalDataRva("TIE_EXE_ENGINE_RVA", "helldivers2.exe", 0x1A10208, "empire-tie-switch/src/package_pin.h"),
            ],
            struct_offsets={"UnitComponentData_bytes": 136, "EagleComponentData_bytes": 152},
        ),
        ModAuditSpec(
            folder="faster-corpse-cleanup",
            mod_id="local.faster-corpse-cleanup",
            version="1.0.6-clonedivers.22",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=16,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/corpse_cleanup.c:15 (CC_BUILD)"],
            uses_shared_em_layout=True,
            uses_shared_host_options=True,
            code_pins=[
                *em_pins,
                _mk_pin("RemoveEntity", "game.dll", 0xFDC310, "48 89 5C 24 08 57 48 83 EC 30 3B 15 4C 82 4A 02 8B DA 48 8B F9 0F 84 D4 00 00 00 8B CA E8 BE D7", "faster-corpse-cleanup/src/factory_cleanup.h"),
            ],
            global_rvas=[
                GlobalDataRva("CC_PLAYERS_RVA", "game.dll", 0x3326468, "faster-corpse-cleanup/src/corpse_cleanup.c"),
                GlobalDataRva("CC_HEALTH_RVA", "game.dll", 0x33266A0, "faster-corpse-cleanup/src/corpse_cleanup.c"),
                GlobalDataRva("CC_TRANSFORM_RVA", "game.dll", 0x3326508, "faster-corpse-cleanup/src/factory_cleanup.h"),
                GlobalDataRva("CC_ENTITIES_RVA", "game.dll", 0x346BF98, "faster-corpse-cleanup/src/factory_cleanup.h"),
            ],
            struct_offsets={"CC_STRIDE": 22096, "CC_DECAY_OFFSET": 0x541C},
        ),
        ModAuditSpec(
            folder="heavy-seaf-presence",
            mod_id="local.heavy-seaf-presence",
            version="1.2.0-clonedivers.48",
            is_hellforge_manifest_mod=True,
            language="C++17",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/heavy_seaf_presence.cpp", "src/seaf_squads/friendly_fire.h:229"],
            uses_shared_em_layout=True,
            uses_shared_host_options=True,
            code_pins=[
                *em_pins,
                _mk_pin("seaf_pin_509a40", "game.dll", 0x509A40, "48 83 EC 28 4C 8B D1 48 85 C9 75 07 33 C0 48 83 C4 28 C3", "heavy-seaf-presence/src/seaf_squads/pins.h"),
                _mk_pin("HEAVY_REMOVE_ENTITY", "game.dll", 0xFDC310, "48 89 5C 24 08 57 48 83 EC 30 3B 15 4C 82 4A 02", "heavy-seaf-presence/src/heavy_seaf_presence.cpp"),
                _mk_pin("NATIVE_1401_SPAWN", "game.dll", 0x94DC20, "48 89 5C 24 08 48 89 7C 24 18 55 48 8D AC 24 70 F7 FF FF 48 81 EC 90 09 00 00 48 8B 05 CF E3 CE 01", "heavy-seaf-presence/src/heavy_seaf_presence.cpp"),
                _mk_pin("steer.mission.0", "game.dll", None, "488b05????????488bd9837808000f84????????8b4040ffc883f8060f87????????488b05????????8378500075??33c0eb??8b80c80a000083f80275??488b4108", "heavy-seaf-presence/tools/verify_steer_layout.py", rip_disp_offset=3, rip_instr_len=7, expected_target_rva=53634720),
                _mk_pin("steer.exe_units.0", "helldivers2.exe", None, "488905????????488d95c801000041b858010000", "heavy-seaf-presence/tools/verify_steer_layout.py", rip_disp_offset=3, rip_instr_len=7, expected_target_rva=27328752),
                _mk_pin("steer.behaviour_stride", "game.dll", None, "8be84869dd????????48035f60393374??4533c94c8bc3488bcf", "heavy-seaf-presence/tools/verify_steer_layout.py", imm32_offset=5, imm32_bias=0, expected_imm32=504),
            ],
            global_rvas=[
                GlobalDataRva("DIRECTOR_RVA", "game.dll", 0x3326D10, "heavy-seaf-presence/src/heavy_seaf_presence.cpp"),
                GlobalDataRva("STEER_MISSION_RVA", "game.dll", 53634720, "heavy-seaf-presence/src/steer/layout.h"),
                GlobalDataRva("STEER_OWNERS_RVA", "game.dll", 54968216, "heavy-seaf-presence/src/steer/layout.h"),
                GlobalDataRva("EXE_UNITS_RVA", "helldivers2.exe", 27328752, "heavy-seaf-presence/src/steer/layout.h"),
            ],
            struct_offsets={"behaviour_record_stride": 504, "perception_stride": 0x13F8, "wielder_stride": 0x1D0},
        ),
        ModAuditSpec(
            folder="lego-compact-leaf-writer",
            mod_id="clonedivers.lego-compact-leaf-writer",
            version="0.2.13",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=16,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/attachment_observer.c"],
            uses_shared_em_layout=True,
            code_pins=[
                *em_pins,
                _mk_pin("resolver_manager", "helldivers2.exe", 0x09D8CF, "48 8B 35 1A 28 97 01 8B D9 48 8D 8E D0 00 00 00 FF 15 7B 8E 35 01 8B C3 25 FF FF 3F 00", "lego-compact-leaf-writer/src/pins.h", rip_disp_offset=3, rip_instr_len=7, expected_target_rva=0x1A100F0),
                _mk_pin("descriptor_50E03D", "helldivers2.exe", 0x50E03D, "45 33 FF 44 89 39 4D 8B F0 C7 41 04 FF FF FF 00 48 8B D9 4C 89 79 18 4C 89 79 20 48 89 51 28 4C", "lego-compact-leaf-writer/src/descriptor_pins.h"),
                _mk_pin("invocation_512B80", "helldivers2.exe", 0x512B80, "40 55 57 48 8D 6C 24 A8 48 81 EC 58 01 00 00 48 83 79 70 00 48 8B F9 75 0F B8 FF FF FF FF 48 81", "lego-compact-leaf-writer/src/invocation_pins.h"),
                _mk_pin("owner_game_606630", "game.dll", 0x606630, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 44 3B 05 CF D5 E7", "lego-compact-leaf-writer/src/owner_pins.h"),
            ],
            global_rvas=[
                GlobalDataRva("MANAGER_RVA", "helldivers2.exe", 0x1A100F0, "lego-compact-leaf-writer/src/attachment_core.h"),
                GlobalDataRva("VTABLE_RVA", "helldivers2.exe", 0x1676D80, "lego-compact-leaf-writer/src/attachment_core.h"),
            ],
        ),
        ModAuditSpec(
            folder="starwars-localization",
            mod_id="clonedivers.starwars-localization",
            version="0.2.26",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/starwars_localization.c:19 (SW_LOC_TARGET_BUILD)"],
            code_pins=[],
            global_rvas=[
                GlobalDataRva("SW_LOC_REG_ENGINE_API_RVA", "game.dll", 0x3326308, "starwars-localization/src/starwars_localization.c"),
            ],
            struct_offsets={"SW_LOC_ENGINE_API_TABLE_OFF": 0x10, "SW_LOC_TEXT_FUNC_SLOT": 1000},
            wwise_dependencies=[
                "US Pilot Bank A 0xD367351049E23B33 (4138 B, SHA-256 377dcc19...)",
                "US Pilot Bank B 0x25A020F2C2A31A89 (4138 B, SHA-256 1dd84b0b...)",
                "Pilot streams 0x8C954FAFE2E27435, 0xD7F3656FAB013E27, 0xD994832667085E8F, 0x3A56B668257659FC",
            ],
        ),
        ModAuditSpec(
            folder="titanfall-walker-hud",
            mod_id="clonedivers.titanfall-walker-hud",
            version="0.2.1",
            is_hellforge_manifest_mod=True,
            language="C11",
            sdk_target=17,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/titanfall_walker_hud.c:26 (TFH_EXPECTED_BUILD)"],
            uses_shared_em_layout=True,
            code_pins=[
                *em_pins,
                _mk_pin("kTfhPinCameraStep", "helldivers2.exe", 0x689BC0, "48 83 EC 58 33 C0 4C 8D 05 EB 71 00 01 48 89 44 24 30 48 8D 54 24 40 89 44 24 38 48 81 C1 90 01", "titanfall-walker-hud/src/titanfall_walker_hud.c"),
                _mk_pin("kTfhPinCameraSubStep", "helldivers2.exe", 0x1C6900, "48 89 5C 24 08 48 89 6C 24 10 44 89 4C 24 20 56 57 41 56 48 83 EC 40 4D 8B F0 48 8B EA 48 8B F1 E8", "titanfall-walker-hud/src/titanfall_walker_hud.c"),
                _mk_pin("kTfhPinSetLocalPose", "helldivers2.exe", 0x1FCAD0, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 49 8B D8 48 63 FA E8 D6 0D EA FF 48 8B C8 48 8B F0", "titanfall-walker-hud/src/titanfall_walker_hud.c"),
                _mk_pin("kTfhPinUpdateUnit", "helldivers2.exe", 0x1B2DC0, "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 54 41 55 41 56 41 57 48 8D AC 24 30 F8 FF FF", "titanfall-walker-hud/src/titanfall_walker_hud.c"),
                _mk_pin("kTfhPinLookupUnit", "helldivers2.exe", 0x09D8C0, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 35 1A 28 97 01 8B D9 48 8D 8E D0 00 00 00 FF", "titanfall-walker-hud/src/titanfall_walker_hud.c"),
                _mk_pin("kTfhPinMainWorld", "helldivers2.exe", 0x317DE0, "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 48 8B 05 12 84 6F 01 33 C9 0F 57 C0 8B D1 8B D9 44", "titanfall-walker-hud/src/titanfall_walker_hud.c"),
                _mk_pin("kTfhPinRaycast", "helldivers2.exe", 0x77DEC0, "48 8B C4 48 89 58 10 48 89 70 18 57 48 83 EC 70 8B D9", "titanfall-walker-hud/src/titanfall_walker_hud.c"),
            ],
            global_rvas=[
                GlobalDataRva("TFH_GAME_PHYSICS_GLOBAL", "game.dll", 0x3326328, "titanfall-walker-hud/src/titanfall_walker_hud.c"),
                GlobalDataRva("TFH_EXE_RAYCAST_QUERIES", "helldivers2.exe", 0x27B9440, "titanfall-walker-hud/src/titanfall_walker_hud.c"),
                GlobalDataRva("TFH_EXE_UNIT_VTABLE", "helldivers2.exe", 0x1676D80, "titanfall-walker-hud/src/titanfall_walker_hud.c"),
            ],
            struct_offsets={"TFH_WORLD_UNITS_COUNT": 0x2305B8, "TFH_WORLD_UNITS_ARRAY": 0x2305C0, "TFH_CAMERA_VERTICAL_FOV": 0x34},
        ),
        # 14th native DLL mod (compatibility wrapper for Vanilla Plus Megapack)
        ModAuditSpec(
            folder="vpm-compat",
            mod_id="cowboybingus.vanilla-plus-megapack",
            version="0.2.1-clonedivers.5",
            is_hellforge_manifest_mod=False,
            language="C11",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/vpm_compat.c:111"],
            uses_shared_em_layout=True,
            code_pins=[*em_pins],
            notes="C11 wrapper built by vpm-compat/build.py; patches 12 EntityManager operands + 0x4AC90 in vanilla_plus_megapack.dll.",
        ),
        # Companion Lua fleet mod
        ModAuditSpec(
            folder="cis-fleet",
            mod_id="clonedivers.cis-fleet",
            version="lua",
            is_hellforge_manifest_mod=False,
            language="Lua",
            sdk_target=20,
            has_hardcoded_build_gate=True,
            build_gate_locations=["src/cis_fleet.lua:19"],
            notes="HellForge Lua scene-unit fleet mod gated on info.build == '25480438'.",
        ),
    ]
    return {s.folder: s for s in specs}


def _parse_c_defines_and_enums(text: str) -> dict[str, int]:
    """Extract simple `#define NAME 0x...` and `enum { NAME = 0x... }` integer constants."""
    consts: dict[str, int] = {}
    for m in re.finditer(r"#define\s+([A-Za-z_]\w*)\s+(0x[0-9A-Fa-f]+|\d+)[uUlL]*\b", text):
        consts[m.group(1)] = int(m.group(2), 0)
    for m in re.finditer(r"enum\s*\w*\s*\{([^}]*)\}", text, re.DOTALL):
        for em in re.finditer(r"([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+|\d+)[uUlL]*", m.group(1)):
            consts[em.group(1)] = int(em.group(2), 0)
    return consts


def _resolve_int_token(token: str, consts: dict[str, int]) -> int | None:
    tok = re.sub(r"[uUlL]+$", "", token.strip())
    if tok in consts:
        return consts[tok]
    if re.fullmatch(r"0x[0-9A-Fa-f]+|\d+", tok):
        return int(tok, 0)
    return None


def _extract_brace_byte_array(raw_bytes_expr: str, limit: int | None = None) -> bytes:
    nums = [int(x, 0) & 0xFF for x in re.findall(r"0x[0-9A-Fa-f]+|\d+", raw_bytes_expr)]
    if limit is not None:
        nums = nums[:limit]
    return bytes(nums)


def extract_wt_pin_catalog(wt_root: Path) -> dict[str, ModAuditSpec]:
    """Dynamically extract the full build-25480438 pin catalog from a `wt-v28` checkout.

    Starts from `build_builtin_mod_catalog()` and enriches every mod with all
    code pins parsed directly from primary C/C++/JSON/Python pin files in
    `wt_root / "forge-mods"`.
    """
    catalog = build_builtin_mod_catalog()
    fm = wt_root / "forge-mods"
    if not fm.is_dir():
        return catalog

    em_pins = shared_em_layout_pins()

    def add_unique_pins(spec: ModAuditSpec, new_pins: Iterable[CodePin], *, replace: bool = False) -> None:
        if replace:
            spec.code_pins = []
        seen = {(p.module, p.rva, p.pattern, p.mask) for p in spec.code_pins}
        for pin in new_pins:
            key = (pin.module, pin.rva, pin.pattern, pin.mask)
            if key not in seen:
                seen.add(key)
                spec.code_pins.append(pin)

    # 1. chaos-invasions
    ci_dir = fm / "chaos-invasions/src"
    if ci_dir.is_dir():
        ci_pins: list[CodePin] = []
        pol_p = ci_dir / "policy.h"
        if pol_p.is_file():
            pol = pol_p.read_text(encoding="utf-8", errors="replace")
            for m in re.finditer(r"\{\s*(0x[0-9A-Fa-f]+)[uU]?\s*,\s*\"([^\"]+)\"\s*,\s*\{([^}]+)\}\s*\}", pol):
                b = _extract_brace_byte_array(m.group(3), 32)
                if b:
                    ci_pins.append(CodePin(m.group(2), "game.dll", int(m.group(1), 16), b, source_file="chaos-invasions/src/policy.h"))
        nl_p = ci_dir / "network_list_pins.h"
        if nl_p.is_file():
            nl = nl_p.read_text(encoding="utf-8", errors="replace")
            for idx, m in enumerate(re.finditer(
                r"\{\s*(0x[0-9A-Fa-f]+)[uU]?\s*,\s*0x[0-9A-Fa-f]+[uU]?\s*,\s*0x[0-9A-Fa-f]+[uU]?\s*,\s*(\d+)\s*,\s*\d+\s*,\s*\{([^}]+)\}\s*\}",
                nl,
            )):
                ln = int(m.group(2))
                b = _extract_brace_byte_array(m.group(3), ln)
                if b:
                    ci_pins.append(CodePin(f"UkNetworkListSite_{idx}", "game.dll", int(m.group(1), 16), b, source_file="chaos-invasions/src/network_list_pins.h"))
        rq_p = ci_dir / "ray_query_guard.h"
        if rq_p.is_file():
            ci_pins.append(_mk_pin("RayQueryExe", "helldivers2.exe", 0x77DEC0, "48 8B C4 48 89 58 10 48 89 70 18 57 48 83 EC 70 8B D9", "chaos-invasions/src/ray_query_guard.h"))
        # Carbon ABI, EnemyCache64, WoundPool, MapCapacity, SensorNode, D12 bounds/distance sites
        ci_pins.extend([
            _mk_pin("kCarbonStickPin", "game.dll", 0x6A2A30, "4C 8B DC 55 53 56 41 55 49 8D AB 98 F6 FF FF 48", "chaos-invasions/src/chaos_carbon_abi.h"),
            _mk_pin("kCarbonShipPin", "game.dll", 0x4FB680, "48 85 C9 74 6C 48 8B 05 0C 09 F7 02 44 8B C1 4C", "chaos-invasions/src/chaos_carbon_abi.h"),
            _mk_pin("kCarbonMountPin", "game.dll", 0x4FE170, "48 85 C9 74 71 48 8B 05 1C DE F6 02 44 8B C1 4C", "chaos-invasions/src/chaos_carbon_abi.h"),
            _mk_pin("kCarbonInitPin", "game.dll", 0x687E40, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 55 41 56", "chaos-invasions/src/chaos_carbon_abi.h"),
            _mk_pin("kCarbonAttachPin", "game.dll", 0x6846C0, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 54 41 55", "chaos-invasions/src/chaos_carbon_abi.h"),
            _mk_pin("kEnemyCache64LoadPin", "game.dll", 0x90164E, "48 8B 35 7B 4E A2 02 4C 8B EA", "chaos-invasions/src/chaos_enemy_cache_guard.h", rip_disp_offset=3, rip_instr_len=7, expected_target_rva=0x33264D0),
            _mk_pin("kEnemyCache64CapPin", "game.dll", 0x901739, "48 81 C2 10 54 00 00 83 F9 40", "chaos-invasions/src/chaos_enemy_cache_guard.h"),
            _mk_pin("kWoundAllocPin", "game.dll", 0x7A2A20, "89 54 24 10 53 55 56 57 41 54 41 55 41 56 41 57 48 83 EC 28", "chaos-invasions/src/chaos_wound_pool_guard.h"),
            _mk_pin("kWoundClearPin", "game.dll", 0x7A2E40, "40 53 56 57 41 55 48 83 EC 28 3B 15 E4 0D CE 02", "chaos-invasions/src/chaos_wound_pool_guard.h"),
            _mk_pin("kWoundFreePin", "game.dll", 0x13A7C10, "40 56 41 54 41 55 48 83 EC 30 48 8B 35 67 52 0D 02", "chaos-invasions/src/chaos_wound_pool_guard.h", rip_disp_offset=13, rip_instr_len=17, expected_target_rva=0x347CE88),
            _mk_pin("kWoundPoolLoadPin", "game.dll", 0x13A7B6F, "4C 8B 15 12 53 0D 02", "chaos-invasions/src/chaos_wound_pool_guard.h", rip_disp_offset=3, rip_instr_len=7, expected_target_rva=0x347CE88),
            _mk_pin("kCdMcgDestrAddAPin", "game.dll", 0x526640, "40 53 48 83 EC 20 48 8B 1D 03 FF DF 02 48 8B D1 44 8B 43 0C 41 8D 40 01", "chaos-invasions/src/map_capacity_guard.h", rip_disp_offset=9, rip_instr_len=13, expected_target_rva=0x3326550),
            _mk_pin("kCdMcgDestrAddBPin", "game.dll", 0x5266A0, "4C 8B 0D A9 FE DF 02 4C 8B D1 41 8B 41 0C FF C0 3D 00 04 00 00 76 0B", "chaos-invasions/src/map_capacity_guard.h", rip_disp_offset=3, rip_instr_len=7, expected_target_rva=0x3326550),
        ])
        sn_p = ci_dir / "sensor_node_pins.h"
        if sn_p.is_file():
            sn_txt = sn_p.read_text(encoding="utf-8", errors="replace")
            sn_consts = _parse_c_defines_and_enums(sn_txt)
            for rva_macro, arr_name in (
                ("UK_SENSORPOSITION_RVA", "kUkSensorPositionPin"),
                ("UK_UNITALIVE_RVA", "kUkUnitAlivePin"),
                ("UK_UNITNODECOUNT_RVA", "kUkUnitNodeCountPin"),
            ):
                rva = sn_consts.get(rva_macro)
                m = re.search(rf"{arr_name}\[\d+\]\s*=\s*\{{([^}}]+)\}}", sn_txt)
                if rva is not None and m:
                    ci_pins.append(CodePin(arr_name, "helldivers2.exe", rva, _extract_brace_byte_array(m.group(1)), source_file="chaos-invasions/src/sensor_node_pins.h"))
        d12_p = ci_dir / "d12_native_slot.h"
        if d12_p.is_file():
            d12_txt = d12_p.read_text(encoding="utf-8", errors="replace")
            m_b = re.search(r"kD12DifficultyBounds\[\d+\]\s*=\s*\{(.*?)\};", d12_txt, re.DOTALL)
            if m_b:
                for idx, bm in enumerate(re.finditer(r"\{\s*(0x[0-9A-Fa-f]+)[uU]?\s*,\s*(\d+)[uU]?\s*,\s*\d+[uU]?\s*,\s*\{([^}]+)\}\s*\}", m_b.group(1))):
                    rva = int(bm.group(1), 16)
                    imm_at = int(bm.group(2))
                    pref = _extract_brace_byte_array(bm.group(3), imm_at)
                    if pref:
                        ci_pins.append(CodePin(f"D12Bound_{idx}_{rva:06X}", "game.dll", rva, pref, source_file="chaos-invasions/src/d12_native_slot.h"))
            m_d = re.search(r"kD12DistanceSites\[\d+\]\s*=\s*\{(.*?)\};", d12_txt, re.DOTALL)
            if m_d:
                for idx, dm in enumerate(re.finditer(r"\{\s*(0x[0-9A-Fa-f]+)[uU]?\s*,\s*(\d+)[uU]?\s*,\s*\{([^}]+)\}\s*\}", m_d.group(1))):
                    rva = int(dm.group(1), 16)
                    disp_at = int(dm.group(2))
                    pref = _extract_brace_byte_array(dm.group(3), disp_at)
                    if pref:
                        ci_pins.append(CodePin(f"D12Dist_{idx}_{rva:06X}", "game.dll", rva, pref, source_file="chaos-invasions/src/d12_native_slot.h"))
        if ci_pins:
            add_unique_pins(catalog["chaos-invasions"], ci_pins, replace=True)

    # 2. clean-exit (8 kBikeshedPins + 19 kScenePins + 5 kBinkPins + 12 kRenderPins + 8 kPosePins + 28 kClothPins = 80 pins)
    ce_bg = fm / "clean-exit/src/bikeshed_guard.h"
    ce_c = fm / "clean-exit/src/clean_exit.c"
    if ce_bg.is_file() and ce_c.is_file():
        bg_txt = ce_bg.read_text(encoding="utf-8", errors="replace")
        ce_txt = ce_c.read_text(encoding="utf-8", errors="replace")
        consts = {**_parse_c_defines_and_enums(bg_txt), **_parse_c_defines_and_enums(ce_txt)}
        ce_pins: list[CodePin] = []
        for src_rel, txt in (("clean-exit/src/bikeshed_guard.h", bg_txt), ("clean-exit/src/clean_exit.c", ce_txt)):
            for m in re.finditer(r"\{\s*\"([^\"]+)\"\s*,\s*([A-Za-z0-9_x]+)\s*,\s*\"([0-9A-Fa-f?\s]+)\"\s*\}", txt):
                rva = _resolve_int_token(m.group(2), consts)
                if rva is not None:
                    ce_pins.append(_mk_pin(m.group(1), "helldivers2.exe", rva, m.group(3), src_rel))
        if ce_pins:
            add_unique_pins(catalog["clean-exit"], ce_pins, replace=True)

    # 3. dedicated-melee-slot (em_pins + sigs.json)
    sigs_p = fm / "dedicated-melee-slot/picker/data/sigs.json"
    if sigs_p.is_file():
        sigs_data = json.loads(sigs_p.read_text(encoding="utf-8"))
        ms_pins: list[CodePin] = [*em_pins]
        ms_pins.append(_mk_pin("RequestEntitySpawn", "game.dll", 0xFD9710, "4C 8B DC 49 89 5B 10 49 89 73 20 57 48 81 EC A0 00 00 00", "dedicated-melee-slot/src/melee_slot.c"))
        ms_pins.append(_mk_pin("AttachWeapon", "game.dll", 0x8BF870, "4C 8B DC 55 53 41 56 49 8D 6B A8 48 81 EC 40 01 00 00", "dedicated-melee-slot/src/melee_slot.c"))
        ms_pins.append(_mk_pin("RefcountedPackageRequest", "game.dll", 0x12FE350, "45 85 C0 0F 84 75 01 00 00 41 56 41 57 48 83 EC 38", "dedicated-melee-slot/src/melee_slot.c"))
        sigs_entries = sigs_data.values() if isinstance(sigs_data, dict) else sigs_data
        for entry in sigs_entries:
            if not isinstance(entry, dict):
                continue
            if "hex" in entry and "mask" in entry:
                vals = bytes.fromhex(entry["hex"])
                masks = bytes.fromhex(entry["mask"])
                ext_off = entry.get("extract_offset")
                ext_end = entry.get("extract_end")
                exp_target: int | None = None
                site_str = str(entry.get("site", ""))
                m_tgt = re.search(r"(?:#|call\s+)\s*(0x[0-9A-Fa-f]+)", site_str)
                if m_tgt:
                    exp_target = int(m_tgt.group(1), 16)
                ms_pins.append(CodePin(
                    name=f"sigs.{entry.get('name', 'unnamed')}",
                    module="game.dll",
                    rva=None,
                    pattern=vals,
                    mask=masks,
                    source_file="dedicated-melee-slot/picker/data/sigs.json",
                    rip_disp_offset=ext_off if isinstance(ext_off, int) else None,
                    rip_instr_len=ext_end if isinstance(ext_end, int) else None,
                    expected_target_rva=exp_target,
                ))
            elif "sig" in entry:
                disp = entry.get("disp_offset")
                ilen = entry.get("rip_base")
                ms_pins.append(_mk_pin(
                    f"sigs.{entry.get('name', 'unnamed')}",
                    "game.dll",
                    None,
                    entry["sig"],
                    "dedicated-melee-slot/picker/data/sigs.json",
                    rip_disp_offset=disp if isinstance(disp, int) else None,
                    rip_instr_len=ilen if isinstance(ilen, int) else None,
                ))
        add_unique_pins(catalog["dedicated-melee-slot"], ms_pins, replace=True)

    # 4. doubled-stratagems (131 instruction windows in build_pins.h)
    ds_p = fm / "doubled-stratagems/src/build_pins.h"
    if ds_p.is_file():
        ds_txt = ds_p.read_text(encoding="utf-8", errors="replace")
        consts = _parse_c_defines_and_enums(ds_txt)
        ds_pins: list[CodePin] = []
        for idx, m in enumerate(re.finditer(r"\{\s*([A-Za-z0-9_x]+)\s*,\s*\"([0-9A-Fa-f?\s]+)\"\s*\}", ds_txt)):
            rva = _resolve_int_token(m.group(1), consts)
            if rva is not None:
                label = m.group(1) if not m.group(1).startswith("0x") else f"pin_{idx}_{rva:06X}"
                ds_pins.append(_mk_pin(label, "game.dll", rva, m.group(2), "doubled-stratagems/src/build_pins.h"))
        if ds_pins:
            add_unique_pins(catalog["doubled-stratagems"], ds_pins, replace=True)

    # 5. empire-atst-writer (17 AT_CODE_PINS)
    at_p = fm / "empire-atst-writer/src/atst_code_pins.h"
    if at_p.is_file():
        at_txt = at_p.read_text(encoding="utf-8", errors="replace")
        consts = _parse_c_defines_and_enums(at_txt)
        at_pins: list[CodePin] = []
        for idx, m in enumerate(re.finditer(r"\{\s*([A-Za-z0-9_x]+)\s*,\s*(\d+)[uU]?\s*,\s*\{([^}]+)\}\s*\}", at_txt)):
            rva = _resolve_int_token(m.group(1), consts)
            sz = int(m.group(2))
            b = _extract_brace_byte_array(m.group(3), sz)
            if rva is not None and b:
                at_pins.append(CodePin(f"AT_PIN_{idx}_{rva:06X}", "helldivers2.exe", rva, b, source_file="empire-atst-writer/src/atst_code_pins.h"))
        if at_pins:
            add_unique_pins(catalog["empire-atst-writer"], at_pins, replace=True)

    # 6. empire-lego-yoda (60 kPassivePins + em_pins)
    ely_p = fm / "empire-lego-yoda/src/passive_pins.h"
    if ely_p.is_file():
        ely_txt = ely_p.read_text(encoding="utf-8", errors="replace")
        ely_pins: list[CodePin] = [*em_pins]
        for idx, m in enumerate(re.finditer(r"\{\s*(0x[0-9A-Fa-f]+)[uU]?\s*,\s*(\d+)\s*,\s*\{([^}]+)\}\s*\}", ely_txt)):
            rva = int(m.group(1), 16)
            sz = int(m.group(2))
            b = _extract_brace_byte_array(m.group(3), sz)
            if b:
                ely_pins.append(CodePin(f"PassivePin_{idx}_{rva:06X}", "game.dll", rva, b, source_file="empire-lego-yoda/src/passive_pins.h"))
        add_unique_pins(catalog["empire-lego-yoda"], ely_pins, replace=True)

    # 7. heavy-seaf-presence (39 seaf_pins + verify_steer_layout.py 12 global groups & 3 immediates + em_pins)
    hsp_p = fm / "heavy-seaf-presence/src/seaf_squads/pins.h"
    vsl_p = fm / "heavy-seaf-presence/tools/verify_steer_layout.py"
    hsp_pins: list[CodePin] = [
        *em_pins,
        _mk_pin("NATIVE_1401_SPAWN", "game.dll", 0x94DC20, "48 89 5C 24 08 48 89 7C 24 18 55 48 8D AC 24 70 F7 FF FF 48 81 EC 90 09 00 00 48 8B 05 CF E3 CE 01", "heavy-seaf-presence/src/heavy_seaf_presence.cpp"),
        _mk_pin("HEAVY_REMOVE_ENTITY", "game.dll", 0xFDC310, "48 89 5C 24 08 57 48 83 EC 30 3B 15 4C 82 4A 02 8B DA 48 8B F9 0F 84 D4 00 00 00 8B CA E8 BE D7", "heavy-seaf-presence/src/heavy_seaf_presence.cpp"),
    ]
    if hsp_p.is_file():
        hsp_txt = hsp_p.read_text(encoding="utf-8", errors="replace")
        for idx, m in enumerate(re.finditer(r"\{\s*(0x[0-9A-Fa-f]+)[uU]?\s*,\s*\"([0-9A-Fa-f]+)\"\s*\}", hsp_txt)):
            rva = int(m.group(1), 16)
            hsp_pins.append(_mk_pin(f"seaf_pin_{idx}_{rva:06X}", "game.dll", rva, m.group(2), "heavy-seaf-presence/src/seaf_squads/pins.h"))
    if vsl_p.is_file():
        vsl_tree = ast.parse(vsl_p.read_text(encoding="utf-8"), filename=str(vsl_p))
        ns: dict[str, Any] = {}
        for node in vsl_tree.body:
            if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
                tname = node.targets[0].id
                if tname in ("GLOBALS", "EXE_UNITS", "IMMEDIATES", "GAME_STAMP", "EXE_STAMP"):
                    ns[tname] = ast.literal_eval(node.value)
        if ns:
            for gname, (pinned_rva, pat_list) in ns.get("GLOBALS", {}).items():
                for pidx, (pat, disp_at, ilen) in enumerate(pat_list):
                    hsp_pins.append(_mk_pin(
                        f"steer.{gname}.{pidx}",
                        "game.dll",
                        None,
                        pat,
                        "heavy-seaf-presence/tools/verify_steer_layout.py",
                        rip_disp_offset=disp_at,
                        rip_instr_len=ilen,
                        expected_target_rva=pinned_rva,
                    ))
            exe_units = ns.get("EXE_UNITS")
            if exe_units:
                pinned_rva, pat_list = exe_units
                for pidx, (pat, disp_at, ilen) in enumerate(pat_list):
                    hsp_pins.append(_mk_pin(
                        f"steer.exe_units.{pidx}",
                        "helldivers2.exe",
                        None,
                        pat,
                        "heavy-seaf-presence/tools/verify_steer_layout.py",
                        rip_disp_offset=disp_at,
                        rip_instr_len=ilen,
                        expected_target_rva=pinned_rva,
                    ))
            for iname, (pinned_val, pat, u32_off, bias) in ns.get("IMMEDIATES", {}).items():
                slug = iname.replace(" ", "_")
                hsp_pins.append(_mk_pin(
                    f"steer.imm.{slug}",
                    "game.dll",
                    None,
                    pat,
                    "heavy-seaf-presence/tools/verify_steer_layout.py",
                    imm32_offset=u32_off,
                    imm32_bias=bias,
                    expected_imm32=pinned_val,
                ))
    if len(hsp_pins) > len(em_pins):
        add_unique_pins(catalog["heavy-seaf-presence"], hsp_pins, replace=True)

    # 8. lego-compact-leaf-writer (7 pin headers: pins.h, descriptor_pins.h, invocation_pins.h, owner_pins.h, render_pins.h, stable_pins.h, world_pins.h)
    lclw_dir = fm / "lego-compact-leaf-writer/src"
    if lclw_dir.is_dir():
        lclw_pins: list[CodePin] = [*em_pins]
        for hdr in ("pins.h", "descriptor_pins.h", "invocation_pins.h", "render_pins.h", "stable_pins.h", "world_pins.h"):
            hp = lclw_dir / hdr
            if not hp.is_file():
                continue
            htxt = hp.read_text(encoding="utf-8", errors="replace")
            for idx, m in enumerate(re.finditer(r"\{\s*(0x[0-9A-Fa-f]+)[uU]?\s*,\s*(\d+)\s*,\s*\{([^}]+)\}\s*\}", htxt)):
                rva = int(m.group(1), 16)
                sz = int(m.group(2))
                b = _extract_brace_byte_array(m.group(3), sz)
                if b:
                    lclw_pins.append(CodePin(f"{hdr[:-2]}_{idx}_{rva:06X}", "helldivers2.exe", rva, b, source_file=f"lego-compact-leaf-writer/src/{hdr}"))
        op = lclw_dir / "owner_pins.h"
        if op.is_file():
            otxt = op.read_text(encoding="utf-8", errors="replace")
            for idx, m in enumerate(re.finditer(r"\{\s*([01])\s*,\s*(0x[0-9A-Fa-f]+)[uU]?\s*,\s*(\d+)\s*,\s*\{([^}]+)\}\s*\}", otxt)):
                is_game = int(m.group(1)) == 1
                mod_name = "game.dll" if is_game else "helldivers2.exe"
                rva = int(m.group(2), 16)
                sz = int(m.group(3))
                b = _extract_brace_byte_array(m.group(4), sz)
                if b:
                    lclw_pins.append(CodePin(f"owner_{idx}_{rva:06X}", mod_name, rva, b, source_file="lego-compact-leaf-writer/src/owner_pins.h"))
        if len(lclw_pins) > len(em_pins):
            add_unique_pins(catalog["lego-compact-leaf-writer"], lclw_pins, replace=True)

    return catalog


# ---------------------------------------------------------------------------
# Stingray Archive (`0xF0000011` & SLIM `DSAR`/`DSAA` `bundles.nxa`) Readers
# ---------------------------------------------------------------------------

def lz4_decompress_block(data: bytes, expected_size: int) -> bytes:
    """Pure-Python raw LZ4 block decoder with strict literal/match bounds checking."""
    result = bytearray()
    pos = 0

    def read_len(initial: int) -> int:
        nonlocal pos
        val = initial
        if initial == 15:
            while True:
                if pos >= len(data):
                    raise ValueError("Truncated LZ4 length")
                extra = data[pos]
                pos += 1
                val += extra
                if extra != 255:
                    break
        return val

    while pos < len(data):
        token = data[pos]
        pos += 1
        lit_len = read_len(token >> 4)
        if pos + lit_len > len(data) or len(result) + lit_len > expected_size:
            raise ValueError("LZ4 literal overflow")
        result.extend(data[pos : pos + lit_len])
        pos += lit_len
        if pos == len(data):
            break
        if pos + 2 > len(data):
            raise ValueError("Truncated LZ4 match offset")
        offset = struct.unpack_from("<H", data, pos)[0]
        pos += 2
        match_len = read_len(token & 0x0F) + 4
        if offset == 0 or offset > len(result) or len(result) + match_len > expected_size:
            raise ValueError("LZ4 match overflow")
        for _ in range(match_len):
            result.append(result[-offset])

    if len(result) != expected_size:
        raise ValueError(f"LZ4 output size mismatch: got {len(result)}, expected {expected_size}")
    return bytes(result)


class NativeSlimReader:
    """Offline reader for Helldivers 2 SLIM `bundles.nxa` (`DSAR` + `DSAA`)."""

    def __init__(self, data_dir: Path) -> None:
        self.data_dir = data_dir
        self.structures: dict[Path, list[tuple[int, ...]]] = {}
        nxa_path = data_dir / "bundles.nxa"
        decoded = b"".join(self._read_chunk(nxa_path, i) for i in range(len(self._structure(nxa_path))))
        if len(decoded) < 24:
            raise ValueError("Truncated bundles.nxa DSAA payload")
        magic, _, _, num_filenames, num_archives = struct.unpack_from("<4s4I", decoded, 0)
        if magic != b"DSAA":
            raise ValueError(f"Invalid bundles.nxa DSAA magic: {magic!r}")

        def read_cstr(off: int) -> str:
            end = decoded.index(0, off)
            return decoded[off:end].decode("ascii")

        self.archives: dict[str, dict[str, Any]] = {}
        for i in range(num_archives):
            size, name_off, count, entries_off = struct.unpack_from("<QIIQ", decoded, 24 + 24 * i)
            name = read_cstr(name_off)
            if name in self.archives:
                raise ValueError(f"Duplicate logical archive in bundles.nxa: {name}")
            entries = [
                struct.unpack_from("<I4xI3xB", decoded, entries_off + 16 * j)
                for j in range(count)
            ]
            self.archives[name] = {"size": size, "entries": entries}

        fn_offsets = struct.unpack_from(f"<{num_filenames}I", decoded, 24 + 24 * num_archives)
        self.filenames = [read_cstr(off) for off in fn_offsets]

    def _structure(self, path: Path) -> list[tuple[int, ...]]:
        if path not in self.structures:
            with path.open("rb") as fh:
                hdr = fh.read(32)
                if len(hdr) != 32:
                    raise ValueError(f"Truncated DSAR header in {path}")
                magic, _, count, hdr_size, _, _ = struct.unpack("<4s4sIIQ8s", hdr)
                if magic != b"DSAR" or hdr_size != 32 + count * 32:
                    raise ValueError(f"Malformed DSAR header in {path}")
                chunks = [DSAR_CHUNK_STRUCT.unpack(fh.read(32)) for _ in range(count)]
            if chunks != sorted(chunks, key=lambda c: c[0]):
                raise ValueError(f"Unsorted DSAR chunks in {path}")
            self.structures[path] = chunks
        return self.structures[path]

    def _read_chunk(self, path: Path, index: int) -> bytes:
        _, offset, uncomp_size, comp_size, codec, _ = self._structure(path)[index]
        with path.open("rb") as fh:
            fh.seek(offset)
            raw = fh.read(comp_size)
        if len(raw) != comp_size:
            raise ValueError(f"Truncated DSAR chunk {index} in {path}")
        if codec == 0:
            if len(raw) != uncomp_size:
                raise ValueError("Raw DSAR chunk size mismatch")
            return raw
        if codec == 3:
            return lz4_decompress_block(raw, uncomp_size)
        raise ValueError(f"Unsupported DSAR codec {codec}")

    def read_logical(self, archive: str, offset: int, size: int) -> bytes:
        if size == 0:
            return b""
        direct = self.data_dir / archive
        if direct.is_file():
            with direct.open("rb") as fh:
                magic = fh.read(4)
            if magic == b"DSAR":
                chunks = self._structure(direct)
                idx = bisect.bisect_right([c[0] for c in chunks], offset) - 1
                skip = offset - chunks[idx][0]
                out = bytearray()
                while len(out) < size:
                    blk = self._read_chunk(direct, idx)
                    out.extend(blk[skip : skip + size - len(out)])
                    skip = 0
                    idx += 1
                return bytes(out)
            with direct.open("rb") as fh:
                fh.seek(offset)
                return fh.read(size)

        if archive not in self.archives:
            return b""
        item = self.archives[archive]
        if offset + size > item["size"]:
            raise ValueError(f"Logical archive read out of bounds for {archive}")
        entries = item["entries"]
        idx = bisect.bisect_right([e[0] for e in entries], offset) - 1
        if idx < 0:
            raise ValueError(f"No DSAA entry covers offset {offset} in {archive}")
        out = bytearray()
        cur = offset
        while len(out) < size:
            start, uncomp_base, bundle_idx = entries[idx]
            end = entries[idx + 1][0] if idx + 1 < len(entries) else item["size"]
            bpath = self.data_dir / self.filenames[bundle_idx]
            chunks = self._structure(bpath)
            ci = bisect.bisect_left([c[0] for c in chunks], uncomp_base)
            if ci >= len(chunks) or chunks[ci][0] != uncomp_base:
                raise ValueError("DSAA entry missing matching DSAR chunk")
            within = cur - start
            while within >= chunks[ci][2]:
                within -= chunks[ci][2]
                ci += 1
            rem = min(size - len(out), end - cur)
            while rem > 0:
                blk = self._read_chunk(bpath, ci)
                take = min(rem, len(blk) - within)
                if take <= 0:
                    raise ValueError("Invalid DSAA read progress")
                out.extend(blk[within : within + take])
                rem -= take
                cur += take
                within = 0
                ci += 1
            idx += 1
        return bytes(out)


@dataclass
class ArchiveResourceRow:
    archive_id: str
    resource_id: int
    type_id: int
    main_offset: int
    stream_offset: int
    gpu_offset: int
    main_size: int
    stream_size: int
    gpu_size: int
    main_sha256: str | None = None
    shader_version: int | None = None
    parent_material_id: int | None = None


# ---------------------------------------------------------------------------
# Wwise v154 SoundBank & HIRC Parser
# ---------------------------------------------------------------------------

def read_wwise_var_count(buf: bytes, pos: int) -> tuple[int, int]:
    acc = 0
    while True:
        if pos >= len(buf):
            raise ValueError("Truncated Wwise varint")
        b = buf[pos]
        pos += 1
        acc = (acc << 7) | (b & 0x7F)
        if not (b & 0x80):
            return acc, pos


def parse_wwise_chunks(bank_bytes: bytes) -> dict[bytes, bytes]:
    chunks: dict[bytes, bytes] = {}
    pos = 0
    while pos + 8 <= len(bank_bytes):
        tag, sz = struct.unpack_from("<4sI", bank_bytes, pos)
        if pos + 8 + sz > len(bank_bytes):
            raise ValueError(f"Truncated Wwise chunk {tag!r}")
        chunks[tag] = bank_bytes[pos + 8 : pos + 8 + sz]
        pos += 8 + sz
    return chunks


def parse_wwise_bank_summary(bank_id: int, bank_bytes: bytes) -> dict[str, Any]:
    """Parse Wwise BKHD, DIDX, and v154 HIRC metadata from a `.bnk` payload."""
    chunks = parse_wwise_chunks(bank_bytes)
    bkhd = chunks.get(b"BKHD", b"")
    bkhd_version = struct.unpack_from("<I", bkhd, 0)[0] if len(bkhd) >= 4 else None
    bkhd_bank_id = struct.unpack_from("<I", bkhd, 4)[0] if len(bkhd) >= 8 else None

    didx_media: dict[int, int] = {}
    didx = chunks.get(b"DIDX", b"")
    for off in range(0, len(didx) - (len(didx) % 12), 12):
        mid, _, msz = struct.unpack_from("<III", didx, off)
        didx_media[mid] = msz

    sounds: dict[int, dict[str, int]] = {}
    events: dict[int, list[int]] = {}
    play_actions: dict[int, int] = {}
    object_kinds: dict[int, int] = {}

    hirc = chunks.get(b"HIRC", b"")
    if len(hirc) >= 4:
        count = struct.unpack_from("<I", hirc, 0)[0]
        at = 4
        for _ in range(count):
            if at + 9 > len(hirc):
                break
            kind, size, oid = struct.unpack_from("<BII", hirc, at)
            end = at + 5 + size
            if size < 4 or end > len(hirc):
                break
            payload = hirc[at + 9 : end]
            object_kinds[oid] = kind
            if kind == 2 and len(payload) >= 18:
                plugin, stype, src_id, cache_id, mem_sz, bits = struct.unpack_from("<IBIIIB", payload, 0)
                sounds[oid] = {
                    "plugin": plugin,
                    "stype": stype,
                    "src_id": src_id,
                    "cache_id": cache_id,
                    "mem_size": mem_sz,
                    "bits": bits,
                }
            elif kind == 3 and len(payload) >= 2:
                if payload[1] == 4 and len(payload) >= 7 and not (payload[6] & 1):
                    play_actions[oid] = struct.unpack_from("<I", payload, 2)[0]
            elif kind == 4 and len(payload) >= 1:
                n_act, pos = read_wwise_var_count(payload, 0)
                if pos + 4 * n_act <= len(payload):
                    events[oid] = [struct.unpack_from("<I", payload, pos + 4 * i)[0] for i in range(n_act)]
            at = end

    return {
        "bank_id": f"0x{bank_id:016x}",
        "size": len(bank_bytes),
        "sha256": sha256_bytes(bank_bytes),
        "bkhd_version": bkhd_version,
        "bkhd_id": bkhd_bank_id,
        "didx_media": didx_media,
        "sounds": sounds,
        "events": events,
        "play_actions": play_actions,
        "object_kinds": object_kinds,
    }


# ---------------------------------------------------------------------------
# Snapshot Loader (Directory or JSON Manifest)
# ---------------------------------------------------------------------------

@dataclass
class BuildSnapshot:
    label: str
    build_id: str | None = None
    images: dict[str, BinaryImage] = field(default_factory=dict)
    archives: dict[str, list[ArchiveResourceRow]] = field(default_factory=dict)
    wwise_banks: dict[int, dict[str, Any]] = field(default_factory=dict)
    wwise_streams: dict[int, dict[str, Any]] = field(default_factory=dict)
    stratagems: dict[int, str] = field(default_factory=dict)
    archive_hints: dict[str, str] = field(default_factory=dict)


def _inspect_stingray_archive_bytes(
    archive_id: str,
    read_fn: Any,
    snapshot: BuildSnapshot,
) -> list[ArchiveResourceRow]:
    hdr = read_fn(archive_id, 0, 72)
    if len(hdr) < 12:
        return []
    magic, num_types, num_files = struct.unpack_from("<III", hdr, 0)
    if magic != STINGRAY_ARCHIVE_MAGIC:
        return []
    dir_bytes = read_fn(archive_id, 72 + 32 * num_types, 80 * num_files)
    if len(dir_bytes) < 80 * num_files:
        return []

    rows: list[ArchiveResourceRow] = []
    for raw_row in STINGRAY_ROW_STRUCT.iter_unpack(dir_bytes):
        res_id, type_id, main_off, stream_off, gpu_off, _, _, main_sz, stream_sz, gpu_sz, _, _, _ = raw_row
        main_sha: str | None = None
        shader_ver: int | None = None
        parent_mat: int | None = None

        if type_id == TYPE_MATERIAL and main_sz >= 20:
            main_buf = read_fn(archive_id, main_off, min(main_sz, 64))
            if len(main_buf) >= 20:
                if gpu_sz > 0 and struct.unpack_from("<I", main_buf, 16)[0] == gpu_sz:
                    shader_ver = struct.unpack_from("<I", main_buf, 0)[0]
                elif gpu_sz == 0 and len(main_buf) >= 32:
                    parent_mat = struct.unpack_from("<Q", main_buf, 24)[0]
        elif type_id == TYPE_BANK and main_sz > 0:
            bank_buf = read_fn(archive_id, main_off, main_sz)
            if len(bank_buf) == main_sz:
                main_sha = sha256_bytes(bank_buf)
                try:
                    snapshot.wwise_banks[res_id] = parse_wwise_bank_summary(res_id, bank_buf)
                except ValueError:
                    snapshot.wwise_banks[res_id] = {
                        "bank_id": f"0x{res_id:016x}",
                        "size": main_sz,
                        "sha256": main_sha,
                        "parse_error": True,
                    }
        elif type_id == TYPE_STREAM:
            stream_buf = read_fn(archive_id + ".stream", stream_off, min(stream_sz, 256)) if stream_sz > 0 else b""
            snapshot.wwise_streams[res_id] = {
                "stream_id": f"0x{res_id:016x}",
                "archive_id": archive_id,
                "main_size": main_sz,
                "stream_size": stream_sz,
                "header_hex": stream_buf[:16].hex(),
            }

        rows.append(
            ArchiveResourceRow(
                archive_id=archive_id,
                resource_id=res_id,
                type_id=type_id,
                main_offset=main_off,
                stream_offset=stream_off,
                gpu_offset=gpu_off,
                main_size=main_sz,
                stream_size=stream_sz,
                gpu_size=gpu_sz,
                main_sha256=main_sha,
                shader_version=shader_ver,
                parent_material_id=parent_mat,
            )
        )
    return rows


def load_builtin_baseline_snapshot(wt_root: Path | None = None) -> BuildSnapshot:
    snap = BuildSnapshot(label="builtin-25480438", build_id=BASELINE_BUILD_ID)
    if wt_root is not None:
        tf_path = wt_root / "tools/title-fields-25480438.json"
        if tf_path.is_file():
            tf = json.loads(tf_path.read_text(encoding="utf-8"))
            for row in tf.get("rows", []):
                if isinstance(row, list) and len(row) >= 2 and isinstance(row[0], int):
                    snap.stratagems[row[0]] = str(row[1])
    return snap


def load_build_snapshot(path_or_spec: Path | str, *, wt_root: Path | None = None) -> BuildSnapshot:
    """Load a build snapshot from `'builtin'`, a JSON manifest file, or a build directory."""
    if str(path_or_spec).lower() == "builtin":
        return load_builtin_baseline_snapshot(wt_root)

    p = Path(path_or_spec)
    if not p.exists():
        raise FileNotFoundError(f"Build snapshot path does not exist: {p}")

    if p.is_file() and p.suffix.lower() == ".json":
        raw = json.loads(p.read_text(encoding="utf-8"))
        snap = BuildSnapshot(label=str(p.name), build_id=str(raw.get("build_id") or raw.get("build") or ""))
        for st_id, st_name in raw.get("stratagems", {}).items():
            snap.stratagems[int(st_id)] = str(st_name)
        if "rows" in raw and "columns" in raw:  # title-fields-*.json compatibility
            for row in raw.get("rows", []):
                if isinstance(row, list) and len(row) >= 2 and isinstance(row[0], int):
                    snap.stratagems[row[0]] = str(row[1])
        for arch_id, entries in raw.get("archives", {}).items():
            parsed_rows: list[ArchiveResourceRow] = []
            for e in entries:
                parsed_rows.append(
                    ArchiveResourceRow(
                        archive_id=arch_id.lower(),
                        resource_id=int(str(e["resource_id"]), 0),
                        type_id=int(str(e["type_id"]), 0),
                        main_offset=int(e.get("main_offset", 0)),
                        stream_offset=int(e.get("stream_offset", 0)),
                        gpu_offset=int(e.get("gpu_offset", 0)),
                        main_size=int(e.get("main_size", 0)),
                        stream_size=int(e.get("stream_size", 0)),
                        gpu_size=int(e.get("gpu_size", 0)),
                        main_sha256=e.get("main_sha256"),
                        shader_version=int(str(e["shader_version"]), 0) if e.get("shader_version") is not None else None,
                        parent_material_id=int(str(e["parent_material_id"]), 0) if e.get("parent_material_id") is not None else None,
                    )
                )
            snap.archives[arch_id.lower()] = parsed_rows
        for k, hint in raw.get("archive_hints", {}).items():
            snap.archive_hints[k.lower()] = str(hint)
        for bid_str, binfo in raw.get("wwise_banks", {}).items():
            snap.wwise_banks[int(str(bid_str), 0)] = binfo
        for sid_str, sinfo in raw.get("wwise_streams", {}).items():
            snap.wwise_streams[int(str(sid_str), 0)] = sinfo
        return snap

    # Directory mode
    snap = BuildSnapshot(label=str(p))

    # 1. Metadata JSONs inside directory
    manifest_json = p / "build-manifest.json"
    if manifest_json.is_file():
        mj = json.loads(manifest_json.read_text(encoding="utf-8"))
        snap.build_id = str(mj.get("build_id") or mj.get("build") or "") or None
        for k, hint in mj.get("archive_hints", {}).items():
            snap.archive_hints[k.lower()] = str(hint)
        for st_id, st_name in mj.get("stratagems", {}).items():
            snap.stratagems[int(st_id)] = str(st_name)

    for tf_cand in sorted(p.glob("title-fields*.json")):
        tf = json.loads(tf_cand.read_text(encoding="utf-8"))
        if not snap.build_id and tf.get("build"):
            snap.build_id = str(tf["build"])
        for row in tf.get("rows", []):
            if isinstance(row, list) and len(row) >= 2 and isinstance(row[0], int):
                snap.stratagems[row[0]] = str(row[1])

    refs_json = p / "references.json"
    if refs_json.is_file():
        rj = json.loads(refs_json.read_text(encoding="utf-8"))
        if not snap.build_id and rj.get("build"):
            snap.build_id = str(rj["build"])
        for k, hint in rj.get("archive_hints", {}).items():
            snap.archive_hints[k.lower()] = str(hint)
        for st in rj.get("stratagems", []):
            if isinstance(st, dict) and "id" in st and "name" in st:
                snap.stratagems[int(st["id"])] = str(st["name"])

    # 2. PE binaries & raw `.text` section captures
    binary_candidates = [
        ("game.dll", [p / "game.dll", p / "bin/game.dll"], [p / "game.dll.text", p / "bin/game.dll.text", p / "game_text.bin"]),
        ("helldivers2.exe", [p / "helldivers2.exe", p / "bin/helldivers2.exe"], [p / "helldivers2.exe.text", p / "bin/helldivers2.exe.text", p / "exe_text.bin"]),
        ("vanilla_plus_megapack.dll", [p / "vanilla_plus_megapack.dll"], [p / "vanilla_plus_megapack.dll.text"]),
    ]
    for mod_name, pe_paths, cap_paths in binary_candidates:
        # Prefer raw unpacked `.text` capture if present alongside a packed retail PE,
        # while retaining PE stamps if both exist.
        pe_img: BinaryImage | None = None
        for pp in pe_paths:
            if pp.is_file():
                pe_img = BinaryImage(mod_name, pp.read_bytes(), source_path=str(pp))
                break
        cap_img: BinaryImage | None = None
        for cp in cap_paths:
            if cp.is_file():
                cap_img = BinaryImage(mod_name, cp.read_bytes(), is_raw_capture=True, capture_base_rva=0x1000, source_path=str(cp))
                break
        if pe_img is not None and cap_img is not None and pe_img.appears_packed:
            cap_img.timestamp = pe_img.timestamp
            cap_img.size_of_image = pe_img.size_of_image or cap_img.size_of_image
            snap.images[mod_name] = cap_img
        elif cap_img is not None and pe_img is None:
            snap.images[mod_name] = cap_img
        elif pe_img is not None:
            snap.images[mod_name] = pe_img

    # Auto-detect baseline build ID from exact 25480438 PE stamps if unset
    if not snap.build_id:
        g_img = snap.images.get("game.dll")
        e_img = snap.images.get("helldivers2.exe")
        if (
            g_img
            and (g_img.timestamp, g_img.size_of_image) == (GAME_DLL_BASELINE["timestamp"], GAME_DLL_BASELINE["size_of_image"])
        ) or (
            e_img
            and (e_img.timestamp, e_img.size_of_image) == (EXE_BASELINE["timestamp"], EXE_BASELINE["size_of_image"])
        ):
            snap.build_id = BASELINE_BUILD_ID

    # 3. Stingray Archives (`data/bundles.nxa` + loose `0xF0000011` archives)
    data_dir = p / "data" if (p / "data").is_dir() else p
    nxa_file = data_dir / "bundles.nxa"
    if nxa_file.is_file():
        slim = NativeSlimReader(data_dir)
        for arch_name in sorted(slim.archives):
            if "." in arch_name:
                continue  # skip `.stream` and `.gpu_resources` companion logical files
            rows = _inspect_stingray_archive_bytes(arch_name.lower(), slim.read_logical, snap)
            if rows:
                snap.archives[arch_name.lower()] = rows

    if data_dir.is_dir():
        def _read_loose(arch: str, off: int, sz: int) -> bytes:
            fp = data_dir / arch
            if not fp.is_file() or sz <= 0:
                return b""
            with fp.open("rb") as fh:
                fh.seek(off)
                return fh.read(sz)

        for child in sorted(data_dir.iterdir()):
            if not child.is_file():
                continue
            if not ARCHIVE_HEX_RE.match(child.name):
                continue
            key = child.name.lower()
            if key in snap.archives:
                continue
            rows = _inspect_stingray_archive_bytes(child.name, _read_loose, snap)
            if rows:
                snap.archives[key] = rows

    return snap


# ---------------------------------------------------------------------------
#Incoming Content Classifier (Warbonds, Guard Dogs, Ships, Vehicles, Weapons)
# ---------------------------------------------------------------------------

def classify_new_archive(
    archive_id: str,
    rows: Sequence[ArchiveResourceRow],
    hint: str = "",
) -> str:
    """Classify a newly added vanilla Stingray archive by hint + resource composition."""
    h = hint.lower()
    if any(k in h for k in ("guard dog", "guard_dog", "ax/", "rover", "dog breath", "hot dog", "k-9", "backpack_drone", "drone")):
        return "guard_dog"
    if any(k in h for k in ("eagle", "pelican", "gunship", "dropship", "shuttle", "fighter", "bomber", "interceptor", "wings", "orbital", "ship")):
        return "ship_or_stratagem"
    if any(k in h for k in ("exo-", "walker", "frv", "bastion", "maelstrom", "apc", "tank", "vehicle")):
        return "vehicle_or_walker"
    if any(k in h for k in ("warbond", "armor", "helmet", "cape", "kit", "garment", "passive")):
        return "warbond_or_kit"
    if any(k in h for k in ("wep_", "weapon", "rifle", "pistol", "shotgun", "smg", "melee", "cqc-", "ar-", "las-", "plas-")):
        return "weapon_or_melee"

    counts = Counter(STINGRAY_TYPE_NAMES.get(r.type_id, "OTHER") for r in rows)
    if counts["PACKAGE"] >= 1 and counts["UNIT"] >= 3 and counts["MATERIAL"] >= 2:
        return "warbond_or_kit"
    if counts["UNIT"] in (1, 2) and counts["STATE_MACHINE"] >= 1 and counts["BANK"] >= 1:
        # Compact animated autonomous unit + dedicated audio bank: drone / guard dog or vehicle
        total_gpu = sum(r.gpu_size for r in rows)
        return "guard_dog" if total_gpu < 8_000_000 else "ship_or_stratagem"
    if counts["UNIT"] >= 1 and counts["PHYSICS"] >= 1 and counts["BONES"] >= 1:
        return "vehicle_or_walker"
    if counts["UNIT"] >= 1 and counts["PARTICLES"] >= 1:
        return "ship_or_stratagem"
    if counts["UNIT"] >= 1 and counts["BANK"] >= 1:
        return "weapon_or_melee"
    return "unclassified_content"


def classify_stratagem_name(name: str) -> str:
    low = name.lower()
    if any(k in low for k in ("ax/", "guard dog", "rover", "dog breath", "hot dog", "k-9", "drone")):
        return "guard_dog"
    if any(k in low for k in ("eagle", "pelican", "orbital", "gunship", "wings", "airstrike", "strafe", "bomb")):
        return "ship_or_stratagem"
    if any(k in low for k in ("exo-", "frv", "bastion", "maelstrom", "apc", "tank", "walker")):
        return "vehicle_or_walker"
    return "support_weapon_or_sentry"


# ---------------------------------------------------------------------------
# Pin, Archive, Shader, and Wwise Delta Analyzers
# ---------------------------------------------------------------------------

def evaluate_pin_on_image(pin: CodePin, img: BinaryImage | None) -> dict[str, Any]:
    res: dict[str, Any] = {
        "name": pin.name,
        "module": pin.module,
        "pinned_rva": f"0x{pin.rva:X}" if pin.rva is not None else None,
        "source_file": pin.source_file,
    }
    if img is None:
        res["status"] = "MISSING_BINARY"
        return res
    if img.appears_packed and not img.code_bytes:
        res["status"] = "UNVERIFIABLE_PACKED"
        return res

    # 1. Check exact RVA first when pinned_rva is set
    if pin.rva is not None:
        window = img.read_rva(pin.rva, len(pin.pattern))
        if window is not None and bytes_match_masked(window, pin.pattern, pin.mask):
            if img.appears_packed:
                res["status"] = "UNVERIFIABLE_PACKED"
                return res
            res["status"] = "MATCH"
            res["matched_rva"] = f"0x{pin.rva:X}"
            _attach_operand_resolution(pin, window, pin.rva, res)
            return res

    if img.appears_packed:
        res["status"] = "UNVERIFIABLE_PACKED"
        return res

    # 2. Scan executable `.text` for unique relocation or signature hit.
    # When a pin specifies `rip_disp_offset`, wildcard those 4 disp32 bytes during
    # relocation search so functions whose RIP-relative displacement changed on
    # rebase are still uniquely located and their new target RVA resolved.
    search_mask = pin.mask
    if pin.rip_disp_offset is not None and pin.rip_disp_offset + 4 <= len(pin.pattern):
        m_arr = bytearray(pin.mask if pin.mask is not None else (b"\xFF" * len(pin.pattern)))
        m_arr[pin.rip_disp_offset : pin.rip_disp_offset + 4] = b"\x00\x00\x00\x00"
        search_mask = bytes(m_arr)

    hits = find_all_masked(img.code_bytes, pin.pattern, search_mask, max_hits=8)
    if len(hits) == 1:
        hit_rva = img.code_rva + hits[0]
        window = img.code_bytes[hits[0] : hits[0] + len(pin.pattern)]
        res["matched_rva"] = f"0x{hit_rva:X}"
        if pin.rva is None:
            _attach_operand_resolution(pin, window, hit_rva, res)
            if res.get("operand_mismatch"):
                res["status"] = "RELOCATED_UNIQUE"
            else:
                res["status"] = "MATCH"
        else:
            res["status"] = "RELOCATED_UNIQUE"
            res["rva_delta"] = hit_rva - pin.rva
            _attach_operand_resolution(pin, window, hit_rva, res)
    elif len(hits) > 1:
        res["status"] = "AMBIGUOUS"
        res["hit_count"] = len(hits)
        res["sample_rvas"] = [f"0x{img.code_rva + h:X}" for h in hits[:5]]
    else:
        res["status"] = "BROKEN"
    return res


def _attach_operand_resolution(pin: CodePin, window: bytes, instr_rva: int, out: dict[str, Any]) -> None:
    if pin.rip_disp_offset is not None and pin.rip_instr_len is not None:
        if pin.rip_disp_offset + 4 <= len(window):
            disp = struct.unpack_from("<i", window, pin.rip_disp_offset)[0]
            target_rva = instr_rva + pin.rip_instr_len + disp
            out["resolved_target_rva"] = f"0x{target_rva:X}"
            if pin.expected_target_rva is not None:
                out["expected_target_rva"] = f"0x{pin.expected_target_rva:X}"
                if target_rva != pin.expected_target_rva:
                    out["operand_mismatch"] = True
                    out["target_rva_delta"] = target_rva - pin.expected_target_rva
    if pin.imm32_offset is not None and pin.imm32_offset + 4 <= len(window):
        imm = struct.unpack_from("<I", window, pin.imm32_offset)[0] + pin.imm32_bias
        out["resolved_imm32"] = imm
        if pin.expected_imm32 is not None:
            out["expected_imm32"] = pin.expected_imm32
            if imm != pin.expected_imm32:
                out["operand_mismatch"] = True


def decode_em_layout_from_image(game_img: BinaryImage | None) -> dict[str, Any]:
    """Mirror `cd_em_decode_sites` in `shared/clonedivers_em_layout.h` offline."""
    if game_img is None or game_img.appears_packed:
        return {"status": "UNAVAILABLE"}
    rec8 = game_img.read_rva(0xFD9DDB, 7)
    rec1 = game_img.read_rva(0x6F41F4, 7)
    cnt1 = game_img.read_rva(0xFDA1C2, 7)
    cnt2 = game_img.read_rva(0xFDC06C, 7)
    if not (rec8 and rec1 and cnt1 and cnt2):
        return {"status": "SITES_OUT_OF_RANGE"}
    if rec8[:3] != b"\x48\x8d\x80" or rec1[:3] != b"\x49\x8d\x85":
        return {"status": "PREFIX_MISMATCH"}
    off8 = struct.unpack_from("<i", rec8, 3)[0] * 8
    off1 = struct.unpack_from("<i", rec1, 3)[0]
    if off8 != off1 or off8 == 0:
        return {"status": "OFFSET_DISAGREEMENT", "off8": off8, "off1": off1}
    cap = 2048
    if cnt1[:3] == b"\x8b\xd0\xba" and cnt2[:3] == b"\xf3\x00\x3d":
        c1 = struct.unpack_from("<I", cnt1, 3)[0]
        c2 = struct.unpack_from("<I", cnt2, 3)[0]
        if c1 != c2:
            return {"status": "CAPACITY_DISAGREEMENT", "c1": c1, "c2": c2}
        cap = c1
    return {
        "status": "RESOLVED",
        "records_offset": f"0x{off8:X}" if off8 >= 0 else f"-0x{-off8:X}",
        "capacity": cap,
        "relocated": off8 != 0xF32F18 or cap != 2048,
    }


def analyze_build_diff(
    baseline: BuildSnapshot,
    candidate: BuildSnapshot,
    *,
    wt_root: Path | None = None,
) -> dict[str, Any]:
    """Compare `baseline` against `candidate` across PE/mods, archives, DX12 shaders, and Wwise v154 banks."""
    mod_catalog = extract_wt_pin_catalog(wt_root) if wt_root is not None else build_builtin_mod_catalog()

    # 1. PE Summary
    pe_report: dict[str, Any] = {}
    for mod_name, base_meta in (("game.dll", GAME_DLL_BASELINE), ("helldivers2.exe", EXE_BASELINE)):
        img = candidate.images.get(mod_name)
        if img is None:
            pe_report[mod_name] = {"present": False}
            continue
        exact_25480438 = (
            (img.timestamp, img.size_of_image) == (base_meta["timestamp"], base_meta["size_of_image"])
            or img.sha256 == base_meta["packed_retail_sha256"]
        )
        pe_report[mod_name] = {
            "present": True,
            "source_path": img.source_path,
            "is_pe": img.is_pe,
            "is_raw_capture": img.is_raw_capture,
            "appears_packed": img.appears_packed,
            "timestamp": img.timestamp,
            "size_of_image": img.size_of_image,
            "sha256": img.sha256,
            "matches_baseline_25480438_stamp": exact_25480438,
        }

    em_layout_report = decode_em_layout_from_image(candidate.images.get("game.dll"))
    is_new_build = bool(candidate.build_id and candidate.build_id != BASELINE_BUILD_ID)
    if not is_new_build:
        for mname in ("game.dll", "helldivers2.exe"):
            pr = pe_report.get(mname, {})
            if pr.get("present") and pr.get("is_pe") and not pr.get("matches_baseline_25480438_stamp"):
                is_new_build = True

    # 2. Evaluate all 13 `hellforge-mod.json` native mods (+ `vpm-compat` & `cis-fleet`)
    mods_report: dict[str, Any] = {}
    readiness_counts: Counter[str] = Counter()

    for folder, spec in sorted(mod_catalog.items()):
        pin_results = [evaluate_pin_on_image(pin, candidate.images.get(pin.module)) for pin in spec.code_pins]
        status_counts = Counter(r["status"] for r in pin_results)

        global_checks: list[dict[str, Any]] = []
        oob_globals = 0
        for g in spec.global_rvas:
            img = candidate.images.get(g.module)
            in_bounds = True
            if img is not None and img.size_of_image is not None:
                in_bounds = (g.rva + 8) <= img.size_of_image
            if not in_bounds:
                oob_globals += 1
            global_checks.append({
                "name": g.name,
                "module": g.module,
                "rva": f"0x{g.rva:X}",
                "in_image_bounds": in_bounds,
            })

        broken = status_counts["BROKEN"] + status_counts["AMBIGUOUS"] + oob_globals
        relocated = status_counts["RELOCATED_UNIQUE"]
        unverifiable = status_counts["UNVERIFIABLE_PACKED"]
        missing_bin = status_counts["MISSING_BINARY"]

        if broken > 0:
            verdict = "MANUAL_RE_REQUIRED"
        elif relocated > 0:
            verdict = "AUTO_RELOCATABLE"
        elif unverifiable > 0 or (len(pin_results) > 0 and missing_bin == len(pin_results)):
            verdict = "UNVERIFIABLE_PACKED"
        elif is_new_build and spec.has_hardcoded_build_gate:
            verdict = "READY_BUILD_ID_BUMP_ONLY"
        else:
            verdict = "MATCHES_BASELINE"

        if spec.is_hellforge_manifest_mod:
            readiness_counts[verdict] += 1

        mods_report[folder] = {
            "mod_id": spec.mod_id,
            "version": spec.version,
            "is_hellforge_manifest_mod": spec.is_hellforge_manifest_mod,
            "language": spec.language,
            "sdk_target": spec.sdk_target,
            "has_hardcoded_build_gate": spec.has_hardcoded_build_gate,
            "build_gate_locations": spec.build_gate_locations,
            "uses_shared_em_layout": spec.uses_shared_em_layout,
            "uses_shared_host_options": spec.uses_shared_host_options,
            "verdict": verdict,
            "pin_total": len(pin_results),
            "pin_status_counts": dict(status_counts),
            "global_rva_checks": global_checks,
            "struct_offsets": spec.struct_offsets,
            "wwise_dependencies": spec.wwise_dependencies,
            "non_matching_pins": [r for r in pin_results if r["status"] != "MATCH"][:25],
            "relocated_pins": [r for r in pin_results if r["status"] == "RELOCATED_UNIQUE"],
        }

    # 3. Stingray Archive & Newly Added Content Deltas
    base_arch_ids = set(baseline.archives.keys())
    cand_arch_ids = set(candidate.archives.keys())
    added_arch_ids = sorted(cand_arch_ids - base_arch_ids)
    removed_arch_ids = sorted(base_arch_ids - cand_arch_ids)
    common_arch_ids = sorted(base_arch_ids & cand_arch_ids)

    added_archives_detail: list[dict[str, Any]] = []
    by_category: dict[str, list[str]] = defaultdict(list)
    for aid in added_arch_ids:
        rows = candidate.archives[aid]
        hint = candidate.archive_hints.get(aid, "")
        category = classify_new_archive(aid, rows, hint)
        by_category[category].append(aid)
        type_hist = Counter(STINGRAY_TYPE_NAMES.get(r.type_id, f"0x{r.type_id:016x}") for r in rows)
        unit_ids = [f"0x{r.resource_id:016x}" for r in rows if r.type_id == TYPE_UNIT]
        pkg_ids = [f"0x{r.resource_id:016x}" for r in rows if r.type_id == TYPE_PACKAGE]
        bank_ids = [f"0x{r.resource_id:016x}" for r in rows if r.type_id == TYPE_BANK]
        added_archives_detail.append({
            "archive_id": aid,
            "category": category,
            "hint": hint,
            "resource_count": len(rows),
            "type_counts": dict(type_hist),
            "unit_ids": unit_ids,
            "package_ids": pkg_ids,
            "bank_ids": bank_ids,
        })

    modified_archives: list[dict[str, Any]] = []
    for aid in common_arch_ids:
        b_map = {(r.resource_id, r.type_id): (r.main_size, r.stream_size, r.gpu_size, r.main_sha256) for r in baseline.archives[aid]}
        c_map = {(r.resource_id, r.type_id): (r.main_size, r.stream_size, r.gpu_size, r.main_sha256) for r in candidate.archives[aid]}
        if b_map != c_map:
            added_res = sorted(set(c_map) - set(b_map))
            removed_res = sorted(set(b_map) - set(c_map))
            changed_res = sorted(k for k in (set(b_map) & set(c_map)) if b_map[k] != c_map[k])
            modified_archives.append({
                "archive_id": aid,
                "added_resources": [f"0x{rid:016x}:{STINGRAY_TYPE_NAMES.get(tid, hex(tid))}" for rid, tid in added_res],
                "removed_resources": [f"0x{rid:016x}:{STINGRAY_TYPE_NAMES.get(tid, hex(tid))}" for rid, tid in removed_res],
                "changed_resources": [f"0x{rid:016x}:{STINGRAY_TYPE_NAMES.get(tid, hex(tid))}" for rid, tid in changed_res],
            })

    # Stratagem table diff (`title-fields` / `references.json`)
    new_stratagems: list[dict[str, Any]] = []
    if candidate.stratagems:
        for st_id, st_name in sorted(candidate.stratagems.items()):
            if st_id not in baseline.stratagems:
                new_stratagems.append({
                    "id": st_id,
                    "name": st_name,
                    "category": classify_stratagem_name(st_name),
                })

    # 4. DX12 Root Occlusion Proxy & GPU Shader Version Scan
    shader_versions: Counter[str] = Counter()
    bumped_shaders: list[dict[str, Any]] = []
    root_occlusion_proxy_status: dict[str, Any] = {"present": False, "expected_version": f"0x{BASELINE_DX12_SHADER_VERSION:04x}"}
    child_material_count = 0

    for aid, rows in sorted(candidate.archives.items()):
        for r in rows:
            if r.type_id != TYPE_MATERIAL:
                continue
            if r.shader_version is not None:
                vhex = f"0x{r.shader_version:04x}"
                shader_versions[vhex] += 1
                if r.resource_id == ROOT_OCCLUSION_PROXY_SHADER_ID:
                    root_occlusion_proxy_status = {
                        "present": True,
                        "archive_id": aid,
                        "expected_version": f"0x{BASELINE_DX12_SHADER_VERSION:04x}",
                        "observed_version": vhex,
                        "matches_baseline": r.shader_version == BASELINE_DX12_SHADER_VERSION,
                    }
                if r.shader_version != BASELINE_DX12_SHADER_VERSION:
                    bumped_shaders.append({
                        "archive_id": aid,
                        "resource_id": f"0x{r.resource_id:016x}",
                        "expected_version": f"0x{BASELINE_DX12_SHADER_VERSION:04x}",
                        "observed_version": vhex,
                    })
            elif r.gpu_size == 0:
                child_material_count += 1

    shader_report = {
        "baseline_expected_version": f"0x{BASELINE_DX12_SHADER_VERSION:04x}",
        "gpu_root_shader_version_histogram": dict(shader_versions),
        "child_material_count": child_material_count,
        "root_occlusion_proxy_0xa27d943b47749d46": root_occlusion_proxy_status,
        "bumped_shader_count": len(bumped_shaders),
        "bumped_shaders": bumped_shaders[:50],
        "re_root_required": len(bumped_shaders) > 0,
    }

    # 5. Wwise v154 Bank & Stream HIRC Delta Scan
    bkhd_versions: Counter[int] = Counter()
    bank_deltas: list[dict[str, Any]] = []
    pinned_bank_checks: dict[str, Any] = {}
    yoda_event_collision = False

    for bid, cbank in sorted(candidate.wwise_banks.items()):
        bver = cbank.get("bkhd_version")
        if isinstance(bver, int):
            bkhd_versions[bver] += 1
        events_map = cbank.get("events", {})
        if YODA_DEATH_EVENT_ID in events_map or str(YODA_DEATH_EVENT_ID) in events_map:
            yoda_event_collision = True

        bbank = baseline.wwise_banks.get(bid)
        if bbank is not None and bbank.get("sha256") != cbank.get("sha256"):
            b_ev = {int(k) for k in bbank.get("events", {}).keys()}
            c_ev = {int(k) for k in cbank.get("events", {}).keys()}
            b_snd = {int(k): v for k, v in bbank.get("sounds", {}).items()}
            c_snd = {int(k): v for k, v in cbank.get("sounds", {}).items()}

            rotated_sources: list[dict[str, Any]] = []
            stype_migrations: list[dict[str, Any]] = []
            codec_changes: list[dict[str, Any]] = []

            for oid in sorted(set(b_snd) & set(c_snd)):
                bs, cs = b_snd[oid], c_snd[oid]
                if bs.get("src_id") != cs.get("src_id"):
                    rotated_sources.append({"sound_id": oid, "old_src_id": bs.get("src_id"), "new_src_id": cs.get("src_id")})
                if bs.get("stype") != cs.get("stype"):
                    stype_migrations.append({"sound_id": oid, "old_stype": bs.get("stype"), "new_stype": cs.get("stype")})
                if bs.get("plugin") != cs.get("plugin"):
                    codec_changes.append({"sound_id": oid, "old_plugin": f"0x{int(bs.get('plugin', 0)):08x}", "new_plugin": f"0x{int(cs.get('plugin', 0)):08x}"})

            bank_deltas.append({
                "bank_id": f"0x{bid:016x}",
                "bkhd_version_old": bbank.get("bkhd_version"),
                "bkhd_version_new": cbank.get("bkhd_version"),
                "added_events": sorted(c_ev - b_ev),
                "removed_events": sorted(b_ev - c_ev),
                "rotated_sources": rotated_sources,
                "stype_migrations": stype_migrations,
                "codec_changes": codec_changes,
            })

    for bid, meta in sorted(PINNED_WWISE_BANKS.items()):
        key_hex = f"0x{bid:016x}"
        cbank = candidate.wwise_banks.get(bid)
        if cbank is None:
            pinned_bank_checks[key_hex] = {"name": meta["name"], "present": False, "consumer": meta["consumer"]}
            continue
        chk: dict[str, Any] = {
            "name": meta["name"],
            "present": True,
            "consumer": meta["consumer"],
            "size": cbank.get("size"),
            "sha256": cbank.get("sha256"),
            "bkhd_version": cbank.get("bkhd_version"),
        }
        if "expected_sha256" in meta:
            chk["matches_pinned_vanilla_sha256"] = (
                cbank.get("sha256") == meta["expected_sha256"]
                and cbank.get("size") == meta["expected_size"]
            )
        if "pinned_events" in meta:
            ev_keys = {int(k) for k in cbank.get("events", {}).keys()}
            chk["missing_pinned_events"] = [f"0x{e:08x}" for e in meta["pinned_events"] if e not in ev_keys]
        if "pinned_hirc_objects" in meta:
            obj_keys = {int(k) for k in cbank.get("object_kinds", {}).keys()}
            chk["missing_pinned_hirc_objects"] = [oid for oid in meta["pinned_hirc_objects"] if oid not in obj_keys]
        pinned_bank_checks[key_hex] = chk

    wwise_report = {
        "baseline_expected_bkhd_version": WWISE_BASELINE_BKHD_VERSION,
        "observed_bkhd_versions": {str(k): v for k, v in sorted(bkhd_versions.items())},
        "bkhd_version_bumped": any(k != WWISE_BASELINE_BKHD_VERSION for k in bkhd_versions),
        "yoda_death_event_0xf1bc14ba_vanilla_collision": yoda_event_collision,
        "changed_bank_count": len(bank_deltas),
        "bank_deltas": bank_deltas,
        "pinned_banks": pinned_bank_checks,
    }

    manifest_native_mods = [m for m in mods_report.values() if m["is_hellforge_manifest_mod"]]
    return {
        "baseline_build": baseline.build_id or BASELINE_BUILD_ID,
        "candidate_build": candidate.build_id or "unknown",
        "is_new_build": is_new_build,
        "pe_images": pe_report,
        "shared_entity_manager_layout": em_layout_report,
        "summary": {
            "hellforge_manifest_native_mods_total": len(manifest_native_mods),
            "all_audited_mods_total": len(mods_report),
            "manifest_mod_verdicts": dict(readiness_counts),
            "added_vanilla_archives_count": len(added_arch_ids),
            "removed_vanilla_archives_count": len(removed_arch_ids),
            "modified_vanilla_archives_count": len(modified_archives),
            "new_stratagems_count": len(new_stratagems),
            "dx12_shader_re_root_required": shader_report["re_root_required"],
            "wwise_bkhd_version_bumped": wwise_report["bkhd_version_bumped"],
            "wwise_changed_banks_count": len(bank_deltas),
        },
        "mods": mods_report,
        "archives": {
            "added_archive_ids": added_arch_ids,
            "removed_archive_ids": removed_arch_ids,
            "added_by_category": dict(by_category),
            "added_archives": added_archives_detail,
            "modified_archives": modified_archives,
            "new_stratagems": new_stratagems,
        },
        "dx12_shaders": shader_report,
        "wwise": wwise_report,
    }


# ---------------------------------------------------------------------------
# Markdown Report Formatter & CLI Entrypoint
# ---------------------------------------------------------------------------

def render_markdown_report(report: dict[str, Any]) -> str:
    s = report["summary"]
    lines: list[str] = [
        f"# HellForge Build Rebase Report (`{report['baseline_build']}` -> `{report['candidate_build']}`)",
        "",
        "## Executive Summary",
        f"- **13 Native `hellforge-mod.json` Mods**: `{s['manifest_mod_verdicts']}` (total audited with `vpm-compat` + `cis-fleet`: `{s['all_audited_mods_total']}`)",
        f"- **Shared `EntityManager` Layout (`clonedivers_em_layout.h`)**: `{report['shared_entity_manager_layout'].get('status')}`",
        f"- **Archive Deltas**: `+{s['added_vanilla_archives_count']}` added, `~{s['modified_vanilla_archives_count']}` modified, `-{s['removed_vanilla_archives_count']}` removed",
        f"- **New Stratagems Detected**: `{s['new_stratagems_count']}`",
        f"- **DX12 Root Shader Re-Root Required (`0x0120` baseline)**: `{s['dx12_shader_re_root_required']}`",
        f"- **Wwise `BKHD` Version Bumped (`v154` baseline)**: `{s['wwise_bkhd_version_bumped']}` (`{s['wwise_changed_banks_count']}` changed banks)",
        "",
        "## Native Mod Pin & RVA Readiness",
        "",
        "| Mod Folder | Mod ID | Kind | Pins | Match | Relocated | Broken | Verdict |",
        "| --- | --- | --- | ---: | ---: | ---: | ---: | --- |",
    ]
    for folder, m in sorted(report["mods"].items()):
        sc = m["pin_status_counts"]
        kind = "Native (manifest)" if m["is_hellforge_manifest_mod"] else f"{m['language']} (companion)"
        broken_n = sc.get("BROKEN", 0) + sc.get("AMBIGUOUS", 0)
        lines.append(
            f"| `{folder}` | `{m['mod_id']}` | {kind} | {m['pin_total']} | "
            f"{sc.get('MATCH', 0)} | {sc.get('RELOCATED_UNIQUE', 0)} | {broken_n} | `{m['verdict']}` |"
        )

    if report["archives"]["added_archives"]:
        lines.extend(["", "## Newly Added Vanilla Archives", "", "| Archive ID | Category | Resources | Units | Banks | Hint |", "| --- | --- | ---: | ---: | ---: | --- |"])
        for a in report["archives"]["added_archives"]:
            lines.append(
                f"| `{a['archive_id']}` | `{a['category']}` | {a['resource_count']} | "
                f"{len(a['unit_ids'])} | {len(a['bank_ids'])} | {a['hint'] or '-'} |"
            )

    if report["archives"]["new_stratagems"]:
        lines.extend(["", "## Newly Added Stratagems", "", "| ID | SDK Name | Category |", "| ---: | --- | --- |"])
        for st in report["archives"]["new_stratagems"]:
            lines.append(f"| `{st['id']}` | {st['name']} | `{st['category']}` |")

    lines.extend([
        "",
        "## DX12 Shader & Wwise v154 Checks",
        f"- **GPU Root Shader Histogram**: `{report['dx12_shaders']['gpu_root_shader_version_histogram']}`",
        f"- **Root Occlusion Proxy (`0xA27D943B47749D46`)**: `{report['dx12_shaders']['root_occlusion_proxy_0xa27d943b47749d46']}`",
        f"- **Wwise Observed `BKHD` Versions**: `{report['wwise']['observed_bkhd_versions']}`",
        f"- **Yoda Death Event (`0xF1BC14BA`) Vanilla Collision**: `{report['wwise']['yoda_death_event_0xf1bc14ba_vanilla_collision']}`",
        "",
    ])
    return "\n".join(lines)


def build_arg_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(
        prog="hellforge_build_diff",
        description="Offline HellForge / Helldivers 2 PE, Stingray archive, DX12 shader, and Wwise v154 build delta analyzer.",
    )
    ap.add_argument(
        "--baseline",
        default="builtin",
        help="Baseline build directory, JSON manifest, or 'builtin' for build 25480438 (default: builtin).",
    )
    ap.add_argument(
        "--candidate",
        required=True,
        help="Candidate HellForge game/SDK build directory or JSON manifest to analyze.",
    )
    ap.add_argument(
        "--wt-root",
        default=None,
        help="Optional read-only Clonedivers wt-v28 checkout root for full dynamic C/C++ pin header extraction.",
    )
    ap.add_argument(
        "--json-out",
        default=None,
        help="Optional path to write full JSON delta report.",
    )
    ap.add_argument(
        "--markdown-out",
        default=None,
        help="Optional path to write Markdown summary report.",
    )
    return ap


def main(argv: Sequence[str] | None = None) -> int:
    ap = build_arg_parser()
    args = ap.parse_args(argv)
    wt_root = Path(args.wt_root) if args.wt_root else None

    baseline_snap = load_build_snapshot(args.baseline, wt_root=wt_root)
    candidate_snap = load_build_snapshot(args.candidate, wt_root=wt_root)
    report = analyze_build_diff(baseline_snap, candidate_snap, wt_root=wt_root)
    md = render_markdown_report(report)

    if args.json_out:
        out_j = Path(args.json_out)
        out_j.parent.mkdir(parents=True, exist_ok=True)
        out_j.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    if args.markdown_out:
        out_m = Path(args.markdown_out)
        out_m.parent.mkdir(parents=True, exist_ok=True)
        out_m.write_text(md, encoding="utf-8")

    if not args.json_out and not args.markdown_out:
        try:
            sys.stdout.write(md)
            sys.stdout.flush()
        except BrokenPipeError:
            pass
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
