#!/usr/bin/env python3
"""
Clonedivers v2.9.0 Pack & CDELTA1 Compaction Optimizer / Quantitative Analyzer.

Audits Clones (r48..r55, latest hellforge-clones-r55.json) and Empire (r66..r74,
latest hellforge-empire-r74.json) Format-3 appearance manifests across all 5
texture profiles and all 9 valid enemy-option presets (135 active selections):
  1. Quantifies exact cold-install vs sequential & skip-upgrade download bytes.
  2. Identifies intra-catalog duplicate SHA-256 shard rows, cross-mode shared
     blobs, multi-revision modified shard chains lacking CDELTA1 skip-deltas,
     and uncompacted overlay append chains.
  3. Parses read-only Stingray 0xF0000011 .patch_<N> archive directories (when
     local read-only blob roots are supplied) to prove which superseded
     resources and 100%-dead patch slots are unconditionally dead across ALL
     valid mode/profile/enemy-option selections.
  4. Implements and verifies deterministic Stingray archive triplet compaction
     paired with wire-compatible CDELTA1 (96-byte header + RFC 7932 Brotli
     OP_COPY/OP_INSERT stream) compaction deltas, preserving byte-for-byte
     SHA-256 verification (PackArtifactEngine.ApplyDeltaAsync / VerifyForLaunchAsync)
     and identical effective runtime Stingray (resource_id, resource_type) maps.

Strictly read-only against repository manifests and optional blob roots.
"""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import ctypes
from dataclasses import dataclass
import glob
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import struct
import sys
from typing import Dict, Iterable, List, Optional, Sequence, Set, Tuple

# ---------------------------------------------------------------------------
# Constants matching Clonedivers C# PackCore / HellForgePack / PackArtifactEngine
# ---------------------------------------------------------------------------

SUPPORTED_GAME_BUILD = "25480438"
EMPTY_SHA256 = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
PINNED_RELEASE_PREFIX = "https://github.com/owendavidgoode/clonedivers/releases/download/"

TEXTURE_PROFILES: Tuple[str, ...] = (
    "full",
    "lighter",
    "reduced1024",
    "reduced512",
    "potato256",
)

# All 9 reachable Automaton (3) x Illuminate (3) enemy-option states under
# HellForgePack.Select / Pack.EffectiveFiles boolean implication rules:
#   mixed-droids=True  => droids=True
#   droids=False       => mixed-droids=False
#   mixed-covenant=True => covenant=True
#   covenant=False      => mixed-covenant=False
ENEMY_PRESETS: Tuple[Tuple[str, Dict[str, bool]], ...] = (
    ("mixed-droids+mixed-covenant", {"droids": True, "mixed-droids": True, "covenant": True, "mixed-covenant": True}),
    ("full-droids+mixed-covenant",  {"droids": True, "mixed-droids": False, "covenant": True, "mixed-covenant": True}),
    ("no-droids+mixed-covenant",    {"droids": False, "mixed-droids": False, "covenant": True, "mixed-covenant": True}),
    ("mixed-droids+full-covenant",  {"droids": True, "mixed-droids": True, "covenant": True, "mixed-covenant": False}),
    ("full-droids+full-covenant",   {"droids": True, "mixed-droids": False, "covenant": True, "mixed-covenant": False}),
    ("no-droids+full-covenant",     {"droids": False, "mixed-droids": False, "covenant": True, "mixed-covenant": False}),
    ("mixed-droids+no-covenant",    {"droids": True, "mixed-droids": True, "covenant": False, "mixed-covenant": False}),
    ("full-droids+no-covenant",     {"droids": True, "mixed-droids": False, "covenant": False, "mixed-covenant": False}),
    ("no-droids+no-covenant",       {"droids": False, "mixed-droids": False, "covenant": False, "mixed-covenant": False}),
)

DEFAULT_ENEMY_PRESET_NAME = ENEMY_PRESETS[0][0]
DEFAULT_ENEMY_PRESET_OPTS = ENEMY_PRESETS[0][1]

PATCH_PARTS_RE = re.compile(
    r"^(?P<arch>[0-9a-fA-F]{16})\.patch_(?P<idx>\d+)(?P<comp>\.(?:gpu_resources|stream))?$"
)
SHA256_RE = re.compile(r"\A[0-9a-fA-F]{64}\Z")

# Stingray 0xF0000011 archive directory format
STINGRAY_ARCHIVE_MAGIC = 0xF0000011
STINGRAY_STREAM_TYPE = 0x504B55235D21440E
STINGRAY_ROW_STRUCT = struct.Struct("<7Q6I")
STINGRAY_SUFFIXES: Tuple[str, ...] = ("", ".stream", ".gpu_resources")

# CDELTA1 wire format (matches PackArtifactEngine.ApplyDeltaAsync & tools/build-pack-deltas.py)
CDELTA1_MAGIC = b"CDELTA1\x00"
CDELTA1_CODEC_BROTLI = 1
CDELTA1_HEADER_STRUCT = struct.Struct("<8sB3sIqq32s32s")
OP_COPY = 0x01
OP_INSERT = 0x02
OP_COPY_STRUCT = struct.Struct("<Bqi")
OP_INSERT_STRUCT = struct.Struct("<Bi")
MAX_SHARD_BYTES = 4 * 1024 * 1024 * 1024
MAX_DELTA_PATCH_BYTES = 512 * 1024 * 1024
MAX_DELTA_OPERATIONS = 4 * 1024 * 1024
MAX_OP_CHUNK = 1 << 30
_CDC_SYNC_RE = re.compile(b"(?:\xa7[\x00-\x0f]|\x00\x00\x00[^\x00])")

DEFAULT_WT_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SAFE_BLOB_ROOTS: Tuple[Path, ...] = (
    Path(r"C:\Users\goode\Clonedivers-QA\v29-staging\release-r56"),
    Path(r"C:\Users\goode\Clonedivers-QA\v29-staging\release-r75"),
    Path(r"C:\Users\goode\Clonedivers-QA\v29-staging\packs\base-blobs"),
    Path(r"C:\Users\goode\AppData\Local\Clonedivers-HellForge-cache\blobs"),
    Path(r"D:\v255-staging\unified-blob-pool"),
    Path(r"D:\v255-staging\clones-r54\blobs"),
    Path(r"D:\v255-staging\empire-r72\blobs"),
    Path(r"D:\v255-staging\empire-r71\blobs"),
    Path(r"D:\v255-staging\empire-audio-r71\blobs"),
    Path(r"D:\v255-staging\wave3-exports"),
    Path(r"D:\Clonedivers-v252-blob-cache"),
)


# ---------------------------------------------------------------------------
# Zero-dependency RFC 7932 Brotli codec (Python module or .NET runtime DLL)
# ---------------------------------------------------------------------------


class _BrotliCodec:
    """RFC 7932 Brotli stream encoder/decoder backed by brotli or .NET System.IO.Compression.Native."""

    def __init__(self) -> None:
        self._mod = None
        self._lib = None
        for mod_name in ("brotli", "brotlicffi"):
            try:
                self._mod = __import__(mod_name)
                return
            except ImportError:
                pass
        self._lib = self._load_native_brotli()
        if self._lib is None:
            raise RuntimeError(
                "Could not locate RFC 7932 Brotli library (checked brotli/brotlicffi and .NET System.IO.Compression.Native)."
            )

    @staticmethod
    def _load_native_brotli() -> Optional[ctypes.CDLL]:
        candidates: List[str] = []
        env_dll = os.environ.get("CLONEDIVERS_BROTLI_NATIVE_DLL")
        if env_dll and os.path.isfile(env_dll):
            candidates.append(env_dll)

        search_roots: List[str] = [
            r"C:\Users\goode\Clonedivers-QA\toolchains\dotnet8-sdk-8.0.428",
        ]
        dotnet_root = os.environ.get("DOTNET_ROOT")
        if dotnet_root:
            search_roots.append(dotnet_root)
        dotnet_exe = shutil.which("dotnet")
        if dotnet_exe:
            search_roots.append(str(Path(dotnet_exe).resolve().parent))
        if sys.platform == "win32":
            search_roots.append(r"C:\Program Files\dotnet")
            lib_pattern = "System.IO.Compression.Native.dll"
        elif sys.platform == "darwin":
            search_roots.extend(["/usr/local/share/dotnet", "/opt/homebrew/share/dotnet"])
            lib_pattern = "libSystem.IO.Compression.Native.dylib"
        else:
            search_roots.extend(["/usr/share/dotnet", "/usr/lib/dotnet"])
            lib_pattern = "libSystem.IO.Compression.Native.so"

        seen: Set[str] = set()
        for root in search_roots:
            if not root or not os.path.isdir(root) or root in seen:
                continue
            seen.add(root)
            candidates.extend(sorted(glob.glob(os.path.join(root, "**", lib_pattern), recursive=True), reverse=True))

        for path in candidates:
            try:
                lib = ctypes.CDLL(path)
                if hasattr(lib, "BrotliEncoderCreateInstance") and hasattr(lib, "BrotliDecoderCreateInstance"):
                    _BrotliCodec._configure_signatures(lib)
                    return lib
            except OSError:
                continue
        return None

    @staticmethod
    def _configure_signatures(lib: ctypes.CDLL) -> None:
        lib.BrotliEncoderCreateInstance.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
        lib.BrotliEncoderCreateInstance.restype = ctypes.c_void_p
        lib.BrotliEncoderDestroyInstance.argtypes = [ctypes.c_void_p]
        lib.BrotliEncoderDestroyInstance.restype = None
        lib.BrotliEncoderSetParameter.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_uint32]
        lib.BrotliEncoderSetParameter.restype = ctypes.c_int
        lib.BrotliEncoderCompressStream.argtypes = [
            ctypes.c_void_p,
            ctypes.c_int,
            ctypes.POINTER(ctypes.c_size_t),
            ctypes.POINTER(ctypes.c_void_p),
            ctypes.POINTER(ctypes.c_size_t),
            ctypes.POINTER(ctypes.c_void_p),
            ctypes.POINTER(ctypes.c_size_t),
        ]
        lib.BrotliEncoderCompressStream.restype = ctypes.c_int
        lib.BrotliEncoderHasMoreOutput.argtypes = [ctypes.c_void_p]
        lib.BrotliEncoderHasMoreOutput.restype = ctypes.c_int

        lib.BrotliDecoderCreateInstance.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
        lib.BrotliDecoderCreateInstance.restype = ctypes.c_void_p
        lib.BrotliDecoderDestroyInstance.argtypes = [ctypes.c_void_p]
        lib.BrotliDecoderDestroyInstance.restype = None
        lib.BrotliDecoderDecompressStream.argtypes = [
            ctypes.c_void_p,
            ctypes.POINTER(ctypes.c_size_t),
            ctypes.POINTER(ctypes.c_void_p),
            ctypes.POINTER(ctypes.c_size_t),
            ctypes.POINTER(ctypes.c_void_p),
            ctypes.POINTER(ctypes.c_size_t),
        ]
        lib.BrotliDecoderDecompressStream.restype = ctypes.c_int

    def compress(self, payload: bytes, quality: int = 5) -> bytes:
        if self._mod is not None:
            return self._mod.compress(payload, quality=quality)
        lib = self._lib
        assert lib is not None
        state = lib.BrotliEncoderCreateInstance(None, None, None)
        if not state:
            raise RuntimeError("BrotliEncoderCreateInstance returned NULL.")
        try:
            lib.BrotliEncoderSetParameter(state, 1, quality)
            lib.BrotliEncoderSetParameter(state, 2, 22)
            in_buf = ctypes.create_string_buffer(payload, len(payload))
            avail_in = ctypes.c_size_t(len(payload))
            next_in = ctypes.c_void_p(ctypes.addressof(in_buf))
            chunk_cap = 262144
            out_chunk = ctypes.create_string_buffer(chunk_cap)
            chunks: List[bytes] = []
            total_out = ctypes.c_size_t(0)
            while True:
                avail_out = ctypes.c_size_t(chunk_cap)
                next_out = ctypes.c_void_p(ctypes.addressof(out_chunk))
                ok = lib.BrotliEncoderCompressStream(
                    state,
                    2,
                    ctypes.byref(avail_in),
                    ctypes.byref(next_in),
                    ctypes.byref(avail_out),
                    ctypes.byref(next_out),
                    ctypes.byref(total_out),
                )
                if not ok:
                    raise ValueError("BrotliEncoderCompressStream failed.")
                produced = chunk_cap - avail_out.value
                if produced > 0:
                    chunks.append(out_chunk.raw[:produced])
                if avail_in.value == 0 and not lib.BrotliEncoderHasMoreOutput(state):
                    break
            return b"".join(chunks)
        finally:
            lib.BrotliEncoderDestroyInstance(state)

    def decompress_bounded(self, compressed: bytes, max_output_bytes: int) -> bytes:
        if max_output_bytes < 0:
            raise ValueError("max_output_bytes must be non-negative.")
        if self._lib is None and self._mod is not None:
            raw = self._mod.decompress(compressed)
            if len(raw) > max_output_bytes:
                raise ValueError("Decompressed CDELTA1 payload exceeds maximum budget.")
            return raw
        lib = self._lib
        assert lib is not None
        state = lib.BrotliDecoderCreateInstance(None, None, None)
        if not state:
            raise RuntimeError("BrotliDecoderCreateInstance returned NULL.")
        try:
            in_buf = ctypes.create_string_buffer(compressed, len(compressed))
            avail_in = ctypes.c_size_t(len(compressed))
            next_in = ctypes.c_void_p(ctypes.addressof(in_buf))
            chunk_cap = min(262144, max(4096, max_output_bytes + 16))
            out_chunk = ctypes.create_string_buffer(chunk_cap)
            chunks: List[bytes] = []
            produced_total = 0
            total_out = ctypes.c_size_t(0)
            while True:
                avail_out = ctypes.c_size_t(chunk_cap)
                next_out = ctypes.c_void_p(ctypes.addressof(out_chunk))
                res = lib.BrotliDecoderDecompressStream(
                    state,
                    ctypes.byref(avail_in),
                    ctypes.byref(next_in),
                    ctypes.byref(avail_out),
                    ctypes.byref(next_out),
                    ctypes.byref(total_out),
                )
                produced = chunk_cap - avail_out.value
                if produced > 0:
                    produced_total += produced
                    if produced_total > max_output_bytes:
                        raise ValueError("Decompressed CDELTA1 stream exceeds target byte budget (zip-bomb rejected).")
                    chunks.append(out_chunk.raw[:produced])
                if res == 1:
                    if avail_in.value != 0:
                        raise ValueError("Unexpected trailing compressed bytes after Brotli stream end.")
                    return b"".join(chunks)
                if res == 3:
                    continue
                raise ValueError(f"Corrupt or truncated Brotli stream in CDELTA1 (code={res}).")
        finally:
            lib.BrotliDecoderDestroyInstance(state)


_CODEC: Optional[_BrotliCodec] = None


def _get_codec() -> _BrotliCodec:
    global _CODEC
    if _CODEC is None:
        _CODEC = _BrotliCodec()
    return _CODEC


# ---------------------------------------------------------------------------
# Deterministic SHA-256 & Pinned URL Validation (mirrors FileSafety / ReleaseSigning)
# ---------------------------------------------------------------------------


def is_valid_sha256(value: Optional[str]) -> bool:
    return bool(value and SHA256_RE.match(value))


def is_pinned_release_url(url: Optional[str]) -> bool:
    if not url or any(ch in url for ch in ("?", "#", "@", "\\", "|", "\r", "\n", "\0")):
        return False
    lower = url.lower()
    if "%2e" in lower or "%2f" in lower or "%5c" in lower:
        return False
    if not url.startswith(PINNED_RELEASE_PREFIX):
        return False
    rest = url[len(PINNED_RELEASE_PREFIX) :]
    parts = rest.split("/")
    if len(parts) != 2 or not parts[0] or not parts[1]:
        return False
    tag, asset = parts
    return tag not in (".", "..") and asset not in (".", "..") and ".." not in tag and ".." not in asset


def parse_patch_name(name: str) -> Tuple[str, int, str]:
    m = PATCH_PARTS_RE.match(name)
    if not m:
        raise ValueError(f"Invalid Stingray patch file name: {name!r}")
    return m.group("arch").lower(), int(m.group("idx")), (m.group("comp") or "").lower()


def validate_selection_targets(files: Sequence[dict]) -> None:
    """Exact Python replica of FileSafety.ValidateTargets + PackFileDelta.Validate."""
    if not files:
        raise ValueError("Selection contains no files.")
    seen_names: Set[str] = set()
    sha_sizes: Dict[str, int] = {}
    for entry in files:
        name = entry.get("name") or ""
        parse_patch_name(name)
        name_lower = name.lower()
        if name_lower in seen_names:
            raise ValueError(f"Duplicate file name in effective selection: {name}")
        seen_names.add(name_lower)

        size = int(entry.get("size", -1))
        sha = (entry.get("sha256") or "").strip().lower()
        if size < 0 or not is_valid_sha256(sha):
            raise ValueError(f"Invalid size or SHA-256 on {name}: size={size}, sha256={sha!r}")
        if size == 0 and sha != EMPTY_SHA256:
            raise ValueError(f"Zero-byte companion {name} must carry empty-file SHA-256.")
        if size > 0 and not is_pinned_release_url(entry.get("url")):
            raise ValueError(f"Non-empty pack file {name} has unpinned URL: {entry.get('url')!r}")
        if sha in sha_sizes and sha_sizes[sha] != size:
            raise ValueError(f"Conflicting sizes for digest {sha}: {sha_sizes[sha]} vs {size}")
        sha_sizes[sha] = size

        for delta in effective_deltas(entry):
            b_sha = (delta.get("baseSha256") or "").strip().lower()
            d_sha = (delta.get("sha256") or "").strip().lower()
            d_size = int(delta.get("size", -1))
            b_size = delta.get("baseSize")
            if not is_valid_sha256(b_sha) or not is_valid_sha256(d_sha):
                raise ValueError(f"Invalid delta SHA-256 on {name}")
            if d_size <= 0 or d_size > MAX_DELTA_PATCH_BYTES:
                raise ValueError(f"Delta patch size out of bounds on {name}: {d_size}")
            if b_size is not None and (int(b_size) < 0 or int(b_size) > MAX_SHARD_BYTES):
                raise ValueError(f"Delta baseSize out of bounds on {name}: {b_size}")
            if not is_pinned_release_url(delta.get("url")):
                raise ValueError(f"Unpinned delta URL on {name}: {delta.get('url')!r}")


def effective_deltas(entry: dict) -> List[dict]:
    out: List[dict] = []
    if entry.get("deltaFrom") is not None:
        out.append(entry["deltaFrom"])
    for d in entry.get("deltas") or []:
        if d is not None:
            out.append(d)
    return out


# ---------------------------------------------------------------------------
# C#-Parity Format-3 Manifest Selection & Upgrade Planner
# ---------------------------------------------------------------------------


@dataclass(frozen=True)
class LoadedCatalog:
    path: Path
    revision: int
    version: str
    manifest_sha256: str
    doc: dict
    pack: dict


def load_catalog(path: Path) -> LoadedCatalog:
    raw = path.read_bytes()
    manifest_sha = hashlib.sha256(raw).hexdigest()
    doc = json.loads(raw.decode("utf-8"))
    if doc.get("format") != 3 or "pack" not in doc:
        raise ValueError(f"{path} is not a Format-3 pack manifest.")
    pack = doc["pack"]
    if pack.get("gameBuild") != SUPPORTED_GAME_BUILD or str(pack.get("status", "ok")).lower() == "broken":
        raise ValueError(f"{path} does not target working build {SUPPORTED_GAME_BUILD}.")
    ver = str(pack["version"])
    m = re.search(r"-r(\d+)$", ver)
    rev = int(m.group(1)) if m else -1
    return LoadedCatalog(
        path=path,
        revision=rev,
        version=ver,
        manifest_sha256=manifest_sha,
        doc=doc,
        pack=pack,
    )


def discover_revision_series(
    resources_dir: Path, prefix: str, min_rev: int, max_rev: Optional[int] = None
) -> Tuple[List[LoadedCatalog], List[int]]:
    candidates: Dict[int, Path] = {}
    pattern = re.compile(rf"^{re.escape(prefix)}-r(\d+)\.json$", re.IGNORECASE)
    for item in resources_dir.iterdir():
        if not item.is_file():
            continue
        m = pattern.match(item.name)
        if not m:
            continue
        rev = int(m.group(1))
        if rev >= min_rev and (max_rev is None or rev <= max_rev):
            candidates[rev] = item
    if not candidates:
        return [], list(range(min_rev, (max_rev if max_rev is not None else min_rev) + 1))
    eff_max = max_rev if max_rev is not None else max(candidates)
    found = {rev: load_catalog(p) for rev, p in sorted(candidates.items())}
    ordered = [found[r] for r in sorted(found)]
    missing_revs = [r for r in range(min_rev, eff_max + 1) if r not in found]
    return ordered, missing_revs


def select_effective_files(
    pack: dict,
    mode: str,
    texture_profile: str,
    changes: Optional[Dict[str, bool]] = None,
    renumber: bool = True,
) -> List[dict]:
    """
    Mirrors HellForgePack.ResolveSelectionFromFeeds + HellForgePack.Select + Pack.EffectiveFiles.
    Preserves `originalName` and `originalSlot` before gap-free patch_0..patch_K renumbering.
    """
    mode_norm = mode.strip().lower()
    if mode_norm not in ("clonedivers", "commandos", "empire"):
        raise ValueError(f"Unsupported mode: {mode!r}")

    supported_profiles = [p["id"].lower() for p in pack.get("textureProfiles") or []]
    prof_norm = texture_profile.strip().lower()
    if prof_norm not in supported_profiles:
        raise ValueError(f"Pack {pack.get('version')} does not support texture profile {texture_profile!r}")

    options: Dict[str, bool] = {
        o["id"].lower(): bool(o.get("default", True)) for o in pack.get("options") or []
    }
    req: Dict[str, bool] = {k.lower(): bool(v) for k, v in (changes or {}).items()}
    req.pop("deathtrooper", None)
    if mode_norm == "empire":
        allowed_emp = {"droids", "covenant", "mixed-droids", "mixed_droids", "mixed-covenant", "mixed_covenant"}
        req = {k: v for k, v in req.items() if k in allowed_emp}

    for mixed_k in ("mixed-droids", "mixed_droids"):
        if mixed_k in req and req[mixed_k]:
            req["droids"] = True
    for mixed_cov_k in ("mixed-covenant", "mixed_covenant"):
        if mixed_cov_k in req and req[mixed_cov_k]:
            req["covenant"] = True

    if "droids" in req and not req["droids"] and not req.get("mixed-droids", False) and not req.get("mixed_droids", False):
        if "mixed-droids" in options:
            req["mixed-droids"] = False
        if "mixed_droids" in options:
            req["mixed_droids"] = False
    if "covenant" in req and not req["covenant"] and not req.get("mixed-covenant", False) and not req.get("mixed_covenant", False):
        if "mixed-covenant" in options:
            req["mixed-covenant"] = False
        if "mixed_covenant" in options:
            req["mixed_covenant"] = False

    for k, v in req.items():
        if k in options:
            options[k] = v

    options["empire"] = mode_norm == "empire"
    options["commandos"] = mode_norm == "commandos"
    if options.get("mixed-droids") or options.get("mixed_droids"):
        options["droids"] = True
    if options.get("mixed-covenant") or options.get("mixed_covenant"):
        options["covenant"] = True

    combined_roster = bool(pack.get("combinedRoster"))

    def always_on(opt_id: str) -> bool:
        return combined_roster and opt_id in ("commandos", "aimpoints")

    def raw_enabled(opt_id: str) -> bool:
        ol = opt_id.lower()
        if ol == "commandos":
            return mode_norm == "commandos"
        if always_on(ol):
            return True
        if ol == "skinny":
            return prof_norm != "full"
        return bool(options.get(ol, False))

    def enabled(opt_id: str) -> bool:
        ol = opt_id.lower()
        if raw_enabled(ol):
            return True
        if ol == "droids" and (
            ("mixed-droids" in options and raw_enabled("mixed-droids"))
            or ("mixed_droids" in options and raw_enabled("mixed_droids"))
        ):
            return True
        if ol == "covenant" and (
            ("mixed-covenant" in options and raw_enabled("mixed-covenant"))
            or ("mixed_covenant" in options and raw_enabled("mixed_covenant"))
        ):
            return True
        return False

    kept: List[dict] = []
    for raw_file in pack.get("files") or []:
        f_modes = [m.lower() for m in raw_file["modes"]] if raw_file.get("modes") is not None else None
        f_profs = [p.lower() for p in raw_file["textureProfiles"]] if raw_file.get("textureProfiles") is not None else None
        if f_modes is not None and mode_norm not in f_modes:
            continue
        if f_profs is not None and prof_norm not in f_profs:
            continue
        opt = raw_file.get("option")
        if opt is not None and not enabled(opt):
            continue
        unless_opt = raw_file.get("unlessOption")
        if unless_opt is not None and enabled(unless_opt):
            continue

        cloned = dict(raw_file)
        cloned["sha256"] = (cloned.get("sha256") or "").strip().lower()
        if int(cloned.get("size", 0)) == 0:
            cloned["sha256"] = EMPTY_SHA256
        arch, idx, comp = parse_patch_name(cloned["name"])
        cloned["originalName"] = cloned["name"]
        cloned["originalSlot"] = idx
        cloned["_arch"] = arch
        cloned["_comp"] = comp
        kept.append(cloned)

    if renumber and len(kept) != len(pack.get("files") or []):
        by_arch: Dict[str, Set[int]] = defaultdict(set)
        for item in kept:
            by_arch[item["_arch"]].add(item["originalSlot"])
        ranks = {
            arch: {orig: rank for rank, orig in enumerate(sorted(slots))}
            for arch, slots in by_arch.items()
        }
        for item in kept:
            new_slot = ranks[item["_arch"]][item["originalSlot"]]
            item["name"] = f"{item['_arch']}.patch_{new_slot}{item['_comp']}"

    for item in kept:
        item.pop("_arch", None)
        item.pop("_comp", None)

    validate_selection_targets(kept)
    return kept


@dataclass(frozen=True)
class UpgradeMetrics:
    target_logical_bytes: int
    target_unique_bytes: int
    reused_local_bytes: int
    raw_download_bytes: int
    effective_download_bytes: int
    delta_saved_bytes: int
    reused_blob_count: int
    delta_patched_blob_count: int
    full_download_blob_count: int


def simulate_upgrade_plan(
    local_known_blobs: Dict[str, int],
    target_files: Sequence[dict],
) -> UpgradeMetrics:
    """
    Exact byte model of HellForgePack.PlanAsync + HellForgePack.ExportFilesAsync:
      - Any target SHA-256 already in local_known_blobs (or earlier in the same export)
        costs 0 network bytes.
      - Any missing target SHA-256 inspects file.EffectiveDeltas ordered by ascending
        delta.Size; if delta.BaseSha256 (and optional BaseSize) matches a verified local
        or newly exported shard, only delta.Size bytes are downloaded.
      - Otherwise full file.Size bytes are downloaded once per unique SHA-256.
    """
    known: Dict[str, int] = {k.lower(): int(v) for k, v in local_known_blobs.items() if int(v) > 0}
    exported: Dict[str, int] = {}

    target_logical = sum(int(f["size"]) for f in target_files)
    unique_targets = {f["sha256"].lower(): int(f["size"]) for f in target_files if int(f["size"]) > 0}
    target_unique = sum(unique_targets.values())

    reused_bytes = 0
    raw_dl = 0
    eff_dl = 0
    reused_cnt = 0
    delta_cnt = 0
    full_cnt = 0

    for entry in target_files:
        size = int(entry["size"])
        if size <= 0:
            continue
        sha = entry["sha256"].lower()
        if sha in exported:
            continue
        if sha in known and known[sha] == size:
            exported[sha] = size
            reused_bytes += size
            reused_cnt += 1
            continue

        raw_dl += size
        best_delta: Optional[int] = None
        for delta in sorted(effective_deltas(entry), key=lambda d: int(d["size"])):
            b_sha = delta["baseSha256"].lower()
            b_expected = delta.get("baseSize")
            b_actual = exported.get(b_sha) if b_sha in exported else known.get(b_sha)
            if b_actual is None:
                continue
            if b_expected is not None and int(b_expected) != b_actual:
                continue
            best_delta = int(delta["size"])
            break

        if best_delta is not None:
            eff_dl += best_delta
            delta_cnt += 1
        else:
            eff_dl += size
            full_cnt += 1
        exported[sha] = size

    return UpgradeMetrics(
        target_logical_bytes=target_logical,
        target_unique_bytes=target_unique,
        reused_local_bytes=reused_bytes,
        raw_download_bytes=raw_dl,
        effective_download_bytes=eff_dl,
        delta_saved_bytes=raw_dl - eff_dl,
        reused_blob_count=reused_cnt,
        delta_patched_blob_count=delta_cnt,
        full_download_blob_count=full_cnt,
    )


# ---------------------------------------------------------------------------
# CDELTA1 Binary Delta Encoder / Decoder & Stingray 0xF0000011 Compactor
# ---------------------------------------------------------------------------


def _chunks_copy(offset: int, length: int) -> List[Tuple[int, int, int]]:
    out: List[Tuple[int, int, int]] = []
    pos, rem = offset, length
    while rem > 0:
        take = min(rem, MAX_OP_CHUNK)
        out.append((OP_COPY, pos, take))
        pos += take
        rem -= take
    return out


def _chunks_insert(target_offset: int, length: int) -> List[Tuple[int, int, int]]:
    out: List[Tuple[int, int, int]] = []
    pos, rem = target_offset, length
    while rem > 0:
        take = min(rem, MAX_OP_CHUNK)
        out.append((OP_INSERT, pos, take))
        pos += take
        rem -= take
    return out


def _extend_forward(base_mv: memoryview, target_mv: memoryview, b_pos: int, t_pos: int, b_end: int, t_end: int) -> int:
    max_len = min(b_end - b_pos, t_end - t_pos)
    matched = 0
    for sub in (65536, 4096, 256, 16):
        while matched + sub <= max_len and base_mv[b_pos + matched : b_pos + matched + sub] == target_mv[t_pos + matched : t_pos + matched + sub]:
            matched += sub
    while matched < max_len and base_mv[b_pos + matched] == target_mv[t_pos + matched]:
        matched += 1
    return matched


def _extend_backward(base_mv: memoryview, target_mv: memoryview, b_pos: int, t_pos: int, b_min: int, t_min: int) -> int:
    max_back = min(b_pos - b_min, t_pos - t_min)
    back = 0
    for sub in (4096, 256, 16):
        while back + sub <= max_back and base_mv[b_pos - back - sub : b_pos - back] == target_mv[t_pos - back - sub : t_pos - back]:
            back += sub
    while back < max_back and base_mv[b_pos - back - 1] == target_mv[t_pos - back - 1]:
        back += 1
    return back


def compute_delta_ops(base_bytes: bytes, target_bytes: bytes, block_size: int = 4096, anchor_len: int = 48) -> List[Tuple[int, int, int]]:
    b_len = len(base_bytes)
    t_len = len(target_bytes)
    if t_len == 0:
        return []
    if b_len < anchor_len or t_len < anchor_len:
        return _chunks_insert(0, t_len)
    if base_bytes == target_bytes:
        return _chunks_copy(0, t_len)

    stride = max(256, block_size)
    if b_len // stride > 131072:
        stride = max(stride, b_len // 131072)

    anchors: Dict[bytes, int] = {}
    for off in range(0, b_len - anchor_len + 1, stride):
        key = base_bytes[off : off + anchor_len]
        if key not in anchors:
            anchors[key] = off

    cdc_budget = 131072
    for m in _CDC_SYNC_RE.finditer(base_bytes):
        off = m.start()
        if off + anchor_len <= b_len:
            key = base_bytes[off : off + anchor_len]
            if key not in anchors:
                anchors[key] = off
                cdc_budget -= 1
                if cdc_budget <= 0:
                    break

    base_mv = memoryview(base_bytes)
    target_mv = memoryview(target_bytes)
    target_cdc = [m.start() for m in _CDC_SYNC_RE.finditer(target_bytes) if m.start() + anchor_len <= t_len]
    cdc_idx = 0
    n_cdc = len(target_cdc)

    ops: List[Tuple[int, int, int]] = []
    emit_from = 0
    t_pos = 0
    probe_step = max(128, stride // 2)

    while t_pos + anchor_len <= t_len:
        while cdc_idx < n_cdc and target_cdc[cdc_idx] < t_pos:
            cdc_idx += 1
        candidates = [t_pos]
        next_fixed = t_pos + probe_step
        if cdc_idx < n_cdc and target_cdc[cdc_idx] < next_fixed and target_cdc[cdc_idx] != t_pos:
            candidates.append(target_cdc[cdc_idx])

        matched = False
        for probe in candidates:
            if probe + anchor_len > t_len:
                break
            b_hit = anchors.get(target_bytes[probe : probe + anchor_len])
            if b_hit is None:
                continue
            back = _extend_backward(base_mv, target_mv, b_hit, probe, 0, emit_from)
            b_start = b_hit - back
            t_start = probe - back
            fwd = _extend_forward(base_mv, target_mv, b_start, t_start, b_len, t_len)
            if fwd >= anchor_len:
                if t_start > emit_from:
                    ops.extend(_chunks_insert(emit_from, t_start - emit_from))
                ops.extend(_chunks_copy(b_start, fwd))
                emit_from = t_start + fwd
                t_pos = emit_from
                matched = True
                break

        if not matched:
            if cdc_idx < n_cdc and target_cdc[cdc_idx] == t_pos:
                cdc_idx += 1
            if cdc_idx < n_cdc and target_cdc[cdc_idx] < next_fixed:
                t_pos = target_cdc[cdc_idx]
            else:
                t_pos = next_fixed

    if emit_from < t_len:
        ops.extend(_chunks_insert(emit_from, t_len - emit_from))
    return ops


def encode_cdelta1(
    base_bytes: bytes,
    target_bytes: bytes,
    block_size: int = 4096,
    brotli_quality: int = 5,
    explicit_ops: Optional[Sequence[Tuple[int, int, int]]] = None,
) -> bytes:
    """Encodes and immediately self-verifies a CDELTA1 binary delta patch."""
    b_len = len(base_bytes)
    t_len = len(target_bytes)
    if b_len > MAX_SHARD_BYTES or t_len > MAX_SHARD_BYTES:
        raise ValueError("Shard exceeds 4 GiB CDELTA1 limit.")

    base_sha = hashlib.sha256(base_bytes).digest()
    target_sha = hashlib.sha256(target_bytes).digest()
    ops = list(explicit_ops) if explicit_ops is not None else compute_delta_ops(base_bytes, target_bytes, block_size=block_size)
    if len(ops) > MAX_DELTA_OPERATIONS:
        raise ValueError(f"CDELTA1 op count {len(ops)} exceeds {MAX_DELTA_OPERATIONS}.")

    raw_stream = io.BytesIO()
    for op, pos, length in ops:
        if op == OP_COPY:
            raw_stream.write(OP_COPY_STRUCT.pack(OP_COPY, pos, length))
        elif op == OP_INSERT:
            raw_stream.write(OP_INSERT_STRUCT.pack(OP_INSERT, length))
            raw_stream.write(target_bytes[pos : pos + length])
        else:
            raise ValueError(f"Unknown CDELTA1 op: {op}")

    compressed = _get_codec().compress(raw_stream.getvalue(), quality=brotli_quality)
    header = CDELTA1_HEADER_STRUCT.pack(
        CDELTA1_MAGIC,
        CDELTA1_CODEC_BROTLI,
        b"\x00\x00\x00",
        len(ops),
        b_len,
        t_len,
        base_sha,
        target_sha,
    )
    patch = header + compressed
    reconstructed = apply_cdelta1_bytes(base_bytes, patch)
    if len(reconstructed) != t_len or hashlib.sha256(reconstructed).digest() != target_sha:
        raise RuntimeError("CDELTA1 self-verification failed: SHA-256 mismatch.")
    return patch


def apply_cdelta1_bytes(base_bytes: bytes, patch_bytes: bytes) -> bytes:
    """Applies and strictly validates a CDELTA1 binary delta patch (mirrors PackArtifactEngine.ApplyDeltaAsync)."""
    if len(patch_bytes) < CDELTA1_HEADER_STRUCT.size or len(patch_bytes) > MAX_DELTA_PATCH_BYTES:
        raise ValueError("Invalid CDELTA1 patch length.")
    magic, codec, flags, op_count, base_size, target_size, base_sha, target_sha = CDELTA1_HEADER_STRUCT.unpack_from(patch_bytes, 0)
    if magic != CDELTA1_MAGIC:
        raise ValueError("Invalid CDELTA1 magic.")
    if codec != CDELTA1_CODEC_BROTLI:
        raise ValueError(f"Unsupported CDELTA1 codec: {codec}")
    if flags != b"\x00\x00\x00":
        raise ValueError("Unsupported non-zero CDELTA1 flags.")
    if base_size < 0 or target_size < 0 or base_size > MAX_SHARD_BYTES or target_size > MAX_SHARD_BYTES:
        raise ValueError("CDELTA1 size out of bounds.")
    if op_count > MAX_DELTA_OPERATIONS or (target_size == 0 and op_count != 0):
        raise ValueError("Invalid CDELTA1 operation count.")
    if len(base_bytes) != base_size or hashlib.sha256(base_bytes).digest() != base_sha:
        raise ValueError("Base shard size or SHA-256 does not match CDELTA1 header.")

    max_decompressed = target_size + op_count * 13
    body = _get_codec().decompress_bounded(patch_bytes[CDELTA1_HEADER_STRUCT.size :], max_decompressed)

    out = io.BytesIO()
    hasher = hashlib.sha256()
    pos = 0
    body_len = len(body)
    written = 0
    for _ in range(op_count):
        if pos >= body_len:
            raise ValueError("Unexpected EOF reading CDELTA1 opcode.")
        opcode = body[pos]
        if opcode == OP_COPY:
            if pos + OP_COPY_STRUCT.size > body_len:
                raise ValueError("Truncated CDELTA1 COPY instruction.")
            _, copy_off, copy_len = OP_COPY_STRUCT.unpack_from(body, pos)
            pos += OP_COPY_STRUCT.size
            if copy_off < 0 or copy_len <= 0 or copy_off > base_size - copy_len:
                raise ValueError("CDELTA1 COPY range escapes base bounds.")
            if copy_len > target_size - written:
                raise ValueError("CDELTA1 COPY exceeds target size.")
            chunk = base_bytes[copy_off : copy_off + copy_len]
            out.write(chunk)
            hasher.update(chunk)
            written += copy_len
        elif opcode == OP_INSERT:
            if pos + OP_INSERT_STRUCT.size > body_len:
                raise ValueError("Truncated CDELTA1 INSERT instruction.")
            _, ins_len = OP_INSERT_STRUCT.unpack_from(body, pos)
            pos += OP_INSERT_STRUCT.size
            if ins_len <= 0 or ins_len > target_size - written or pos + ins_len > body_len:
                raise ValueError("CDELTA1 INSERT length out of bounds.")
            chunk = body[pos : pos + ins_len]
            pos += ins_len
            out.write(chunk)
            hasher.update(chunk)
            written += ins_len
        else:
            raise ValueError(f"Unknown CDELTA1 opcode: {opcode:#x}")

    if pos != body_len:
        raise ValueError("Unexpected trailing bytes in decompressed CDELTA1 body.")
    if written != target_size:
        raise ValueError(f"CDELTA1 wrote {written} bytes, expected {target_size}.")
    if hasher.digest() != target_sha:
        raise ValueError("Reconstructed CDELTA1 target SHA-256 mismatch.")
    return out.getvalue()


def parse_stingray_directory_bytes(main_bytes: bytes) -> List[Tuple[int, ...]]:
    if len(main_bytes) < 72:
        raise ValueError("Truncated Stingray archive header (<72 bytes).")
    magic, num_types, num_files = struct.unpack_from("<III", main_bytes, 0)
    if magic != STINGRAY_ARCHIVE_MAGIC or num_types > 100000 or num_files > 1000000:
        raise ValueError(f"Invalid Stingray 0xF0000011 archive header (magic={magic:#x}).")
    dir_offset = 72 + 32 * num_types
    dir_end = dir_offset + 80 * num_files
    if dir_end > len(main_bytes):
        raise ValueError("Truncated Stingray archive directory table.")
    rows = list(STINGRAY_ROW_STRUCT.iter_unpack(main_bytes[dir_offset:dir_end]))
    if len(rows) != num_files or len({r[:2] for r in rows}) != num_files:
        raise ValueError("Corrupt or duplicate resource keys in Stingray archive directory.")
    return rows


def parse_stingray_directory_file(path: Path) -> List[Tuple[int, ...]]:
    with path.open("rb") as fp:
        header = fp.read(72)
        if len(header) < 72:
            raise ValueError(f"Truncated Stingray archive header in {path}")
        magic, num_types, num_files = struct.unpack_from("<III", header, 0)
        if magic != STINGRAY_ARCHIVE_MAGIC or num_types > 100000 or num_files > 1000000:
            raise ValueError(f"Invalid Stingray archive magic in {path}: {magic:#x}")
        fp.seek(72 + 32 * num_types)
        raw_rows = fp.read(80 * num_files)
    rows = list(STINGRAY_ROW_STRUCT.iter_unpack(raw_rows))
    if len(rows) != num_files or len({r[:2] for r in rows}) != num_files:
        raise ValueError(f"Incomplete or duplicate Stingray directory in {path}")
    return rows


def build_stingray_triplet_bytes(
    resources: Dict[Tuple[int, int], Tuple[bytes, bytes, bytes]],
    header_template: Optional[bytes] = None,
    stream_alignment: int = 64,
) -> Tuple[bytes, bytes, bytes]:
    """
    Deterministically builds a Stingray 0xF0000011 (.patch_N, .stream, .gpu_resources)
    triplet in memory (matching tools/empire-forge/empire_port.py write_archive).
    """
    if not resources:
        raise ValueError("Cannot write an empty Stingray archive; drop 100%-dead slots from manifest instead.")
    head = bytearray(header_template[:72]) if header_template and len(header_template) >= 72 else bytearray(struct.pack("<III60x", STINGRAY_ARCHIVE_MAGIC, 0, 0))
    struct.pack_into("<I", head, 0, STINGRAY_ARCHIVE_MAGIC)
    kinds = sorted({k[1] for k in resources})
    keys = sorted(resources, key=lambda k: (k[1], k[0]))
    struct.pack_into("<II", head, 4, len(kinds), len(keys))
    type_table = b"".join(
        struct.pack("<QQQII", 0, kind, sum(1 for k in keys if k[1] == kind), 16, 64)
        for kind in kinds
    )
    toc_end = 72 + len(type_table) + len(keys) * 80
    payload_start = ((toc_end + 8 + 255) // 256) * 256

    lanes = [io.BytesIO(), io.BytesIO(), io.BytesIO()]
    lanes[0].write(bytes(head) + type_table + bytes(payload_start - 72 - len(type_table)))
    rows: List[bytes] = []

    for ordinal, key in enumerate(keys):
        parts = resources[key]
        offsets: List[int] = []
        for lane_idx, buf in enumerate(lanes):
            if len(parts[lane_idx]) == 0 and lane_idx in (1, 2):
                offsets.append(buf.tell())
                continue
            align = 64 if lane_idx == 2 else (stream_alignment if lane_idx == 1 else 16)
            pad = (-buf.tell()) % align
            if pad:
                buf.write(b"\x00" * pad)
            offsets.append(buf.tell())
            buf.write(parts[lane_idx])
            if lane_idx == 0 and key[1] == STINGRAY_STREAM_TYPE and len(parts[0]) < 16:
                buf.write(b"\x00" * (16 - len(parts[0])))
        rows.append(
            STINGRAY_ROW_STRUCT.pack(
                key[0],
                key[1],
                offsets[0],
                offsets[1],
                offsets[2],
                0,
                0,
                len(parts[0]),
                len(parts[1]),
                len(parts[2]),
                16,
                64,
                ordinal,
            )
        )

    lanes[0].seek(72 + len(type_table))
    lanes[0].write(b"".join(rows))
    return lanes[0].getvalue(), lanes[1].getvalue(), lanes[2].getvalue()


@dataclass(frozen=True)
class CompactedTripletResult:
    kept_resource_count: int
    removed_resource_count: int
    original_sizes: Tuple[int, int, int]
    compacted_sizes: Tuple[int, int, int]
    original_sha256: Tuple[str, str, str]
    compacted_sha256: Tuple[str, str, str]
    compacted_bytes: Tuple[bytes, bytes, bytes]
    cdelta_patches: Tuple[Optional[bytes], Optional[bytes], Optional[bytes]]

    @property
    def cold_bytes_saved(self) -> int:
        return sum(self.original_sizes) - sum(self.compacted_sizes)

    @property
    def upgrade_cdelta_bytes(self) -> int:
        return sum(len(p) for p in self.cdelta_patches if p is not None)


def compact_stingray_triplet(
    base_triplet: Tuple[bytes, bytes, bytes],
    live_keys: Set[Tuple[int, int]],
    stream_alignment: int = 64,
) -> CompactedTripletResult:
    """
    Strips dead/superseded (resource_id, resource_type) entries from a Stingray
    (.patch_N, .stream, .gpu_resources) triplet, constructs exact OP_COPY-driven
    CDELTA1 compaction patches from each uncompacted lane to its compacted lane,
    and verifies byte-for-byte SHA-256 reconstruction on every non-empty lane.
    """
    main_b, stream_b, gpu_b = base_triplet
    rows = parse_stingray_directory_bytes(main_b)
    kept_map: Dict[Tuple[int, int], Tuple[bytes, bytes, bytes]] = {}
    base_lane_spans: Dict[Tuple[int, int], Tuple[Tuple[int, int], Tuple[int, int], Tuple[int, int]]] = {}
    removed = 0

    for row in rows:
        key = (row[0], row[1])
        off0, off1, off2 = row[2], row[3], row[4]
        sz0, sz1, sz2 = row[7], row[8], row[9]
        if (
            (sz0 > 0 and off0 + sz0 > len(main_b))
            or (sz1 > 0 and off1 + sz1 > len(stream_b))
            or (sz2 > 0 and off2 + sz2 > len(gpu_b))
        ):
            raise ValueError(f"Resource {key[0]:016x}.{key[1]:016x} extent escapes base triplet bounds.")
        if key not in live_keys:
            removed += 1
            continue
        kept_map[key] = (
            main_b[off0 : off0 + sz0] if sz0 else b"",
            stream_b[off1 : off1 + sz1] if sz1 else b"",
            gpu_b[off2 : off2 + sz2] if sz2 else b"",
        )
        base_lane_spans[key] = ((off0, sz0), (off1, sz1), (off2, sz2))

    comp_triplet = build_stingray_triplet_bytes(kept_map, header_template=main_b[:72], stream_alignment=stream_alignment)
    comp_rows = parse_stingray_directory_bytes(comp_triplet[0])
    comp_row_by_key = {(r[0], r[1]): r for r in comp_rows}

    patches: List[Optional[bytes]] = []
    for lane_idx in range(3):
        b_lane = base_triplet[lane_idx]
        t_lane = comp_triplet[lane_idx]
        if len(t_lane) == 0:
            patches.append(None)
            continue
        if b_lane == t_lane:
            patches.append(None)
            continue

        # Build exact span-mapped OP_COPY instructions from the base lane's known offsets!
        # Every surviving resource payload in t_lane is an exact slice of b_lane, so only
        # the compact header/TOC + zero-alignment padding need OP_INSERT.
        ops: List[Tuple[int, int, int]] = []
        cursor = 0
        ordered_spans = sorted(
            (
                comp_row_by_key[k][2 + lane_idx],
                comp_row_by_key[k][7 + lane_idx],
                base_lane_spans[k][lane_idx][0],
            )
            for k in kept_map
            if comp_row_by_key[k][7 + lane_idx] > 0
        )
        for t_off, length, b_off in ordered_spans:
            if t_off > cursor:
                ops.extend(_chunks_insert(cursor, t_off - cursor))
            ops.extend(_chunks_copy(b_off, length))
            cursor = t_off + length
        if cursor < len(t_lane):
            ops.extend(_chunks_insert(cursor, len(t_lane) - cursor))

        patch = encode_cdelta1(b_lane, t_lane, explicit_ops=ops)
        reconstructed = apply_cdelta1_bytes(b_lane, patch)
        if reconstructed != t_lane:
            raise RuntimeError(f"Compacted lane {lane_idx} failed byte-for-byte CDELTA1 verification.")
        patches.append(patch)

    orig_sizes = (len(main_b), len(stream_b), len(gpu_b))
    comp_sizes = (len(comp_triplet[0]), len(comp_triplet[1]), len(comp_triplet[2]))
    orig_shas = tuple(hashlib.sha256(x).hexdigest() for x in base_triplet)
    comp_shas = tuple(hashlib.sha256(x).hexdigest() for x in comp_triplet)

    return CompactedTripletResult(
        kept_resource_count=len(kept_map),
        removed_resource_count=removed,
        original_sizes=orig_sizes,
        compacted_sizes=comp_sizes,
        original_sha256=(orig_shas[0], orig_shas[1], orig_shas[2]),
        compacted_sha256=(comp_shas[0], comp_shas[1], comp_shas[2]),
        compacted_bytes=comp_triplet,
        cdelta_patches=(patches[0], patches[1], patches[2]),
    )


def effective_resource_digest_map(
    ordered_triplets: Sequence[Tuple[bytes, bytes, bytes]]
) -> Dict[Tuple[int, int], Tuple[str, str, str]]:
    """
    Evaluates an ascending Stingray patch_0..patch_K stack and returns the
    authoritative (resource_id, resource_type) -> (cpu_sha256, stream_sha256, gpu_sha256)
    map seen by the game engine at runtime.
    """
    effective: Dict[Tuple[int, int], Tuple[str, str, str]] = {}
    for main_b, stream_b, gpu_b in ordered_triplets:
        for row in parse_stingray_directory_bytes(main_b):
            key = (row[0], row[1])
            p0 = main_b[row[2] : row[2] + row[7]] if row[7] else b""
            p1 = stream_b[row[3] : row[3] + row[8]] if row[8] else b""
            p2 = gpu_b[row[4] : row[4] + row[9]] if row[9] else b""
            effective[key] = (
                hashlib.sha256(p0).hexdigest(),
                hashlib.sha256(p1).hexdigest(),
                hashlib.sha256(p2).hexdigest(),
            )
    return effective


# ---------------------------------------------------------------------------
# Comprehensive Quantitative Audit of r48..r55 (Clones) & r66..r74 (Empire)
# ---------------------------------------------------------------------------


def index_readonly_blobs(blob_roots: Iterable[Path]) -> Dict[str, Path]:
    """Indexes content-addressed SHA-256 blobs and receipt-backed export folders read-only."""
    sha_to_path: Dict[str, Path] = {}
    for root in blob_roots:
        if not root or not root.is_dir():
            continue
        # Never touch live soak directory
        if "r22-24" in str(root).lower():
            continue
        receipt = root / "clonedivers-export.json"
        if receipt.is_file():
            _index_export_receipt(root, receipt, sha_to_path)
            continue
        for entry in os.scandir(root):
            if entry.is_file(follow_symlinks=False):
                stem = entry.name.split(".", 1)[0].lower()
                if len(stem) == 64 and is_valid_sha256(stem) and stem not in sha_to_path:
                    sha_to_path[stem] = Path(entry.path)
            elif entry.is_dir(follow_symlinks=False):
                sub_receipt = Path(entry.path) / "clonedivers-export.json"
                if sub_receipt.is_file():
                    _index_export_receipt(Path(entry.path), sub_receipt, sha_to_path)
    return sha_to_path


def _index_export_receipt(folder: Path, receipt_path: Path, sha_to_path: Dict[str, Path]) -> None:
    try:
        doc = json.loads(receipt_path.read_text(encoding="utf-8"))
        sel = doc.get("Selection") or doc.get("selection") or {}
        for f in sel.get("Files") or sel.get("files") or []:
            sha = (f.get("Sha256") or f.get("sha256") or "").lower()
            name = f.get("Name") or f.get("name") or ""
            candidate = folder / name
            if is_valid_sha256(sha) and sha not in sha_to_path and candidate.is_file():
                sha_to_path[sha] = candidate
    except (OSError, json.JSONDecodeError):
        pass


def analyze_manifest_duplicates_and_chains(series: Sequence[LoadedCatalog], modes: Sequence[str]) -> dict:
    """Pure manifest-level analysis of duplicate SHA-256 rows, modified shard chains, and missing CDELTA1 skip-deltas."""
    latest = series[-1]
    pack = latest.pack

    # 1. Intra-catalog duplicate non-empty SHA-256 entries
    by_sha: Dict[str, List[dict]] = defaultdict(list)
    for f in pack["files"]:
        if int(f["size"]) > 0:
            by_sha[f["sha256"].lower()].append(f)

    duplicate_groups = []
    redundant_catalog_bytes = 0
    for sha, entries in sorted(by_sha.items(), key=lambda kv: -(len(kv[1]) - 1) * int(kv[1][0]["size"])):
        if len(entries) > 1:
            sz = int(entries[0]["size"])
            extra = (len(entries) - 1) * sz
            redundant_catalog_bytes += extra
            duplicate_groups.append(
                {
                    "sha256": sha,
                    "size": sz,
                    "rowCount": len(entries),
                    "redundantCatalogBytes": extra,
                    "rows": [
                        {
                            "name": e["name"],
                            "textureProfiles": e.get("textureProfiles"),
                            "option": e.get("option"),
                            "unlessOption": e.get("unlessOption"),
                            "modes": e.get("modes"),
                        }
                        for e in entries
                    ],
                }
            )

    # Verify intra-selection duplicates across all modes x 5 profiles x 9 enemy presets
    intra_selection_duplicates = 0
    for mode in modes:
        for prof in TEXTURE_PROFILES:
            for _, eopts in ENEMY_PRESETS:
                sel = select_effective_files(pack, mode, prof, eopts)
                logical = sum(int(x["size"]) for x in sel)
                unique = sum({x["sha256"].lower(): int(x["size"]) for x in sel if int(x["size"]) > 0}.values())
                if logical != unique:
                    intra_selection_duplicates += 1

    # 2. Multi-revision shard evolution & missing CDELTA1 delta / skip-delta chains
    def row_gate_key(e: dict) -> Tuple[str, Tuple[str, ...], Optional[str], Optional[str], Tuple[str, ...]]:
        return (
            e["name"].lower(),
            tuple(sorted(p.lower() for p in (e.get("textureProfiles") or []))),
            (e.get("option") or "").lower() or None,
            (e.get("unlessOption") or "").lower() or None,
            tuple(sorted(m.lower() for m in (e.get("modes") or []))),
        )

    history_by_gate: Dict[Tuple, List[Tuple[str, dict]]] = defaultdict(list)
    step_transitions = []
    for idx, cat in enumerate(series):
        for f in cat.pack["files"]:
            if int(f["size"]) > 0:
                history_by_gate[row_gate_key(f)].append((cat.version, f))
        if idx > 0:
            prev = series[idx - 1]
            prev_map = {row_gate_key(f): f for f in prev.pack["files"] if int(f["size"]) > 0}
            prev_shas = {f["sha256"].lower() for f in prev.pack["files"] if int(f["size"]) > 0}
            modified_rows = []
            appended_rows = []
            for f in cat.pack["files"]:
                sz = int(f["size"])
                if sz <= 0 or f["sha256"].lower() in prev_shas:
                    continue
                gk = row_gate_key(f)
                deltas = effective_deltas(f)
                has_prev_delta = False
                if gk in prev_map:
                    old_f = prev_map[gk]
                    has_prev_delta = any(d["baseSha256"].lower() == old_f["sha256"].lower() for d in deltas)
                    modified_rows.append(
                        {
                            "name": f["name"],
                            "textureProfiles": f.get("textureProfiles"),
                            "option": f.get("option"),
                            "baseSize": int(old_f["size"]),
                            "targetSize": sz,
                            "baseSha256": old_f["sha256"].lower(),
                            "targetSha256": f["sha256"].lower(),
                            "hasDeltaFromPrev": has_prev_delta,
                        }
                    )
                else:
                    appended_rows.append(
                        {
                            "name": f["name"],
                            "slot": parse_patch_name(f["name"])[1],
                            "textureProfiles": f.get("textureProfiles"),
                            "option": f.get("option"),
                            "size": sz,
                            "sha256": f["sha256"].lower(),
                        }
                    )
            step_transitions.append(
                {
                    "fromVersion": prev.version,
                    "toVersion": cat.version,
                    "modifiedRowCount": len(modified_rows),
                    "modifiedTargetBytes": sum(r["targetSize"] for r in modified_rows),
                    "modifiedWithoutDeltaCount": sum(1 for r in modified_rows if not r["hasDeltaFromPrev"]),
                    "modifiedWithoutDeltaBytes": sum(r["targetSize"] for r in modified_rows if not r["hasDeltaFromPrev"]),
                    "appendedRowCount": len(appended_rows),
                    "appendedTargetBytes": sum(r["size"] for r in appended_rows),
                    "appendedSlots": sorted({r["slot"] for r in appended_rows}),
                    "modifiedRows": modified_rows,
                }
            )

    # Identify multi-version shard chains in latest catalog missing skip-deltas from earlier bases in series
    missing_skip_deltas = []
    latest_map = {row_gate_key(f): f for f in pack["files"] if int(f["size"]) > 0}
    for gk, latest_f in latest_map.items():
        latest_sha = latest_f["sha256"].lower()
        covered_bases = {d["baseSha256"].lower() for d in effective_deltas(latest_f)}
        prior_distinct_bases: List[Tuple[str, str, int]] = []
        seen_b: Set[str] = set()
        for ver, hist_f in history_by_gate[gk]:
            h_sha = hist_f["sha256"].lower()
            if h_sha != latest_sha and h_sha not in seen_b:
                seen_b.add(h_sha)
                prior_distinct_bases.append((ver, h_sha, int(hist_f["size"])))
        uncovered = [
            {"firstSeenVersion": v, "baseSha256": s, "baseSize": bsz}
            for v, s, bsz in prior_distinct_bases
            if s not in covered_bases
        ]
        if uncovered:
            missing_skip_deltas.append(
                {
                    "name": latest_f["name"],
                    "textureProfiles": latest_f.get("textureProfiles"),
                    "option": latest_f.get("option"),
                    "unlessOption": latest_f.get("unlessOption"),
                    "latestSha256": latest_sha,
                    "latestSize": int(latest_f["size"]),
                    "coveredDeltaBaseCount": len(covered_bases),
                    "uncoveredHistoricalBases": uncovered,
                }
            )

    base_slots = {parse_patch_name(f["name"])[1] for f in series[0].pack["files"]}
    latest_slots = {parse_patch_name(f["name"])[1] for f in pack["files"]}
    appended_overlay_slots = sorted(latest_slots - base_slots)
    appended_overlay_unique_shas = {
        f["sha256"].lower(): int(f["size"])
        for f in pack["files"]
        if int(f["size"]) > 0 and parse_patch_name(f["name"])[1] in appended_overlay_slots
    }

    return {
        "catalogLogicalBytes": sum(int(f["size"]) for f in pack["files"]),
        "catalogUniqueBlobCount": len(by_sha),
        "catalogUniqueBytes": sum(int(v[0]["size"]) for v in by_sha.values()),
        "duplicateDigestCount": len(duplicate_groups),
        "duplicateRowCount": sum(g["rowCount"] for g in duplicate_groups),
        "redundantCatalogBytes": redundant_catalog_bytes,
        "intraSelectionDuplicatesAcrossAllPresets": intra_selection_duplicates,
        "duplicateGroups": duplicate_groups,
        "baseSlotRange": [min(base_slots), max(base_slots)],
        "latestSlotRange": [min(latest_slots), max(latest_slots)],
        "appendedOverlaySlots": appended_overlay_slots,
        "appendedOverlayUniqueBlobCount": len(appended_overlay_unique_shas),
        "appendedOverlayUniqueBytes": sum(appended_overlay_unique_shas.values()),
        "stepTransitions": step_transitions,
        "missingSkipDeltaChains": missing_skip_deltas,
        "missingSkipDeltaUniqueTargetBytes": sum(
            {m["latestSha256"]: m["latestSize"] for m in missing_skip_deltas}.values()
        ),
    }


def analyze_cold_and_upgrade_matrices(series: Sequence[LoadedCatalog], modes: Sequence[str]) -> dict:
    """Computes exact cold-install and upgrade byte matrices across all 5 profiles and 9 enemy options."""
    latest = series[-1]
    cold_matrix: Dict[str, Dict[str, Dict[str, dict]]] = {}

    sel_cache: Dict[Tuple[int, str, str, str], Tuple[List[dict], Dict[str, int]]] = {}

    def cached_selection(cat: LoadedCatalog, mode: str, prof: str, ename: str, eopts: Dict[str, bool]) -> Tuple[List[dict], Dict[str, int]]:
        key = (cat.revision, mode, prof, ename)
        if key not in sel_cache:
            files = select_effective_files(cat.pack, mode, prof, eopts)
            blobs = {f["sha256"].lower(): int(f["size"]) for f in files if int(f["size"]) > 0}
            sel_cache[key] = (files, blobs)
        return sel_cache[key]

    for mode in modes:
        cold_matrix[mode] = {}
        for prof in TEXTURE_PROFILES:
            cold_matrix[mode][prof] = {}
            for ename, eopts in ENEMY_PRESETS:
                sel, _ = cached_selection(latest, mode, prof, ename, eopts)
                cold = simulate_upgrade_plan({}, sel)
                cold_matrix[mode][prof][ename] = {
                    "fileCount": len(sel),
                    "nonEmptyBlobCount": cold.full_download_blob_count,
                    "downloadBytes": cold.effective_download_bytes,
                    "logicalDiskBytes": cold.target_logical_bytes,
                }

    # Sequential step upgrades & direct skip-upgrades to latest across all modes, 5 profiles, and all 9 enemy options
    upgrades_by_mode: Dict[str, dict] = {}
    for mode in modes:
        sequential_steps: List[dict] = []
        for idx in range(len(series) - 1):
            b_cat = series[idx]
            t_cat = series[idx + 1]
            by_prof_default = {}
            min_eff_across_opts = {}
            max_eff_across_opts = {}
            for prof in TEXTURE_PROFILES:
                opt_vals = []
                for ename, eopts in ENEMY_PRESETS:
                    _, b_blobs = cached_selection(b_cat, mode, prof, ename, eopts)
                    t_sel, _ = cached_selection(t_cat, mode, prof, ename, eopts)
                    m = simulate_upgrade_plan(b_blobs, t_sel)
                    opt_vals.append((ename, m))
                    if ename == DEFAULT_ENEMY_PRESET_NAME:
                        by_prof_default[prof] = {
                            "rawDownloadBytes": m.raw_download_bytes,
                            "effectiveDownloadBytes": m.effective_download_bytes,
                            "deltaSavedBytes": m.delta_saved_bytes,
                            "reusedLocalBytes": m.reused_local_bytes,
                            "deltaPatchedFiles": m.delta_patched_blob_count,
                            "fullDownloadFiles": m.full_download_blob_count,
                        }
                min_eff_across_opts[prof] = min(x[1].effective_download_bytes for x in opt_vals)
                max_eff_across_opts[prof] = max(x[1].effective_download_bytes for x in opt_vals)
            sequential_steps.append(
                {
                    "fromRevision": b_cat.revision,
                    "toRevision": t_cat.revision,
                    "fromVersion": b_cat.version,
                    "toVersion": t_cat.version,
                    "defaultEnemyPreset": by_prof_default,
                    "minEffectiveDownloadAcrossEnemyOptions": min_eff_across_opts,
                    "maxEffectiveDownloadAcrossEnemyOptions": max_eff_across_opts,
                }
            )

        direct_to_latest: List[dict] = []
        for idx in range(len(series) - 1):
            b_cat = series[idx]
            by_prof_default = {}
            by_prof_all_enemy: Dict[str, Dict[str, dict]] = {}
            for prof in TEXTURE_PROFILES:
                by_prof_all_enemy[prof] = {}
                for ename, eopts in ENEMY_PRESETS:
                    _, b_blobs = cached_selection(b_cat, mode, prof, ename, eopts)
                    t_sel, _ = cached_selection(latest, mode, prof, ename, eopts)
                    m = simulate_upgrade_plan(b_blobs, t_sel)
                    rec = {
                        "rawDownloadBytes": m.raw_download_bytes,
                        "effectiveDownloadBytes": m.effective_download_bytes,
                        "deltaSavedBytes": m.delta_saved_bytes,
                        "reusedLocalBytes": m.reused_local_bytes,
                        "deltaPatchedFiles": m.delta_patched_blob_count,
                        "fullDownloadFiles": m.full_download_blob_count,
                    }
                    by_prof_all_enemy[prof][ename] = rec
                    if ename == DEFAULT_ENEMY_PRESET_NAME:
                        by_prof_default[prof] = rec
            direct_to_latest.append(
                {
                    "fromRevision": b_cat.revision,
                    "toRevision": latest.revision,
                    "fromVersion": b_cat.version,
                    "toVersion": latest.version,
                    "defaultEnemyPreset": by_prof_default,
                    "allEnemyPresets": by_prof_all_enemy,
                }
            )

        # Cumulative sequential vs single-hop direct comparison (first rev -> latest rev)
        cumulative_vs_direct = {}
        for prof in TEXTURE_PROFILES:
            seq_eff = sum(s["defaultEnemyPreset"][prof]["effectiveDownloadBytes"] for s in sequential_steps)
            seq_raw = sum(s["defaultEnemyPreset"][prof]["rawDownloadBytes"] for s in sequential_steps)
            dir_rec = direct_to_latest[0]["defaultEnemyPreset"][prof]
            cumulative_vs_direct[prof] = {
                "sequentialCumulativeEffectiveBytes": seq_eff,
                "sequentialCumulativeRawBytes": seq_raw,
                "directSkipEffectiveBytes": dir_rec["effectiveDownloadBytes"],
                "directSkipRawBytes": dir_rec["rawDownloadBytes"],
                "intermediateChurnBytes": seq_eff - dir_rec["effectiveDownloadBytes"],
            }

        upgrades_by_mode[mode] = {
            "sequentialSteps": sequential_steps,
            "directToLatest": direct_to_latest,
            "cumulativeSequentialVsDirectFromFirst": cumulative_vs_direct,
        }

    return {
        "coldInstall": cold_matrix,
        "upgrades": upgrades_by_mode,
    }


def analyze_stingray_superseded_overlays(
    catalog: LoadedCatalog,
    modes: Sequence[str],
    sha_to_path: Dict[str, Path],
) -> dict:
    """
    Parses Stingray 0xF0000011 .patch_<N> archive directories across ALL reachable
    (mode, texture_profile, enemy_option) selections to compute:
      - Per-selection superseded resource bytes
      - Globally / unconditionally superseded resource bytes (resources in a main
        archive SHA that NEVER win in ANY valid selection!)
      - Unconditionally 100%-dead patch slots (can be dropped from manifest with
        zero shard rebuilds and zero effect on any runtime resource!).
    """
    pack = catalog.pack
    main_entries = {
        f["sha256"].lower(): f
        for f in pack["files"]
        if int(f["size"]) > 0 and parse_patch_name(f["name"])[2] == ""
    }

    dir_cache: Dict[str, List[Tuple[int, ...]]] = {}
    via_delta_base_shas: Set[str] = set()
    missing_main_shas: List[str] = []

    for sha, entry in main_entries.items():
        path = sha_to_path.get(sha)
        if path is None:
            for d in effective_deltas(entry):
                b_sha = d["baseSha256"].lower()
                if b_sha in sha_to_path:
                    path = sha_to_path[b_sha]
                    via_delta_base_shas.add(sha)
                    break
        if path is None:
            missing_main_shas.append(f"{entry['name']}:{sha[:12]}")
            continue
        dir_cache[sha] = parse_stingray_directory_file(path)

    if missing_main_shas:
        return {
            "available": False,
            "resolvedMainHeaders": len(dir_cache),
            "totalMainHeaders": len(main_entries),
            "missingMainHeaders": missing_main_shas,
        }

    all_keys_in_sha: Dict[str, Dict[Tuple[int, int], Tuple[int, int, int]]] = {
        sha: {(r[0], r[1]): (r[7], r[8], r[9]) for r in rows}
        for sha, rows in dir_cache.items()
    }
    ever_live_keys_in_sha: Dict[str, Set[Tuple[int, int]]] = defaultdict(set)

    selection_count = 0
    for mode in modes:
        for prof in TEXTURE_PROFILES:
            for _, eopts in ENEMY_PRESETS:
                selection_count += 1
                sel = select_effective_files(pack, mode, prof, eopts, renumber=False)
                mains = sorted(
                    (f for f in sel if parse_patch_name(f["name"])[2] == ""),
                    key=lambda x: x["originalSlot"],
                )
                winner_sha: Dict[Tuple[int, int], str] = {}
                for mf in mains:
                    h = mf["sha256"].lower()
                    for key in all_keys_in_sha[h]:
                        winner_sha[key] = h
                for key, wh in winner_sha.items():
                    ever_live_keys_in_sha[wh].add(key)

    by_profile_summary: Dict[str, dict] = {}
    for prof in TEXTURE_PROFILES:
        sel = select_effective_files(pack, modes[0], prof, DEFAULT_ENEMY_PRESET_OPTS, renumber=False)
        by_orig_name = {f["originalName"]: f for f in sel}
        mains = sorted(
            (f for f in sel if parse_patch_name(f["originalName"])[2] == ""),
            key=lambda x: x["originalSlot"],
        )

        winner_slot: Dict[Tuple[int, int], Tuple[int, int]] = {}
        superseded_pairs: Counter = Counter()
        slot_dead_default: Dict[int, int] = defaultdict(int)
        slot_live_default: Dict[int, int] = defaultdict(int)
        slot_uncond_dead: Dict[int, int] = {}
        slot_file_bytes: Dict[int, int] = {}
        uncond_dead_slots: List[dict] = []

        for mf in mains:
            sl = mf["originalSlot"]
            h = mf["sha256"].lower()
            stem = mf["originalName"]
            tot_f = (
                int(mf["size"])
                + int(by_orig_name.get(stem + ".stream", {"size": 0})["size"])
                + int(by_orig_name.get(stem + ".gpu_resources", {"size": 0})["size"])
            )
            slot_file_bytes[sl] = tot_f

            kmap = all_keys_in_sha[h]
            slot_uncond_dead[sl] = sum(
                sum(ext) for k, ext in kmap.items() if k not in ever_live_keys_in_sha[h]
            )
            if len(ever_live_keys_in_sha[h]) == 0 and len(kmap) > 0:
                uncond_dead_slots.append({"slot": sl, "name": stem, "totalTripletBytes": tot_f, "resourceCount": len(kmap)})

            for key, ext in kmap.items():
                res_bytes = sum(ext)
                if key in winner_slot:
                    prev_sl, prev_bytes = winner_slot[key]
                    slot_live_default[prev_sl] -= prev_bytes
                    slot_dead_default[prev_sl] += prev_bytes
                    superseded_pairs[(prev_sl, sl)] += prev_bytes
                winner_slot[key] = (sl, res_bytes)
                slot_live_default[sl] += res_bytes

        total_pack_b = sum(slot_file_bytes.values())
        default_dead_b = sum(slot_dead_default.values())
        uncond_dead_b = sum(slot_uncond_dead.values())
        top_pairs = [
            {
                "overriddenSlot": osl,
                "overridingSlot": nsl,
                "supersededBytes": b,
                "overriddenSlotTotalFileBytes": slot_file_bytes[osl],
                "overriddenSlotRemainingLiveBytes": slot_live_default[osl],
            }
            for (osl, nsl), b in superseded_pairs.most_common(12)
        ]

        by_profile_summary[prof] = {
            "totalSelectionBytes": total_pack_b,
            "defaultPresetSupersededBytes": default_dead_b,
            "unconditionallySupersededBytes": uncond_dead_b,
            "unconditionallySupersededPct": round(100.0 * uncond_dead_b / max(1, total_pack_b), 2),
            "compactedColdInstallBytes": total_pack_b - uncond_dead_b,
            "unconditionallyDeadSlots": uncond_dead_slots,
            "unconditionallyDeadSlotFileBytes": sum(x["totalTripletBytes"] for x in uncond_dead_slots),
            "topSupersededSlotChains": top_pairs,
        }

    # Unique catalog-wide unconditionally dead bytes across all unique main archives in pack
    catalog_uncond_dead_by_main_sha = {
        h: sum(sum(ext) for k, ext in kmap.items() if k not in ever_live_keys_in_sha[h])
        for h, kmap in all_keys_in_sha.items()
    }

    return {
        "available": True,
        "selectionsChecked": selection_count,
        "resolvedMainHeaders": len(dir_cache),
        "totalMainHeaders": len(main_entries),
        "viaDeltaBaseHeaderCount": len(via_delta_base_shas),
        "catalogWideUnconditionallyDeadBytes": sum(catalog_uncond_dead_by_main_sha.values()),
        "byProfile": by_profile_summary,
    }


def analyze_cross_catalog_reuse(clones_cat: LoadedCatalog, empire_cat: LoadedCatalog) -> dict:
    """Quantifies exact shared blobs and Clones <-> Empire switch download savings across all 5 profiles."""
    c_all = {f["sha256"].lower(): int(f["size"]) for f in clones_cat.pack["files"] if int(f["size"]) > 0}
    e_all = {f["sha256"].lower(): int(f["size"]) for f in empire_cat.pack["files"] if int(f["size"]) > 0}
    shared_all = set(c_all) & set(e_all)

    by_profile = {}
    for prof in TEXTURE_PROFILES:
        c_sel = select_effective_files(clones_cat.pack, "clonedivers", prof, DEFAULT_ENEMY_PRESET_OPTS)
        e_sel = select_effective_files(empire_cat.pack, "empire", prof, DEFAULT_ENEMY_PRESET_OPTS)
        c_map = {f["sha256"].lower(): int(f["size"]) for f in c_sel if int(f["size"]) > 0}
        e_map = {f["sha256"].lower(): int(f["size"]) for f in e_sel if int(f["size"]) > 0}
        shared = set(c_map) & set(e_map)
        shared_bytes = sum(c_map[h] for h in shared)
        c_tot = sum(c_map.values())
        e_tot = sum(e_map.values())
        by_profile[prof] = {
            "clonesColdBytes": c_tot,
            "empireColdBytes": e_tot,
            "sharedBlobCount": len(shared),
            "sharedBytes": shared_bytes,
            "clonesToEmpireDownloadBytes": e_tot - shared_bytes,
            "empireToClonesDownloadBytes": c_tot - shared_bytes,
        }

    return {
        "catalogSharedBlobCount": len(shared_all),
        "catalogSharedBytes": sum(c_all[h] for h in shared_all),
        "byProfileDefaultPreset": by_profile,
    }


def run_full_audit(
    wt_root: Path = DEFAULT_WT_ROOT,
    blob_roots: Optional[Sequence[Path]] = None,
    *,
    clones_max_rev: Optional[int] = None,
    empire_max_rev: Optional[int] = None,
) -> dict:
    resources_dir = wt_root / "Clonedivers" / "Resources"
    if not resources_dir.is_dir():
        raise FileNotFoundError(f"Resources directory not found: {resources_dir}")

    clones_series, clones_unpublished = discover_revision_series(resources_dir, "hellforge-clones", 48, clones_max_rev)
    empire_series, empire_unpublished = discover_revision_series(resources_dir, "hellforge-empire", 66, empire_max_rev)
    if not clones_series or (clones_max_rev is not None and clones_series[-1].revision != clones_max_rev) or clones_series[-1].revision < 55:
        raise RuntimeError(f"Expected hellforge-clones-r{clones_max_rev or '55+'}.json in Resources.")
    if not empire_series or (empire_max_rev is not None and empire_series[-1].revision != empire_max_rev) or empire_series[-1].revision < 74:
        raise RuntimeError(f"Expected hellforge-empire-r{empire_max_rev or '74+'}.json in Resources.")

    sha_to_path = index_readonly_blobs(blob_roots) if blob_roots else {}

    clones_chains = analyze_manifest_duplicates_and_chains(clones_series, ("clonedivers", "commandos"))
    empire_chains = analyze_manifest_duplicates_and_chains(empire_series, ("empire",))

    clones_matrices = analyze_cold_and_upgrade_matrices(clones_series, ("clonedivers", "commandos"))
    empire_matrices = analyze_cold_and_upgrade_matrices(empire_series, ("empire",))

    cross_reuse = analyze_cross_catalog_reuse(clones_series[-1], empire_series[-1])

    clones_stingray = (
        analyze_stingray_superseded_overlays(clones_series[-1], ("clonedivers", "commandos"), sha_to_path)
        if sha_to_path
        else {"available": False, "reason": "No --blob-roots supplied (manifest-only mode)."}
    )
    empire_stingray = (
        analyze_stingray_superseded_overlays(empire_series[-1], ("empire",), sha_to_path)
        if sha_to_path
        else {"available": False, "reason": "No --blob-roots supplied (manifest-only mode)."}
    )

    return {
        "gameBuild": SUPPORTED_GAME_BUILD,
        "wtRoot": str(wt_root),
        "textureProfiles": list(TEXTURE_PROFILES),
        "enemyPresets": [name for name, _ in ENEMY_PRESETS],
        "clones": {
            "latestFile": clones_series[-1].path.name,
            "latestVersion": clones_series[-1].version,
            "latestManifestSha256": clones_series[-1].manifest_sha256,
            "revisionsAnalyzed": [c.revision for c in clones_series],
            "unpublishedInternalRevisions": clones_unpublished,
            "manifestChains": clones_chains,
            "matrices": clones_matrices,
            "stingrayOverlayCompaction": clones_stingray,
        },
        "empire": {
            "latestFile": empire_series[-1].path.name,
            "latestVersion": empire_series[-1].version,
            "latestManifestSha256": empire_series[-1].manifest_sha256,
            "revisionsAnalyzed": [c.revision for c in empire_series],
            "unpublishedInternalRevisions": empire_unpublished,
            "manifestChains": empire_chains,
            "matrices": empire_matrices,
            "stingrayOverlayCompaction": empire_stingray,
        },
        "crossCatalogReuse": cross_reuse,
    }


# ---------------------------------------------------------------------------
# Human-Readable Markdown / Console Summary Formatter
# ---------------------------------------------------------------------------


def _fmt_gb(num_bytes: int) -> str:
    return f"{num_bytes / 1_000_000_000:.3f} GB ({num_bytes:,} B)"


def _fmt_mb(num_bytes: int) -> str:
    return f"{num_bytes / 1_000_000:.2f} MB ({num_bytes:,} B)"


def format_markdown_report(report: dict) -> str:
    lines: List[str] = []
    c = report["clones"]
    e = report["empire"]

    c_rev = c["revisionsAnalyzed"][-1]
    e_rev = e["revisionsAnalyzed"][-1]
    lines.append("# Clonedivers v2.9.0 Pack & `CDELTA1` Compaction Audit")
    lines.append("")
    lines.append(f"- **Clones Catalog**: `{c['latestFile']}` (`{c['latestVersion']}`, sha256 `{c['latestManifestSha256']}`)")
    lines.append(f"  - Revisions in `r48..r{c_rev}`: `{c['revisionsAnalyzed']}` (internal staging `{c['unpublishedInternalRevisions']}` folded into `r54`)")
    lines.append(f"- **Empire Catalog**: `{e['latestFile']}` (`{e['latestVersion']}`, sha256 `{e['latestManifestSha256']}`)")
    lines.append(f"  - Revisions in `r66..r{e_rev}`: `{e['revisionsAnalyzed']}` (internal staging `{e['unpublishedInternalRevisions']}` folded into `r72`)")
    lines.append("")

    lines.append("## 1. Cold-Install Download Bytes Across All 5 Texture Profiles & Enemy Options")
    lines.append("")
    lines.append("| Mode | Profile | Default (`mixed-droids+mixed-covenant`) | Max (`full-droids+full-covenant`) | Min (`no-droids+no-covenant`) | Files (Default) |")
    lines.append("| --- | --- | --- | --- | --- | --- |")
    for cat_obj, mode_list in ((c, ("clonedivers", "commandos")), (e, ("empire",))):
        for mode in mode_list:
            for prof in TEXTURE_PROFILES:
                row_def = cat_obj["matrices"]["coldInstall"][mode][prof]["mixed-droids+mixed-covenant"]
                row_max = cat_obj["matrices"]["coldInstall"][mode][prof]["full-droids+full-covenant"]
                row_min = cat_obj["matrices"]["coldInstall"][mode][prof]["no-droids+no-covenant"]
                lines.append(
                    f"| `{mode}` | `{prof}` | {_fmt_gb(row_def['downloadBytes'])} | {_fmt_gb(row_max['downloadBytes'])} | {_fmt_gb(row_min['downloadBytes'])} | {row_def['fileCount']} |"
                )
    lines.append("")

    lines.append("## 2. Upgrade Download Bytes (`r48..r55` & `r66..r74`, Default Enemy Preset)")
    lines.append("")
    for title, cat_obj, mode in (
        ("Clones Sequential & Direct Skip-Upgrades (`clonedivers`)", c, "clonedivers"),
        ("Empire Sequential & Direct Skip-Upgrades (`empire`)", e, "empire"),
    ):
        lines.append(f"### {title}")
        lines.append("")
        lines.append("| Transition | `full` (Delta / Raw) | `lighter` (Delta / Raw) | `reduced1024` | `reduced512` | `potato256` |")
        lines.append("| --- | --- | --- | --- | --- | --- |")
        for step in cat_obj["matrices"]["upgrades"][mode]["sequentialSteps"]:
            dp = step["defaultEnemyPreset"]
            cells = [
                f"{dp[p]['effectiveDownloadBytes']/1e6:.2f} / {dp[p]['rawDownloadBytes']/1e6:.2f} MB"
                for p in TEXTURE_PROFILES
            ]
            lines.append(f"| `r{step['fromRevision']} -> r{step['toRevision']}` (step) | " + " | ".join(cells) + " |")
        for hop in cat_obj["matrices"]["upgrades"][mode]["directToLatest"]:
            dp = hop["defaultEnemyPreset"]
            cells = [
                f"{dp[p]['effectiveDownloadBytes']/1e6:.2f} / {dp[p]['rawDownloadBytes']/1e6:.2f} MB"
                for p in TEXTURE_PROFILES
            ]
            lines.append(f"| **`r{hop['fromRevision']} -> r{hop['toRevision']}` (direct)** | " + " | ".join(cells) + " |")
        lines.append("")

    lines.append("## 3. Duplicate Shards, Missing Skip-Deltas & Stingray Overlay Compaction Wins")
    lines.append("")
    cm = c["manifestChains"]
    em = e["manifestChains"]
    lines.append(
        f"- **Intra-catalog duplicate SHA-256 rows**: Clones `r{c_rev}` has `{cm['duplicateDigestCount']}` shared digests across `{cm['duplicateRowCount']}` rows (`{_fmt_mb(cm['redundantCatalogBytes'])}` redundant catalog bytes); Empire `r{e_rev}` has `{em['duplicateDigestCount']}` shared digests across `{em['duplicateRowCount']}` rows (`{_fmt_gb(em['redundantCatalogBytes'])}` redundant catalog bytes). Active intra-selection duplicates across all 135 `(mode, profile, enemy)` presets: **`0`**."
    )
    cr = report["crossCatalogReuse"]
    lines.append(
        f"- **Cross-catalog (`Clones r{c_rev}` <-> `Empire r{e_rev}`) shared blobs**: `{cr['catalogSharedBlobCount']}` shared SHA-256 digests (`{_fmt_gb(cr['catalogSharedBytes'])}` catalog-wide; `{_fmt_gb(cr['byProfileDefaultPreset']['full']['sharedBytes'])}` reused on `full`, `{_fmt_gb(cr['byProfileDefaultPreset']['lighter']['sharedBytes'])}` on `lighter`)."
    )
    lines.append(
        f"- **Missing historical `CDELTA1` skip-delta chains**: Clones `r{c_rev}` has `{len(cm['missingSkipDeltaChains'])}` modified rows without historical base coverage (`{_fmt_mb(cm['missingSkipDeltaUniqueTargetBytes'])}`); Empire `r{e_rev}` has `{len(em['missingSkipDeltaChains'])}` modified rows without historical skip-deltas (`{_fmt_gb(em['missingSkipDeltaUniqueTargetBytes'])}` unique target bytes)."
    )

    if c["stingrayOverlayCompaction"].get("available") and e["stingrayOverlayCompaction"].get("available"):
        cs = c["stingrayOverlayCompaction"]
        es = e["stingrayOverlayCompaction"]
        lines.append("")
        lines.append("### Stingray `0xF0000011` Unconditionally Superseded Resource Compaction (Verified Across All 135 Selections)")
        lines.append("")
        lines.append("| Pack | Profile | Current Cold Install | Unconditionally Dead Bytes | Compacted Cold Install | 100%-Dead Drop-Only Slots |")
        lines.append("| --- | --- | --- | --- | --- | --- |")
        for label, st in ((f"Clones `r{c_rev}`", cs), (f"Empire `r{e_rev}`", es)):
            for prof in TEXTURE_PROFILES:
                bp = st["byProfile"][prof]
                dead_slots = ", ".join(f"`patch_{s['slot']}`" for s in bp["unconditionallyDeadSlots"]) or "—"
                lines.append(
                    f"| {label} | `{prof}` | {_fmt_gb(bp['totalSelectionBytes'])} | **{_fmt_gb(bp['unconditionallySupersededBytes'])} ({bp['unconditionallySupersededPct']}%)** | {_fmt_gb(bp['compactedColdInstallBytes'])} | {dead_slots} ({_fmt_mb(bp['unconditionallyDeadSlotFileBytes'])}) |"
                )
    return "\n".join(lines) + "\n"


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Analyze Clonedivers r48..r55 & r66..r74 pack download matrices, shard chains, and CDELTA1 compaction wins."
    )
    parser.add_argument("--wt-root", type=Path, default=DEFAULT_WT_ROOT, help="Clonedivers repository root.")
    parser.add_argument("--blob-roots", type=Path, nargs="*", default=None, help="Optional read-only Stingray blob directories.")
    parser.add_argument("--auto-blobs", action="store_true", help="Auto-discover local read-only staging/cache blob directories if present.")
    parser.add_argument("--clones-max-rev", type=int, default=None, help="Optional max Clones revision (defaults to latest in Resources).")
    parser.add_argument("--empire-max-rev", type=int, default=None, help="Optional max Empire revision (defaults to latest in Resources).")
    parser.add_argument("--json-out", type=Path, default=None, help="Optional path to write full JSON report.")
    parser.add_argument("--markdown-out", type=Path, default=None, help="Optional path to write Markdown summary.")
    args = parser.parse_args(argv)

    blob_roots: Optional[List[Path]] = list(args.blob_roots) if args.blob_roots else None
    if args.auto_blobs:
        existing = [p for p in DEFAULT_SAFE_BLOB_ROOTS if p.is_dir()]
        blob_roots = (blob_roots or []) + existing

    report = run_full_audit(
        wt_root=args.wt_root,
        blob_roots=blob_roots,
        clones_max_rev=args.clones_max_rev,
        empire_max_rev=args.empire_max_rev,
    )
    md = format_markdown_report(report)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if args.markdown_out is not None:
        args.markdown_out.parent.mkdir(parents=True, exist_ok=True)
        args.markdown_out.write_text(md, encoding="utf-8")

    sys.stdout.write(md)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
