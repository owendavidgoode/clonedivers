#!/usr/bin/env python3
"""Zero-dependency pre-publish and post-publish release readback verifier for Clonedivers (default --version 2.9.0).

Default mode (`post-publish`) verifies in one command right after release publication:
  1. All 7 public GitHub Release assets across `v<version>` (3 Windows assets) and `linux-v<version>`
     (4 Linux assets): non-draft release status, API digests, full-stream anonymous HTTPS
     downloads, exact byte counts, exact SHA-256 digests, internal `SHA256SUMS` consistency,
     and the detached ECDSA P-256 signature on `clonedivers-forge-channel.json`.
  2. All 3 live `origin/main` feeds (`manifest.json`, `manifest-v3.json`,
     `manifest-v3-current.json`) via both the GitHub Contents API and cache-busted
     `raw.githubusercontent.com`: duplicate-key-free JSON, `app` version/channel/URL/size/sha256,
     pure-Python NIST P-256 (`secp256r1`) ECDSA IEEE-P1363 signature verification against the
     production Clonedivers SPKI public key, zero `hf-mod.com` URLs, and non-`app` raw byte
     preservation against baseline feeds when `--wt-root` is provided.

Additional modes:
  - `--pre-publish`: Performs full-stream anonymous HTTPS readback of all published backing
    gameplay + appearance pack assets in `Clonedivers/Resources` (including 96-byte `CDELTA1\\0`
    headers on all `.cdelta` patches) and audits staged CI packages + pre-signed feeds read-only.
  - `--dry-run`: Fast offline verification of release expectations, `SHA256SUMS`,
    and pure-Python ECDSA P-256 signatures against local staged CI and feed directories.
"""
from __future__ import annotations

import argparse
import base64
import binascii
import concurrent.futures
import datetime as dt
import hashlib
import io
import json
import os
import re
import struct
import sys
import tarfile
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path
from typing import Any, Callable

REPO_SLUG = "owendavidgoode/clonedivers"
DEFAULT_VERSION = "2.9.0"
ExpectedVersion = DEFAULT_VERSION
EXPECTED_VERSION = DEFAULT_VERSION
EXPECTED_PREVIOUS_VERSION = "2.8.0"
EXPECTED_GAME_BUILD = "25480438"

PRODUCTION_PUBLIC_KEY_SPKI_B64 = (
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEWawN8GbKwKWtHL0bC35cQTFsSsFp"
    "T2hiNV4Cc7zsvGGB30lnCAd+Y6v+GJalEoyjx96NeTE6Voo1WvlOmnjKsg=="
)
P256_SPKI_PREFIX = bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d03010703420004")

# NIST P-256 (secp256r1 / prime256v1, OID 1.2.840.10045.3.1.7) domain parameters.
P256_P = 0xFFFFFFFF00000001000000000000000000000000FFFFFFFFFFFFFFFFFFFFFFFF
P256_A = P256_P - 3
P256_B = 0x5AC635D8AA3A93E7B3EBBD55769886BC651D06B0CC53B0F63BCE3C3E27D2604B
P256_N = 0xFFFFFFFF00000000FFFFFFFFFFFFFFFFBCE6FAADA7179E84F3B9CAC2FC632551
P256_G = (
    0x6B17D1F2E12C4247F8BCE6E563A440F277037D812DEB33A0F4A13945D898C296,
    0x4FE342E2FE1A7F9B8EE7EB4A7C0F9E162BCE33576B315ECECBB6406837BF51F5,
)

CDELTA1_MAGIC = b"CDELTA1\x00"
CDELTA1_HEADER_SIZE = 96
CDELTA1_CODEC_BROTLI = 1
CDELTA1_MAX_OPS = 4 * 1024 * 1024
CDELTA1_MAX_SHARD_BYTES = 4 * 1024 * 1024 * 1024

FEEDS: tuple[str, ...] = ("manifest.json", "manifest-v3.json", "manifest-v3-current.json")

# Pinned v2.8.0 & linux-v2.8.0 public release assets (7 total) from qualified CI run 52008460198.
PINNED_RELEASE_ASSETS: dict[str, list[dict[str, Any]]] = {
    "v2.8.0": [
        {
            "name": "Clonedivers.exe",
            "size": 76872174,
            "sha256": "f2381d63e705d14818e3af5c4aa8fec34eae6f783ebbdf030851f07d35cb9220",
            "kind": "win-exe",
        },
        {
            "name": "Clonedivers-windows-2.8.0.zip",
            "size": 71448601,
            "sha256": "632ee0d6a78cb6c5cf41e317a899b47a6f5b3ce751c0f121983b1211230d149f",
            "kind": "win-zip",
        },
        {
            "name": "SHA256SUMS",
            "size": 180,
            "sha256": "c8b4b94790f20fa01a7dc5ac2277a443dd51084d23c51cdbb673d4d62d27a3e6",
            "kind": "sha256sums",
            "expectedRows": {
                "Clonedivers.exe": "f2381d63e705d14818e3af5c4aa8fec34eae6f783ebbdf030851f07d35cb9220",
                "Clonedivers-windows-2.8.0.zip": "632ee0d6a78cb6c5cf41e317a899b47a6f5b3ce751c0f121983b1211230d149f",
            },
        },
    ],
    "linux-v2.8.0": [
        {
            "name": "Clonedivers-linux-x64.tar.gz",
            "size": 67893654,
            "sha256": "acdbaf7ad0e9439e3d25ccd30b612eb39fe50c0a12ba0900e258dd281f0ca7bb",
            "kind": "linux-tar",
        },
        {
            "name": "Clonedivers-linux-x64.deb",
            "size": 61655260,
            "sha256": "ba8ecb477122ef93b7a794e19d6cdda6a82d37fcb4c9da6b6d0562ccb79a2ba8",
            "kind": "linux-deb",
        },
        {
            "name": "clonedivers-forge-channel.json",
            "size": 624,
            "sha256": "4a7cf27d94359e037ed059dbe802da10541e38c8bc6db07ce93804d778b87212",
            "kind": "forge-channel",
        },
        {
            "name": "SHA256SUMS",
            "size": 284,
            "sha256": "05bca630ef367566ad9bb980787965ab6072142a220cba6e08e1b593993f88de",
            "kind": "sha256sums",
            "expectedRows": {
                "Clonedivers-linux-x64.tar.gz": "acdbaf7ad0e9439e3d25ccd30b612eb39fe50c0a12ba0900e258dd281f0ca7bb",
                "Clonedivers-linux-x64.deb": "ba8ecb477122ef93b7a794e19d6cdda6a82d37fcb4c9da6b6d0562ccb79a2ba8",
                "clonedivers-forge-channel.json": "4a7cf27d94359e037ed059dbe802da10541e38c8bc6db07ce93804d778b87212",
            },
        },
    ],
}

PINNED_WIN_APP = {
    "channel": "forge",
    "version": "2.8.0",
    "url": "https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/Clonedivers.exe",
    "size": 76872174,
    "sha256": "f2381d63e705d14818e3af5c4aa8fec34eae6f783ebbdf030851f07d35cb9220",
}

PINNED_LINUX_TAR = {
    "channel": "forge",
    "version": "2.8.0",
    "architecture": "x64",
    "tag": "linux-v2.8.0",
    "url": "https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.8.0/Clonedivers-linux-x64.tar.gz",
    "size": 67893654,
    "sha256": "acdbaf7ad0e9439e3d25ccd30b612eb39fe50c0a12ba0900e258dd281f0ca7bb",
}

DEFAULT_WT_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_STAGING_CI = Path(r"C:\Users\goode\Clonedivers-QA\v29-staging\ci")
DEFAULT_STAGING_FEEDS = Path(r"C:\Users\goode\Clonedivers-QA\v29-staging\feeds-v290")
V280_STAGING_CI = Path(r"C:\Users\goode\Clonedivers-QA\v28-staging\ci-52008460198")
V280_STAGING_FEEDS = Path(r"C:\Users\goode\Clonedivers-QA\v28-staging\feeds-v280")
_DEFAULT_PINNED_ASSETS_REF = PINNED_RELEASE_ASSETS

USER_AGENT = "Clonedivers-ReleaseReadbackVerifier/2.9.0 (+https://github.com/owendavidgoode/clonedivers)"
STREAM_CHUNK_BYTES = 256 * 1024


def infer_previous_version(version: str) -> str:
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", version.strip())
    if not m:
        raise ValueError(f"Invalid semantic version: {version!r}")
    maj, minor, patch = int(m.group(1)), int(m.group(2)), int(m.group(3))
    if patch > 0:
        return f"{maj}.{minor}.{patch - 1}"
    if minor > 0:
        return f"{maj}.{minor - 1}.0"
    return f"{max(0, maj - 1)}.0.0"


def _sha_and_size_file(path: Path) -> tuple[int, str]:
    with path.open("rb") as fh:
        digest = hashlib.file_digest(fh, "sha256").hexdigest()
    return path.stat().st_size, digest


def build_version_profile(
    version: str = DEFAULT_VERSION,
    *,
    repo_slug: str = REPO_SLUG,
    previous_version: str | None = None,
    staging_ci: Path | None = None,
    expected_exe_size: int | None = None,
    expected_exe_sha256: str | None = None,
    expected_zip_size: int | None = None,
    expected_zip_sha256: str | None = None,
    expected_tar_size: int | None = None,
    expected_tar_sha256: str | None = None,
    expected_deb_size: int | None = None,
    expected_deb_sha256: str | None = None,
) -> dict[str, Any]:
    ver = version.strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", ver):
        raise ValueError(f"Version must be X.Y.Z, got {version!r}")
    prev = previous_version.strip() if previous_version else infer_previous_version(ver)
    win_tag = f"v{ver}"
    linux_tag = f"linux-v{ver}"
    win_zip_name = f"Clonedivers-windows-{ver}.zip"

    has_overrides = any(
        x is not None
        for x in (
            expected_exe_size,
            expected_exe_sha256,
            expected_zip_size,
            expected_zip_sha256,
            expected_tar_size,
            expected_tar_sha256,
            expected_deb_size,
            expected_deb_sha256,
        )
    )

    if win_tag in PINNED_RELEASE_ASSETS and linux_tag in PINNED_RELEASE_ASSETS and not has_overrides and (
        staging_ci is None or not staging_ci.is_dir() or ver == "2.8.0"
    ):
        win_assets = [dict(a) for a in PINNED_RELEASE_ASSETS[win_tag]]
        lin_assets = [dict(a) for a in PINNED_RELEASE_ASSETS[linux_tag]]
        exe_entry = next(a for a in win_assets if a["kind"] == "win-exe")
        tar_entry = next(a for a in lin_assets if a["kind"] == "linux-tar")
        return {
            "version": ver,
            "previousVersion": prev,
            "winTag": win_tag,
            "linuxTag": linux_tag,
            "releaseAssets": {win_tag: win_assets, linux_tag: lin_assets},
            "winApp": {
                "channel": "forge",
                "version": ver,
                "url": f"https://github.com/{repo_slug}/releases/download/{win_tag}/Clonedivers.exe",
                "size": exe_entry["size"],
                "sha256": exe_entry["sha256"],
            },
            "linuxTar": {
                "channel": "forge",
                "version": ver,
                "architecture": "x64",
                "tag": linux_tag,
                "url": f"https://github.com/{repo_slug}/releases/download/{linux_tag}/Clonedivers-linux-x64.tar.gz",
                "size": tar_entry["size"],
                "sha256": tar_entry["sha256"],
            },
        }

    # Populate from local staging_ci if present, then apply explicit CLI overrides
    exe_sz, exe_sha = expected_exe_size, (expected_exe_sha256.lower() if expected_exe_sha256 else None)
    zip_sz, zip_sha = expected_zip_size, (expected_zip_sha256.lower() if expected_zip_sha256 else None)
    wsum_sz, wsum_sha, wsum_rows = None, None, None
    tar_sz, tar_sha = expected_tar_size, (expected_tar_sha256.lower() if expected_tar_sha256 else None)
    deb_sz, deb_sha = expected_deb_size, (expected_deb_sha256.lower() if expected_deb_sha256 else None)
    ch_sz, ch_sha = None, None
    lsum_sz, lsum_sha, lsum_rows = None, None, None

    if staging_ci is not None and staging_ci.is_dir():
        w_dir = staging_ci / "win"
        l_dir = staging_ci / "linux"
        if exe_sz is None and (w_dir / "Clonedivers.exe").is_file():
            exe_sz, exe_sha = _sha_and_size_file(w_dir / "Clonedivers.exe")
        if zip_sz is None and (w_dir / win_zip_name).is_file():
            zip_sz, zip_sha = _sha_and_size_file(w_dir / win_zip_name)
        if (w_dir / "SHA256SUMS").is_file():
            wsum_sz, wsum_sha = _sha_and_size_file(w_dir / "SHA256SUMS")
            if exe_sha and zip_sha:
                wsum_rows = {"Clonedivers.exe": exe_sha, win_zip_name: zip_sha}
        if tar_sz is None and (l_dir / "Clonedivers-linux-x64.tar.gz").is_file():
            tar_sz, tar_sha = _sha_and_size_file(l_dir / "Clonedivers-linux-x64.tar.gz")
        if deb_sz is None and (l_dir / "Clonedivers-linux-x64.deb").is_file():
            deb_sz, deb_sha = _sha_and_size_file(l_dir / "Clonedivers-linux-x64.deb")
        if (l_dir / "clonedivers-forge-channel.json").is_file():
            ch_sz, ch_sha = _sha_and_size_file(l_dir / "clonedivers-forge-channel.json")
        if (l_dir / "SHA256SUMS").is_file():
            lsum_sz, lsum_sha = _sha_and_size_file(l_dir / "SHA256SUMS")
            if tar_sha and deb_sha and ch_sha:
                lsum_rows = {
                    "Clonedivers-linux-x64.tar.gz": tar_sha,
                    "Clonedivers-linux-x64.deb": deb_sha,
                    "clonedivers-forge-channel.json": ch_sha,
                }

    if wsum_rows is None and exe_sha and zip_sha:
        wsum_rows = {"Clonedivers.exe": exe_sha, win_zip_name: zip_sha}

    release_assets = {
        win_tag: [
            {"name": "Clonedivers.exe", "size": exe_sz, "sha256": exe_sha, "kind": "win-exe"},
            {"name": win_zip_name, "size": zip_sz, "sha256": zip_sha, "kind": "win-zip"},
            {
                "name": "SHA256SUMS",
                "size": wsum_sz,
                "sha256": wsum_sha,
                "kind": "sha256sums",
                "expectedRows": wsum_rows,
            },
        ],
        linux_tag: [
            {"name": "Clonedivers-linux-x64.tar.gz", "size": tar_sz, "sha256": tar_sha, "kind": "linux-tar"},
            {"name": "Clonedivers-linux-x64.deb", "size": deb_sz, "sha256": deb_sha, "kind": "linux-deb"},
            {
                "name": "clonedivers-forge-channel.json",
                "size": ch_sz,
                "sha256": ch_sha,
                "kind": "forge-channel",
            },
            {
                "name": "SHA256SUMS",
                "size": lsum_sz,
                "sha256": lsum_sha,
                "kind": "sha256sums",
                "expectedRows": lsum_rows,
            },
        ],
    }
    return {
        "version": ver,
        "previousVersion": prev,
        "winTag": win_tag,
        "linuxTag": linux_tag,
        "releaseAssets": release_assets,
        "winApp": {
            "channel": "forge",
            "version": ver,
            "url": f"https://github.com/{repo_slug}/releases/download/{win_tag}/Clonedivers.exe",
            "size": exe_sz,
            "sha256": exe_sha,
        },
        "linuxTar": {
            "channel": "forge",
            "version": ver,
            "architecture": "x64",
            "tag": linux_tag,
            "url": f"https://github.com/{repo_slug}/releases/download/{linux_tag}/Clonedivers-linux-x64.tar.gz",
            "size": tar_sz,
            "sha256": tar_sha,
        },
    }


def unique_object_hook(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"Duplicate JSON key: {key!r}")
        result[key] = value
    return result


def parse_json_strict(text: str) -> Any:
    return json.loads(text, object_pairs_hook=unique_object_hook)


def is_hf_mod_url(url: str) -> bool:
    if "hf-mod.com" in url.lower():
        return True
    host = (urllib.parse.urlparse(url).hostname or "").lower()
    return host == "hf-mod.com" or host.endswith(".hf-mod.com")


def is_pinned_clonedivers_release_url(url: str) -> bool:
    if not url or any(ch in url for ch in ("|", "\r", "\n", "\x00")):
        return False
    lower = url.lower()
    if "%2e" in lower or "%2f" in lower or "%5c" in lower:
        return False
    parsed = urllib.parse.urlsplit(url)
    if parsed.scheme != "https" or parsed.hostname != "github.com":
        return False
    if parsed.port is not None or parsed.username or parsed.password or parsed.query or parsed.fragment:
        return False
    prefix = f"/{REPO_SLUG}/releases/download/"
    if not parsed.path.startswith(prefix):
        return False
    rest = parsed.path[len(prefix) :]
    if ".." in rest or "\\" in rest:
        return False
    parts = rest.split("/")
    return len(parts) == 2 and bool(parts[0]) and bool(parts[1])


def build_canonical_release_payload(
    channel: str | None,
    version: str,
    url: str,
    size: int,
    sha256: str,
) -> str:
    norm_channel = (channel or "").strip()
    if not re.fullmatch(r"[a-z0-9-]*", norm_channel):
        raise ValueError(f"Invalid release channel: {norm_channel!r}")
    if not version or not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise ValueError(f"Invalid release version: {version!r}")
    if not is_pinned_clonedivers_release_url(url):
        raise ValueError(f"URL is not a pinned Clonedivers GitHub release asset: {url!r}")
    if not isinstance(size, int) or isinstance(size, bool) or size <= 0:
        raise ValueError(f"Invalid release asset size: {size!r}")
    if not sha256 or not re.fullmatch(r"[0-9a-fA-F]{64}", sha256.strip()):
        raise ValueError(f"Invalid SHA-256 digest: {sha256!r}")
    return f"clonedivers-release-v1|{norm_channel}|{version}|{url}|{size}|{sha256.strip().lower()}"


# --- Pure-Python NIST P-256 (secp256r1) arithmetic & ECDSA verifier ---


def _p256_is_on_curve(pt: tuple[int, int] | None) -> bool:
    if pt is None:
        return True
    x, y = pt
    if not (0 <= x < P256_P and 0 <= y < P256_P):
        return False
    return (y * y - (x * x * x + P256_A * x + P256_B)) % P256_P == 0


def _p256_add(
    p1: tuple[int, int] | None,
    p2: tuple[int, int] | None,
) -> tuple[int, int] | None:
    if p1 is None:
        return p2
    if p2 is None:
        return p1
    x1, y1 = p1
    x2, y2 = p2
    if x1 == x2:
        if (y1 + y2) % P256_P == 0:
            return None
        lam = ((3 * x1 * x1 + P256_A) * pow(2 * y1, -1, P256_P)) % P256_P
    else:
        lam = ((y2 - y1) * pow((x2 - x1) % P256_P, -1, P256_P)) % P256_P
    x3 = (lam * lam - x1 - x2) % P256_P
    y3 = (lam * (x1 - x3) - y1) % P256_P
    return (x3, y3)


def _p256_mul(k: int, pt: tuple[int, int] | None) -> tuple[int, int] | None:
    if k % P256_N == 0 or pt is None:
        return None
    result: tuple[int, int] | None = None
    addend: tuple[int, int] | None = pt
    scalar = k % P256_N
    while scalar > 0:
        if scalar & 1:
            result = _p256_add(result, addend)
        addend = _p256_add(addend, addend)
        scalar >>= 1
    return result


def parse_p256_spki_public_key(spki_b64: str) -> tuple[int, int]:
    try:
        der = base64.b64decode(spki_b64.strip(), validate=True)
    except (binascii.Error, ValueError) as exc:
        raise ValueError("Invalid base64 in SubjectPublicKeyInfo") from exc
    if len(der) != 91 or der[:27] != P256_SPKI_PREFIX:
        raise ValueError("Unsupported ECDSA P-256 SubjectPublicKeyInfo DER header or length")
    x = int.from_bytes(der[27:59], "big")
    y = int.from_bytes(der[59:91], "big")
    pt = (x, y)
    if pt == (0, 0) or not _p256_is_on_curve(pt):
        raise ValueError("ECDSA P-256 public key point is not on secp256r1")
    return pt


def verify_p256_p1363_signature(
    message: bytes,
    signature_b64: str | None,
    spki_b64: str = PRODUCTION_PUBLIC_KEY_SPKI_B64,
) -> bool:
    if not signature_b64 or not isinstance(signature_b64, str):
        return False
    trimmed = signature_b64.strip()
    if not trimmed or len(trimmed) > 256:
        return False
    try:
        pub = parse_p256_spki_public_key(spki_b64)
        sig = base64.b64decode(trimmed, validate=True)
    except (binascii.Error, ValueError):
        return False
    if len(sig) != 64:
        return False
    r = int.from_bytes(sig[:32], "big")
    s = int.from_bytes(sig[32:], "big")
    if not (1 <= r < P256_N and 1 <= s < P256_N):
        return False
    e = int.from_bytes(hashlib.sha256(message).digest(), "big") % P256_N
    w = pow(s, -1, P256_N)
    u1 = (e * w) % P256_N
    u2 = (r * w) % P256_N
    pt = _p256_add(_p256_mul(u1, P256_G), _p256_mul(u2, pub))
    if pt is None:
        return False
    return (pt[0] % P256_N) == r


def verify_release_signature(
    channel: str | None,
    version: str,
    url: str,
    size: int,
    sha256: str,
    signature_b64: str | None,
    spki_b64: str = PRODUCTION_PUBLIC_KEY_SPKI_B64,
) -> bool:
    try:
        canonical = build_canonical_release_payload(channel, version, url, size, sha256)
    except ValueError:
        return False
    return verify_p256_p1363_signature(canonical.encode("utf-8"), signature_b64, spki_b64=spki_b64)


def verify_forge_channel_metadata(
    channel_text: str,
    expected_tag: str = "linux-v2.8.0",
    expected_version: str = EXPECTED_VERSION,
    expected_arch: str = "x64",
    expected_tar_size: int | None = PINNED_LINUX_TAR["size"],
    expected_tar_sha256: str | None = PINNED_LINUX_TAR["sha256"],
    spki_b64: str = PRODUCTION_PUBLIC_KEY_SPKI_B64,
) -> tuple[bool, list[str], dict[str, Any]]:
    errors: list[str] = []
    if not channel_text or len(channel_text.encode("utf-8")) > 65536:
        return False, ["Empty or oversized clonedivers-forge-channel.json"], {}
    if expected_tag not in (f"linux-v{expected_version}", f"v{expected_version}"):
        return False, [f"Invalid expected release tag {expected_tag!r} for version {expected_version!r}"], {}
    try:
        obj = parse_json_strict(channel_text)
    except Exception as exc:
        return False, [f"Invalid JSON in clonedivers-forge-channel.json: {exc}"], {}
    if not isinstance(obj, dict):
        return False, ["Root of clonedivers-forge-channel.json is not an object"], {}

    if obj.get("channel") != "forge":
        errors.append(f"Expected channel='forge', got {obj.get('channel')!r}")
    if obj.get("architecture") != expected_arch:
        errors.append(f"Expected architecture={expected_arch!r}, got {obj.get('architecture')!r}")
    versions = obj.get("versions")
    if not isinstance(versions, dict) or versions.get("linux") != expected_version:
        errors.append(f"Expected versions.linux={expected_version!r}, got {versions!r}")
    if isinstance(versions, dict):
        for comp in ("windows", "linux", "bridge"):
            if versions.get(comp) != expected_version:
                errors.append(f"Expected versions.{comp}={expected_version!r}, got {versions.get(comp)!r}")
    if obj.get("gameBuild") != EXPECTED_GAME_BUILD:
        errors.append(f"Expected gameBuild={EXPECTED_GAME_BUILD!r}, got {obj.get('gameBuild')!r}")

    expected_url = f"https://github.com/{REPO_SLUG}/releases/download/{expected_tag}/Clonedivers-linux-{expected_arch}.tar.gz"
    url = obj.get("url")
    size = obj.get("size")
    sha = obj.get("sha256")
    sig = obj.get("signature")
    if url != expected_url:
        errors.append(f"Forge channel URL mismatch: expected {expected_url!r}, got {url!r}")
    if not isinstance(size, int) or isinstance(size, bool) or size <= 0:
        errors.append(f"Invalid Forge channel size: {size!r}")
    elif expected_tar_size is not None and size != expected_tar_size:
        errors.append(f"Forge channel size mismatch: expected {expected_tar_size}, got {size}")
    if not isinstance(sha, str) or not re.fullmatch(r"[0-9a-f]{64}", sha.lower()):
        errors.append(f"Invalid Forge channel sha256: {sha!r}")
    elif expected_tar_sha256 is not None and sha.lower() != expected_tar_sha256.lower():
        errors.append(f"Forge channel sha256 mismatch: expected {expected_tar_sha256}, got {sha}")
    if (
        isinstance(url, str)
        and isinstance(size, int)
        and not isinstance(size, bool)
        and isinstance(sha, str)
        and not verify_release_signature("forge", expected_version, url, size, sha, sig, spki_b64=spki_b64)
    ):
        errors.append("ECDSA P-256 signature verification failed for clonedivers-forge-channel.json")

    return len(errors) == 0, errors, obj


# --- CDELTA1 header & SHA256SUMS helpers ---


def parse_and_verify_cdelta1_header(
    header: bytes,
    expected_base_size: int | None = None,
    expected_base_sha256: str | None = None,
    expected_target_size: int | None = None,
    expected_target_sha256: str | None = None,
) -> dict[str, Any]:
    if len(header) < CDELTA1_HEADER_SIZE:
        raise ValueError(f"CDELTA1 stream shorter than {CDELTA1_HEADER_SIZE} bytes ({len(header)} B)")
    if header[:8] != CDELTA1_MAGIC:
        raise ValueError(f"Invalid CDELTA1 magic header: {header[:8]!r}")
    codec = header[8]
    flags = header[9:12]
    if codec != CDELTA1_CODEC_BROTLI:
        raise ValueError(f"Unsupported CDELTA1 codec: {codec}")
    if flags != b"\x00\x00\x00":
        raise ValueError(f"Non-zero CDELTA1 flags: {flags.hex()}")
    op_count, base_size, target_size = struct.unpack_from("<Iqq", header, 12)
    base_sha = header[32:64].hex()
    target_sha = header[64:96].hex()
    if base_size < 0 or base_size > CDELTA1_MAX_SHARD_BYTES:
        raise ValueError(f"CDELTA1 baseSize out of bounds: {base_size}")
    if target_size < 0 or target_size > CDELTA1_MAX_SHARD_BYTES:
        raise ValueError(f"CDELTA1 targetSize out of bounds: {target_size}")
    if op_count > CDELTA1_MAX_OPS or (target_size == 0 and op_count != 0):
        raise ValueError(f"CDELTA1 opCount out of bounds: {op_count}")
    if expected_base_size is not None and base_size != expected_base_size:
        raise ValueError(f"CDELTA1 header baseSize {base_size} != manifest baseSize {expected_base_size}")
    if expected_target_size is not None and target_size != expected_target_size:
        raise ValueError(f"CDELTA1 header targetSize {target_size} != manifest targetSize {expected_target_size}")
    if expected_base_sha256 is not None and base_sha != expected_base_sha256.lower():
        raise ValueError(f"CDELTA1 header baseSha256 {base_sha} != manifest baseSha256 {expected_base_sha256}")
    if expected_target_sha256 is not None and target_sha != expected_target_sha256.lower():
        raise ValueError(f"CDELTA1 header targetSha256 {target_sha} != manifest targetSha256 {expected_target_sha256}")
    return {
        "magic": "CDELTA1\\0",
        "codec": codec,
        "opCount": op_count,
        "baseSize": base_size,
        "targetSize": target_size,
        "baseSha256": base_sha,
        "targetSha256": target_sha,
    }


def parse_sha256sums(text: str) -> dict[str, str]:
    cleaned = text.lstrip("\ufeff")
    rows: dict[str, str] = {}
    for raw_line in cleaned.splitlines():
        line = raw_line.strip()
        if not line:
            continue
        m = re.fullmatch(r"([0-9a-fA-F]{64})\s+\*?([^\r\n]+)", line)
        if not m:
            raise ValueError(f"Malformed SHA256SUMS line: {raw_line!r}")
        digest = m.group(1).lower()
        name = Path(m.group(2).strip()).name
        if name in rows:
            raise ValueError(f"Duplicate filename in SHA256SUMS: {name!r}")
        rows[name] = digest
    if not rows:
        raise ValueError("Empty SHA256SUMS file")
    return rows


def app_span(text: str) -> tuple[int, int]:
    """Locate the exact [start, end) character span of the root `app` JSON value."""
    decoder = json.JSONDecoder(object_pairs_hook=unique_object_hook)
    root = decoder.decode(text)
    if not isinstance(root, dict) or not isinstance(root.get("app"), dict):
        raise ValueError("Expected root JSON object containing an 'app' object")
    offset = text.index("{") + 1
    while True:
        while text[offset].isspace() or text[offset] == ",":
            offset += 1
        key, offset = decoder.raw_decode(text, offset)
        while text[offset].isspace():
            offset += 1
        if text[offset] != ":":
            raise ValueError("Expected ':' property separator")
        offset += 1
        while text[offset].isspace():
            offset += 1
        start = offset
        _, offset = decoder.raw_decode(text, offset)
        if key == "app":
            return start, offset


def compare_feed_against_baseline(
    baseline_bytes: bytes,
    candidate_bytes: bytes,
    feed_name: str,
    expected_app: dict[str, Any] = PINNED_WIN_APP,
    spki_b64: str = PRODUCTION_PUBLIC_KEY_SPKI_B64,
) -> dict[str, Any]:
    errors: list[str] = []
    base_text = baseline_bytes.decode("utf-8")
    cand_text = candidate_bytes.decode("utf-8")
    base_obj = parse_json_strict(base_text)
    cand_obj = parse_json_strict(cand_text)

    expected_format = 2 if feed_name == "manifest.json" else 3
    if cand_obj.get("format") != expected_format:
        errors.append(f"{feed_name}: expected format {expected_format}, got {cand_obj.get('format')!r}")

    app = cand_obj.get("app")
    if not isinstance(app, dict):
        errors.append(f"{feed_name}: missing 'app' object")
        sig_ok = False
    else:
        for k in ("channel", "version", "url", "size", "sha256"):
            exp_val = expected_app.get(k)
            if exp_val is not None and app.get(k) != exp_val:
                errors.append(f"{feed_name}: app.{k}={app.get(k)!r} != expected {exp_val!r}")
        if expected_app.get("size") is None:
            sz_val = app.get("size")
            if not isinstance(sz_val, int) or isinstance(sz_val, bool) or sz_val <= 0:
                errors.append(f"{feed_name}: invalid app.size={sz_val!r}")
        if expected_app.get("sha256") is None:
            sha_val = app.get("sha256")
            if not isinstance(sha_val, str) or not re.fullmatch(r"[0-9a-f]{64}", sha_val.lower()):
                errors.append(f"{feed_name}: invalid app.sha256={sha_val!r}")
        sig_ok = verify_release_signature(
            app.get("channel"),
            str(app.get("version") or ""),
            str(app.get("url") or ""),
            int(app.get("size") or 0),
            str(app.get("sha256") or ""),
            app.get("signature"),
            spki_b64=spki_b64,
        )
        if not sig_ok:
            errors.append(f"{feed_name}: invalid ECDSA P-256 app.signature")

    base_no_app = {k: v for k, v in base_obj.items() if k != "app"}
    cand_no_app = {k: v for k, v in cand_obj.items() if k != "app"}
    json_non_app_equal = base_no_app == cand_no_app
    if not json_non_app_equal:
        errors.append(f"{feed_name}: non-app JSON structure differs from baseline")

    b_start, b_end = app_span(base_text)
    c_start, c_end = app_span(cand_text)
    raw_outside_app_equal = (
        base_text[:b_start].encode("utf-8") == cand_text[:c_start].encode("utf-8")
        and base_text[b_end:].encode("utf-8") == cand_text[c_end:].encode("utf-8")
    )

    hf_mod_hits = 0
    for f_entry in (cand_obj.get("pack") or {}).get("files") or []:
        u = f_entry.get("url") or ""
        if u and is_hf_mod_url(u):
            hf_mod_hits += 1
        for d_entry in f_entry.get("deltas") or []:
            du = d_entry.get("url") or ""
            if du and is_hf_mod_url(du):
                hf_mod_hits += 1
    if hf_mod_hits:
        errors.append(f"{feed_name}: {hf_mod_hits} forbidden hf-mod.com URL(s) in pack")

    return {
        "name": feed_name,
        "format": cand_obj.get("format"),
        "baselineBytes": len(baseline_bytes),
        "baselineSha256": hashlib.sha256(baseline_bytes).hexdigest(),
        "candidateBytes": len(candidate_bytes),
        "candidateSha256": hashlib.sha256(candidate_bytes).hexdigest(),
        "appVersion": (app or {}).get("version") if isinstance(app, dict) else None,
        "ecdsaSignatureValid": sig_ok,
        "jsonNonAppEqual": json_non_app_equal,
        "rawOutsideAppBytesUnchanged": raw_outside_app_equal,
        "hfModUrlCount": hf_mod_hits,
        "packFileCount": len((cand_obj.get("pack") or {}).get("files") or []),
        "errors": errors,
    }


# --- Anonymous HTTPS full-stream download & GitHub API helpers ---


def stream_verify_https_url(
    url: str,
    expected_bytes: int,
    expected_sha256: str,
    context: str,
    capture_bytes: int = 128,
    retain_full_body_limit: int = 0,
    timeout: float = 60.0,
    max_attempts: int = 3,
    opener: Callable[..., Any] = urllib.request.urlopen,
) -> dict[str, Any]:
    """Perform a 100% anonymous full-stream HTTPS GET and verify exact byte size + SHA-256."""
    if not url or not url.startswith("https://"):
        return {
            "context": context,
            "url": url,
            "ok": False,
            "error": f"Non-HTTPS or empty URL: {url!r}",
        }
    if is_hf_mod_url(url):
        return {
            "context": context,
            "url": url,
            "ok": False,
            "error": f"Forbidden hf-mod.com URL: {url}",
        }

    expected_sha_lower = expected_sha256.strip().lower()
    last_error = ""
    t0 = time.monotonic()

    for attempt in range(1, max_attempts + 1):
        # Deliberately omit Authorization headers to prove anonymous public reachability.
        req = urllib.request.Request(
            url,
            method="GET",
            headers={
                "User-Agent": USER_AGENT,
                "Accept-Encoding": "identity",
            },
        )
        hasher = hashlib.sha256()
        total_read = 0
        head_buf = bytearray()
        full_buf = bytearray() if (0 < retain_full_body_limit and expected_bytes <= retain_full_body_limit) else None

        try:
            with opener(req, timeout=timeout) as resp:
                status = getattr(resp, "status", 200)
                cl_header = resp.headers.get("Content-Length") if hasattr(resp, "headers") and resp.headers else None
                if status != 200:
                    last_error = f"HTTP {status}"
                else:
                    while True:
                        chunk = resp.read(STREAM_CHUNK_BYTES)
                        if not chunk:
                            break
                        hasher.update(chunk)
                        total_read += len(chunk)
                        if len(head_buf) < capture_bytes:
                            need = capture_bytes - len(head_buf)
                            head_buf.extend(chunk[:need])
                        if full_buf is not None and len(full_buf) + len(chunk) <= retain_full_body_limit:
                            full_buf.extend(chunk)

                    actual_sha = hasher.hexdigest()
                    cl_int = int(cl_header) if (cl_header is not None and cl_header.isdigit()) else None
                    errors: list[str] = []
                    if cl_int is not None and cl_int != total_read:
                        errors.append(f"Content-Length {cl_int} != streamed bytes {total_read}")
                    if total_read != expected_bytes:
                        errors.append(f"Byte size mismatch: expected {expected_bytes}, streamed {total_read}")
                    if actual_sha != expected_sha_lower:
                        errors.append(f"SHA-256 mismatch: expected {expected_sha_lower}, streamed {actual_sha}")

                    return {
                        "context": context,
                        "url": url,
                        "ok": len(errors) == 0,
                        "httpStatus": status,
                        "expectedBytes": expected_bytes,
                        "streamedBytes": total_read,
                        "expectedSha256": expected_sha_lower,
                        "streamedSha256": actual_sha,
                        "headBytes": bytes(head_buf),
                        "bodyBytes": bytes(full_buf) if full_buf is not None else None,
                        "elapsedMs": round((time.monotonic() - t0) * 1000, 1),
                        "attempts": attempt,
                        "error": "; ".join(errors) if errors else None,
                    }
        except urllib.error.HTTPError as exc:
            last_error = f"HTTP {exc.code} {exc.reason}"
            if exc.code < 500 and exc.code != 429:
                break
        except Exception as exc:
            last_error = str(exc)

        if attempt < max_attempts:
            time.sleep(0.8 * attempt)

    return {
        "context": context,
        "url": url,
        "ok": False,
        "expectedBytes": expected_bytes,
        "expectedSha256": expected_sha_lower,
        "elapsedMs": round((time.monotonic() - t0) * 1000, 1),
        "attempts": max_attempts,
        "error": last_error,
    }


def fetch_github_json(
    api_url: str,
    token: str | None = None,
    accept: str = "application/vnd.github+json",
    timeout: float = 30.0,
    opener: Callable[..., Any] = urllib.request.urlopen,
) -> tuple[int, bytes]:
    headers = {
        "User-Agent": USER_AGENT,
        "Accept": accept,
    }
    if token:
        headers["Authorization"] = f"Bearer {token}"
    req = urllib.request.Request(api_url, headers=headers)
    with opener(req, timeout=timeout) as resp:
        return getattr(resp, "status", 200), resp.read()


def fetch_github_release_metadata(
    tag: str,
    repo_slug: str = REPO_SLUG,
    token: str | None = None,
    opener: Callable[..., Any] = urllib.request.urlopen,
) -> dict[str, Any]:
    quoted_tag = urllib.parse.quote(tag, safe="")
    url = f"https://api.github.com/repos/{repo_slug}/releases/tags/{quoted_tag}"
    _, body = fetch_github_json(url, token=token, opener=opener)
    return parse_json_strict(body.decode("utf-8"))


# --- Pre-publish audit (Requirement 1 & Requirement 2) ---


def collect_pack_tag_targets(manifest_path: Path, target_tag: str) -> dict[str, Any]:
    data = parse_json_strict(manifest_path.read_text(encoding="utf-8"))
    files = (data.get("pack") or {}).get("files") or []
    hf_mod_urls: list[str] = []
    non_https_urls: list[str] = []
    tag_targets: list[dict[str, Any]] = []
    tag_marker = f"/releases/download/{target_tag}/"

    for idx, entry in enumerate(files):
        file_name = entry.get("name") or f"files[{idx}]"
        u = entry.get("url") or ""
        sz = int(entry.get("size") or 0)
        sha = (entry.get("sha256") or "").strip().lower()
        if u:
            if not u.startswith("https://"):
                non_https_urls.append(f"{file_name}: {u}")
            if is_hf_mod_url(u):
                hf_mod_urls.append(f"{file_name}: {u}")
            if tag_marker in u:
                asset_name = urllib.parse.unquote(u.rsplit("/", 1)[-1])
                tag_targets.append(
                    {
                        "context": f"{manifest_path.name}:files[{idx}]({file_name})",
                        "assetName": asset_name,
                        "url": u,
                        "size": sz,
                        "sha256": sha,
                        "isCdelta": asset_name.endswith(".cdelta"),
                    }
                )
        for d_idx, delta in enumerate(entry.get("deltas") or []):
            du = delta.get("url") or ""
            dsz = int(delta.get("size") or 0)
            dsha = (delta.get("sha256") or "").strip().lower()
            if not du.startswith("https://"):
                non_https_urls.append(f"{file_name}.deltas[{d_idx}]: {du}")
            if is_hf_mod_url(du):
                hf_mod_urls.append(f"{file_name}.deltas[{d_idx}]: {du}")
            if tag_marker in du:
                asset_name = urllib.parse.unquote(du.rsplit("/", 1)[-1])
                tag_targets.append(
                    {
                        "context": f"{manifest_path.name}:files[{idx}]({file_name}).deltas[{d_idx}]",
                        "assetName": asset_name,
                        "url": du,
                        "size": dsz,
                        "sha256": dsha,
                        "isCdelta": True,
                        "baseSize": int(delta["baseSize"]) if delta.get("baseSize") is not None else None,
                        "baseSha256": (delta.get("baseSha256") or "").strip().lower() or None,
                        "targetSize": sz,
                        "targetSha256": sha,
                    }
                )

    # Deduplicate by assetName while asserting identical metadata if referenced multiple times.
    unique_by_asset: dict[str, dict[str, Any]] = {}
    conflicts: list[str] = []
    for item in tag_targets:
        key = item["assetName"]
        if key in unique_by_asset:
            prev = unique_by_asset[key]
            if (prev["url"], prev["size"], prev["sha256"]) != (item["url"], item["size"], item["sha256"]):
                conflicts.append(f"Conflicting metadata for {key} in {manifest_path.name}")
        else:
            unique_by_asset[key] = item

    ordered = [unique_by_asset[k] for k in sorted(unique_by_asset)]
    return {
        "manifest": manifest_path.name,
        "totalPackFiles": len(files),
        "hfModUrls": hf_mod_urls,
        "nonHttpsUrls": non_https_urls,
        "metadataConflicts": conflicts,
        "targetTag": target_tag,
        "assets": ordered,
        "totalAssetBytes": sum(x["size"] for x in ordered),
    }


def discover_latest_resource_catalogs(
    res_dir: Path,
    version: str = DEFAULT_VERSION,
) -> tuple[Path, Path, str, Path, str]:
    """Locate the active gameplay, Clones, and Empire catalogs (and their release tags) in Resources."""
    if version == "2.8.0":
        gp = res_dir / "forge-gameplay-build25480438-r33.json"
        cl = res_dir / "hellforge-clones-r55.json"
        em = res_dir / "hellforge-empire-r74.json"
        if gp.is_file() and cl.is_file() and em.is_file():
            return gp, cl, "pack-2026.12.26-r55-files", em, "pack-2026.12.26-r74-files"

    def _pick_latest(pattern_str: str) -> Path:
        rx = re.compile(pattern_str, re.IGNORECASE)
        matches: list[tuple[int, Path]] = []
        for item in res_dir.iterdir():
            if item.is_file():
                m = rx.match(item.name)
                if m:
                    matches.append((int(m.group(1)), item))
        if not matches:
            raise FileNotFoundError(f"No catalog matching {pattern_str} in {res_dir}")
        matches.sort(key=lambda x: x[0])
        return matches[-1][1]

    gp_path = _pick_latest(rf"^forge-gameplay-build{re.escape(EXPECTED_GAME_BUILD)}-r(\d+)\.json$")
    cl_path = _pick_latest(r"^hellforge-clones-r(\d+)\.json$")
    em_path = _pick_latest(r"^hellforge-empire-r(\d+)\.json$")

    cl_ver = str((parse_json_strict(cl_path.read_text(encoding="utf-8")).get("pack") or {})["version"])
    em_ver = str((parse_json_strict(em_path.read_text(encoding="utf-8")).get("pack") or {})["version"])
    return gp_path, cl_path, f"pack-{cl_ver}-files", em_path, f"pack-{em_ver}-files"


def audit_published_backing_urls(
    wt_root: Path = DEFAULT_WT_ROOT,
    workers: int = 6,
    token: str | None = None,
    opener: Callable[..., Any] = urllib.request.urlopen,
    *,
    version: str = DEFAULT_VERSION,
) -> dict[str, Any]:
    failures: list[str] = []
    res_dir = wt_root / "Clonedivers" / "Resources"

    gp_path, cl_path, cl_tag, em_path, em_tag = discover_latest_resource_catalogs(res_dir, version=version)

    # 1. Gameplay catalog
    r33_data = parse_json_strict(gp_path.read_text(encoding="utf-8"))
    r33_artifacts = r33_data.get("Artifacts") or []
    if len(r33_artifacts) < 13:
        failures.append(f"Expected >=13 gameplay artifacts in {gp_path.name}, found {len(r33_artifacts)}")
    if version == "2.8.0" and len(r33_artifacts) != 19:
        failures.append(f"Expected 19 gameplay artifacts in {gp_path.name}, found {len(r33_artifacts)}")

    r33_hf_mod = [a.get("Url") for a in r33_artifacts if is_hf_mod_url(a.get("Url") or "")]
    if r33_hf_mod:
        failures.append(f"Found {len(r33_hf_mod)} forbidden hf-mod.com URLs in {gp_path.name}")

    # 2. Clones & Empire latest packs
    r55_info = collect_pack_tag_targets(cl_path, cl_tag)
    r74_info = collect_pack_tag_targets(em_path, em_tag)

    v280_pins = (
        ((r55_info, 12, 31855160), (r74_info, 17, 42668897))
        if version == "2.8.0" and cl_path.name.endswith("-r55.json") and em_path.name.endswith("-r74.json")
        else ((r55_info, None, None), (r74_info, None, None))
    )

    for info, exp_count, exp_bytes in v280_pins:
        if info["hfModUrls"]:
            failures.extend(info["hfModUrls"])
        if info["nonHttpsUrls"]:
            failures.extend(info["nonHttpsUrls"])
        if info["metadataConflicts"]:
            failures.extend(info["metadataConflicts"])
        if exp_count is not None and len(info["assets"]) != exp_count:
            failures.append(
                f"{info['manifest']}@{info['targetTag']}: expected {exp_count} assets, found {len(info['assets'])}"
            )
        if exp_bytes is not None and info["totalAssetBytes"] != exp_bytes:
            failures.append(
                f"{info['manifest']}@{info['targetTag']}: expected {exp_bytes} total bytes, found {info['totalAssetBytes']}"
            )

        # Cross-check live GitHub release tag asset roster & server digests.
        rel_meta = fetch_github_release_metadata(info["targetTag"], token=token, opener=opener)
        if rel_meta.get("draft"):
            failures.append(f"GitHub release {info['targetTag']} is still marked draft")
        hosted_map = {a["name"]: a for a in rel_meta.get("assets") or []}
        expected_hosted = exp_count if exp_count is not None else len(info["assets"])
        if len(hosted_map) != expected_hosted:
            failures.append(
                f"GitHub release {info['targetTag']} has {len(hosted_map)} hosted assets, expected {expected_hosted}"
            )
        for item in info["assets"]:
            hosted = hosted_map.get(item["assetName"])
            if not hosted:
                failures.append(f"Missing asset {item['assetName']} on GitHub release {info['targetTag']}")
                continue
            if int(hosted.get("size") or 0) != item["size"]:
                failures.append(
                    f"{info['targetTag']}/{item['assetName']}: API size {hosted.get('size')} != manifest {item['size']}"
                )
            digest = hosted.get("digest")
            if isinstance(digest, str) and digest.lower().startswith("sha256:"):
                if digest[7:].lower() != item["sha256"]:
                    failures.append(
                        f"{info['targetTag']}/{item['assetName']}: API digest {digest} != manifest {item['sha256']}"
                    )

    # Build all 48 download tasks and execute full-stream anonymous HTTPS readback in parallel.
    tasks: list[dict[str, Any]] = []
    for art in r33_artifacts:
        tasks.append(
            {
                "group": "r33",
                "id": art["Id"],
                "context": f"r33:{art['Id']}",
                "url": art["Url"],
                "size": int(art["Bytes"]),
                "sha256": art["Sha256"].strip().lower(),
                "isZip": True,
                "isCdelta": False,
                # Retain small/medium mod zips (<= 4 MiB) in memory to run zipfile CRC testzip().
                "retainLimit": 4 * 1024 * 1024,
            }
        )
    for group_key, info in (("r55", r55_info), ("r74", r74_info)):
        for item in info["assets"]:
            tasks.append(
                {
                    "group": group_key,
                    "id": item["assetName"],
                    "context": item["context"],
                    "url": item["url"],
                    "size": item["size"],
                    "sha256": item["sha256"],
                    "isZip": False,
                    "isCdelta": item["isCdelta"],
                    "deltaMeta": item if item["isCdelta"] else None,
                    "retainLimit": 0,
                }
            )

    def _run_task(t: dict[str, Any]) -> dict[str, Any]:
        res = stream_verify_https_url(
            url=t["url"],
            expected_bytes=t["size"],
            expected_sha256=t["sha256"],
            context=t["context"],
            capture_bytes=CDELTA1_HEADER_SIZE,
            retain_full_body_limit=t["retainLimit"],
            opener=opener,
        )
        head = res.pop("headBytes", b"")
        body = res.pop("bodyBytes", None)
        res["group"] = t["group"]
        res["id"] = t["id"]

        if res["ok"] and t["isZip"]:
            if head[:4] != b"PK\x03\x04":
                res["ok"] = False
                res["error"] = f"Expected ZIP magic PK\\x03\\x04, got {head[:4]!r}"
            elif body is not None:
                with zipfile.ZipFile(io.BytesIO(body), "r") as zf:
                    bad_member = zf.testzip()
                    if bad_member is not None:
                        res["ok"] = False
                        res["error"] = f"Corrupt ZIP CRC on member {bad_member!r}"
                    res["zipEntryCount"] = len(zf.namelist())

        if res["ok"] and t["isCdelta"]:
            dm = t["deltaMeta"] or {}
            try:
                cdelta_hdr = parse_and_verify_cdelta1_header(
                    head,
                    expected_base_size=dm.get("baseSize"),
                    expected_base_sha256=dm.get("baseSha256"),
                    expected_target_size=dm.get("targetSize"),
                    expected_target_sha256=dm.get("targetSha256"),
                )
                res["cdelta1Header"] = cdelta_hdr
            except ValueError as exc:
                res["ok"] = False
                res["error"] = str(exc)

        return res

    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, workers)) as pool:
        results = list(pool.map(_run_task, tasks))

    for r in results:
        if not r["ok"]:
            failures.append(f"{r['context']} ({r['url']}): {r.get('error')}")

    r33_res = [r for r in results if r["group"] == "r33"]
    r55_res = [r for r in results if r["group"] == "r55"]
    r74_res = [r for r in results if r["group"] == "r74"]
    cdelta_res = [r for r in results if "cdelta1Header" in r]

    return {
        "passed": len(failures) == 0,
        "anonymousFullStream": True,
        "totalAssetsVerified": sum(1 for r in results if r["ok"]),
        "totalAssetsExpected": len(tasks),
        "totalStreamedBytes": sum(int(r.get("streamedBytes") or 0) for r in results),
        "cdelta1HeadersVerified": len(cdelta_res),
        "gameplayCatalogR33": {
            "catalogId": r33_data.get("Id"),
            "gameBuild": r33_data.get("GameBuild"),
            "artifactCount": len(r33_res),
            "verifiedCount": sum(1 for r in r33_res if r["ok"]),
            "hfModUrlCount": len(r33_hf_mod),
            "totalBytes": sum(int(r.get("streamedBytes") or 0) for r in r33_res),
            "artifacts": r33_res,
        },
        "clonesPackR55": {
            "manifest": r55_info["manifest"],
            "releaseTag": r55_info["targetTag"],
            "totalManifestEntries": r55_info["totalPackFiles"],
            "hfModUrlCount": len(r55_info["hfModUrls"]),
            "assetCount": len(r55_res),
            "verifiedCount": sum(1 for r in r55_res if r["ok"]),
            "cdeltaCount": sum(1 for r in r55_res if "cdelta1Header" in r),
            "totalBytes": sum(int(r.get("streamedBytes") or 0) for r in r55_res),
            "assets": r55_res,
        },
        "empirePackR74": {
            "manifest": r74_info["manifest"],
            "releaseTag": r74_info["targetTag"],
            "totalManifestEntries": r74_info["totalPackFiles"],
            "hfModUrlCount": len(r74_info["hfModUrls"]),
            "assetCount": len(r74_res),
            "verifiedCount": sum(1 for r in r74_res if r["ok"]),
            "cdeltaCount": sum(1 for r in r74_res if "cdelta1Header" in r),
            "totalBytes": sum(int(r.get("streamedBytes") or 0) for r in r74_res),
            "assets": r74_res,
        },
        "failures": failures,
    }


def audit_staged_ci_and_feeds(
    wt_root: Path = DEFAULT_WT_ROOT,
    staging_ci: Path = DEFAULT_STAGING_CI,
    staging_feeds: Path = DEFAULT_STAGING_FEEDS,
    *,
    version: str = DEFAULT_VERSION,
    previous_version: str | None = None,
) -> dict[str, Any]:
    failures: list[str] = []
    warnings: list[str] = []

    profile = build_version_profile(version, previous_version=previous_version, staging_ci=staging_ci)
    exp_version = profile["version"]
    exp_prev_version = profile["previousVersion"]
    exp_win_app = profile["winApp"]
    exp_lin_tar = profile["linuxTar"]
    win_zip_name = f"Clonedivers-windows-{exp_version}.zip"
    linux_tag = profile["linuxTag"]

    def _sha_and_size(path: Path) -> tuple[int, str]:
        with path.open("rb") as fh:
            digest = hashlib.file_digest(fh, "sha256").hexdigest()
        return path.stat().st_size, digest

    gp_path, _, _, _, _ = discover_latest_resource_catalogs(wt_root / "Clonedivers" / "Resources", version=exp_version)
    r33_bytes = gp_path.read_bytes()
    r33_sha = hashlib.sha256(r33_bytes).hexdigest()

    # 1. Windows staged CI directory
    win_dir = staging_ci / "win"
    win_sums_path = win_dir / "SHA256SUMS"
    win_sums_rows = parse_sha256sums(win_sums_path.read_text(encoding="utf-8"))
    win_checked_rows: list[dict[str, Any]] = []
    for fname, recorded_sha in win_sums_rows.items():
        fpath = win_dir / fname
        if not fpath.is_file():
            failures.append(f"win/SHA256SUMS references missing file {fname}")
            continue
        actual_size, actual_sha = _sha_and_size(fpath)
        ok = actual_sha == recorded_sha
        if not ok:
            failures.append(f"win/SHA256SUMS mismatch for {fname}: recorded {recorded_sha}, actual {actual_sha}")
        win_checked_rows.append(
            {"name": fname, "size": actual_size, "recordedSha256": recorded_sha, "actualSha256": actual_sha, "ok": ok}
        )

    exe_path = win_dir / "Clonedivers.exe"
    exe_size, exe_sha = _sha_and_size(exe_path)
    if exp_win_app["size"] is None:
        exp_win_app["size"] = exe_size
    if exp_win_app["sha256"] is None:
        exp_win_app["sha256"] = exe_sha
    with exe_path.open("rb") as ef:
        exe_head = ef.read(4096)
    pe_offset = struct.unpack_from("<I", exe_head, 60)[0] if exe_head[:2] == b"MZ" else -1
    pe_x64_ok = pe_offset >= 0 and exe_head[pe_offset : pe_offset + 6] == b"PE\x00\x00\x64\x86"
    if not pe_x64_ok:
        failures.append("win/Clonedivers.exe failed PE32+ x86-64 header check")

    zip_path = win_dir / win_zip_name
    with zipfile.ZipFile(zip_path, "r") as zf:
        bad_zip = zf.testzip()
        zip_members = sorted(zf.namelist())
        zip_exe_sha = hashlib.sha256(zf.read("Clonedivers.exe")).hexdigest()
        zip_cat_sha = hashlib.sha256(zf.read("gameplay-catalog.json")).hexdigest()
    if bad_zip is not None:
        failures.append(f"win/{win_zip_name} corrupt member: {bad_zip}")
    if zip_exe_sha != exp_win_app["sha256"]:
        failures.append("Clonedivers.exe inside Windows ZIP does not match standalone win/Clonedivers.exe")
    if zip_cat_sha != r33_sha or (win_dir / "gameplay-catalog.json").read_bytes() != r33_bytes:
        failures.append(f"Windows staged gameplay-catalog.json does not match {gp_path.name}")

    # 2. Linux staged CI directory
    linux_dir = staging_ci / "linux"
    linux_sums_text = (linux_dir / "SHA256SUMS").read_text(encoding="utf-8")
    linux_sums_alt_path = linux_dir / "SHA256SUMS-linux"
    linux_sums_alt_identical = (
        linux_sums_alt_path.is_file() and linux_sums_alt_path.read_bytes() == (linux_dir / "SHA256SUMS").read_bytes()
    )
    if linux_sums_alt_path.is_file() and not linux_sums_alt_identical:
        failures.append("linux/SHA256SUMS and linux/SHA256SUMS-linux differ")

    linux_sums_rows = parse_sha256sums(linux_sums_text)
    linux_checked_rows: list[dict[str, Any]] = []
    for fname, recorded_sha in linux_sums_rows.items():
        fpath = linux_dir / fname
        if not fpath.is_file():
            failures.append(f"linux/SHA256SUMS references missing file {fname}")
            continue
        actual_size, actual_sha = _sha_and_size(fpath)
        ok = actual_sha == recorded_sha
        if not ok:
            failures.append(f"linux/SHA256SUMS mismatch for {fname}: recorded {recorded_sha}, actual {actual_sha}")
        linux_checked_rows.append(
            {"name": fname, "size": actual_size, "recordedSha256": recorded_sha, "actualSha256": actual_sha, "ok": ok}
        )

    tar_path = linux_dir / "Clonedivers-linux-x64.tar.gz"
    tar_size, tar_sha = _sha_and_size(tar_path)
    if exp_lin_tar["size"] is None:
        exp_lin_tar["size"] = tar_size
    if exp_lin_tar["sha256"] is None:
        exp_lin_tar["sha256"] = tar_sha

    channel_path = linux_dir / "clonedivers-forge-channel.json"
    channel_ok, channel_errors, channel_obj = verify_forge_channel_metadata(
        channel_path.read_text(encoding="utf-8"),
        expected_tag=linux_tag,
        expected_version=exp_version,
        expected_arch="x64",
        expected_tar_size=exp_lin_tar["size"],
        expected_tar_sha256=exp_lin_tar["sha256"],
    )
    if not channel_ok:
        failures.extend(channel_errors)

    with tarfile.open(tar_path, "r:gz") as tf:
        tar_names = [m.name.lstrip("./") for m in tf.getmembers()]
        by_norm = {m.name.lstrip("./"): m for m in tf.getmembers()}
        elf_launcher_head = tf.extractfile(by_norm["clonedivers"]).read(64)  # type: ignore[union-attr]
        elf_bridge_head = tf.extractfile(by_norm["forge/HellForge.Launcher.ClonediversBridge"]).read(64)  # type: ignore[union-attr]
        tar_cat_bytes = tf.extractfile(by_norm["gameplay-catalog.json"]).read()  # type: ignore[union-attr]
    elf_ok = (
        elf_launcher_head[:7] == b"\x7fELF\x02\x01\x01"
        and elf_bridge_head[:7] == b"\x7fELF\x02\x01\x01"
    )
    if not elf_ok:
        failures.append("Linux tarball binaries failed ELF64 header check")
    if tar_cat_bytes != r33_bytes:
        failures.append(f"Linux tarball gameplay-catalog.json does not match {gp_path.name}")

    deb_path = linux_dir / "Clonedivers-linux-x64.deb"
    with deb_path.open("rb") as df:
        deb_head = df.read(128)
    deb_ar_ok = deb_head[:8] == b"!<arch>\n" and b"debian-binary" in deb_head
    if not deb_ar_ok:
        failures.append("Linux .deb package failed Debian ar archive header check")

    # 3. Staged pre-signed feeds vs baseline feeds
    receipt_path = staging_feeds / "receipt.json"
    receipt = parse_json_strict(receipt_path.read_text(encoding="utf-8"))
    if receipt.get("version") != exp_version or receipt.get("previousVersion") != exp_prev_version:
        failures.append(f"Unexpected receipt.json versions: {receipt.get('previousVersion')} -> {receipt.get('version')}")
    if receipt.get("size") != exp_win_app["size"] or receipt.get("sha256") != exp_win_app["sha256"]:
        failures.append("receipt.json binary size/sha256 disagrees with win/Clonedivers.exe")

    receipt_rows_by_name = {r["name"]: r for r in receipt.get("feeds") or []}
    feed_audits: list[dict[str, Any]] = []
    for feed_name in FEEDS:
        base_bytes = (wt_root / feed_name).read_bytes()
        cand_bytes = (staging_feeds / feed_name).read_bytes()
        comp = compare_feed_against_baseline(base_bytes, cand_bytes, feed_name, expected_app=exp_win_app)
        r_row = receipt_rows_by_name.get(feed_name) or {}
        comp["receiptOriginalSha256MatchesWtV28"] = comp["baselineSha256"] == r_row.get("originalSha256")
        comp["receiptPreSignCandidateSha256"] = r_row.get("candidateSha256")
        comp["matchesPreSignCandidateSha256"] = comp["candidateSha256"] == r_row.get("candidateSha256")
        if not comp["receiptOriginalSha256MatchesWtV28"]:
            failures.append(f"{feed_name}: baseline SHA-256 does not match receipt.json originalSha256")
        if comp["errors"]:
            failures.extend(comp["errors"])
        if comp["jsonNonAppEqual"] and not comp["rawOutsideAppBytesUnchanged"]:
            warnings.append(
                f"{feed_name}: semantic JSON non-app content is 100% identical to baseline and ECDSA signature is valid, "
                f"but raw bytes outside 'app' changed ({comp['baselineBytes']} B -> {comp['candidateBytes']} B)."
            )
        feed_audits.append(comp)

    feeds_summary = {
        "receiptVersion": receipt.get("version"),
        "receiptPreviousVersion": receipt.get("previousVersion"),
        "allEcdsaSignaturesValid": all(f["ecdsaSignatureValid"] for f in feed_audits),
        "allJsonNonAppPreserved": all(f["jsonNonAppEqual"] for f in feed_audits),
        "allRawNonAppBytesPreserved": all(f["rawOutsideAppBytesUnchanged"] for f in feed_audits),
        "feeds": feed_audits,
    }
    return {
        "passed": len(failures) == 0,
        "version": exp_version,
        "stagingCiDir": str(staging_ci),
        "stagingFeedsDir": str(staging_feeds),
        "baselineWtRoot": str(wt_root),
        "windowsCi": {
            "sha256SumsFileSha256": _sha_and_size(win_sums_path)[1],
            "sha256SumsRows": win_checked_rows,
            "pe64Valid": pe_x64_ok,
            "zipMemberCount": len(zip_members),
            "zipExeMatchesStandalone": zip_exe_sha == exp_win_app["sha256"],
            "gameplayCatalogMatchesR33": zip_cat_sha == r33_sha,
        },
        "linuxCi": {
            "sha256SumsFileSha256": _sha_and_size(linux_dir / "SHA256SUMS")[1],
            "sha256SumsLinuxCopyIdentical": linux_sums_alt_identical,
            "sha256SumsRows": linux_checked_rows,
            "forgeChannelSignatureValid": channel_ok,
            "forgeChannelVersion": (channel_obj.get("versions") or {}).get("linux"),
            "tarMemberCount": len(tar_names),
            "elf64BinariesValid": elf_ok,
            "debArchiveHeaderValid": deb_ar_ok,
            "gameplayCatalogMatchesR33": tar_cat_bytes == r33_bytes,
        },
        "feeds": feeds_summary,
        "feedsV280": feeds_summary,
        "warnings": warnings,
        "failures": failures,
    }


# --- Post-publish verification (Requirement 3) ---


def verify_post_publish_live(
    repo_slug: str = REPO_SLUG,
    wt_root: Path | None = DEFAULT_WT_ROOT,
    workers: int = 7,
    cdn_wait_seconds: float = 15.0,
    allow_resigned_channel: bool = False,
    token: str | None = None,
    opener: Callable[..., Any] = urllib.request.urlopen,
    *,
    version: str | None = None,
    staging_ci: Path | None = None,
    expected_exe_size: int | None = None,
    expected_exe_sha256: str | None = None,
    expected_tar_size: int | None = None,
    expected_tar_sha256: str | None = None,
) -> dict[str, Any]:
    """Verify all 7 public v<version> + linux-v<version> release assets and all 3 live origin/main signed feeds."""
    if version is None:
        if PINNED_RELEASE_ASSETS is not _DEFAULT_PINNED_ASSETS_REF:
            first_tag = next((t for t in PINNED_RELEASE_ASSETS if t.startswith("v")), f"v{EXPECTED_VERSION}")
            eff_version = first_tag[1:]
        else:
            eff_version = EXPECTED_VERSION
    else:
        eff_version = version.strip()

    profile = build_version_profile(
        eff_version,
        repo_slug=repo_slug,
        staging_ci=staging_ci,
        expected_exe_size=expected_exe_size,
        expected_exe_sha256=expected_exe_sha256,
        expected_tar_size=expected_tar_size,
        expected_tar_sha256=expected_tar_sha256,
    )
    win_tag = profile["winTag"]
    linux_tag = profile["linuxTag"]
    expected_release_assets = profile["releaseAssets"]
    exp_win_app = dict(profile["winApp"])
    exp_lin_tar = dict(profile["linuxTar"])

    failures: list[str] = []
    release_reports: dict[str, Any] = {}
    download_tasks: list[dict[str, Any]] = []

    # 1. Inspect GitHub Release metadata for `v<version>` and `linux-v<version>`.
    for tag, expected_assets in expected_release_assets.items():
        try:
            meta = fetch_github_release_metadata(tag, repo_slug=repo_slug, token=token, opener=opener)
        except urllib.error.HTTPError as exc:
            failures.append(f"GitHub release `{tag}` metadata query failed: HTTP {exc.code} {exc.reason}")
            continue
        except Exception as exc:
            failures.append(f"GitHub release `{tag}` metadata query failed: {exc}")
            continue

        is_draft = bool(meta.get("draft"))
        is_prerelease = bool(meta.get("prerelease"))
        if is_draft:
            failures.append(f"GitHub release `{tag}` is still a draft")
        if tag == win_tag and is_prerelease:
            failures.append(f"Windows release `{win_tag}` must not be marked prerelease")

        hosted_assets = {a["name"]: a for a in meta.get("assets") or []}
        expected_names = {a["name"] for a in expected_assets}
        if set(hosted_assets) != expected_names:
            missing = sorted(expected_names - set(hosted_assets))
            extra = sorted(set(hosted_assets) - expected_names)
            if missing:
                failures.append(f"Release `{tag}` missing expected asset(s): {missing}")
            if extra:
                failures.append(f"Release `{tag}` has unexpected extra asset(s): {extra}")

        for exp in expected_assets:
            name = exp["name"]
            url = f"https://github.com/{repo_slug}/releases/download/{tag}/{name}"
            hosted = hosted_assets.get(name)
            can_relax_digest = (
                (allow_resigned_channel and tag == linux_tag and name in ("clonedivers-forge-channel.json", "SHA256SUMS"))
                or exp["size"] is None
                or exp["sha256"] is None
            )
            hosted_size = int(hosted["size"]) if (hosted and "size" in hosted) else 0
            hosted_digest = (hosted or {}).get("digest") or ""
            hosted_sha = (
                hosted_digest[7:].lower()
                if (isinstance(hosted_digest, str) and hosted_digest.lower().startswith("sha256:"))
                else ""
            )

            exp_size = exp["size"] if (exp["size"] is not None and not (allow_resigned_channel and tag == linux_tag and name in ("clonedivers-forge-channel.json", "SHA256SUMS"))) else hosted_size
            exp_sha = exp["sha256"] if (exp["sha256"] is not None and not (allow_resigned_channel and tag == linux_tag and name in ("clonedivers-forge-channel.json", "SHA256SUMS"))) else hosted_sha

            if not exp_sha:
                failures.append(f"Release `{tag}` asset `{name}` lacks pinned or API SHA-256 digest")

            if hosted:
                if exp["size"] is not None and not can_relax_digest and hosted_size != exp["size"]:
                    failures.append(f"Release `{tag}` asset `{name}` API size {hosted.get('size')} != {exp['size']}")
                if (
                    exp["sha256"] is not None
                    and not can_relax_digest
                    and hosted_sha
                    and hosted_sha != exp["sha256"]
                ):
                    failures.append(
                        f"Release `{tag}` asset `{name}` API digest {hosted_digest} != sha256:{exp['sha256']}"
                    )

            download_tasks.append(
                {
                    "tag": tag,
                    "name": name,
                    "kind": exp["kind"],
                    "url": url,
                    "expectedSize": exp_size,
                    "expectedSha256": exp_sha or ("0" * 64),
                    "expectedRows": exp.get("expectedRows"),
                }
            )

        release_reports[tag] = {
            "tag": tag,
            "draft": is_draft,
            "prerelease": is_prerelease,
            "hostedAssetCount": len(hosted_assets),
            "expectedAssetCount": len(expected_assets),
        }

    # 2. Full-stream anonymous HTTPS download of all 7 release assets in parallel.
    def _download_asset(task: dict[str, Any]) -> dict[str, Any]:
        retain = 65536 if task["kind"] in ("sha256sums", "forge-channel") else 0
        res = stream_verify_https_url(
            url=task["url"],
            expected_bytes=task["expectedSize"],
            expected_sha256=task["expectedSha256"],
            context=f"{task['tag']}/{task['name']}",
            capture_bytes=64,
            retain_full_body_limit=retain,
            opener=opener,
        )
        res.pop("headBytes", None)
        body = res.pop("bodyBytes", None)
        res["tag"] = task["tag"]
        res["name"] = task["name"]
        res["kind"] = task["kind"]
        res["bodyText"] = body.decode("utf-8") if body is not None else None
        res["expectedRows"] = task.get("expectedRows")
        return res

    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, workers)) as pool:
        asset_results = list(pool.map(_download_asset, download_tasks))

    by_tag_name = {(r["tag"], r["name"]): r for r in asset_results}

    # Cross-bind streamed Clonedivers.exe and Clonedivers-linux-x64.tar.gz into dynamic profile expectations if unpinned
    streamed_win_exe = by_tag_name.get((win_tag, "Clonedivers.exe"))
    if streamed_win_exe and streamed_win_exe.get("ok"):
        if exp_win_app["size"] is None:
            exp_win_app["size"] = streamed_win_exe["streamedBytes"]
        if exp_win_app["sha256"] is None:
            exp_win_app["sha256"] = streamed_win_exe["streamedSha256"]

    streamed_lin_tar = by_tag_name.get((linux_tag, "Clonedivers-linux-x64.tar.gz"))
    if streamed_lin_tar and streamed_lin_tar.get("ok"):
        if exp_lin_tar["size"] is None:
            exp_lin_tar["size"] = streamed_lin_tar["streamedBytes"]
        if exp_lin_tar["sha256"] is None:
            exp_lin_tar["sha256"] = streamed_lin_tar["streamedSha256"]

    for r in asset_results:
        expected_rows = r.pop("expectedRows", None)
        body_text = r.pop("bodyText", None)
        if not r["ok"]:
            failures.append(f"{r['context']}: {r.get('error')}")
            continue

        if r["kind"] == "forge-channel":
            ch_ok, ch_errs, _ = verify_forge_channel_metadata(
                body_text or "",
                expected_tag=linux_tag,
                expected_version=eff_version,
                expected_arch="x64",
                expected_tar_size=exp_lin_tar["size"],
                expected_tar_sha256=exp_lin_tar["sha256"],
                spki_b64=PRODUCTION_PUBLIC_KEY_SPKI_B64,
            )
            r["ecdsaSignatureValid"] = ch_ok
            if not ch_ok:
                r["ok"] = False
                failures.extend([f"{linux_tag}/clonedivers-forge-channel.json: {e}" for e in ch_errs])

        elif r["kind"] == "sha256sums":
            try:
                parsed_rows = parse_sha256sums(body_text or "")
                r["parsedRows"] = parsed_rows
                for sibling_name, recorded_sha in parsed_rows.items():
                    sibling = by_tag_name.get((r["tag"], sibling_name))
                    if not sibling:
                        failures.append(f"{r['context']}: unknown file {sibling_name!r} in SHA256SUMS")
                    elif sibling.get("streamedSha256") != recorded_sha:
                        failures.append(
                            f"{r['context']}: SHA256SUMS digest for {sibling_name} ({recorded_sha}) "
                            f"!= streamed digest ({sibling.get('streamedSha256')})"
                        )
                if expected_rows and not allow_resigned_channel and parsed_rows != expected_rows:
                    failures.append(f"{r['context']}: SHA256SUMS rows differ from pinned CI rows")
            except ValueError as exc:
                r["ok"] = False
                failures.append(f"{r['context']}: {exc}")

    # 3. Verify all 3 live `origin/main` signed feeds via GitHub Contents API + raw.githubusercontent.com.
    feed_reports: list[dict[str, Any]] = []
    has_baseline = wt_root is not None and all((wt_root / f).is_file() for f in FEEDS)

    for feed_name in FEEDS:
        api_url = f"https://api.github.com/repos/{repo_slug}/contents/{feed_name}?ref=main"
        try:
            _, api_bytes = fetch_github_json(
                api_url,
                token=token,
                accept="application/vnd.github.raw+json",
                opener=opener,
            )
        except Exception as exc:
            failures.append(f"Live API feed `{feed_name}` fetch failed: {exc}")
            continue

        # Fetch cache-busted raw.githubusercontent.com feed (poll briefly if Fastly CDN lags right after push).
        raw_bytes: bytes | None = None
        deadline = time.monotonic() + max(0.0, cdn_wait_seconds)
        raw_err = ""
        while True:
            raw_url = f"https://raw.githubusercontent.com/{repo_slug}/main/{feed_name}?t={int(time.time() * 1000)}"
            raw_req = urllib.request.Request(
                raw_url,
                headers={
                    "User-Agent": USER_AGENT,
                    "Cache-Control": "no-cache",
                    "Pragma": "no-cache",
                    "Accept-Encoding": "identity",
                },
            )
            try:
                with opener(raw_req, timeout=30) as resp:
                    raw_bytes = resp.read()
                try:
                    raw_parsed = parse_json_strict(raw_bytes.decode("utf-8"))
                    if (raw_parsed.get("app") or {}).get("version") == eff_version:
                        break
                except Exception:
                    pass
            except Exception as exc:
                raw_err = str(exc)

            if time.monotonic() >= deadline:
                break
            time.sleep(2.0)

        if raw_bytes is None:
            failures.append(f"Live raw CDN feed `{feed_name}` fetch failed: {raw_err}")
            continue

        baseline_bytes = (wt_root / feed_name).read_bytes() if has_baseline and wt_root is not None else api_bytes
        api_check = compare_feed_against_baseline(
            baseline_bytes,
            api_bytes,
            feed_name,
            expected_app=exp_win_app,
            spki_b64=PRODUCTION_PUBLIC_KEY_SPKI_B64,
        )
        raw_obj = parse_json_strict(raw_bytes.decode("utf-8"))
        api_obj = parse_json_strict(api_bytes.decode("utf-8"))
        api_equals_raw = api_obj == raw_obj
        if not api_equals_raw:
            failures.append(
                f"Live raw CDN feed `{feed_name}` disagrees with GitHub Contents API "
                f"(raw app.version={(raw_obj.get('app') or {}).get('version')!r})"
            )
        if api_check["errors"]:
            failures.extend(api_check["errors"])

        api_check["apiEqualsRawCdn"] = api_equals_raw
        api_check["rawCdnSha256"] = hashlib.sha256(raw_bytes).hexdigest()
        api_check["baselineChecked"] = has_baseline
        feed_reports.append(api_check)

    verified_assets = sum(1 for r in asset_results if r["ok"])
    verified_feeds = sum(
        1 for f in feed_reports if not f["errors"] and f.get("apiEqualsRawCdn") and f.get("ecdsaSignatureValid")
    )

    return {
        "passed": len(failures) == 0 and verified_assets == 7 and verified_feeds == 3,
        "utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "version": eff_version,
        "repo": repo_slug,
        "publicReleaseAssetsExpected": 7,
        "publicReleaseAssetsVerified": verified_assets,
        "signedFeedsExpected": 3,
        "signedFeedsVerified": verified_feeds,
        "releases": release_reports,
        "assets": asset_results,
        "feeds": feed_reports,
        "failures": failures,
    }


def run_dry_run(
    wt_root: Path = DEFAULT_WT_ROOT,
    staging_ci: Path = DEFAULT_STAGING_CI,
    staging_feeds: Path = DEFAULT_STAGING_FEEDS,
    *,
    version: str = DEFAULT_VERSION,
    previous_version: str | None = None,
) -> dict[str, Any]:
    """Offline dry-run verifying the 7 release assets and 4 ECDSA P-256 signatures locally."""
    staged = audit_staged_ci_and_feeds(
        wt_root=wt_root,
        staging_ci=staging_ci,
        staging_feeds=staging_feeds,
        version=version,
        previous_version=previous_version,
    )
    profile = build_version_profile(version, previous_version=previous_version, staging_ci=staging_ci)
    total_pinned = sum(len(v) for v in profile["releaseAssets"].values())
    return {
        "mode": "dry-run",
        "version": version,
        "passed": staged["passed"] and total_pinned == 7,
        "pinnedReleaseAssetCount": total_pinned,
        "pinnedFeeds": list(FEEDS),
        "stagedAudit": staged,
    }


def generate_byte_preserved_feeds(
    wt_root: Path,
    staging_feeds: Path,
    output_dir: Path,
) -> list[dict[str, Any]]:
    """Produce 2-space byte-preserved feeds using the existing valid ECDSA signature from staging_feeds."""
    staged_sample = parse_json_strict((staging_feeds / "manifest.json").read_text(encoding="utf-8"))
    staged_app = staged_sample["app"]
    sig = staged_app["signature"]
    if not verify_release_signature(
        staged_app["channel"],
        staged_app["version"],
        staged_app["url"],
        int(staged_app["size"]),
        staged_app["sha256"],
        sig,
    ):
        raise ValueError("Staged manifest.json signature failed ECDSA P-256 verification")

    expected_app = {
        "channel": staged_app["channel"],
        "version": staged_app["version"],
        "url": staged_app["url"],
        "size": int(staged_app["size"]),
        "sha256": staged_app["sha256"],
    }
    output_dir.mkdir(parents=True, exist_ok=True)
    results: list[dict[str, Any]] = []
    for feed_name in FEEDS:
        orig_bytes = (wt_root / feed_name).read_bytes()
        text = orig_bytes.decode("utf-8")
        parsed = parse_json_strict(text)
        old_app = parsed["app"]
        new_app = dict(
            old_app,
            version=expected_app["version"],
            url=expected_app["url"],
            size=expected_app["size"],
            sha256=expected_app["sha256"],
            signature=sig,
        )
        start, end = app_span(text)
        newline = "\r\n" if "\r\n" in text else "\n"
        replacement = json.dumps(new_app, indent=2, ensure_ascii=False).replace("\n", newline + "  ")
        updated_bytes = (text[:start] + replacement + text[end:]).encode("utf-8")
        comp = compare_feed_against_baseline(orig_bytes, updated_bytes, feed_name, expected_app=expected_app)
        if comp["errors"] or not comp["rawOutsideAppBytesUnchanged"]:
            raise ValueError(f"Byte-preserved feed self-check failed for {feed_name}: {comp['errors']}")
        out_path = output_dir / feed_name
        out_path.write_bytes(updated_bytes)
        results.append(comp)
    return results


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    mode_group = parser.add_mutually_exclusive_group()
    mode_group.add_argument(
        "--post-publish",
        action="store_true",
        help="Verify all 7 public v<version> + linux-v<version> release assets and 3 live origin/main signed feeds (default).",
    )
    mode_group.add_argument(
        "--pre-publish",
        action="store_true",
        help="Run full-stream anonymous HTTPS readback of all backing URLs + staged CI/feeds audit.",
    )
    mode_group.add_argument(
        "--dry-run",
        action="store_true",
        help="Run offline verification of the 7 release assets and ECDSA P-256 signatures against local staging.",
    )
    parser.add_argument("--version", default=DEFAULT_VERSION, help="Target release version X.Y.Z (default: 2.9.0)")
    parser.add_argument("--previous-version", default=None, help="Optional expected previous version X.Y.Z")
    parser.add_argument("--repo", default=REPO_SLUG, help="GitHub owner/repo slug")
    parser.add_argument("--wt-root", type=Path, default=DEFAULT_WT_ROOT, help="Repository root")
    parser.add_argument("--staging-ci", type=Path, default=None, help="Optional staged CI directory (win/ and linux/)")
    parser.add_argument(
        "--staging-feeds", type=Path, default=None, help="Optional staged pre-signed feeds directory"
    )
    parser.add_argument("--expected-exe-size", type=int, default=None, help="Optional pinned Clonedivers.exe byte size")
    parser.add_argument("--expected-exe-sha256", default=None, help="Optional pinned Clonedivers.exe SHA-256")
    parser.add_argument("--expected-tar-size", type=int, default=None, help="Optional pinned Linux tar.gz byte size")
    parser.add_argument("--expected-tar-sha256", default=None, help="Optional pinned Linux tar.gz SHA-256")
    parser.add_argument("--workers", type=int, default=7, help="Concurrent HTTPS download workers")
    parser.add_argument(
        "--cdn-wait-seconds",
        type=float,
        default=15.0,
        help="Max seconds to poll raw.githubusercontent.com for CDN propagation right after push",
    )
    parser.add_argument(
        "--allow-resigned-channel",
        action="store_true",
        help="Allow freshly re-signed clonedivers-forge-channel.json / Linux SHA256SUMS digest if ECDSA signature & tarball match",
    )
    parser.add_argument(
        "--include-backing-packs",
        action="store_true",
        help="In post-publish mode, also re-stream all backing gameplay & appearance pack assets",
    )
    parser.add_argument(
        "--use-env-token",
        action="store_true",
        help="Use GITHUB_TOKEN/GH_TOKEN for GitHub API metadata calls only (asset streams remain anonymous)",
    )
    parser.add_argument(
        "--emit-byte-preserved-feeds",
        type=Path,
        default=None,
        help="Optional output directory to write surgical app-span byte-preserved feeds",
    )
    parser.add_argument("--json-out", type=Path, default=None, help="Optional JSON receipt output path")
    args = parser.parse_args(argv)

    ver = args.version.strip()
    staging_ci = args.staging_ci
    staging_feeds = args.staging_feeds
    if staging_ci is None:
        staging_ci = V280_STAGING_CI if ver == "2.8.0" else DEFAULT_STAGING_CI
    if staging_feeds is None:
        staging_feeds = V280_STAGING_FEEDS if ver == "2.8.0" else DEFAULT_STAGING_FEEDS

    token = (os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")) if args.use_env_token else None

    if args.dry_run:
        report = run_dry_run(
            wt_root=args.wt_root,
            staging_ci=staging_ci,
            staging_feeds=staging_feeds,
            version=ver,
            previous_version=args.previous_version,
        )
        if args.json_out:
            args.json_out.parent.mkdir(parents=True, exist_ok=True)
            args.json_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        status = "PASS" if report["passed"] else "FAIL"
        print(
            f"[{status}] v{ver} dry-run: pinned_release_assets={report['pinnedReleaseAssetCount']} "
            f"staged_ci_ok={report['stagedAudit']['passed']} "
            f"ecdsa_feeds_ok={report['stagedAudit']['feeds']['allEcdsaSignaturesValid']}"
        )
        for w in report["stagedAudit"]["warnings"]:
            print(f"NOTE: {w}")
        for f in report["stagedAudit"]["failures"]:
            print(f"FAIL: {f}")
        return 0 if report["passed"] else 1

    if args.pre_publish:
        t0 = time.monotonic()
        backing = audit_published_backing_urls(
            wt_root=args.wt_root,
            workers=args.workers,
            token=token,
            version=ver,
        )
        staged = audit_staged_ci_and_feeds(
            wt_root=args.wt_root,
            staging_ci=staging_ci,
            staging_feeds=staging_feeds,
            version=ver,
            previous_version=args.previous_version,
        )
        preserved_feeds: list[dict[str, Any]] | None = None
        if args.emit_byte_preserved_feeds is not None:
            preserved_feeds = generate_byte_preserved_feeds(
                wt_root=args.wt_root,
                staging_feeds=staging_feeds,
                output_dir=args.emit_byte_preserved_feeds,
            )
        overall_passed = backing["passed"] and staged["passed"]
        report = {
            "schema": "clonedivers-pre-publish-audit-v2",
            "version": ver,
            "utc": dt.datetime.now(dt.timezone.utc).isoformat(),
            "elapsedSeconds": round(time.monotonic() - t0, 2),
            "passed": overall_passed,
            "publishedBackingAudit": backing,
            "stagedCiAndFeedsAudit": staged,
        }
        if preserved_feeds is not None:
            report["remediatedBytePreservedFeeds"] = {
                "outputDir": str(args.emit_byte_preserved_feeds),
                "allRawOutsideAppBytesUnchanged": all(x["rawOutsideAppBytesUnchanged"] for x in preserved_feeds),
                "allEcdsaSignaturesValid": all(x["ecdsaSignatureValid"] for x in preserved_feeds),
                "feeds": preserved_feeds,
            }
        if args.json_out:
            args.json_out.parent.mkdir(parents=True, exist_ok=True)
            args.json_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

        status = "PASS" if overall_passed else "FAIL"
        print(
            f"[{status}] v{ver} pre-publish audit ({report['elapsedSeconds']}s): "
            f"backing_assets={backing['totalAssetsVerified']}/{backing['totalAssetsExpected']} "
            f"(cdelta1_headers={backing['cdelta1HeadersVerified']}) | "
            f"staged_ci_and_ecdsa_ok={staged['passed']}"
        )
        for w in staged["warnings"]:
            print(f"NOTE: {w}")
        for f in backing["failures"] + staged["failures"]:
            print(f"FAIL: {f}")
        return 0 if overall_passed else 1

    # Default: post-publish verification
    wt_arg = args.wt_root if (args.wt_root and args.wt_root.exists()) else None
    report = verify_post_publish_live(
        repo_slug=args.repo,
        wt_root=wt_arg,
        workers=args.workers,
        cdn_wait_seconds=args.cdn_wait_seconds,
        allow_resigned_channel=args.allow_resigned_channel,
        token=token,
        version=ver,
        staging_ci=staging_ci if (staging_ci and staging_ci.is_dir()) else None,
        expected_exe_size=args.expected_exe_size,
        expected_exe_sha256=args.expected_exe_sha256,
        expected_tar_size=args.expected_tar_size,
        expected_tar_sha256=args.expected_tar_sha256,
    )
    if args.include_backing_packs and wt_arg is not None:
        backing = audit_published_backing_urls(wt_root=wt_arg, workers=args.workers, token=token, version=ver)
        report["publishedBackingAudit"] = backing
        report["passed"] = bool(report["passed"] and backing["passed"])
        report["failures"].extend(backing["failures"])

    if args.json_out:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    status = "PASS" if report["passed"] else "FAIL"
    print(
        f"[{status}] v{ver} post-publish verification: "
        f"release_assets={report['publicReleaseAssetsVerified']}/{report['publicReleaseAssetsExpected']} "
        f"signed_feeds={report['signedFeedsVerified']}/{report['signedFeedsExpected']}"
    )
    for f in report["failures"]:
        print(f"FAIL: {f}")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
