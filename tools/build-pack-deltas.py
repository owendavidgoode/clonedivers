#!/usr/bin/env python3
"""
CDELTA1 Content-Defined / Rolling-Anchor Binary Delta Builder & Verifier for Clonedivers Packs.

Produces streaming Brotli-compressed chunk-copy + literal-insert binary patches (CDELTA1)
between two appearance pack revisions or shard files, verifies exact byte-for-byte SHA-256
reconstruction before emitting any patch, and emits pinned GitHub release delta descriptors.

Wire format (CDELTA1):
  Uncompressed 96-byte header:
    [0..8)   magic       = b"CDELTA1\\x00"
    [8]      codec       = 1 (RFC 7932 Brotli stream)
    [9..12)  flags       = 0, 0, 0 (reserved; must be zero)
    [12..16) op_count    = uint32 LE
    [16..24) base_size   = int64 LE
    [24..32) target_size = int64 LE
    [32..64) base_sha256 = 32 raw bytes
    [64..96) target_sha256 = 32 raw bytes
  Brotli-compressed instruction stream (bytes 96..EOF), exactly op_count operations:
    0x01 COPY:   int64 LE base_offset, int32 LE length
    0x02 INSERT: int32 LE length, <length> literal bytes
"""

from __future__ import annotations

import argparse
import ctypes
import glob
import hashlib
import io
import json
import os
import re
import shutil
import struct
import sys
import tempfile
from pathlib import Path
from typing import Callable, Iterable, List, Optional, Tuple

CDELTA1_MAGIC = b"CDELTA1\x00"
CDELTA1_CODEC_BROTLI = 1
CDELTA1_HEADER_STRUCT = struct.Struct("<8sB3sIqq32s32s")
OP_COPY = 0x01
OP_INSERT = 0x02
OP_COPY_STRUCT = struct.Struct("<Bqi")
OP_INSERT_STRUCT = struct.Struct("<Bi")

MAX_SHARD_BYTES = 4 * 1024 * 1024 * 1024
MAX_DELTA_OPERATIONS = 4 * 1024 * 1024
PINNED_RELEASE_PREFIX = "https://github.com/owendavidgoode/clonedivers/releases/download/"

# Two complementary C-regex content-defined sync markers:
# 1. High-entropy 12-bit sync marker (~1 hit per 4096 bytes on BC7/compressed GPU data)
# 2. Structured zero-run transition marker (for Stingray headers / padded tables)
_CDC_SYNC_RE = re.compile(b"(?:\xa7[\x00-\x0f]|\x00\x00\x00[^\x00])")


class _BrotliCodec:
    """Zero-dependency RFC 7932 Brotli compressor/decompressor backed by brotli module or .NET runtime lib."""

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
                "Could not locate RFC 7932 Brotli library (checked Python brotli/brotlicffi and .NET System.IO.Compression.Native)."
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

        seen = set()
        for root in search_roots:
            if not root or not os.path.isdir(root) or root in seen:
                continue
            seen.add(root)
            found = sorted(glob.glob(os.path.join(root, "**", lib_pattern), recursive=True), reverse=True)
            candidates.extend(found)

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
            # BROTLI_PARAM_QUALITY = 1, BROTLI_PARAM_LGWIN = 2
            lib.BrotliEncoderSetParameter(state, 1, quality)
            lib.BrotliEncoderSetParameter(state, 2, 22)

            in_buf = ctypes.create_string_buffer(payload, len(payload))
            avail_in = ctypes.c_size_t(len(payload))
            next_in = ctypes.c_void_p(ctypes.addressof(in_buf))

            chunk_cap = 262144
            out_chunk = ctypes.create_string_buffer(chunk_cap)
            chunks: List[bytes] = []
            total_out = ctypes.c_size_t(0)
            # BROTLI_OPERATION_FINISH = 2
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
                raise ValueError(f"Decompressed CDELTA1 payload exceeds maximum budget ({max_output_bytes} bytes).")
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
                # Result: 0=ERROR, 1=SUCCESS, 2=NEEDS_MORE_INPUT, 3=NEEDS_MORE_OUTPUT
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


def _validate_pinned_url(url: str) -> None:
    if not url.startswith(PINNED_RELEASE_PREFIX) or any(ch in url for ch in ("?", "#", "@", "\\", "|", "\r", "\n", "\0")):
        raise ValueError(f"Unpinned delta release URL: {url}")
    rest = url[len(PINNED_RELEASE_PREFIX) :]
    parts = rest.split("/")
    if len(parts) != 2 or not parts[0] or not parts[1] or ".." in parts:
        raise ValueError(f"Malformed delta release asset path: {url}")


def _extend_forward(base_mv: memoryview, target_mv: memoryview, b_pos: int, t_pos: int, b_end: int, t_end: int) -> int:
    max_len = min(b_end - b_pos, t_end - t_pos)
    matched = 0
    step = 65536
    while matched + step <= max_len and base_mv[b_pos + matched : b_pos + matched + step] == target_mv[t_pos + matched : t_pos + matched + step]:
        matched += step
    for sub in (4096, 256, 16):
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
    """
    Computes (op, offset_or_target_start, length) instructions reconstructing target_bytes from base_bytes.
    Combines fixed-stride anchors with C-regex content-defined chunking (CDC) sync markers so arbitrary
    insertions/deletions/offset shifts inside multi-hundred-MB Stingray GPU shards resynchronize cleanly.
    """
    b_len = len(base_bytes)
    t_len = len(target_bytes)
    if t_len == 0:
        return []
    if b_len < anchor_len or t_len < anchor_len:
        return [(OP_INSERT, 0, t_len)]

    if base_bytes == target_bytes:
        return self_chunks_copy(0, t_len)

    stride = max(512, block_size)
    # Index up to 262,144 anchors across base (both fixed stride and CDC sync boundaries)
    if b_len // stride > 131072:
        stride = max(stride, b_len // 131072)

    anchors: dict[bytes, int] = {}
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

    # Pre-collect CDC candidate positions in target in C speed
    target_cdc = [m.start() for m in _CDC_SYNC_RE.finditer(target_bytes) if m.start() + anchor_len <= t_len]
    cdc_idx = 0
    n_cdc = len(target_cdc)

    ops: List[Tuple[int, int, int]] = []
    emit_from = 0
    t_pos = 0
    probe_step = max(256, stride // 2)

    while t_pos + anchor_len <= t_len:
        # Pick the earliest candidate probe at or after t_pos (fixed probe vs next CDC sync marker)
        while cdc_idx < n_cdc and target_cdc[cdc_idx] < t_pos:
            cdc_idx += 1

        candidates = [t_pos]
        next_fixed = t_pos + probe_step
        if cdc_idx < n_cdc and target_cdc[cdc_idx] < next_fixed:
            if target_cdc[cdc_idx] != t_pos:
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
                    ops.extend(self_chunks_insert(emit_from, t_start - emit_from))
                ops.extend(self_chunks_copy(b_start, fwd))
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
        ops.extend(self_chunks_insert(emit_from, t_len - emit_from))

    return ops


MAX_OP_CHUNK = (1 << 30)  # 1 GiB per single int32 length instruction


def self_chunks_copy(offset: int, length: int) -> List[Tuple[int, int, int]]:
    out: List[Tuple[int, int, int]] = []
    pos = offset
    rem = length
    while rem > 0:
        take = min(rem, MAX_OP_CHUNK)
        out.append((OP_COPY, pos, take))
        pos += take
        rem -= take
    return out


def self_chunks_insert(target_offset: int, length: int) -> List[Tuple[int, int, int]]:
    out: List[Tuple[int, int, int]] = []
    pos = target_offset
    rem = length
    while rem > 0:
        take = min(rem, MAX_OP_CHUNK)
        out.append((OP_INSERT, pos, take))
        pos += take
        rem -= take
    return out


def encode_cdelta1(base_bytes: bytes, target_bytes: bytes, block_size: int = 4096, brotli_quality: int = 5) -> bytes:
    b_len = len(base_bytes)
    t_len = len(target_bytes)
    if b_len > MAX_SHARD_BYTES or t_len > MAX_SHARD_BYTES:
        raise ValueError("Shard exceeds 4 GiB CDELTA1 limit.")

    base_sha = hashlib.sha256(base_bytes).digest()
    target_sha = hashlib.sha256(target_bytes).digest()
    ops = compute_delta_ops(base_bytes, target_bytes, block_size=block_size)
    if len(ops) > MAX_DELTA_OPERATIONS:
        raise ValueError(f"Delta operation count {len(ops)} exceeds safety cap {MAX_DELTA_OPERATIONS}.")

    raw_stream = io.BytesIO()
    for op, pos, length in ops:
        if op == OP_COPY:
            raw_stream.write(OP_COPY_STRUCT.pack(OP_COPY, pos, length))
        elif op == OP_INSERT:
            raw_stream.write(OP_INSERT_STRUCT.pack(OP_INSERT, length))
            raw_stream.write(target_bytes[pos : pos + length])
        else:
            raise ValueError(f"Unknown internal op: {op}")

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

    # Mandatory byte-for-byte SHA-256 reconstruction check before returning any patch!
    reconstructed = apply_cdelta1_bytes(base_bytes, patch)
    if len(reconstructed) != t_len or hashlib.sha256(reconstructed).digest() != target_sha:
        raise RuntimeError("CDELTA1 self-verification failed: reconstructed digest mismatch.")
    return patch


def apply_cdelta1_bytes(base_bytes: bytes, patch_bytes: bytes) -> bytes:
    if len(patch_bytes) < CDELTA1_HEADER_STRUCT.size:
        raise ValueError("Truncated CDELTA1 header.")
    magic, codec, flags, op_count, base_size, target_size, base_sha, target_sha = CDELTA1_HEADER_STRUCT.unpack_from(patch_bytes, 0)
    if magic != CDELTA1_MAGIC:
        raise ValueError("Invalid CDELTA1 magic.")
    if codec != CDELTA1_CODEC_BROTLI:
        raise ValueError(f"Unsupported CDELTA1 codec: {codec}")
    if flags != b"\x00\x00\x00":
        raise ValueError("Unsupported non-zero CDELTA1 header flags.")
    if base_size < 0 or target_size < 0 or base_size > MAX_SHARD_BYTES or target_size > MAX_SHARD_BYTES:
        raise ValueError("CDELTA1 size out of bounds.")
    if op_count > MAX_DELTA_OPERATIONS or (target_size == 0 and op_count != 0):
        raise ValueError("Invalid CDELTA1 operation count.")
    if len(base_bytes) != base_size or hashlib.sha256(base_bytes).digest() != base_sha:
        raise ValueError("Base file size or SHA-256 does not match CDELTA1 header.")

    # Decompressed instruction budget cannot exceed target_size + 13 bytes per instruction
    max_decompressed = target_size + op_count * 13
    body = _get_codec().decompress_bounded(patch_bytes[CDELTA1_HEADER_STRUCT.size :], max_decompressed)

    out = io.BytesIO()
    hasher = hashlib.sha256()
    pos = 0
    body_len = len(body)
    written = 0

    for _ in range(op_count):
        if pos >= body_len:
            raise ValueError("Unexpected EOF reading CDELTA1 instruction opcode.")
        opcode = body[pos]
        if opcode == OP_COPY:
            if pos + OP_COPY_STRUCT.size > body_len:
                raise ValueError("Truncated CDELTA1 COPY instruction.")
            _, copy_off, copy_len = OP_COPY_STRUCT.unpack_from(body, pos)
            pos += OP_COPY_STRUCT.size
            if copy_off < 0 or copy_len <= 0 or copy_off > base_size - copy_len:
                raise ValueError("CDELTA1 COPY range out of base bounds.")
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


def _resolve_asset(directory: Path, name: str, sha256_hex: str) -> Optional[Path]:
    by_sha = directory / sha256_hex.lower()
    if by_sha.is_file() and not by_sha.is_symlink():
        return by_sha
    by_name = directory / name
    if by_name.is_file() and not by_name.is_symlink():
        return by_name
    return None


def build_manifest_deltas(
    base_manifest_path: Path,
    target_manifest_path: Path,
    assets_dir: Path,
    base_assets_dir: Path,
    output_dir: Path,
    release_tag: str,
    output_manifest_path: Optional[Path] = None,
    max_ratio: float = 0.80,
    block_size: int = 4096,
) -> dict:
    if not release_tag or "/" in release_tag or ".." in release_tag:
        raise ValueError(f"Invalid GitHub release tag: {release_tag}")

    base_doc = json.loads(base_manifest_path.read_text(encoding="utf-8"))
    target_doc = json.loads(target_manifest_path.read_text(encoding="utf-8"))
    base_files = base_doc.get("pack", base_doc).get("files", [])
    target_files = target_doc.get("pack", target_doc).get("files", [])

    # Map base files by exact name for matching shards that changed content across revisions
    base_by_name: dict[str, List[dict]] = {}
    for entry in base_files:
        name = entry.get("name") or ""
        sha = (entry.get("sha256") or "").lower()
        size = int(entry.get("size") or 0)
        if name and size > 0 and len(sha) == 64:
            base_by_name.setdefault(name.lower(), []).append(entry)

    output_dir.mkdir(parents=True, exist_ok=True)
    generated = 0
    saved_bytes = 0

    for t_entry in target_files:
        t_name = t_entry.get("name") or ""
        t_sha = (t_entry.get("sha256") or "").lower()
        t_size = int(t_entry.get("size") or 0)
        if not t_name or t_size <= 0:
            continue
        candidates = base_by_name.get(t_name.lower(), [])
        if not candidates:
            continue
        t_path = _resolve_asset(assets_dir, t_name, t_sha)
        if t_path is None:
            continue
        t_bytes = t_path.read_bytes()
        if len(t_bytes) != t_size or hashlib.sha256(t_bytes).hexdigest() != t_sha:
            raise ValueError(f"Target asset {t_path} failed size/SHA-256 verification.")

        deltas: List[dict] = list(t_entry.get("deltas") or [])
        seen_bases = {d.get("baseSha256", "").lower() for d in deltas}

        for b_entry in candidates:
            b_sha = (b_entry.get("sha256") or "").lower()
            b_size = int(b_entry.get("size") or 0)
            if not b_sha or b_sha == t_sha or b_sha in seen_bases:
                continue
            b_path = _resolve_asset(base_assets_dir, b_entry.get("name", ""), b_sha)
            if b_path is None:
                continue
            b_bytes = b_path.read_bytes()
            if len(b_bytes) != b_size or hashlib.sha256(b_bytes).hexdigest() != b_sha:
                raise ValueError(f"Base asset {b_path} failed size/SHA-256 verification.")

            patch_bytes = encode_cdelta1(b_bytes, t_bytes, block_size=block_size)
            if len(patch_bytes) >= int(t_size * max_ratio):
                continue

            patch_sha = hashlib.sha256(patch_bytes).hexdigest()
            patch_name = f"{patch_sha}.cdelta"
            patch_url = f"{PINNED_RELEASE_PREFIX}{release_tag}/{patch_name}"
            _validate_pinned_url(patch_url)

            out_patch = output_dir / patch_name
            out_patch.write_bytes(patch_bytes)

            deltas.append(
                {
                    "baseSha256": b_sha,
                    "baseSize": b_size,
                    "url": patch_url,
                    "size": len(patch_bytes),
                    "sha256": patch_sha,
                }
            )
            seen_bases.add(b_sha)
            generated += 1
            saved_bytes += t_size - len(patch_bytes)

        if deltas:
            t_entry["deltas"] = deltas

    if output_manifest_path is not None:
        output_manifest_path.write_text(json.dumps(target_doc, indent=2) + "\n", encoding="utf-8")

    return {"generated": generated, "savedBytes": saved_bytes}


def run_self_tests() -> None:
    # 1. Shifted high-entropy 2 MiB GPU shard -> small 2 KiB edit in middle (>= 50x compression!)
    rng_blocks = [hashlib.sha512(f"clonedivers-bc7-block-{i}".encode()).digest() for i in range(32768)]
    base_shard = b"".join(rng_blocks)  # 2,097,152 bytes (2 MiB high-entropy)
    inserted_edit = hashlib.sha512(b"updated-imperial-visor-mip").digest() * 16  # 1,024 bytes (shifts second 1 MiB!)
    target_shard = base_shard[:1048576] + inserted_edit + base_shard[1049088:]

    patch = encode_cdelta1(base_shard, target_shard)
    ratio = len(target_shard) / max(1, len(patch))
    assert ratio > 100.0, f"Expected >100x delta compression on shifted 2 MiB shard, got {ratio:.1f}x ({len(patch)} B)"
    reconstructed = apply_cdelta1_bytes(base_shard, patch)
    assert reconstructed == target_shard, "Reconstructed shifted shard did not match byte-for-byte"

    # 2. Tamper / corruption / trailing-byte / wrong-base rejections
    tampered_magic = b"BADMAGIC" + patch[8:]
    for label, bad_patch, bad_base in [
        ("bad magic", tampered_magic, base_shard),
        ("bad codec", patch[:8] + b"\x02" + patch[9:], base_shard),
        ("non-zero flags", patch[:9] + b"\x01\x00\x00" + patch[12:], base_shard),
        ("wrong base", patch, b"wrong" + base_shard[5:]),
        ("tampered target hash", patch[:64] + (b"\xff" * 32) + patch[96:], base_shard),
        ("corrupt brotli tail", patch[:-4] + bytes([patch[-4] ^ 0xFF, patch[-3] ^ 0xFF, patch[-2], patch[-1]]), base_shard),
    ]:
        failed = False
        try:
            apply_cdelta1_bytes(bad_base, bad_patch)
        except ValueError:
            failed = True
        assert failed, f"Expected ValueError for {label}"

    # 3. Manifest-to-manifest pipeline test
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        base_dir = tmp_dir / "base"
        target_dir = tmp_dir / "target"
        out_dir = tmp_dir / "deltas"
        base_dir.mkdir()
        target_dir.mkdir()

        b_sha = hashlib.sha256(base_shard).hexdigest()
        t_sha = hashlib.sha256(target_shard).hexdigest()
        (base_dir / b_sha).write_bytes(base_shard)
        (target_dir / t_sha).write_bytes(target_shard)

        b_manifest = tmp_dir / "r72.json"
        t_manifest = tmp_dir / "r73.json"
        out_manifest = tmp_dir / "r73-with-deltas.json"
        b_manifest.write_text(
            json.dumps(
                {
                    "format": 3,
                    "pack": {
                        "version": "2026.12.20-r72",
                        "files": [
                            {
                                "name": "9ba626afa44a3aa3.patch_0.gpu_resources",
                                "size": len(base_shard),
                                "sha256": b_sha,
                                "url": f"{PINNED_RELEASE_PREFIX}pack-r72/{b_sha}",
                            }
                        ],
                    },
                }
            ),
            encoding="utf-8",
        )
        t_manifest.write_text(
            json.dumps(
                {
                    "format": 3,
                    "pack": {
                        "version": "2026.12.25-r73",
                        "files": [
                            {
                                "name": "9ba626afa44a3aa3.patch_0.gpu_resources",
                                "size": len(target_shard),
                                "sha256": t_sha,
                                "url": f"{PINNED_RELEASE_PREFIX}pack-r73/{t_sha}",
                            }
                        ],
                    },
                }
            ),
            encoding="utf-8",
        )
        stats = build_manifest_deltas(
            b_manifest,
            t_manifest,
            target_dir,
            base_dir,
            out_dir,
            "pack-2026.12.25-r73-deltas",
            out_manifest,
        )
        assert stats["generated"] == 1
        emitted = json.loads(out_manifest.read_text(encoding="utf-8"))
        delta_desc = emitted["pack"]["files"][0]["deltas"][0]
        assert delta_desc["baseSha256"] == b_sha
        assert delta_desc["baseSize"] == len(base_shard)
        assert delta_desc["url"].startswith(f"{PINNED_RELEASE_PREFIX}pack-2026.12.25-r73-deltas/")
        patch_disk = (out_dir / f"{delta_desc['sha256']}.cdelta").read_bytes()
        assert len(patch_disk) == delta_desc["size"]
        assert apply_cdelta1_bytes(base_shard, patch_disk) == target_shard

    print(f"PASS: build-pack-deltas.py self-tests passed (2 MiB shifted shard delta = {len(patch)} B, {ratio:.1f}x smaller)")


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Build or verify CDELTA1 binary delta patches for Clonedivers packs.")
    parser.add_argument("--self-test", action="store_true", help="Run built-in CDELTA1 encoder/decoder self-tests.")
    parser.add_argument("--verify", action="store_true", help="Verify/reconstruct target from --base-file and --delta-file.")
    parser.add_argument("--base-file", type=Path, help="Base shard file path.")
    parser.add_argument("--target-file", type=Path, help="Target shard file path (or output/expected path with --verify).")
    parser.add_argument("--delta-file", type=Path, help="Input CDELTA1 patch path for --verify.")
    parser.add_argument("--output", type=Path, help="Output CDELTA1 patch file path for single-file pair mode.")
    parser.add_argument("--base-manifest", type=Path, help="Previous pack manifest JSON path.")
    parser.add_argument("--target-manifest", type=Path, help="New pack manifest JSON path.")
    parser.add_argument("--assets-dir", type=Path, help="Directory containing target pack shard assets.")
    parser.add_argument("--base-assets-dir", type=Path, help="Directory containing base pack shard assets (defaults to --assets-dir).")
    parser.add_argument("--output-dir", type=Path, help="Output directory for content-addressed .cdelta patches.")
    parser.add_argument("--release-tag", type=str, help="GitHub release tag for pinned delta asset URLs.")
    parser.add_argument("--output-manifest", type=Path, help="Optional path to write updated target manifest JSON with deltas.")
    parser.add_argument("--max-ratio", type=float, default=0.80, help="Maximum delta/target size ratio to emit (default: 0.80).")
    parser.add_argument("--block-size", type=int, default=4096, help="Anchor block size in bytes (default: 4096).")
    args = parser.parse_args(argv)

    if args.self_test:
        run_self_tests()
        return 0

    if args.verify:
        if not args.base_file or not args.delta_file:
            parser.error("--verify requires --base-file and --delta-file.")
        reconstructed = apply_cdelta1_bytes(args.base_file.read_bytes(), args.delta_file.read_bytes())
        sha = hashlib.sha256(reconstructed).hexdigest()
        if args.target_file and args.target_file.is_file():
            expected = args.target_file.read_bytes()
            if reconstructed != expected:
                raise RuntimeError("Reconstructed file did not match expected --target-file.")
        elif args.target_file:
            args.target_file.write_bytes(reconstructed)
        print(f"VERIFIED CDELTA1: {len(reconstructed)} bytes, sha256={sha}")
        return 0

    if args.base_file and args.target_file and args.output:
        base_b = args.base_file.read_bytes()
        target_b = args.target_file.read_bytes()
        patch = encode_cdelta1(base_b, target_b, block_size=args.block_size)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(patch)
        patch_sha = hashlib.sha256(patch).hexdigest()
        print(f"BUILT CDELTA1: {len(patch)} bytes (from {len(target_b)} B target), sha256={patch_sha}")
        return 0

    if args.base_manifest and args.target_manifest and args.assets_dir and args.output_dir and args.release_tag:
        base_assets = args.base_assets_dir or args.assets_dir
        stats = build_manifest_deltas(
            args.base_manifest,
            args.target_manifest,
            args.assets_dir,
            base_assets,
            args.output_dir,
            args.release_tag,
            args.output_manifest,
            max_ratio=args.max_ratio,
            block_size=args.block_size,
        )
        print(f"BUILT {stats['generated']} CDELTA1 pack patches (saved {stats['savedBytes']:,} download bytes)")
        return 0

    parser.error("Specify --self-test, --verify, single-file (--base-file/--target-file/--output), or manifest mode.")
    return 2


if __name__ == "__main__":
    sys.exit(main())
