"""Read-only preflight for one explicitly pinned, reversible asset triplet."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
import struct

MAIN = re.compile(r"([0-9a-f]{16})\.patch_(\d+)")
SUFFIXES = ("", ".stream", ".gpu_resources")


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def verify_row(source: Path, target: Path, pin: dict) -> None:
    if source.stat().st_size != pin["size"] or digest(source) != pin["sha256"]:
        raise ValueError("Asset overlay source pin mismatch")
    actual = digest(target) if target.exists() else None
    if actual != pin["previousSha256"]:
        raise ValueError("Asset overlay target preimage changed")


def plan(directory: Path, manifest: Path, expected_sha256: str,
         prepared: dict, target: Path, mods: Path,
         occupied_targets: list[Path]) -> tuple[list[tuple[Path, Path]], dict]:
    """Validate without creating directories, backups, settings or installed files."""
    manifest_bytes = manifest.read_bytes()
    if hashlib.sha256(manifest_bytes).hexdigest() != expected_sha256:
        raise ValueError("Asset overlay manifest pin mismatch")
    doc = json.loads(manifest_bytes)
    selection = prepared["selection"]
    if (doc["format"] != 1 or doc["mode"] != selection["Mode"]
            or doc["gameBuild"] != selection["GameBuild"]
            or doc["baseManifestSha256"] != selection["ManifestSha256"]):
        raise ValueError("Asset overlay mode/build/base selection mismatch")
    match = MAIN.fullmatch(doc["main"])
    if not match:
        raise ValueError("Asset overlay main must be a plain archive filename")
    base, number = match[1], int(match[2])
    expected_names = {doc["main"] + suffix for suffix in SUFFIXES}
    if set(doc["files"]) != expected_names:
        raise ValueError("Asset overlay requires exactly one complete triplet")
    selected = [MAIN.fullmatch(row["Name"]) for row in selection["Files"]]
    selected = [m for m in selected if m and m[1] == base]
    if not selected or number <= max(int(m[2]) for m in selected):
        raise ValueError("Asset overlay must follow selected base patches")
    directory = directory.resolve(strict=True)
    target = target.resolve(strict=True)
    mods = mods.resolve(strict=True)
    if not target.is_relative_to(mods) or target == mods:
        raise ValueError("Asset overlay target must be the selected mode directory")
    occupied = {p.resolve() for p in occupied_targets}
    for candidate in mods.rglob("*.patch_*"):
        if candidate.name in expected_names and candidate.parent.resolve() != target:
            raise ValueError("Asset overlay filename collides with another mod")
        other = MAIN.fullmatch(candidate.name)
        if (candidate.parent.resolve() == target and other and other[1] == base
                and int(other[2]) > number):
            raise ValueError("Asset overlay has a later installed patch")
    rows, pins = [], {}
    for name in sorted(expected_names):
        source = (directory / name).resolve(strict=True)
        destination = (target / name).resolve()
        if destination != target / name:
            raise ValueError("Asset overlay target alias changes the approved filename")
        if source.parent != directory or destination.parent != target or destination in occupied:
            raise ValueError("Asset overlay path escapes or duplicates a staged target")
        pin = doc["files"][name]
        if (not isinstance(pin["size"], int) or pin["size"] < 0
                or not re.fullmatch(r"[0-9a-f]{64}", pin["sha256"])
                or (pin["previousSha256"] is not None
                    and not re.fullmatch(r"[0-9a-f]{64}", pin["previousSha256"]))):
            raise ValueError("Invalid asset overlay file pin")
        verify_row(source, destination, pin)
        rows.append((source, destination))
        pins[str(destination)] = pin
    # Read only the resource directory, never shader instructions or native code.
    with (directory / doc["main"]).open("rb") as stream:
        header = stream.read(72)
        magic, types, count = struct.unpack_from("<III", header)
        if magic != 0xF0000011 or types > 1000 or not 0 < count <= 1000:
            raise ValueError("Invalid asset overlay archive directory")
        stream.seek(72 + 32 * types)
        resources = list(struct.iter_unpack("<7Q6I", stream.read(80 * count)))
    actual = [(f"{r[0]:016x}", f"{r[1]:016x}") for r in resources]
    allowed = [(r["id"], r["type"]) for r in doc["allowedResources"]]
    if (len(resources) != count or len(set(actual)) != count
            or len(set(allowed)) != len(allowed) or set(actual) != set(allowed)):
        raise ValueError("Asset overlay resource allowlist mismatch")
    return rows, {"directory": str(directory), "manifest": str(manifest.resolve()),
                  "manifestSha256": expected_sha256, "pins": pins}
