#!/usr/bin/env python3
"""Build same-name Empire r69 archive replacements for both Lambda variants.

Keep the personnel ship's shared Pelican animation skeleton unchanged. Only
its UNIT gains visual leaves, driven by empire-camera-pullback. Extraction
already has two keyed joints, with the wing geometry baked 135 degrees down.
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import struct

import numpy as np

import build_lambda_r55 as r55
import empire_port as archive
from stage_and_verify_r55 import PROFILES, murmur64a
from verify_candidate import pointers

MANIFEST = Path(__file__).resolve().parents[2] / "Clonedivers/Resources/hellforge-empire-r69.json"
MAIN = "9ba626afa44a3aa3.patch_"
ANIMS = MAIN + "1036"
UNITS = MAIN + "1038"
GPU = UNITS + ".gpu_resources"
PERSONNEL = 0x18F11A4E18192CFE
EXTRACTION = 0xEF3A4136B21592CB
WING_NAMES = ("empire_lambda_port", "empire_lambda_starboard")
PIVOTS = np.array([[-2.75, 0, 0.82384497], [2.75, 0, 0.82384497]], dtype="<f4")
FLIGHT_DEG = 123.0
CLIPS_SHA = "b64517af8e21048d50577c86c9c183777f595fa0987b819965736195f5e6776d"


def require(ok: bool, message: str) -> None:
    if not ok:
        raise ValueError(message)


def u32(data: bytes, at: int) -> int:
    return struct.unpack_from("<I", data, at)[0]


def add_hinges(unit: bytes) -> bytes:
    """Append a replacement scene graph and skin. All old node indices survive."""
    sg = u32(unit, 52)
    count = u32(unit, sg)
    skin, = pointers(unit, 88)
    require(count == 137 and struct.unpack_from("<4I", unit, skin) == (5, 16, 336, 356),
            "unexpected personnel skin")
    require(struct.unpack_from("<16I", unit, skin + 336) ==
            (13, 9, 39, 40, 37, 2, 20, 1, 24, 5, 0, 0, 1, 2, 3, 4), "unexpected ramp remap")
    local = sg + 16
    world = local + count * 64
    parents = world + count * 64
    names = parents + count * 4
    chassis = np.frombuffer(unit, "<f4", 16, world + 13 * 64).reshape(4, 4)
    require(u32(unit, names + 13 * 4) == murmur64a("chassi") >> 32 and
            np.array_equal(chassis[:3], np.eye(4)[:3]), "unexpected chassis basis")
    hashes = [murmur64a(name) >> 32 for name in WING_NAMES]
    require(set(hashes).isdisjoint(struct.unpack_from("<137I", unit, names)), "duplicate hinges")
    poses = np.tile(np.eye(4, dtype="<f4"), (2, 1, 1))
    poses[:, 3, :3] = PIVOTS
    binds = poses.copy()
    binds[:, 3, :3] *= -1
    locals_ = b"".join(struct.pack("<16f", 1, 0, 0, 0, 1, 0, 0, 0, 1,
                                   *(pivot - chassis[3, :3]), 1, 1, 1, 0) for pivot in PIVOTS)
    out = bytearray(unit)
    out.extend(bytes(-len(out) % 16))
    struct.pack_into("<I", out, 52, len(out))
    out += struct.pack("<4I", count + 2, 0, 0, 0)
    out += unit[local:world] + locals_
    out += unit[world:parents] + poses.tobytes()
    out += unit[parents:names] + struct.pack("<HH", 1, 13) * 2
    out += unit[names:names + count * 4] + struct.pack("<2I", *hashes)
    out.extend(bytes(-len(out) % 16))
    struct.pack_into("<I", out, 88, len(out))
    out += struct.pack("<8I", 1, 16, 0, 0, 7, 16, 464, 492)
    out += unit[skin + 16:skin + 336] + binds.tobytes()
    out += struct.pack("<7I", 13, 9, 39, 40, 37, count, count + 1)
    # Draw palette 0 now has chassis, port and starboard. Palette 1 is the ramp.
    out += struct.pack("<13I", 2, 20, 3, 32, 5, 0, 5, 6, 0, 1, 2, 3, 4)
    out.extend(bytes(-len(out) % 16))
    return bytes(out)


def skin_wings(unit: bytes, gpu: bytearray, start: int, size: int) -> tuple[int, int]:
    """The nine LODs share vertices. Split draw 0 by side, never by LOD."""
    layout, = pointers(unit, 92)
    meshes = pointers(unit, 100)
    vo, vb, io, ib = struct.unpack_from("<4I", unit, layout + 416)
    require(len(meshes) == 9 and u32(unit, layout + 356) == 28 and
            max(vo + vb, io + ib) <= size, "unexpected vertex layout")
    count = u32(unit, meshes[0] + u32(unit, meshes[0] + 124) + 8)
    require(0 < count * 28 < vb, "invalid wing span")
    vertices = np.ndarray((count, 28), "u1", gpu, start + vo)
    x = np.ndarray(count, "<f4", gpu, start + vo, (28,))
    require(np.all(vertices[:, 20:] == [0, 60, 0, 0, 0, 0, 0, 0]) and
            np.all(np.isfinite(x) & (np.abs(x) > 0.1)), "unexpected wing weights or positions")
    left = x < 0
    for mesh in meshes:
        groups = mesh + u32(unit, mesh + 124)
        require(u32(unit, mesh + 60) == 0 and u32(unit, mesh + 120) == 14, "unexpected LOD")
        mat, base, n, first, length, palette = struct.unpack_from("<6I", unit, groups)
        require((mat, base, n, palette) == (0, 0, count, 0) and (first + length) * 2 <= ib,
                "wing vertex span differs across LODs")
        faces = np.frombuffer(gpu, "<u2", length, start + io + first * 2).reshape(-1, 3)
        require(faces.max() < n and np.all(left[faces] == left[faces[:, :1]]),
                "triangle crosses hinges")
        require(all(u32(unit, groups + i * 24 + 4) >= n for i in range(1, 14)),
                "other draws use wing vertices")
    vertices[:, 24] = np.where(left, 1, 2)
    return int(left.sum()), int((~left).sum())


def retarget_clip(clip: bytes) -> bytes:
    """Retain the shipped 30 Hz timing, both copies and all non-wing channels."""
    half = len(clip) // 2
    require(clip[16:half] == clip[half + 16:] and u32(clip, 4) == 136 and
            clip[half - 6:half] == struct.pack("<HI", 3, half - 4), "unexpected clip sections")
    # 3 compression flags per bone. Uncompressed T/Q/S take 6/12/6 more bytes.
    flags = int.from_bytes(clip[26:77], "little")
    initial = 78 + 134 * 16 + sum((6, 12, 6)[i % 3] for i in range(134 * 3) if not flags >> i & 1)
    if flags >> 402 == 63:
        require(clip[initial:initial + 32] == bytes.fromhex(r55.ADDITIVE_IDENTITY_HEX) * 2,
                "non-identity additive wings")
        return clip
    require(flags >> 402 == 0, "mixed wing compression")
    out = bytearray(clip)
    # r69 keys run from the 135-degree mesh bind to a 135.53-degree fold.
    # Map the actual keyed interval to [12, 135] without changing the curve.
    old_half_angle = math.atan2(0.9256376028060913, 0.3784111440181732)

    def rewrite(at: int, sign: int) -> None:
        x, y, z, w = struct.unpack_from("<4f", clip, at)
        fold = math.atan2(sign * y, w) / old_half_angle
        require(x == z == 0 and 0 <= fold <= 1 and abs(y*y + w*w - 1) < 1e-6, "bad wing key")
        angle = math.radians(135 - FLIGHT_DEG * (1 - fold)) / 2
        q = struct.pack("<4f", 0, sign * math.sin(angle), 0, math.cos(angle))
        out[at:at + 16] = out[half + at:half + at + 16] = q

    rewrite(initial + 12, 1)
    rewrite(initial + 52, -1)
    start = clip.find(struct.pack("<HI", 5, 134), initial + 80, half - 6)
    if start >= 0:
        require((half - 6 - start) % 52 == 0, "invalid rotation tail")
        for offset in range(start, half - 6, 26):
            tag, bone = struct.unpack_from("<HI", clip, offset)
            require(tag == 5 and bone in (134, 135), "unexpected animation channel")
            rewrite(offset + 10, 1 if bone == 134 else -1)
    return bytes(out)


def make_animations(path: Path, output: Path) -> None:
    raw = path.read_bytes()
    clips = {r[:2]: raw[r[2]:r[2] + r[7]] for r in archive.directory(path) if r[1] == r55.ANIMATION}
    pin = archive.sha(b"".join(struct.pack("<Q", key[0]) + clip for key, clip in clips.items()))
    require(len(clips) == 66 and pin == CLIPS_SHA, "not the Empire r69 Lambda animation set")
    r55.repack_main_preserving_companions(path, {k: retarget_clip(v) for k, v in clips.items()}, output)


def source_files(pack: dict, cache: Path, tier: str) -> dict[str, Path]:
    require((pack["name"], pack["gameBuild"], pack["version"]) ==
            ("EmpireDivers Forge", "25480438", "2026.12.20-r69"), "requires Empire r69")
    paths = {}
    for name in (ANIMS, UNITS, GPU):
        entry, = [f for f in pack["files"] if f["name"] == name and tier in f["textureProfiles"]]
        require(entry["modes"] == ["empire"], "requires Empire-only files")
        path = cache / entry["sha256"]
        require(path.stat().st_size == entry["size"] and r55.file_sha256(path) == entry["sha256"],
                f"bad input for {tier}/{name}")
        paths[name] = path
    return paths


def build(cache: Path, output: Path) -> dict:
    pack = json.loads(MANIFEST.read_text(encoding="utf-8-sig"))["pack"]
    require(not output.resolve().is_relative_to(cache.resolve()), "use a separate output directory")
    results = {}
    for tier in PROFILES:
        src = source_files(pack, cache, tier)
        dst = output / tier
        m = src[UNITS].read_bytes()
        gpu = bytearray(src[GPU].read_bytes())
        row, = [r for r in archive.directory(src[UNITS]) if r[:2] == (PERSONNEL, archive.UNIT)]
        unit = m[row[2]:row[2] + row[7]]
        replacement = add_hinges(unit)
        left, right = skin_wings(unit, gpu, row[4], row[9])
        require(archive.unit_safe((replacement, b"", gpu[row[4]:row[4] + row[9]]), unit),
                "unsafe personnel UNIT")
        make_animations(src[ANIMS], dst / ANIMS)
        r55.repack_main_preserving_companions(src[UNITS], {row[:2]: replacement}, dst / UNITS)
        (dst / GPU).write_bytes(gpu)
        results[tier] = {
            "portVertices": left, "starboardVertices": right,
            "files": [{"name": name, "baseSha256": path.name, "bytes": (dst / name).stat().st_size,
                       "sha256": r55.file_sha256(dst / name)} for name, path in src.items()],
        }
    receipt = {"base": pack["version"], "mode": "empire", "flightDegrees": FLIGHT_DEG, "tiers": results}
    (output / "lambda.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf8", newline="\n")
    return receipt


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, required=True, help="read-only SHA-256 blob cache")
    parser.add_argument("--output", type=Path, required=True, help="directory outside the cache")
    args = parser.parse_args()
    print(json.dumps(build(args.cache, args.output), indent=2))
