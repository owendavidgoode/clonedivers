#!/usr/bin/env python3
"""Build and audit the offline Clonedivers 25480438 r54 delta from approved r53 files."""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from collections.abc import Iterator
from contextlib import contextmanager
from functools import cache
import importlib
import json
import logging
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage, signal

sys.dont_write_bytecode = True
TOOLS = Path(__file__).resolve().parent
sys.path[:0] = [str(TOOLS), str(TOOLS / "empire-forge"), str(TOOLS / "forge-lab")]
STAGE = Path("D:/v255-staging")
R53 = STAGE / "clones-r53"
OUT = STAGE / "clones-r54"
SHARED = STAGE / "shared-aat-wreck-fix"
WRECK_MANIFEST = SHARED / "manifest-r71.json"
CACHE = STAGE / "unified-blob-pool"
BLOBS = OUT / "blobs"
QA = Path("C:/Users/goode/Clonedivers-QA")
GAME = QA / "project/HellForge/game/data"
INDEX = QA / "project/empire-forge/clones/verification/native-index-25480438.json"
PRIVATE = GAME.parent.parent / "mods/imperial-command-voice-local"
AUDIT = STAGE / "w4_vanilla_vo_audit.json"
BASE = R53 / "hellforge-clones-r53.json"
CATALOG = OUT / "hellforge-clones-r54.json"
CODEC = STAGE / "w4-codec/EmpireBC.exe"
SDK = QA / "toolchains/dotnet8-sdk-8.0.428/sdk"
os.environ["VGMSTREAM_CLI"] = str(QA / "tools/vgmstream-r2117/unpacked/vgmstream-cli.exe")

import empire_audio_bank as B
import empire_audio_dsp as dsp
import empire_port as P
import r70_assets as ra
import r70_finish as finish
import r70_fleet as fleet
import r70_mesh as mesh
import r70_render as render
import visual_asset_audit as visual_audit
import visuals_v25 as V
from clonewars_v23 import build_skybox_units as sky
from empire_audio_bank import BANK, STREAM, Bank, digest, sha, stem
from r70_assets import Key, Parts, save
from visuals_v25 import MAT, TEX, UNIT, require, u

A = B.audit
film = importlib.import_module("audit_pack_audio_content")
dds = render.dds
VERSION = "2026.12.20-r54"
MODES = ["clonedivers", "commandos"]
PROFILES = tuple(finish.PROFILES)
URL = f"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{VERSION}-files/"
ROOTS = [
    STAGE / "release-assets/pack-2026.12.20-r53-files", GAME,
    Path("D:/v254-staging/release-assets/pack-2026.12.20-r52-files"),
    Path("D:/v254-staging/release-assets/pack-2026.12.20-r70-files"),
    Path("D:/Clonedivers-v252-blob-cache"),
    Path("D:/v254-staging/w5/inputs"),
    QA / "project/Clonedivers-HellForge-cache/downloads",
    Path("D:/ClaudeWork/swarm-packs/blob-cache"),
    Path("D:/ClaudeWork/clonedivers-2.4-qa/persistent/remediation91/c02/tier-delta"),
    Path("D:/ClaudeWork/swarm-packs/audio-final-03/empire-r59-local03/launcher/lighter"),
    Path("D:/Clonedivers-HellForge-cache/exports/attachment-fix-2d5daeee3e59495d8ff2fc84c792960a"),
    QA / "project/HellForge/mods/empire-2f0469be18ac4acb8f0601fc33e4e061",
    QA / "project/HellForge/mods/commandos-b42be6e37075472d936fb4f57cc5bc0a",
    QA / "qa/r22-24/HellForge/mods/commandos-e99f990472be48e2bedf94073495c317",
]
HEADER = struct.pack("<III60x", 0xF0000011, 0, 0)
type Archive = dict[Key, P.Resource | P.Generated]


def base_catalog() -> dict:
    """Recover the unchanged slots 0..60 used by the r53 regression tests."""
    require(digest(BASE) == "68986be39775d96a78309b5d39ee76427ccd855b5dd688c1093237c1cf2d0676",
            "The pinned r53 catalog has changed")
    doc = json.loads(BASE.read_bytes())
    pack = doc["pack"]
    pack["files"] = [e for e in pack["files"] if slot(e["name"]) < 61]
    pack["totalSize"] = sum(e["size"] for e in pack["files"])
    return doc


def slot(name: str) -> int:
    return int(name.split("patch_")[1].split(".")[0])


def patch(number: int, tier: str = "audio") -> Path:
    return OUT / "patches" / tier / stem(number)


def companions(path: Path) -> Iterator[Path]:
    for suffix in P.SUFFIXES:
        yield path.with_name(path.name + suffix)


def file_info(path: Path) -> dict:
    return dict(name=path.name, size=path.stat().st_size, sha256=digest(path))


class Inputs:
    """Read SHA-addressed companions directly, including triplets split across roots."""

    def __init__(self) -> None:
        self.pack = base_catalog()["pack"]
        self.native = B.native(GAME, INDEX)
        self.files = self.pack["files"]
        self.paths: dict[str, Path] = {}
        self.verified: set[str] = set()
        self.keys: set[Key] = set()
        self.rows: dict[str, list[tuple]] = {}
        # The shared pool is read-only. Rehash each input before first use.
        self.paths.update({p.name: p for p in CACHE.iterdir() if p.is_file()})
        needed = {e["sha256"]: e["size"] for e in self.files if e["size"] and
                  (not e["name"].endswith((".gpu_resources", ".stream")) or
                   "full" in e.get("textureProfiles", PROFILES) or
                   (e["name"] in (stem(34)+".gpu_resources", stem(43)+".gpu_resources")
                    and "potato256" in e.get("textureProfiles", PROFILES)))}
        self.resolve(needed)
        streamed = set()
        for e in self.files:
            h = e["sha256"]
            if P.MAIN.fullmatch(e["name"]) and h not in self.rows:
                rows = A.parse_directory(self.checked(e))
                self.rows[h] = rows
                self.keys.update(r[:2] for r in rows)
            if h in self.rows and any(r[1] == STREAM for r in self.rows[h]):
                streamed.add(e["name"] + ".stream")
        self.resolve({e["sha256"]: e["size"] for e in self.files if e["name"] in streamed and e["size"]})
        self.full = self.stack()

    def resolve(self, needed: dict[str, int]) -> None:
        missing = {h: n for h, n in needed.items()
                   if h not in self.paths or self.paths[h].stat().st_size != n}
        if missing:
            self.paths.update(A.resolve_blob_index(missing, ROOTS))

    def checked(self, entry: dict) -> Path | None:
        if not entry["size"]:
            require(entry["sha256"] == sha(b""), "Invalid empty companion")
            return None
        h = entry["sha256"]
        if h not in self.paths:
            raise FileNotFoundError(f"Missing r52 {entry['name']} blob {h} in {ROOTS}")
        path = self.paths[h]
        if h not in self.verified:
            require(path.stat().st_size == entry["size"] and digest(path) == h,
                    f"r52 hash/size mismatch {path}")
            self.verified.add(h)
        return path

    def unit(self, uid: int, number: int, tier: str, option: str | None = None) -> Parts:
        """The potato256 profile includes separately decimated geometry."""
        entries = {e["name"]: e for e in self.files if slot(e["name"]) == number and
                   e.get("option") == option and tier in e.get("textureProfiles", PROFILES)}
        name = stem(number)
        row = next(r for r in self.rows[entries[name]["sha256"]] if r[:2] == (uid, UNIT))
        paths = tuple(self.checked(entries[name+s]) if row[7+i] else None
                      for i, s in enumerate(P.SUFFIXES))
        return P.Resource(paths[0], row, paths).parts()

    def stack(self, mode: str = "clonedivers", options: tuple[str, ...] = ("droids",),
              *, audio_only: bool = False, tier: str = "full") -> Archive:
        opts = set(options)
        if mode == "commandos":
            opts.add(mode)
        selected = {f["name"]: f for f in A.selection_entries(self.pack, tier, mode, opts)}
        result = {}
        for name in sorted((s for s in selected if P.MAIN.fullmatch(s)), key=slot):
            rows = self.rows[selected[name]["sha256"]]
            if audio_only:
                rows = [r for r in rows if r[1] in (BANK, STREAM)]
            if not rows:
                continue
            paths = tuple(self.checked(selected[name + suffix]) if any(r[7+i] for r in rows)
                          else None for i, suffix in enumerate(P.SUFFIXES))
            for row in rows:
                result[row[:2]] = P.Resource(paths[0], row, paths)
        return result


@contextmanager
def encoder() -> Iterator[subprocess.Popen]:
    """Use the prebuilt apphost with the pinned SDK runtime, never a project build."""
    env = dict(os.environ, DOTNET_ROOT=str(SDK))
    with subprocess.Popen([str(CODEC)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env) as proc:
        try:
            yield proc
        finally:
            if proc.poll() is None:
                proc.communicate(struct.pack("<I", 0))
        require(proc.returncode == 0, "EmpireBC exited unsuccessfully")


def texture(raw: bytes, pixels: np.ndarray, proc: subprocess.Popen, fmt: int = 98,
            *, bounds: tuple | None = None) -> P.Generated:
    image = Image.fromarray(np.rint(pixels).clip(0, 255).astype("uint8")).convert("RGBA")
    if bounds is None:
        parts = dds.encode_chain(raw, image, fmt, proc)
    else:
        # Lanczos can ring well outside a physical mask's range near metal/paint edges.
        w, h = image.size
        count = max(w, h).bit_length()
        output = bytearray()
        low, high = np.asarray(bounds, dtype="uint8")
        for i in range(count):
            if i:
                image = dds.scale(image, (max(1, w >> i), max(1, h >> i)), False)
            image = Image.fromarray(np.clip(np.asarray(image), low, high))
            output.extend(dds.encode(proc, image, fmt))
        parts = V.resident(raw, w, h, count, fmt, bytes(output))
    V.check(parts)
    return P.Generated(parts)


def write_visual(path: Path, resources: Archive, tier: str | None = None) -> Archive:
    path.parent.mkdir(parents=True, exist_ok=True)
    output = {k: P.Generated(finish.tier(v.parts(), tier)) if tier and k[1] == TEX else v
              for k, v in resources.items()}
    P.write_archive(path, HEADER, output, stream_alignment=256)
    reread = V.archive(path)
    require(reread.keys() == output.keys(), f"Directory mismatch {path}")
    for key, item in reread.items():
        parts = item.parts()
        require(parts == output[key].parts(), f"Round-trip mismatch {path} {key}")
        if key[1] == TEX:
            V.check(parts)
    return reread


# AAT turret, armor and PBR masks
TURRET = 0x49674794A165EDA8
HULL = 0x00BCF8247A544CDC
ARMOR = 0x00C27DCCB8878332
DIFFUSE = 0xA3387E9ECB7BD18B
ORM = 0xE081FC901678A3F9
NORMAL = 0x1F69B3EC0591E010
AAT_KEYS = {(TURRET, UNIT), (ARMOR, MAT), (DIFFUSE, TEX), (ORM, TEX), (NORMAL, TEX)}
DETACHED = 0x5721A2904FD3A147
DESTROYED = 0x1127B5B2E2E60F62
WRECK_MAT = 0x171E1EEEB61D2D5B
WRECK_COLOR = 0x05D91C15B10F081E
SHREDDER_COLOR = 0x409453F3DD0D353E


def turret_source(ctx: Inputs, tier: str) -> Parts:
    return ctx.unit(TURRET, 43, tier, "droids")


def culling_offsets(raw: bytes) -> list[int]:
    meshes = ra.table(raw, 100)
    footers = visual_audit.check_lod_steps(raw, meshes)
    return [m + 8 for m in meshes] + [offset for _, _, offset in footers]


def lod_endpoints(raw: bytes) -> Iterator[tuple[int, int]]:
    for group in ra.table(raw, 48):
        levels = u(raw, group + 16)
        require(levels > 0, "Empty turret LOD group")
        yield group + u(raw, group + 20), group + u(raw, group + 16 + 4*levels) + 4


def rebase_turret(source: Parts, native: bytes, shared: Parts) -> Parts:
    old, stream, gpu = source
    old_names, _ = mesh.graph(old)
    names, world = mesh.graph(native)
    lookup = {int(name): i for i, name in enumerate(names)}
    require(len(lookup) == len(names) == 35 and len(set(old_names)) == len(old_names) == 34
            and names[10] == 0xE3193C0F and set(names) - set(old_names) == {0xE3193C0F},
            "Unexpected AAT turret hierarchy")
    remap = [lookup[int(h)] for h in old_names]
    # Leave the complete native prefix, graph and visibility record in place.
    # Redirect only visual tables, skipping the stale mesh copy.
    out = bytearray(native)
    require(old[u(old, 96):u(old, 96)+16] == native[u(native, 96):u(native, 96)+16],
            "Unexpected native mesh count table")
    last = ra.table(old, 88)[-1]
    palettes = last + u(old, last + 12)
    skin_end = max(palettes + offset + count*4
                   for offset, count in (struct.unpack_from("<2I", old, palettes + 4 + i*8)
                                         for i in range(u(old, palettes))))
    for field, end in ((48, u(old, 100)), (88, skin_end), (92, ra.table(old, 92)[-1] + 448),
                       (100, len(old)), (112, u(old, 112) + 4 + 12 * len(ra.bindings(old)))):
        out.extend(bytes(-len(out) % 16))
        struct.pack_into("<I", out, field, len(out))
        out.extend(old[u(old, field):end])
    for skin in ra.table(out, 88):
        count, matrices, bones, _ = struct.unpack_from("<4I", out, skin)
        joints = [remap[i] for i in struct.unpack_from(f"<{count}I", out, skin + bones)]
        struct.pack_into(f"<{count}I", out, skin + bones, *joints)
        inverse = np.linalg.inv(world[joints].astype(np.float64)).astype("<f4")
        out[skin + matrices:skin + matrices + inverse.nbytes] = inverse.tobytes()
    for m in ra.table(out, 100):
        for offset in (44, 48):
            struct.pack_into("<I", out, m + offset, remap[u(out, m + offset)])
    # Patch 64 wins over #97. Carry forward its wider boxes and spheres for
    # every mesh and LOD footer without inheriting the older inverse binds.
    require(shared[2] == gpu, "Mismatched #97 turret geometry")
    for dest, src in zip(culling_offsets(out), culling_offsets(shared[0]), strict=True):
        out[dest:dest+28] = shared[0][src:src+28]
    for high, low in lod_endpoints(out):
        struct.pack_into("<f", out, high, 100.)
        struct.pack_into("<f", out, low, 0.)
    # Keep every GPU byte and index offset, but exclude trailing alignment from VB sizes.
    for layout in ra.table(out, 92):
        nv, stride = struct.unpack_from("<II", out, layout + 352)
        pos, size = struct.unpack_from("<II", out, layout + 416)
        require(0 <= size - nv * stride < 16 and not any(gpu[pos+nv*stride:pos+size]),
                "Unexpected AAT vertex padding")
        struct.pack_into("<I", out, layout + 420, nv * stride)
    return bytes(out), stream, gpu


def check_turret(result: Parts, source: Parts, native: bytes) -> dict:
    raw, stream, gpu = result
    names, world = mesh.graph(raw)
    stock, matrices = mesh.graph(native)
    old_names, _ = mesh.graph(source[0])
    require(len(names) == 35 and np.array_equal(names, stock) and np.array_equal(world, matrices)
            and result[1:] == source[1:], "Turret scene or buffers changed")
    vis = u(raw, 80)
    require(raw[vis:vis+16] == native[u(native, 80):u(native, 80)+16] and
            u(raw, vis+4) == 0xAB5DD948, "Native visibility group missing")
    info = visual_audit.unit(raw, weapon=True)
    require(P.unit_safe(result, native), "Native turret prefix or palette safety failed")
    require(not info["errors"] and visual_audit.check_draws(raw, gpu) == {ARMOR}, info["errors"])
    endpoints = [(struct.unpack_from("<f", raw, a)[0], struct.unpack_from("<f", raw, b)[0])
                 for a, b in lod_endpoints(raw)]
    require(endpoints == [(100., 0.)]*2, "Turret LOD culling range")
    bounds = {struct.unpack_from("<7f", raw, start) for start in culling_offsets(raw)}
    require(len(bounds) == 1, "Mismatched turret mesh and LOD bounds")
    box = np.asarray(next(iter(bounds)))
    skins = ra.table(raw, 88)
    max_error = 0.0
    for before, skin in zip(ra.table(source[0], 88), skins, strict=True):
        count, mo, bo, ro = struct.unpack_from("<4I", raw, skin)
        joints = np.frombuffer(raw, "<u4", count, skin + bo)
        prior = np.frombuffer(source[0], "<u4", count, before + u(source[0], before + 8))
        require(np.array_equal(names[joints], old_names[prior]), "Changed skin joint")
        inv = np.frombuffer(raw, "<f4", count * 16, skin + mo).reshape(-1, 4, 4)
        err = np.max(abs(inv @ world[joints] - np.eye(4)))
        require(err < 3e-5, "Bad inverse bind")
        max_error = max(max_error, float(err))
        for i in range(u(raw, skin + ro)):
            off, n = struct.unpack_from("<II", raw, skin + ro + 4 + i * 8)
            require(0 < n <= 64 and max(struct.unpack_from(f"<{n}I", raw, skin + ro + off)) < count,
                    "Bad AAT joint palette")
    draws = ra.draws(raw)
    for prev, draw in zip(ra.draws(source[0]), draws, strict=True):
        for offset in (44, 48):
            require(names[u(raw, draw[0]+offset)] == old_names[u(source[0], prev[0]+offset)],
                    "Changed mesh node")
        a = mesh.load_group(source, *prev)
        b = mesh.load_group(result, *draw, strict=True)
        require(np.all((b.xyz >= box[:3]) & (b.xyz <= box[3:6])) and
                np.max(np.linalg.norm(b.xyz, axis=1)) <= box[6], "Turret extends outside culling bounds")
        for attr in ("xyz", "normal", "uv", "faces", "weights", "joints"):
            require(np.allclose(getattr(a, attr), getattr(b, attr), rtol=0, atol=3e-5),
                    f"AAT draw changed {attr}")
    return dict(nodes=len(names), thinHashes=[f"{x:08x}" for x in names], skins=len(skins), unitSafe=True,
                visibilityGroup=f"{u(raw, vis+4):08x}", draws=len(draws), errors=info["errors"],
                maxInverseBindError=max_error, gpuSha256=sha(gpu), lodHigh=100., lodLow=0.,
                cullingBounds=box.round(6).tolist())


def mirror_blocks(parts: Parts) -> Parts:
    """Mirror the encoded upper blocks exactly, including BC7's shortened anchor index."""
    raw, _, data = parts
    buf = bytearray(data)
    at = 0
    for w, h, size in V.levels(raw):
        if h < 8:
            break
        blocks = np.frombuffer(buf, "<u8", size // 8, at).reshape(h//4, w//4, 2)
        top = blocks[:h//8][::-1]
        bottom = blocks[h//8:]
        if u(raw, 320) == 83:  # BC5 has two 48-bit sets of 3-bit selectors.
            bottom[:] = top & 0xFFFF
            for j in range(4):
                bottom |= ((top >> (16 + j*12)) & 0xFFF) << (52 - j*12)
        else:
            lo, hi = top[..., 0], top[..., 1]
            require(np.all((lo & 127) == 64), "Expected EmpireBC mode 6")
            indices = (hi & 0xFFFFFFFFFFFFFFF0) | ((hi >> 1) & 7)
            rows = indices.copy().view("<u2").reshape(*indices.shape, 4)
            flipped = rows[..., ::-1].copy().view("<u8")[..., 0]
            swap = (flipped & 8) != 0
            flipped[swap] = ~flipped[swap]
            mask = sum(127 << (7 + 14*j) for j in range(4))
            reversed_endpoints = 64 | ((lo & mask) << 7) | ((lo >> 7) & mask) | ((hi & 1) << 63)
            bottom[..., 0] = np.where(swap, reversed_endpoints, lo)
            bottom[..., 1] = ((flipped & 0xFFFFFFFFFFFFFFF0) | ((flipped & 7) << 1)
                              | np.where(swap, lo >> 63, hi & 1))
        at += size
    return raw, b"", bytes(buf)


def pixels(parts: Parts, limit: int | None = None) -> np.ndarray:
    return np.asarray(finish.top(V.cap(parts, limit)), dtype=np.float32)


def relief(x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """Unsigned crease strength from the tangent normal, not the albedo's hue."""
    return np.clip((np.abs(ndimage.sobel(x, axis=1)) + np.abs(ndimage.sobel(y, axis=0))) / 195,
                   0, 1)


def aat_textures(original: Archive, proc: subprocess.Popen) -> Archive:
    base = pixels(original[DIFFUSE, TEX].parts())[:2048, :, :3]
    normal = pixels(original[NORMAL, TEX].parts())[:2048]
    x, y = normal[..., 0], normal[..., 1]
    creases = relief(x, y)
    light = base.mean(axis=2)
    # Neutral steel, cannon bores and burnt areas are distinct from the ochre paint.
    sand = (base[..., 0] - base[..., 2] > 32) & (light > 69)
    scorch = np.clip((111 - light) / 64, 0, 1)
    grain = np.clip((light - ndimage.gaussian_filter(light, 2.2)) / 42, -1, 1)
    occlusion = (243 - 93*creases - 54*scorch + 22*np.minimum(grain, 0)).clip(77, 244)
    metal = np.where(sand, 23 + 4*grain, 165 + 30*scorch)
    rough = np.where(sand, 165 + 21*scorch + 13*creases - 7*grain, 108 + 12*scorch + 4*grain)
    orm = np.stack([metal, rough, occlusion, np.full_like(light, 255)], axis=2)
    tint = np.where(sand[..., None], [1.035, 1.018, .969], [.95, .99, 1.05]).astype("f4")
    albedo = ((base - 127)*1.07 + 129)*tint + (grain*9 - 8*scorch)[..., None]
    albedo = np.clip(albedo, 33, 247)
    result = {}
    for tid, top in ((DIFFUSE, albedo), (ORM, orm), (NORMAL, normal)):
        image = np.concatenate([top, top[::-1]])
        bounds = ((19, 97, 77, 255), (203, 194, 244, 255)) if tid == ORM else None
        item = texture(original[tid, TEX].parts()[0], image, proc, 83 if tid == NORMAL else 98,
                       bounds=bounds)
        result[tid, TEX] = P.Generated(mirror_blocks(item.parts()))
    return result


def check_aat_maps(pack: Archive) -> dict:
    require(dict(V.textures(pack[ARMOR, MAT].parts()[0])) ==
            {V.DIFFUSE: DIFFUSE, V.NORMAL: NORMAL, V.MASK: ORM}, "AAT material slots")
    stats = {}
    for tid in (DIFFUSE, ORM, NORMAL):
        parts = pack[tid, TEX].parts()
        px = np.asarray(finish.top(parts))
        require(np.array_equal(px, px[::-1]), f"Mirror padding mismatch {tid:016x}")
        if tid == DIFFUSE:
            require(px[..., :3].min() > 0, "Black AAT albedo")
        if tid == ORM:
            r, g, b = px[..., 0], px[..., 1], px[..., 2]
            # Mip filtering and block interpolation can mix adjacent paint and steel.
            require(18 <= r.min() < 32 and 155 <= r.max() <= 205 and
                    96 <= g.min() <= 126 and 144 <= g.max() <= 196 and
                    75 <= b.min() < 190 and 215 <= b.max() <= 246, "Invalid AAT PBR range")
        stats[f"{tid:016x}"] = dict(min=px.min((0, 1)).tolist(), max=px.max((0, 1)).tolist(),
                                    mean=px.mean((0, 1)).round(3).tolist(), exactMirror=True)
    return stats


def stage_wrecks(tier: str, manifest: dict, *, rebuild: bool = False) -> Archive:
    """Copy the #97 triplet intact. Only its external slot name changes.

    The source slot follows the manifest, so @empire-art may renumber its own
    Empire slot (1076 -> 1081) without changing the pinned payload bytes."""
    path = patch(63, tier)
    if rebuild:
        path.parent.mkdir(parents=True, exist_ok=True)
    main_ref = manifest["profiles"][tier]["main"]["path"]
    require(re.fullmatch(rf"{tier}/9ba626afa44a3aa3\.patch_\d+", main_ref), f"Unexpected #97 main path {main_ref}")
    for part, source, dest in zip(("main", "stream", "gpu_resources"),
                                  companions(SHARED / main_ref), companions(path), strict=True):
        ref = manifest["profiles"][tier][part]
        require(source.relative_to(SHARED).as_posix() == ref["path"] and
                source.stat().st_size == ref["size"] and digest(source) == ref["sha256"],
                f"Unexpected #97 source {source}")
        if rebuild:
            shutil.copyfile(source, dest)
        require(dest.stat().st_size == ref["size"] and digest(dest) == ref["sha256"],
                f"Changed #97 copy {dest}")
    items = V.archive(path)
    expected = {(int(rid, 16), kind) for label, kind in (("UNIT", UNIT), ("MAT", MAT), ("TEX", TEX))
                for rid in manifest["resources"][label]}
    require(len(expected) == 14 and items.keys() == expected and
            {(DETACHED, UNIT), (DESTROYED, UNIT), (WRECK_MAT, MAT), (WRECK_COLOR, TEX),
             (SHREDDER_COLOR, TEX), (0xA8E00EC2C637C631, UNIT), (0x9653A9A329999C90, UNIT),
             (0x13366314B782BB4F, UNIT)} <= expected, "Missing #97 wreck or debris")
    for (rid, kind), entry in items.items():
        parts = entry.parts()
        if kind == TEX:
            V.check(parts)
        if kind == UNIT:
            require(not visual_audit.unit(parts[0], weapon=True)["errors"], f"Invalid wreck {rid:x}")
            visual_audit.check_draws(parts[0], parts[2])
    return items


# Effective Wwise banks and media
LASER = 0x2603D6A9CD4191C9
WEAPON_NAME = re.compile(
    r"wep_|wpn_|weapons_|seaf_weapons_|stratagems?_|vehicle_|passive_booster_ammorack_turret|"
    r".*pistol|p(?:2|8|18|113)_|las_7$|broomhandle$|energy_revolver$|ombudsman$|"
    r"obj_gen_seaf_gun$|bots_(?:assaultwalker|scoutwalker)$|obj_cy_orbital_cannon$"
)


class Sources:
    def __init__(self, files: Archive, native: A.NativeAudioBaseline) -> None:
        self.files, self.native = files, native

    def get(self, rid: int, kind: int = BANK) -> bytes:
        i = int(kind == STREAM)
        if (rid, kind) not in self.files:
            return self.native.resource(rid, kind, i)
        return self.files[rid, kind].parts()[i]


def checked_wem(bank: Bank, oid: int, sources: Sources) -> bytes:
    j = bank.sounds[oid]
    wem = bank.wem(oid, sources)
    require(B.rebase.wem_plugin_for_payload(wem) == j["plugin"], f"Codec mismatch {oid}")
    if j["stype"] in (0, 1):
        stored = bank.media[bank.key(oid)]
        require(j["mem_size"] == len(stored) and stored and wem.startswith(stored),
                f"Embedded or prefetch mismatch {oid}")
    return wem


def rms(x: np.ndarray) -> float:
    return float(np.sqrt(np.mean(x*x)))


def dbfs(x: np.ndarray) -> float:
    return 20 * math.log10(max(1e-12, rms(x)))


GAS = 0xE2C84431724FF8F0
EAGLE_BANKS = {GAS, 0x0E1E6CD2D363CBEC, 0xF9495E58EE7A4019, 0x5671C78C55884ED6,
               0x12ACE8545E648BD5, 0x61CB93048FC69E49, 0x305EA229B288ADDF}
EAGLE_SOURCES = {372539692, 461335485, 980141631}
EAGLE_STREAMS = {B.stream_id(i, False) for i in EAGLE_SOURCES}
SENTRY = 0xAAE2D70CFD27DBC8
LASER_SHARED = {340517659, 439907410, 767085837, 876988183, 1035135359}
BEAMS = {439907410, 1035135359, 357197018, 842044450, 652380333, 671198277}
STA52 = 0xDA07E3C6EA011336
STA52_EVENT = 1415111537
STA52_SOUNDS = {621999299, 625020832, 881127886}


def attenuate(samples: np.ndarray, peak: float) -> bytes:
    """One linked gain for every channel. Leave headroom for PCM16 quantization."""
    gain = min(1., 10**(-1.55/20) / peak)
    wem = dsp.encode(samples * gain)
    _, pcm = B.pcm(wem)
    require(pcm.shape == samples.shape and true_peak_32x(pcm) <= 10**(-1.5/20),
            "Gain-only render exceeds true peak ceiling")
    return wem


def sync_eagle(sources: Sources) -> tuple[dict, dict, dict]:
    originals = {sources.get(sid, STREAM) for sid in EAGLE_STREAMS}
    require(len(originals) == 1, "Eagle streams no longer share one recording")
    original = originals.pop()
    require(sha(original) == "b558ac20432daba94be741377384b3bef7897e96b8f07ad504bcd588e031b26a",
            "Unexpected Eagle donor")
    stereo = B.decode_many({0: original}, BLOBS)[0]
    require(stereo.shape == (646227, 2), "Unexpected Eagle channel count or length")
    peak = true_peak_32x(stereo)
    wem = attenuate(stereo, peak)
    streams = dict.fromkeys(sorted(EAGLE_STREAMS), wem)
    banks, prefixes = {}, {}
    for bid in sorted(EAGLE_BANKS):
        bank = Bank(sources.get(bid))
        oids = [o for o, j in bank.sounds.items() if j["stype"] == 1 and bank.sid(o) in streams]
        require(len(oids) == 3 and {bank.sid(o) for o in oids} == EAGLE_STREAMS,
                f"Unexpected Eagle stream owners {bid:x}")
        banks[bid] = bank.rebuild({}, streams, sources)
        prefixes[f"{bid:016x}"] = sorted(bank.key(o) for o in oids)
    return banks, streams, dict(prefetches=prefixes, streams=sorted(f"{s:016x}" for s in streams),
                                originalSha256=sha(original), sha256=sha(wem), channels=2,
                                beforeDBTP=round(20*math.log10(peak), 5),
                                afterDBTP=round(20*math.log10(true_peak_32x(B.pcm(wem)[1])), 5))


def sustain_sounds(bank: Bank) -> set[int]:
    """Read the initial AkPropBundle on each v154 sentry CAkSound."""
    loops = set()
    for oid in bank.sounds:
        payload = bank.graph["payloads"][oid]
        # Source (18), empty FX/attachment overrides (4), bus, parent, priority.
        require(payload[18:22] == bytes(4) and u(payload, 26) == bank.graph["parent_of"].get(oid, 0),
                f"Unexpected sentry NodeBaseParams {oid}")
        n = payload[31]
        ids = payload[32:32+n]
        values = struct.unpack_from(f"<{n}f", payload, 32+n)
        if dict(zip(ids, values, strict=True)).get(0x4A) == 0.:
            loops.add(oid)
    return loops


def sentry_loop(wem: bytes) -> bytes:
    """Keep the beam PCM intact and match rising zero crossings near 1s and 5s."""
    rate, x = B.pcm(wem)
    require(rate == RATE and x.shape == (6*RATE,) and wem[56:60] == b"data",
            "Unexpected sentry beam format")
    crossings = np.flatnonzero((x[:-1] <= 0.) & (x[1:] > 0.)) + 1
    starts, ends = (crossings[abs(crossings - t*rate) < rate//40] for t in (1, 5))
    # Match the local waveform on both sides of the splice, including its slope.
    windows = np.lib.stride_tricks.sliding_window_view(x, 64)
    a, b = windows[starts-32], windows[ends-32]
    error = ((a[:, None] - b)**2).sum(axis=2)
    i, j = np.unravel_index(error.argmin(), error.shape)
    start, end = int(starts[i]), int(ends[j])
    seam = np.concatenate((x[end-2048:end], x[start:start+2048]))
    require(max(true_peak_32x(x), true_peak_32x(seam)) <= 10**(-1/20), "Beam peak exceeded")
    # RIFF smpl uses the inclusive final sample, vgmstream reports an exclusive end.
    smpl = struct.pack("<4sI15I", b"smpl", 60, 0, 0, round(1e9/rate), 60, 0, 0, 0, 1, 0,
                       0, 0, start, end-1, 0, 0)
    return wem[:4] + struct.pack("<I", len(wem)+len(smpl)-8) + wem[8:56] + smpl + wem[56:]


def loop_bounds(wem: bytes) -> tuple[int, int]:
    with decoder_directory() as work:
        path = Path(work) / "beam.wem"
        path.write_bytes(wem)
        output = subprocess.check_output([str(B.rebase.find_vgmstream_cli()), "-m", str(path)], text=True)
    values = {k: int(v) for k, v in re.findall(r"(loop start|loop end|stream total samples): (\d+)", output)}
    require(0 < values.get("loop start", 0) < values.get("loop end", 0) <= values["stream total samples"],
            f"Missing or invalid sustain loop {sha(wem)}")
    return values["loop start"], values["loop end"]


def sync_sentry(sources: Sources, occupied: set[int], approved: Bank | None = None) -> bytes:
    sentry, laser = Bank(sources.get(SENTRY)), Bank(sources.get(LASER))
    require(sentry.sounds.keys() & laser.sounds.keys() == LASER_SHARED, "Unexpected shared LAS-98 sounds")
    loops = sustain_sounds(sentry)
    require({o for o in loops if sentry.sounds[o]["plugin"] == PCM} == BEAMS, "Sentry beams changed")
    edits = {o: laser.wem(o) for o in LASER_SHARED}
    private = BEAMS - LASER_SHARED
    originals = {sentry.wem(o) for o in BEAMS}
    require(len(originals) == 1, "Unexpected beam donor")
    if approved is None:
        edits.update(dict.fromkeys(private, sentry_loop(originals.pop())))
    else:
        edits.update({o: approved.wem(o) for o in private})
    # Three entries alias LAS-98 keys, including an unrelated one-shot. Split
    # those aliases before overwriting the canonical five LAS-98 definitions.
    shared_keys = {sentry.key(o) for o in LASER_SHARED}
    aliases = {o for o in sentry.sounds.keys() - LASER_SHARED if sentry.key(o) in shared_keys}
    require(aliases == {157770643, 652380333, 671198277}, "Unexpected sentry aliases")
    isolated = {o for o, j in sentry.sounds.items() if j["stype"] == 0 and j["plugin"] == PCM} - LASER_SHARED
    require(len(isolated) == 19 and private | aliases <= isolated, "Unexpected sentry PCM inventory")
    for o in isolated - private:
        edits[o] = sentry.wem(o)
    moves = {o: claim_id(occupied, SENTRY, o) for o in sorted(isolated)}
    return split_aliases(sentry, set(moves), occupied, SENTRY).rebuild(edits, relocate=moves)


def weapon_sanity(sources: Sources, variants: set[Key], delta: Archive) -> dict:
    """Decode every playable media leaf, including native fallbacks and prefetched streams."""
    banks = {}
    levels: dict[str, float] = {}
    exceptions = []
    for bid, name in sorted(sources.native.bank_names.items(), key=lambda item: item[1]):
        if not WEAPON_NAME.match(name.rsplit("/", 1)[-1]) or not sources.native.has_resource(bid, BANK):
            continue
        require((bid, BANK) not in variants, f"Weapon bank varies across selectors {name}")
        raw = sources.get(bid)
        if b"HIRC" not in B.audio.chunks(raw):
            banks[name] = dict(bankId=f"0x{bid:016x}", source="native", sounds=0,
                               playableEvents=0, silentSounds=0, silentPlayableEvents=[],
                               events=0, nativeOpaqueActions=0, min_dBFS=None, brokenMappings=0,
                               note="No HIRC objects")
            continue
        bank = Bank(raw)
        stock = Bank(sources.native.resource(bid, BANK))
        require(bank.graph["events"] == stock.graph["events"] and bank.sounds.keys() == stock.sounds.keys(),
                f"Changed weapon events or sound IDs {name}")
        if bid == PUMP_GRENADE:
            for o in stock.sounds:
                require(A.R.bus_route(stock.graph, o) == A.R.bus_route(bank.graph, o)
                        and stock.graph["payloads"][o][17:] == bank.graph["payloads"][o][17:],
                        f"Changed pump properties or bus route {o}")
        events = {}
        opaque_count = 0
        for event in bank.graph["events"]:
            # Compare action IDs, typed paths and any opaque Play payloads, including
            # native-only banks outside the catalog verifier's winning patch set.
            paths, opaque = A.event_routes(bank.graph, event)
            require((paths, opaque) == A.event_routes(stock.graph, event) and paths.keys() <= bank.sounds.keys(),
                    f"Changed or broken weapon route {name}/{event}")
            opaque_count += len(opaque)
            if paths:
                events[event] = set(paths)
        by_oid = {}
        pending = {}
        for oid in bank.sounds:
            if bank.sounds[oid]["stype"] in (1, 2):
                require((bank.sid(oid), STREAM) not in variants, f"Variable weapon stream {name}/{oid}")
            payload = checked_wem(bank, oid, sources)
            key = by_oid[oid] = sha(payload)
            if key not in levels:
                pending[key] = payload
        for start in range(0, len(pending), 96):
            batch = {h: pending[h] for h in list(pending)[start:start+96]}
            levels.update({h: dbfs(x) for h, x in B.decode_many(batch, BLOBS).items()})
        measured = {o: levels[h] for o, h in by_oid.items()}
        quiet = [o for o, value in measured.items() if value < -55]
        silent = sorted(event for event, leaves in events.items()
                        if all(measured[o] < -55 for o in leaves))
        for event in silent:
            # Keep the whole-clip result even for native transients embedded in
            # long quiet tails. Report active windows separately for diagnosis.
            native = Sources({}, sources.native)
            wems = {o: bank.wem(o, sources) for o in sorted(events[event])}
            leaves = []
            for o, x in B.decode_many(wems, BLOBS).items():
                window = RATE//50
                active = max(dbfs(x[i:i+window]) for i in range(0, max(1, len(x)-window+1), window//4))
                leaves.append(dict(oid=o, sha256=by_oid[o], fullRmsDBFS=round(measured[o], 3),
                                   max20msRmsDBFS=round(active, 3),
                                   unchangedNative=wems[o] == stock.wem(o, native)))
            exceptions.append(dict(bank=name, event=event, leaves=leaves))
        origin = "r53" if (bid, BANK) in delta else "r52" if (bid, BANK) in sources.files else "native"
        banks[name] = dict(bankId=f"0x{bid:016x}", source=origin,
                           events=len(bank.graph["events"]), nativeOpaqueActions=opaque_count,
                           sounds=len(measured), playableEvents=len(events),
                           min_dBFS=round(min(measured.values()), 2) if measured else None,
                           silentSounds=len(quiet), belowThreshold={str(o): round(measured[o], 3) for o in quiet},
                           silentPlayableEvents=silent, brokenMappings=0,
                           mappingSha256=sha(json.dumps(by_oid, sort_keys=True).encode()))
        if len(banks) % 40 == 0:
            logging.info("Checked %d weapon/support banks", len(banks))
    laser = banks[sources.native.bank_names[LASER]]
    require(laser["sounds"] == 276 and laser["min_dBFS"] == -41.07 and laser["silentSounds"] == 0,
            f"LAS-98 baseline mismatch {laser}")
    return dict(gameBuild="25480438", version=VERSION, threshold_dBFS=-55, banks=banks,
                selectorsWithIdenticalWeaponMedia=180,
                passed=not exceptions, fullClipExceptions=exceptions,
                newSilentEvents=sum(not all(x["unchangedNative"] for x in e["leaves"]) for e in exceptions),
                silentAt20ms=sum(all(x["max20msRmsDBFS"] < -55 for x in e["leaves"]) for e in exceptions),
                bankCount=len(banks), uniqueDecodedWems=len(levels), laserCannon=laser,
                eventsComparedToNative=sum(v["events"] for v in banks.values()),
                unchangedOpaqueActions=sum(v["nativeOpaqueActions"] for v in banks.values()),
                playableEvents=sum(v["playableEvents"] for v in banks.values()),
                sounds=sum(v["sounds"] for v in banks.values()),
                silentSounds=sum(v["silentSounds"] for v in banks.values()),
                silentPlayableEvents=sum(len(v["silentPlayableEvents"]) for v in banks.values()),
                brokenMappings=sum(v["brokenMappings"] for v in banks.values()))


US = "content/audio/us/"
ADMIRAL = "Radio_Admiral_VO"
MISSION = "Radio_Mission_Control_VO"
EXTRACTION = "Radio_Extraction_Pilot_VO"
SHUTTLE = "Radio_Shuttle_Pilot_VO"
EAGLE = "Radio_Eagle_Pilot_VO"
HUB = "Shiphub_Admiral_VO"
MASTER = "Shiphub_Ship_Master_VO"
TV = "cutscenes"
CIVILIAN = "Mission_Civilian_VO"
SPEAKERS = "vo_speakers"
SEAF = "Mission_SEAF_VO"
RETAINED = {"content/audio/Mission_Civilian_Exertions", US + TV}
VOICE_COUNTS = {ADMIRAL: 43, MISSION: 245, EXTRACTION: 4, SHUTTLE: 4, CIVILIAN: 1414, SPEAKERS: 162}
# Listening selection from pinned r52. Keep evacuation orders, distress calls,
# acknowledgments and Republic support. Exclude unrelated victory/defeat dialogue.
EVAC_CALLS = {
    HUB: {300206639, 340421641, 127180856, 165281838, 13771586, 221562529, 109961961,
          310033975, 3095939, 219842543, 20183217, 23793497},
    EAGLE: {64253009, 456629922},
    EXTRACTION: {540074241, 90181957},
    MISSION: {179166310, 15065302, 983869353, 275933795, 25223661, 561652053, 838667346,
              732551342, 313527730, 758463121, 45732080, 694289440, 676242995, 739922568,
              986741832, 652674709, 802007672, 75610448, 218370225, 472300898, 442098700,
              530004102, 373674751, 1030748340, 488968327, 372992485, 224759631, 150914861,
              183570340, 740788532},
    SEAF: {78913802, 75205926, 777410676, 58409949, 856987042, 113893189, 1042573741,
           185031321, 758395021, 481153930, 833489563, 79031026, 445260506, 450469861,
           662576539, 1036083041, 883844390, 501408159, 99206109, 870920666, 383111047,
           960467155, 127187598, 485952202, 592013835, 269989446, 597475871, 1055357597,
           150389716, 676498740, 738208091, 62599383, 321532273, 637991211, 782674270,
           605894770, 67256626, 831521652, 254002002, 727687639, 733400720, 462576241,
           1011996457, 373096014, 334250043, 312322979, 142340200, 177871589, 739924910,
           799450248, 76842194, 343188129, 385355816, 157127214, 341502785, 228937102,
           755938396, 363645508, 272240602, 660209818, 207655802, 891182038, 188725009,
           730763258, 1034315457, 928287996, 173498279, 1073382026, 506813556, 886092869,
           965622064, 835786999, 610797721, 1024338173, 865349042, 380095023, 592602903,
           633946592, 582728741, 84660160, 700271141, 227720814, 73984704, 50997378,
           118360825, 290272157, 945570080, 707023163, 919191982, 289326994, 278914090,
           468813780, 1055427882, 850516657, 675640840, 602373051, 683179291},
}
# Speech-free radio release at the end of these Mission Control transmissions.
KEY_OUT_MS = {388890119: 125, 1056962853: 165, 113051311: 125}
DONORS = {ADMIRAL: (HUB, ADMIRAL), MISSION: (MISSION, ADMIRAL, MASTER),
          EXTRACTION: (EXTRACTION, EAGLE), CIVILIAN: tuple(EVAC_CALLS), SPEAKERS: tuple(EVAC_CALLS)}
INTRO_BANK_SHA = "1121100ad0ee7c49ce4bbb3f8e5dcba916d96bc54d76ae8770d7007b5512abf8"
INTRO_OID = 628788775
INTRO_SRC = 193288922
SHARED_PILOTS = {364682190, 627396961, 704616667, 940432235}
PCM = 0x10001
RATE = dsp.RATE


def voice_path(name: str) -> str:
    return ("content/audio/" if name == SPEAKERS else US) + name


def voice_id(name: str) -> int:
    return A.murmur64(voice_path(name))


class Fingerprints:
    """Compare both exact media and Wwise recordings with non-audio padding stripped."""

    def __init__(self) -> None:
        self.raw: set[str] = set()
        self.recordings: set[str] = set()

    def add(self, wem: bytes) -> None:
        self.raw.add(sha(wem))
        if key := A.recording_sha256(wem):
            self.recordings.add(key)

    def __contains__(self, wem: bytes) -> bool:
        return sha(wem) in self.raw or A.recording_sha256(wem) in self.recordings


def private_hashes() -> Fingerprints:
    # Read just the media for comparison. The private package is never a donor root.
    found = Fingerprints()
    for folder in (PRIVATE, STAGE / "imperial-command-voice-local"):
        if folder != PRIVATE and not folder.is_dir():
            continue
        main = folder / stem(1999)
        resources = V.archive(main)
        require(sum(k == STREAM for _, k in resources) == 970, f"Unexpected private overlay {main}")
        for (_, k), resource in resources.items():
            if k == STREAM:
                found.add(resource.parts()[1])
    require(len(found.raw) == 706, f"Unexpected private voice census {len(found.raw)}")
    return found


def audio_coverage(ctx: Inputs, delta: Archive, private: Fingerprints) -> tuple[dict, set[Key]]:
    """Compare final bytes, including option winners and mixed texture/audio shards."""
    fingerprints = {}
    by_mode = {}
    variants = set()
    counts = Counter()
    selectors = A.enumerate_180_selectors(False)
    for tier, mode, options in selectors:
        files = ctx.stack(mode, tuple(options), audio_only=True, tier=tier) | delta
        hashes = {}
        for key, item in files.items():
            part = int(key[1] == STREAM)
            loc = item.companions[part], item.row[2+part], item.row[7+part]
            if loc not in fingerprints:
                raw = item.parts()[part]
                media = [raw] if part else B.audio.media(B.audio.chunks(raw)).values()
                require(all(w not in private for w in media), f"Private recording in {key}")
                counts["stream" if part else "embeddedOrPrefetch"] += len(media)
                fingerprints[loc] = sha(raw)
            hashes[key] = fingerprints[loc]
        reference = by_mode.setdefault(mode, hashes)
        variants.update(k for k in reference.keys() | hashes.keys() if reference.get(k) != hashes.get(k))
    require(len(selectors) == 180 and all(kind == BANK and
            ctx.native.bank_names[rid].startswith("content/audio/illuminates_") for rid, kind in variants),
            "VO or weapon media changed within a mode")
    a, b = (by_mode[m] for m in MODES)
    variants.update(k for k in a.keys() | b.keys() if a.get(k) != b.get(k))
    return dict(selectors=len(selectors), privateHashOverlap=0, payloadsCompared=dict(counts),
                variableBanks=sorted(ctx.native.bank_names[rid] for rid, kind in variants if kind == BANK),
                modeSpecificStreams=sum(kind == STREAM for _, kind in variants)), variants


def native_voices(native: A.NativeAudioBaseline, audit: dict) -> Fingerprints:
    result = Fingerprints()
    require(audit["gameBuild"] == "25480438" and len(audit["banks"]) == 27, "Wrong VO audit")
    src = Sources({}, native)
    for path, entry in audit["banks"].items():
        bid = int(entry["bankId"], 16)
        require(native.bank_names[bid] == path, f"Native bank name mismatch {path}")
        bank = Bank(src.get(bid))
        require(len(bank.sounds) == entry["nativeSoundCount"], f"Native count mismatch {path}")
        for oid in bank.sounds:
            result.add(checked_wem(bank, oid, src))
    require((len(result.raw), len(result.recordings)) ==
            (audit["nativeVoUniqueRawWems"], audit["nativeVoUniqueRecordings"]),
            f"Native VO fingerprint drift {len(result.raw)} / {len(result.recordings)}")
    return result


def voice_audit(sources: Sources, audit: dict, native: Fingerprints, mode: str,
                *, candidate: bool) -> dict:
    report = {}
    for path, entry in audit["banks"].items():
        bid = int(entry["bankId"], 16)
        prior = entry["modes"]["clones_" + mode]
        expected = 0 if candidate and path not in RETAINED else prior["vanillaCount"]
        bank = Bank(sources.get(bid))
        vanilla = {}
        for oid in bank.sounds:
            wem = checked_wem(bank, oid, sources)
            if wem in native:
                vanilla[oid] = sha(wem)
        require(len(bank.sounds) == prior["totalSounds"] and len(vanilla) == expected,
                f"VO mismatch for {mode} {path} expected {expected}, found {len(vanilla)}")
        if expected and prior["vanillaSounds"]:
            require(vanilla == {r["oid"]: r["wemSha256"] for r in prior["vanillaSounds"]},
                    f"Unattested VO targets in {path}")
        report[path] = dict(bankId=entry["bankId"], sounds=len(bank.sounds),
                            vanillaBefore=prior["vanillaCount"], vanillaAfter=len(vanilla))
    return report


# Embedded CIS voice cues
VO_BUSES = {1875240947, 4292825214, 1633982068, 4076598933, 2849867024}
CYBORG = 0x92F1E21432E0F1B3
ENV_BOTS = 0x0119CD5EF35B8CF0
PUMP_GRENADE = 0x1172FF880BCDEAE9
PUMP_PRIVATE_EVENT = 4024844129
PUMP_SHARED_EVENT = 3775926642
DEVASTATOR = 0x0B2F7DD676929755
INTERCEPTOR = 0x4BAFB87E5BDFE2DA
FABRICATOR = 0xD1A016DD4FC4DBB9
FAB_WARNING = 409190872
BOTS = {
    CYBORG: 295,
    0xEA19E8EDC136D2C3: 78,
    0xE94FA266BD90D06E: 55,
    0x7F8D7A0A6AF85D4C: 19,
    DEVASTATOR: 12,
}
ROGER = "197731871aac203c"
# Reviewed dialogue pools on other buses. The short relay noises within them
# are VO choices too. Blaster, footstep and explosion containers are excluded.
OFF_BUS = {
    DEVASTATOR: {2835385839, 3174326116, 3524619173, 977198017},
    INTERCEPTOR: {2156045830, 964688044, 4098236263, 2039441195, 2242381963},
    FABRICATOR: {1247084353, 964688044, 1666354442},
}
BOT_SLOTS = BOTS | {DEVASTATOR: 88, INTERCEPTOR: 76, FABRICATOR: 39}
# Listening review of distinct r52 donor takes. Hashes identify recordings,
# not wording. The long Interceptor hangar announcement ends in "Roger, Roger".
PHRASE_GROUPS = {
    "Roger, Roger": ("ec01a83c3457", "7ba4d2b8a770", "9fcc70055963", "5c92468a528f",
                     ROGER[:12], "441b4eee3d54"),
    "Power up": ("108435090583",),
    "Enemy approaching": ("b8e3c0ee553b", "662473e67b8d"),
    "Republic attack": ("bf1a582066df", "36524335cbe4"),
    "Affirmative": ("fceb87b110eb", "3896ddbdb215"),
    "Trooper detected": ("ec7c59ebb9e4", "ec042bdb0261"),
    "Destroy": ("3d47ff7cd7cc", "66f98ff4cc1f"),
    "Uh-oh": ("362d96d85458", "9dc164ef32ff", "dc2e8a4bfeba", "8b162e8d9156",
              "8b74376d4203", "af4cb763620d"),
    "Acknowledged": ("603e7d32639a",),
    "This unit is surrounded": ("5f6b487b74ac",),
    "Stop the intruders": ("e53b4a36fb21", "f459f09006dd"),
    "Attack the clone": ("c7d9dbe4821a", "5351a4520f2e"),
    "Clone trooper": ("4e3a8cc909e1", "173f52e4a56b"),
    "Charge": ("79c4fb29fcba", "1b71be98e9fa"),
    "Double checking": ("2530f9664445", "366b39023114"),
    "Terminate them": ("677ae99fd2a6",),
    "Danger, danger": ("15c77ae1b98a",),
}
PHRASES = {h: phrase for phrase, keys in PHRASE_GROUPS.items() for h in keys}


def phrase_key(h: str) -> str:
    return PHRASES.get(h[:12], h)


def off_bus_slots(bid: int, bank: Bank) -> set[int]:
    buses = OFF_BUS.get(bid, set())
    slots = {o for o in bank.sounds if bank.bus(o) in buses}
    if bid == FABRICATOR:
        # Only this alarm on the machinery bus has a spoken "take cover" overlay.
        slots.update(bank.graph["children_of"][FAB_WARNING])
    return slots


def off_bus_repeats(bid: int, bank: Bank, sources: Sources) -> set[int]:
    """Deduplicate across the bank as well as within each sibling container."""
    repeats = set()
    seen = set()
    if bid == INTERCEPTOR:
        seen.add("Roger, Roger")  # Preserve the unique streamed hangar announcement.
    for oid in sorted(off_bus_slots(bid, bank)):
        if bank.sounds[oid]["stype"] != 0:
            continue
        wem = checked_wem(bank, oid, sources)
        if A.voice_seconds(wem) < .35:
            continue  # Original relay click
        phrase = phrase_key(sha(wem))
        # Even one spoken slot in the Fabricator bank exceeds 2%.
        if phrase in seen or BOT_SLOTS[bid] < 50:
            repeats.add(oid)
        seen.add(phrase)
    return repeats


def r52_banks(ctx: Inputs) -> Iterator[tuple[int, bytes]]:
    """Include shadowed and option-specific providers, even when inactive."""
    for h, rows in ctx.rows.items():
        for row in rows:
            if row[1] == BANK:
                yield row[0], P.Resource(ctx.paths[h], row, (ctx.paths[h],)).parts()[0]


def media_namespace(ctx: Inputs) -> tuple[set[int], set[int]]:
    reserved = set()
    rifle = Bank(V.cpu(ctx.full[STA52, BANK]))
    targets = {rifle.key(o) for o in STA52_SOUNDS}
    shared = set()
    eagle_owners = defaultdict(set)

    def collect(bid: int, raw: bytes) -> None:
        chunks = B.audio.chunks(raw)
        mids = {mid for mid, _, _ in struct.iter_unpack("<III", chunks.get(b"DIDX", b""))}
        reserved.update(mids)
        if bid != STA52:
            shared.update(mids & targets)
        graph = B.rebase.parse_hirc_v154(chunks.get(b"HIRC", bytes(4)))
        reserved.update(graph["kinds"])
        for oid, j in graph["sounds_by_oid"].items():
            if j["stype"] in (1, 2) and j["src_id"] in EAGLE_SOURCES:
                require(j["stype"] == 1 and not j["bits"] & 1, f"Unexpected Eagle route {bid:x}/{oid}")
                eagle_owners[bid].add(j["src_id"])
            ids = {j["src_id"], j["cache_id"]}
            reserved.update(ids)
            if bid != STA52 or oid not in STA52_SOUNDS:
                shared.update(ids & targets)

    for key, providers in ctx.native.index.items():
        if key.endswith(f".{BANK:016x}"):
            for item in providers:
                row = item["row"]
                collect(row[0], ctx.native.native.read(item["archive"], row[2], row[7]))
    for bid, raw in r52_banks(ctx):
        collect(bid, raw)
    require(eagle_owners == dict.fromkeys(EAGLE_BANKS, EAGLE_SOURCES),
            f"Eagle owners across native and r52 providers changed {eagle_owners}")
    shared.update(mid for mid, count in Counter(rifle.key(o) for o in STA52_SOUNDS).items() if count > 1)
    return reserved, shared


def claim_id(reserved: set[int], bid: int, oid: int, prefix: int = 0x34000000) -> int:
    start = A.murmur64(f"clonedivers/r53/media/{bid:016x}/{oid}")
    for attempt in range(1 << 24):
        mid = prefix | ((start + attempt) & 0xFFFFFF)
        if mid not in reserved:
            reserved.add(mid)
            return mid
    raise ValueError("No free media or HIRC ID")


def split_aliases(bank: Bank, targets: set[int], reserved: set[int], bid: int) -> Bank:
    """Expand many-to-one DIDX aliases before Bank.rebuild's one-to-one relocation.

    The temporary keys exist only in memory. All final media are allocated independently
    per sound, while non-target references keep their original bytes and IDs.
    """
    hirc = bytearray(bank.chunks[b"HIRC"])
    table = bytearray(bank.chunks[b"DIDX"])
    data = bytearray(bank.chunks[b"DATA"])
    seen = {bank.key(o) for o in bank.sounds if o not in targets}
    for oid in sorted(targets):
        key = bank.key(oid)
        if key not in seen:
            seen.add(key)
            continue
        mid = claim_id(reserved, bid, oid, 0x35000000)
        wem = bank.wem(oid)
        data.extend(bytes(-len(data) % 16))
        table.extend(struct.pack("<III", mid, len(data), len(wem)))
        data.extend(wem)
        struct.pack_into("<II", hirc, bank.sounds[oid]["offset"] + 14, mid, mid)
    chunks = bank.chunks | {b"HIRC": bytes(hirc), b"DIDX": bytes(table), b"DATA": bytes(data)}
    body = b"".join(struct.pack("<4sI", tag, len(w)) + w for tag, w in chunks.items())
    header = bytearray(bank.raw[:16])
    struct.pack_into("<I", header, 4, len(body))
    return Bank(bytes(header) + body)


def lift_sta52(sources: Sources, occupied: set[int], shared: set[int]) -> tuple[bytes, dict]:
    bank = Bank(sources.get(STA52))
    native = Bank(sources.native.resource(STA52, BANK))
    routes, unresolved = A.event_routes(bank.graph, STA52_EVENT)
    require(routes.keys() == STA52_SOUNDS and not unresolved, "Unexpected STA-52 event routes")
    original = {}
    for o in sorted(STA52_SOUNDS):
        require(bank.events[o] == {STA52_EVENT} and bank.sounds[o]["stype"] == 0 and
                bank.wem(o) == native.wem(o), f"STA-52 sound {o} is no longer isolated stock media")
        original[o] = bank.wem(o)

    edits, moves, results = {}, {}, {}
    for o, samples in B.decode_many(original, BLOBS).items():
        level = dbfs(samples)
        require(level < -55, f"Unexpected STA-52 input RMS {o}")
        gain = -48. - level
        lifted = samples * 10**(gain/20)
        require(dsp.true_peak(lifted) <= 10**(-3/20), f"STA-52 headroom {o}")
        edits[o] = dsp.encode(lifted)
        rate, pcm = B.pcm(edits[o])
        peak = 20*math.log10(dsp.true_peak(pcm))
        require(rate == RATE and pcm.shape == samples.shape and np.max(abs(pcm-lifted)) <= .5/32768
                and abs(dbfs(pcm)+48) < .01 and peak <= -3, f"STA-52 gain-only check {o}")
        mid = bank.key(o)
        if mid in shared:
            moves[o] = claim_id(occupied, STA52, o)
        results[str(o)] = dict(beforeDBFS=round(level, 5), afterDBFS=round(dbfs(pcm), 5),
                               gainDB=round(gain, 5), truePeakDBTP=round(peak, 5),
                               mediaId=moves.get(o, mid), relocated=o in moves,
                               originalSha256=sha(original[o]), sha256=sha(edits[o]))
    if moves:
        bank = split_aliases(bank, STA52_SOUNDS, occupied, STA52)
    return bank.rebuild(edits, relocate=moves), dict(bankId=f"0x{STA52:016x}", event=STA52_EVENT,
                                                     targetDBFS=-48., sounds=results)


def mono(x: np.ndarray) -> np.ndarray:
    return x.mean(axis=1) if x.ndim > 1 else x


def true_peak_32x(samples: np.ndarray) -> float:
    """Measure intersample true peak via 32x zero-padded FFT reconstruction."""
    x = np.asarray(samples, dtype=np.float64)
    if not x.size:
        return 0.
    if x.ndim == 2:
        return max(true_peak_32x(channel) for channel in x.T)
    require(x.ndim == 1 and np.isfinite(x).all(), "Invalid true peak input")
    peak = float(np.max(np.abs(x)))
    step, pad, factor = 16384, 512, 32
    for start in range(0, len(x), step):
        lo = max(0, start - pad)
        hi = min(len(x), start + step + pad)
        seg = x[lo:hi]
        spectrum = np.fft.rfft(seg)
        if len(seg) % 2 == 0:
            # Padding turns the real Nyquist bin into a positive/negative pair.
            spectrum[-1] *= .5
        up = np.fft.irfft(spectrum, n=len(seg) * factor) * factor
        a = (start - lo) * factor
        b = a + min(step, len(x) - start) * factor
        peak = max(peak, float(np.max(np.abs(up[a:b]))))
    return peak


def speech_wem(samples: np.ndarray, target: float = -19.) -> bytes:
    """Measure quantized Wwise PCM under both polyphase and 32x long-sinc FFT ceilings."""
    ceiling = 10**(-1.5/20)
    x = dsp.fade(samples, .002, .007)
    for attempt in range(8):
        y = dsp.master(x, target)
        peak32 = true_peak_32x(y)
        if peak32 > ceiling * 0.985:
            knee = max(0.45, 0.72 - 0.04 * attempt)
            x = knee * np.tanh(y / knee)
            continue
        wem = dsp.encode(y)
        _, pcm = B.pcm(wem)
        if (max(dsp.true_peak(pcm), true_peak_32x(pcm)) <= ceiling
                and abs(dsp.lufs(pcm) - target) <= .25):
            return wem
        knee = max(0.45, 0.72 - 0.04 * attempt)
        x = knee * np.tanh(y / knee)
    raise ValueError("Could not master speech within the loudness and true peak limits")


def servo(samples: np.ndarray, bid: int, oid: int) -> bytes:
    rng = np.random.default_rng(A.murmur64(f"servo/{bid}/{oid}"))
    n = int(rng.uniform(.156, .307) * RATE)
    x = dsp.pitched(samples, int(rng.integers(-82, 83)))
    x = dsp.band(x, [rng.uniform(210, 360), rng.uniform(3500, 6400)])
    # Keep a complete transient. Answer very short actuations with a quieter latch.
    start = int(np.clip(np.argmax(abs(x)) - n//3, 0, max(0, len(x) - n)))
    x = dsp.fade(x[start:start+n], .001, .006)
    y = np.zeros(n)
    dsp.layer(y, x, 0, 1.)
    if len(x) < n*.8:
        dsp.layer(y, x, n - len(x), .34)
    require(rms(y) > 1e-6, "Silent CIS servo donor")
    t = np.arange(n) / RATE
    # Short, quiet relay transient under the recorded droid motor.
    y += rms(y)*.47*np.exp(-t*95)*signal.chirp(t, rng.uniform(1600, 3100), .023, 580)
    y = dsp.fade(y, .001, .009)
    level = 10**(rng.uniform(-17.35, -14.65) / 20)
    ceiling = 10**(-1.5/20)
    for attempt in range(12):
        y *= level / rms(y)
        if np.max(abs(y)) <= .79 and true_peak_32x(y) <= ceiling * .985:
            wem = dsp.encode(y)
            _, pcm = B.pcm(wem)
            if true_peak_32x(pcm) <= ceiling:
                return wem
        knee = max(.4, .69 - .03*attempt)
        y = knee*np.tanh(y/knee)
    raise ValueError(f"Excessive servo crest factor {oid}")


def fabricator_alarm(original: bytes, machine: bytes, cue: bytes) -> bytes:
    """Replace the repeated PA warning, keeping the stereo attack, tail and event clock."""
    require(sha(original) == "941120a0a3bb2b30a3340718cc16136fadb8dab3879b93f0ddf304945d48a6bf",
            "Unexpected Fabricator warning")
    clips = B.decode_many({"alarm": original, "ramp": machine}, BLOBS)
    x, ramp = clips["alarm"], clips["ramp"]
    require(x.shape == (235191, 2) and ramp.shape[1] == 2, "Unexpected alarm format")
    # Outside the two crossfades the speech interval contains only the native
    # motor ramp and a unique servo. Let the initial impact decay into the ramp.
    start, end = round(.42*RATE), round(4.2*RATE)
    blend = dsp.fade(np.ones(end-start), .22, .22)[:, None]
    y = signal.resample(ramp, end-start, axis=0) * 10**((-15-dbfs(ramp))/20)
    tail = dsp.band(x[:round(.6*RATE)], (45, 300), 4)
    tail = signal.resample_poly(tail[::-1], 2, 1, axis=0)
    dsp.layer(y, dsp.fade(tail, .07, 1.12), 0, .64)
    dsp.layer(y, B.pcm(cue)[1][:, None], RATE//2, 1.)
    x[start:end] = x[start:end]*(1-blend) + y*blend
    x *= 10**((-15.5-dbfs(x))/20)
    return attenuate(x, true_peak_32x(x))


def bot_targets(bank: Bank, stock: Bank) -> set[int]:
    return {o for o in bank.sounds if bank.bus(o) in VO_BUSES
            and not A.same_embedded_recording(bank.wem(o), stock.wem(o))}


def verbal_slots(bank: Bank, stock: Bank, targets: set[int]) -> list[int]:
    # Keep the shortest native calls and the most frequently shared pools mechanical.
    # Spread speech across parents before giving any parent another spoken child.
    if len(targets) < 50:
        return []
    pools: dict[int, list[int]] = defaultdict(list)
    for o in targets:
        parent = bank.graph["parent_of"][o]
        require(bank.graph["kinds"][parent] == 5, "Expected CAkRanSeqCntr")
        pools[parent].append(o)
    ranked = []
    for parent, children in pools.items():
        count = len(bank.graph["children_of"][parent])
        for i, o in enumerate(sorted(children, key=lambda o: (-A.voice_seconds(stock.wem(o)), o))):
            seconds = A.voice_seconds(stock.wem(o))
            score = 1.8*i + .12*count + .7*len(bank.events[o]) - min(seconds, 4.)
            ranked.append((score, o))
    return [o for _, o in sorted(ranked)[:int(.15*len(targets))]]


def build_bots(sources: Sources, reserved: set[int], private: Fingerprints) -> tuple[dict, dict, dict]:
    banks, streams = {}, {}
    slots = {}
    alarms = {}
    short, verbal = {}, {}
    for bid, size in BOT_SLOTS.items():
        bank = Bank(sources.get(bid))
        stock = Bank(sources.native.resource(bid, BANK))
        targets = bot_targets(bank, stock)
        if bid == FABRICATOR:
            alarms = {o: stock.wem(o) for o in bank.graph["children_of"][FAB_WARNING]}
            require(len(alarms) == 4 and all(bank.events[o] == {1496578573} for o in alarms),
                    "Unexpected Fabricator alarm routes")
        require(len(targets) == BOTS.get(bid, 0) and len(targets) + len(off_bus_slots(bid, bank)) == size,
                f"Unexpected custom VO count for {bid:016x}")
        slots[bid] = bank, targets, verbal_slots(bank, stock, targets)
        for o in sorted(targets):
            raw = bank.wem(o)
            require(raw not in private, f"Private recording in CIS donors {bid:x}/{o}")
            key = sha(raw)
            duration = A.voice_seconds(raw)
            if key.startswith(ROGER):
                continue
            if .06 <= duration < .45:
                short[key] = raw
            elif .45 <= duration <= 4.2:
                verbal[key] = raw
    decoded = {h: mono(x) for h, x in B.decode_many(short | verbal, BLOBS).items()}
    motors = sorted(short)
    takes = sorted(verbal)
    require(len(motors) >= 100 and len(takes) >= sum(len(v[2]) for v in slots.values()),
            "Insufficient attested CIS recordings")
    report = dict(mechanicalPool=len(motors), verbalPool=len(takes), banks={})
    spoken_pcm = set()
    for bid, (bank, targets, words) in slots.items():
        edits, moves, provenance = {}, {}, {}
        seen = set()
        repeats = off_bus_repeats(bid, bank, sources)
        # A coprime stride traverses every mechanical donor before reusing one.
        stride = next(n for n in range(37, 100) if math.gcd(n, len(motors)) == 1)
        for i, o in enumerate(sorted(targets) + sorted(repeats)):
            rejected = sha(bank.wem(o)) if o in repeats else None
            if o in words:
                key = min(takes, key=lambda h: (abs(A.voice_seconds(verbal[h]) -
                                                       A.voice_seconds(bank.wem(o))), h))
                takes.remove(key)
                if phrase_key(key) in seen:
                    rejected = key
            if o in words and not rejected:
                seen.add(phrase_key(key))
                recording = sha(decoded[key].astype("<f4").tobytes())
                require(recording not in spoken_pcm, "Duplicate CIS speech after decoding")
                spoken_pcm.add(recording)
                wem = speech_wem(decoded[key], -20.)
                kind = "speech"
            else:
                key = motors[(bid + i*stride) % len(motors)]
                wem = servo(decoded[key], bid, o)
                kind = "servo"
                if bid == FABRICATOR and o in alarms:
                    wem = fabricator_alarm(bank.wem(o), alarms[o], wem)
                    kind = "alarm"
            moves[o] = claim_id(reserved, bid, o)
            edits[o] = wem
            provenance[str(o)] = dict(donor=key, mediaId=moves[o], kind=kind,
                                      sha256=sha(wem), replacedDonor=rejected)
        independent = split_aliases(bank, set(edits), reserved, bid)
        banks[bid] = independent.rebuild(edits, relocate=moves)
        report["banks"][f"{bid:016x}"] = provenance

    # Exact r52 exception: both references are type-2 streams, not DIDX entries.
    interceptor = Bank(banks[INTERCEPTOR])
    for oid, j in interceptor.sounds.items():
        if j["stype"] == 2 and sha(interceptor.wem(oid, sources)).startswith(ROGER):
            key = motors[oid % len(motors)]
            streams[interceptor.sid(oid)] = servo(decoded[key], INTERCEPTOR, oid)
    require(len(streams) == 2, "Unexpected Interceptor repeat routes")
    banks[INTERCEPTOR] = rebuild_streams(interceptor, streams, sources)
    report["interceptorStreams"] = sorted(f"{k:016x}" for k in streams)
    report["uniqueDecodedVerbalTakes"] = len(spoken_pcm)
    return banks, streams, report


def replace_hirc(raw: bytes, hirc: bytearray) -> bytes:
    """Replace a fixed-size v154 HIRC in place, preserving every other bank byte."""
    tag = b"HIRC" + struct.pack("<I", len(hirc))
    require(raw.count(tag) == 1, "Missing or ambiguous HIRC chunk")
    pos = raw.index(tag) + len(tag)
    return raw[:pos] + hirc + raw[pos+len(hirc):]


def rebuild_streams(bank: Bank, streams: dict[int, bytes], sources: Sources) -> bytes:
    """Bank.rebuild handles type 1. Type 2 has no prefix, but still declares its codec."""
    raw = bank.rebuild({}, streams, sources)
    hirc = bytearray(B.audio.chunks(raw)[b"HIRC"])
    for oid, sound in bank.sounds.items():
        if sound["stype"] == 2 and bank.sid(oid) in streams:
            plugin = B.rebase.wem_plugin_for_payload(streams[bank.sid(oid)])
            struct.pack_into("<I", hirc, sound["offset"] + 9, plugin)
    return replace_hirc(raw, hirc)


def sync_pump(ctx: Inputs, before: Sources, occupied: set[int]) -> tuple[bytes, dict, list[int]]:
    """Keep the native hierarchy and restore authored media only on the private fire event."""
    stock = Bank(ctx.native.resource(PUMP_GRENADE, BANK))
    authored = Bank(before.get(PUMP_GRENADE))
    require(len(stock.sounds) == 273 and stock.sounds.keys() == authored.sounds.keys()
            and all(j["stype"] == 0 for j in stock.sounds.values()), "Unexpected pump sound inventory")
    changed = {o for o in stock.sounds if stock.wem(o) != authored.wem(o)}
    private = {o for o in changed if set(stock.events[o]) == {PUMP_PRIVATE_EVENT}}
    shared = {o for o in changed if set(stock.events[o]) == {PUMP_SHARED_EVENT}}
    require(changed == private | shared and len(private) == 23 and len(shared) == 36,
            "Unexpected pump event partition")
    expected = bytearray(stock.chunks[b"HIRC"])
    for targets, pcm_count in ((private, 19), (shared, 25)):
        pcm = {o for o in targets if authored.sounds[o]["plugin"] == PCM}
        require(len(pcm) == pcm_count and all(authored.sounds[o]["plugin"] == 0x40001
                and len(authored.wem(o)) == 368 for o in targets - pcm), "Unexpected authored pump layers")
        for o in targets:
            j = stock.sounds[o]
            require(j["plugin"] == 0x40001 and authored.sounds[o]["stype"] == 0,
                    f"Unexpected pump source {o}")
            at = j["offset"] + 9
            expected[at:at+17] = authored.graph["payloads"][o][:17]
    require(expected == authored.chunks[b"HIRC"], "Pump routing, properties or containers changed")
    split = split_aliases(stock, private, occupied, PUMP_GRENADE)
    moves = {o: claim_id(occupied, PUMP_GRENADE, o) for o in sorted(private)}
    raw = split.rebuild({o: authored.wem(o) for o in private}, relocate=moves)
    return raw, moves, sorted(shared)


def verify_parameter_nodes(ctx: Inputs, delta: Archive) -> list[dict]:
    """Check Wwise's global audio-node index against the r52 winners, including native banks."""
    native = {int(k.split(".")[0], 16) for k in ctx.native.index if k.endswith(f".{BANK:016x}")}
    pump = Bank(delta[PUMP_GRENADE, BANK].parts()[0])
    stock = Bank(ctx.native.resource(PUMP_GRENADE, BANK))
    private = {o for o in pump.sounds if pump.wem(o) != stock.wem(o)}
    private_nodes = private | {pump.graph["parent_of"][o] for o in private}
    shared = A.event_routes(stock.graph, PUMP_SHARED_EVENT)[0].keys()
    require(len(private) == 23 and len(shared) == 49 and not private & shared, "Unexpected pump routes")
    providers = {}

    def scan(files: Archive, bids: set[int]) -> tuple[set[int], Counter]:
        first, conflicts, peers = {}, set(), Counter()
        for bid in bids:
            item = files.get((bid, BANK))
            loc = (bid, item is None) if item is None or isinstance(item, P.Generated) else (
                bid, item.path, item.row[2], item.row[7])
            if loc not in providers:
                raw = ctx.native.resource(bid, BANK) if item is None else item.parts()[0]
                chunks = B.audio.chunks(raw)
                graph = B.rebase.parse_hirc_v154(chunks.get(b"HIRC", bytes(4)))
                nodes = {o: (kind, payload) for _, kind, o, payload in graph["objects_list"]
                         if kind in (2, 5, 6, 7, 9)}
                common = shared & nodes.keys()
                if bid != PUMP_GRENADE:
                    require(private_nodes.isdisjoint(nodes), f"Private pump route shared with {bid:x}")
                    if common:
                        media = B.audio.media(chunks)
                        require(all(nodes[o] == (2, stock.graph["payloads"][o])
                                    and media.get(stock.key(o)) == stock.wem(o) for o in common),
                                f"Noncanonical shared pump media in {bid:x}")
                providers[loc] = nodes, len(common)
            nodes, common_count = providers[loc]
            if common_count and bid != PUMP_GRENADE:
                peers[common_count] += 1
            for oid, definition in nodes.items():
                if first.setdefault(oid, definition) != definition:
                    conflicts.add(oid)
        return conflicts, peers

    rows = []
    for mode in MODES:
        for options in ((), ("droids",)):
            prior = ctx.stack(mode, options, audio_only=True)
            current = prior | delta
            bids = native | {bid for bid, kind in current if kind == BANK}
            require(len(bids) == 437, "Incomplete parameter-node coverage")
            before, _ = scan(prior, bids)
            after, peers = scan(current, bids)
            added = sorted(after - before)
            require(not added and (len(before), len(after)) == (1812, 1180),
                    f"Parameter-node conflicts {mode}/{options}: {len(before)} -> {len(after)}, new {added}")
            require(peers == {11: 15, 49: 5}, f"Unexpected pump co-load owners {peers}")
            rows.append(dict(mode=mode, options=list(options), winningBanks=len(bids),
                             r52Conflicts=len(before), conflicts=len(after), newConflictingOids=added,
                             pumpPeerBanks=sum(peers.values())))
    return rows


def pcm_conflicts(ctx: Inputs, delta: Archive) -> dict[tuple[int, int], set[int]]:
    """Compare both ID fields with every effective owner, including native fallbacks.

    The delta is active for all selectors. Cache parsed bank references by provider
    but resolve each stream against its selector's winner, including type 1.
    """
    targets = defaultdict(set)
    for (bid, kind), item in delta.items():
        if kind == BANK:
            for oid, j in Bank(item.parts()[0]).sounds.items():
                if j["plugin"] == PCM:
                    for mid in {j["src_id"], j["cache_id"]} - {0}:
                        targets[mid].add((bid, oid))
    native = {int(key.split(".")[0], 16) for key in ctx.native.index if key.endswith(f".{BANK:016x}")}
    variants = defaultdict(set)
    references, streams = {}, {}

    def provider(key: Key) -> tuple:
        if key in delta or key not in files:
            return key
        item = files[key]
        i = int(key[1] == STREAM)
        return item.companions[i], item.row[2+i], item.row[7+i]

    for tier, mode, options in A.enumerate_180_selectors(False):
        files = ctx.stack(mode, tuple(options), audio_only=True, tier=tier) | delta
        sources = Sources(files, ctx.native)
        for bid in native | {b for b, k in files if k == BANK}:
            loc = provider((bid, BANK))
            if loc not in references:
                refs = references[loc] = []
                raw = sources.get(bid)
                if b"HIRC" not in B.audio.chunks(raw):
                    continue
                bank = Bank(raw)
                for o, j in bank.sounds.items():
                    for mid in {j["src_id"], j["cache_id"]} & targets.keys():
                        if j["stype"] == 0:
                            variants[mid].add((0, j["plugin"], sha(bank.wem(o))))
                        else:
                            refs.append((mid, j["stype"], j["plugin"], bank.sid(o)))
            for mid, stype, plugin, sid in references[loc]:
                owner = provider((sid, STREAM))
                if owner not in streams:
                    streams[owner] = sha(sources.get(sid, STREAM))
                variants[mid].add((stype, plugin, streams[owner]))
    require(variants.keys() == targets.keys(), "Incomplete effective PCM ownership scan")
    conflicts = defaultdict(set)
    for mid, values in variants.items():
        if len(values) > 1:
            for sound in targets[mid]:
                conflicts[sound].add(mid)
    return dict(conflicts)


def set_stream_caches(bank: Bank, moves: dict[int, int]) -> bytes:
    hirc = bytearray(bank.chunks[b"HIRC"])
    for oid, cache_id in moves.items():
        j = bank.sounds[oid]
        require(j["plugin"] == PCM and j["stype"] in (1, 2)
                and (j["stype"] == 2 or bank.key(oid) == j["src_id"]), f"Invalid PCM stream {oid}")
        struct.pack_into("<I", hirc, j["offset"] + 18, cache_id)
    return replace_hirc(bank.raw, hirc)


def isolate_stream_caches(ctx: Inputs, banks: dict, streams: dict, occupied: set[int]) -> dict:
    delta = {(bid, BANK): P.Generated((raw, b"", b"")) for bid, raw in banks.items()}
    delta.update({(sid, STREAM): P.Generated((b"", wem, b"")) for sid, wem in streams.items()})
    conflicts = pcm_conflicts(ctx, delta)
    moves = defaultdict(dict)
    for (bid, oid), mids in sorted(conflicts.items()):
        bank = Bank(banks[bid])
        j = bank.sounds[oid]
        # This LAS-98 leaf must remain identical to the co-loaded laser cannon.
        if (bid, oid, j["src_id"], j["cache_id"]) == (SENTRY, 340517659, 77026389, 147319377):
            continue
        require(j["stype"] in (1, 2) and bank.sid(oid) in streams and mids == {j["cache_id"]}
                and j["src_id"] not in mids, f"Unresolved PCM media conflict {bid:x}/{oid}: {mids}")
        moves[bid][oid] = claim_id(occupied, bid, oid)
    for bid, replacements in moves.items():
        banks[bid] = set_stream_caches(Bank(banks[bid]), replacements)
    return dict(moves)


def environment_owners(ctx: Inputs, env: Bank, overrides: dict[int, bytes] | None = None) -> tuple[dict, dict]:
    """Find audible native effects sharing a media key with a muted r52 owner."""
    conflicts, owners = {}, {}
    for bid, raw in r52_banks(ctx):
        if bid in (ENV_BOTS, CYBORG):
            continue
        if overrides and bid in overrides:
            raw = overrides[bid]
        chunks = B.audio.chunks(raw)
        media = B.audio.media(chunks)
        shared = env.media.keys() & media.keys()
        sounds = B.rebase.parse_hirc_v154(chunks.get(b"HIRC", bytes(4)))["sounds_by_oid"]
        objects = env.sounds.keys() & sounds.keys()
        if shared or objects:
            owners[f"{bid:016x}"] = dict(sharedOids=len(objects), sharedMedia=len(shared))
        for mid in shared:
            if media[mid] != env.media[mid]:
                conflicts[bid, mid, sha(media[mid])] = media[mid]
                conflicts[ENV_BOTS, mid, sha(env.media[mid])] = env.media[mid]
    muted = defaultdict(set)
    items = sorted(conflicts.items())
    for i in range(0, len(items), 24):
        for (bid, mid, _), pcm in B.decode_many(dict(items[i:i+24]), BLOBS).items():
            if np.max(abs(pcm))*32768 <= B.rebase.SILENT_PEAK_THRESHOLD:
                require(bid != ENV_BOTS, f"Silent environment effect {mid}")
                muted[bid].add(mid)
    return muted, owners


def sync_environment(ctx: Inputs, sources: Sources, banks: dict, occupied: set[int]) -> dict:
    """Build both providers from the identical native graph and one set of active media.

    Starting with native DIDX drops 337 stale r52 orphans (including 170 silent
    aliases). Preserve the authored sound on each active route except the eight
    muted effects, which get their audible native recordings back.
    """
    env = Bank(sources.get(ENV_BOTS))
    base = Bank(ctx.native.resource(CYBORG, BANK))
    bot = Bank(banks[CYBORG])
    require(len(bot.sounds) == 873 and bot.sounds.keys() == base.sounds.keys() <= env.sounds.keys()
            and len(base.graph["events"].keys() & env.graph["events"].keys()) == 32,
            "Unexpected Cyborg co-load graph")
    require(all(base.graph["payloads"][o] == env.graph["payloads"][o] and base.wem(o) == env.wem(o)
                for o in base.sounds), "Native Cyborg and environment media disagree")
    muted, owners = environment_owners(ctx, env)
    require({bid: len(mids) for bid, mids in muted.items()} == {FABRICATOR: 10, PUMP_GRENADE: 6},
            "Unexpected mixed-silence environment owners")
    # The audible objects also occur verbatim in Siege Engine and five other
    # weapon banks. Moving those would introduce new competing CAkSound IDs.
    # Isolate the muted owners instead, retaining their complete DATA chunks.
    addresses = {}
    for bid, mids in sorted(muted.items()):
        owner = Bank(banks[bid] if bid in banks else sources.get(bid))
        oids = {o for o, j in owner.sounds.items() if j["stype"] == 0 and owner.key(o) in mids}
        require(len(oids) == len(mids) and {owner.key(o) for o in oids} == mids,
                f"Unexpected muted media references {bid:x}")
        moves = {o: claim_id(occupied, bid, o) for o in sorted(oids)}
        banks[bid] = owner.rebuild({o: owner.wem(o) for o in oids}, relocate=moves)
        moved = Bank(banks[bid])
        require(moved.chunks[b"DATA"] == owner.chunks[b"DATA"] and mids.isdisjoint(moved.media)
                and all(moved.wem(o) == owner.wem(o) for o in oids), f"Changed effect pool {bid:x}")
        addresses[f"{bid:016x}"] = {str(o): mid for o, mid in moves.items()}
    voice = bot_targets(Bank(sources.get(CYBORG)), base)
    edits = {o: bot.wem(o) for o in voice}
    moves = {o: bot.key(o) for o in voice}
    effects = {o: bot.wem(o) for o in bot.sounds.keys() - voice if bot.wem(o) != base.wem(o)}
    restored, gains = set(), {}
    unique = {sha(w): w for w in effects.values()}
    mastered = {}
    for i in range(0, len(unique), 24):
        batch = {h: unique[h] for h in sorted(unique)[i:i+24]}
        for h, x in B.decode_many(batch, BLOBS).items():
            peak = true_peak_32x(x)
            if peak*32768 <= B.rebase.SILENT_PEAK_THRESHOLD:
                mastered[h] = None
            elif peak > 10**(-1.5/20):
                require(b"smpl" not in batch[h], "Refusing to strip an effect loop")
                mastered[h] = attenuate(x, peak)
                gains[h] = round(-1.55 - 20*math.log10(peak), 6)
            else:
                mastered[h] = batch[h]
    for o in sorted(effects):
        wem = mastered[sha(effects[o])]
        if wem is None:
            restored.add(o)
            continue
        edits[o] = wem
        moves[o] = claim_id(occupied, CYBORG, o)
    require(restored == set(base.graph["children_of"][11625404]) and len(restored) == 8,
            f"Unexpected muted Cyborg effects {restored}")
    for o, x in B.decode_many({o: base.wem(o) for o in restored}, BLOBS).items():
        require(np.max(abs(x))*32768 > 512 and true_peak_32x(x) <= 10**(-1/20),
                f"Bad restored Cyborg effect {o}")
    for bid, original in ((CYBORG, base), (ENV_BOTS, env)):
        split = split_aliases(original, set(edits), occupied, bid)
        banks[bid] = split.rebuild(edits, relocate=moves)
    final, mirror = Bank(banks[CYBORG]), Bank(banks[ENV_BOTS])
    require(final.media.keys() == {final.key(o) for o in final.sounds}
            and final.media.items() <= mirror.media.items()
            and all(final.graph["payloads"][o] == mirror.graph["payloads"][o] for o in final.sounds),
            "Competing environment media")
    require(not environment_owners(ctx, mirror, banks)[0], "Mixed-silence environment references remain")
    return dict(sharedSounds=len(base.sounds), sharedEvents=32, sharedVoiceSounds=len(voice),
                voiceEvents=len(set().union(*(bot.events[o] for o in voice))),
                restoredOids=sorted(restored), effectOids=sorted(effects),
                mutedOwnerMoves=addresses, isolatedMixedIds=sorted(set.union(*muted.values())), r52Owners=owners,
                gainDBByOriginalSha256=gains, mixedSilenceIds=0, competingSharedSounds=0)


def donor_pool(sources: Sources, stock: Fingerprints, private: Fingerprints) -> tuple[dict, dict]:
    donors = {}
    wems = {}
    for name in dict.fromkeys(n for group in DONORS.values() for n in group):
        bid = voice_id(name)
        require(sources.native.bank_names[bid] == US + name, f"Incorrect donor bank {name}")
        bank = Bank(sources.get(bid))
        for o in sorted(bank.sounds):
            if name == SEAF and o not in EVAC_CALLS[SEAF]:
                continue
            raw = checked_wem(bank, o, sources)
            if raw in stock:
                continue
            require(raw not in private, f"Private overlap in {name} {o}")
            h = sha(raw)
            wems[h] = raw
            donors.setdefault(h, dict(bank=name, bankId=f"0x{bid:016x}", oid=o,
                                      duration=A.voice_seconds(raw)))
    for name, expected in EVAC_CALLS.items():
        selected = {row["oid"] for row in donors.values() if row["bank"] == name}
        require(expected <= selected, f"Missing evacuation donors {name} {expected - selected}")
    decoded = {}
    for h, samples in B.decode_many(wems, BLOBS).items():
        x = mono(samples)
        require(dbfs(x) > -55, f"Silent donor {h}")
        decoded[h] = x
    return donors, decoded


def select_take(name: str, duration: float, donors: dict, usage: Counter) -> str:
    """Match the target duration and balance reuse across the approved radio sources."""
    evacuation = name in (SPEAKERS, CIVILIAN)
    pool = [h for h, row in donors.items() if row["bank"] in DONORS[name]
            and (name != EXTRACTION or not usage[h]) and row["duration"] <= duration*1.05
            and (not evacuation or row["duration"] >= duration*.8)
            and (not evacuation or row["oid"] in EVAC_CALLS[row["bank"]])]

    def cost(h: str) -> tuple:
        ratio = donors[h]["duration"] / duration
        return abs(math.log(ratio)) + (.024 if evacuation else .102)*usage[h], usage[h], h

    take = min(pool, key=cost)
    usage[take] += 1
    return take


def comms(samples: np.ndarray, sid: int) -> np.ndarray:
    rng = np.random.default_rng(sid)
    voice = dsp.band(samples, [rng.uniform(175, 245), rng.uniform(4250, 5800)])
    return dsp.fade(voice*.82 + samples*.18, .002, .009)


def fit_take(take: np.ndarray, frames: int) -> np.ndarray:
    # Match the original event clock without clipping a final consonant.
    # Keep shorter calls at their natural cadence and leave room for the radio release.
    if len(take) <= frames:
        return np.pad(take, (0, frames - len(take)))
    require(len(take) <= 1.05*frames, "Voice take too long for this slot")
    return signal.resample(take, frames)


def voice_take(name: str, seconds: float, seed: int, donors: dict, recordings: dict,
               usage: Counter) -> tuple[bytes, dict]:
    frames = round(seconds*RATE)
    if name == CIVILIAN and seconds > 4.5:
        # Long slots fit a whole distress call followed by a support reply.
        calls = [h for h, r in donors.items() if r["bank"] == SEAF and
                 r["oid"] in {227720814, 73984704, 118360825, 707023163, 278914090,
                              468813780, 1055427882, 850516657, 675640840, 602373051}]
        replies = [h for h, r in donors.items() if r["bank"] == MISSION and
                   r["oid"] in {561652053, 313527730, 442098700, 530004102, 488968327, 224759631, 740788532}]
        pause = RATE//5
        choices = [(frames-len(recordings[a])-pause-len(recordings[b]), a, b) for a in calls for b in replies]
        gap, call, reply = min((d, a, b) for d, a, b in choices if d >= 0 and (a, b) not in usage)
        require(gap < RATE, "Excessive dead air in civilian dialogue")
        usage[call, reply] += 1
        x = np.concatenate((comms(recordings[call], seed), np.zeros(pause+gap),
                            comms(recordings[reply], seed+1)))
        wem = speech_wem(x)
        return wem, dict(kind="exchange", targetSeconds=seconds, donorHashes=[call, reply], sha256=sha(wem))
    if name == SPEAKERS and not any(row["duration"] <= seconds*1.05 for row in donors.values()):
        # These PA key clicks are shorter than the shortest complete "On it".
        # Keep the recorded key release, avoiding the word immediately before it.
        available = [h for h, r in donors.items() if r["bank"] == MISSION and r["oid"] in KEY_OUT_MS]
        take = min(available, key=lambda h: (usage[h], h))
        usage[take] += 1
        n = min(frames, KEY_OUT_MS[donors[take]["oid"]] * RATE // 1000)
        x = recordings[take][-n:]
        detail = dict(kind="radioRelease", releaseFrames=n)
    else:
        take = select_take(name, seconds, donors, usage)
        x = recordings[take]
        detail = dict(kind="speech")
    samples = fit_take(comms(x, seed), frames)
    wem = speech_wem(samples)
    return wem, dict(detail, targetSeconds=seconds, donorHashes=[take], sha256=sha(wem))


def build_speakers(bank: Bank, targets: list[dict], donors: dict, recordings: dict,
                   occupied: set[int], stock: Fingerprints, private: Fingerprints) -> tuple[bytes, dict]:
    bid = voice_id(SPEAKERS)
    edits, moves, records = {}, {}, {}
    usage = Counter()
    require(len(bank.media) == 135 and {r["oid"] for r in targets} == bank.sounds.keys(),
            "Unexpected speaker aliases")
    for row in sorted(targets, key=lambda r: (r["durationSec"], r["oid"])):
        oid = row["oid"]
        raw = bank.wem(oid)
        require(bank.sounds[oid]["stype"] == 0 and raw in stock and sha(raw) == row["wemSha256"],
                f"Unverified PA source {oid}")
        moves[oid] = claim_id(occupied, bid, oid)
        wem, detail = voice_take(SPEAKERS, A.voice_seconds(raw), oid, donors, recordings, usage)
        require(wem not in stock and wem not in private, "Disallowed speaker recording")
        edits[oid] = wem
        records[str(oid)] = dict(detail, mediaId=moves[oid])
    expanded = split_aliases(bank, set(edits), occupied, bid)
    return expanded.rebuild(edits, relocate=moves), records


def build_voices(sources: Sources, stock: Fingerprints, private: Fingerprints,
                 audit: dict, occupied: set[int]) -> tuple[dict, dict, dict]:
    donors, recordings = donor_pool(sources, stock, private)
    streams = {}
    banks = {}
    choices = {}
    usages: dict[str, Counter] = defaultdict(Counter)
    pilots = {}
    for name in VOICE_COUNTS:
        bid = voice_id(name)
        bank = Bank(sources.get(bid))
        entry = audit["banks"][voice_path(name)]["modes"]["clones_clonedivers"]
        targets = entry["vanillaSounds"]
        if name == CIVILIAN:
            # The audit only enumerates individual rows for smaller banks. Pin
            # both the complete directory and each effective stream to native.
            require(bank.raw == sources.native.resource(bid, BANK) and
                    len(bank.sounds) == entry["vanillaCount"], "Unexpected civilian bank")
            targets = []
            for oid in bank.sounds:
                sid = bank.sid(oid)
                raw = sources.native.resource(sid, STREAM, 1)
                targets.append(dict(oid=oid, streamId=f"{sid:016x}", wemSha256=sha(raw),
                                    durationSec=A.voice_seconds(raw)))
        require(len(targets) == VOICE_COUNTS[name], f"Unexpected target count {name}")
        if name == SPEAKERS:
            banks[bid], speakers = build_speakers(bank, targets, donors, recordings, occupied, stock, private)
            logging.info("Rebuilt %s with %d isolated sounds", name, len(speakers))
            continue
        owned = {}
        for row in sorted(targets, key=lambda r: (-r["durationSec"], r["oid"])):
            o = row["oid"]
            j = bank.sounds[o]
            sid = bank.sid(o)
            raw = checked_wem(bank, o, sources)
            require(o != INTRO_OID and j["src_id"] != INTRO_SRC and sid == int(row["streamId"], 16)
                    and j["stype"] == 2 and raw in stock and sha(raw) == row["wemSha256"],
                    f"Unverified stream {name} {o}")
            seconds = A.voice_seconds(raw)
            if name == SHUTTLE:
                require(pilots[j["src_id"]] == sid, "Unmatched pilot stream")
            else:
                require(sid not in streams, f"Unexpected stream alias {name} {sid}")
                if name == EXTRACTION:
                    pilots[j["src_id"]] = sid
                wem, detail = voice_take(name, seconds, sid, donors, recordings, usages[name])
                require(wem not in stock and wem not in private, "Disallowed output recording")
                streams[sid] = wem
                choices[f"{sid:016x}"] = dict(detail, bank=name, oid=o, srcId=j["src_id"])
            owned[sid] = streams[sid]
        banks[bid] = rebuild_streams(bank, owned, sources)
        logging.info("Rebuilt %s with %d streams", name, len(owned))
    require(set(pilots) == SHARED_PILOTS and len(streams) == 1706, "Unexpected shared pilot routes")
    return banks, streams, dict(donors=donors, streams=choices, speakers=speakers, sharedPilots=sorted(pilots))


def limits(values: list[float]) -> dict:
    return dict(min=round(min(values), 5), max=round(max(values), 5),
                mean=round(sum(values) / len(values), 5))


def measure_pcm(wem: bytes) -> tuple[np.ndarray, int]:
    rate, x = B.pcm(wem)
    peak = round(float(np.max(abs(x))) * 32768)
    require(rate == RATE and x.ndim == 1 and peak >= 1800 and
            not B.rebase.is_silent_wem(wem, {sha(wem): peak}) and
            not A.voice_placeholder(wem, peak, wem), "Inaudible or invalid mono WEM")
    return x, peak


def verify_bots(before: Sources, after: Sources, reserved: set[int], edits: dict, sync: dict,
                cache_moves: dict) -> dict:
    report = {}
    allocated, emitted = set(), set()
    for bid, count in BOT_SLOTS.items():
        old, bank = Bank(before.get(bid)), Bank(after.get(bid))
        original = Bank(before.native.resource(bid, BANK))
        primary = bot_targets(old, original)
        off_bus = off_bus_slots(bid, old)
        targets = primary | off_bus_repeats(bid, old, before)
        require(len(primary | off_bus) == count and old.sounds.keys() == bank.sounds.keys(), "CIS slot drift")
        records = edits["banks"][f"{bid:016x}"]
        moves = sync["mutedOwnerMoves"].get(f"{bid:016x}", {})
        require(set(map(int, records)) == targets, "CIS provenance drift")
        mechanical, lufs, peaks, donors = [], [], [], []
        parents = {bank.graph["parent_of"][o] for o in primary | off_bus}
        expected = bytearray(old.chunks[b"HIRC"])
        for o, j in bank.sounds.items():
            wem = checked_wem(bank, o, after)
            if bid == CYBORG and o in sync["effectOids"]:
                # Native restores and gain-only copies are shared with env_bots.
                expected[j["offset"]+9:j["offset"]+26] = bank.graph["payloads"][o][:17]
                continue
            if bid == INTERCEPTOR and j["stype"] == 2 and sha(old.wem(o, before)).startswith(ROGER):
                struct.pack_into("<I", expected, j["offset"]+9, PCM)
                if o in cache_moves.get(bid, {}):
                    struct.pack_into("<I", expected, j["offset"]+18, cache_moves[bid][o])
                continue
            if o not in targets:
                require(wem == old.wem(o, before), f"Non-target WEM changed {bid:x}/{o}")
                if str(o) in moves:
                    struct.pack_into("<II", expected, j["offset"]+14, moves[str(o)], moves[str(o)])
                if o in off_bus and A.voice_seconds(wem) >= .35:
                    donors.append(sha(wem))
                continue
            record = records[str(o)]
            mid = bank.key(o)
            require(j["stype"] == 0 and j["plugin"] == PCM and j["src_id"] == j["cache_id"] == mid
                    and mid >> 24 == 0x34 and mid not in reserved and mid not in allocated and
                    record["mediaId"] == mid, f"Unsafe relocation {bid:x}/{o}")
            require(record["sha256"] == sha(wem) and sha(wem) not in emitted, "Duplicate CIS WEM")
            allocated.add(mid)
            emitted.add(sha(wem))
            struct.pack_into("<IBIII", expected, j["offset"] + 9, PCM, 0, mid, mid, len(wem))
            if bid == FABRICATOR and bank.graph["parent_of"][o] == FAB_WARNING:
                rate, x = B.pcm(wem)
                require(record["kind"] == "alarm" and rate == RATE and x.shape == (235191, 2)
                        and -17.5 <= dbfs(x) <= -14.5 and true_peak_32x(x) <= 10**(-1.5/20),
                        "Invalid Fabricator mechanical warning")
                mechanical.append(dbfs(x))
                peaks.append(round(np.max(abs(x))*32768))
                continue
            x, peak = measure_pcm(wem)
            peaks.append(peak)
            duration = len(x) / RATE
            if record["kind"] == "servo":
                level = dbfs(x)
                require(.14 <= duration <= .32 and -17.5 <= level <= -14.5, "CIS servo bounds")
                mechanical.append(level)
            else:
                level = dsp.lufs(x)
                require(.45 <= duration <= 4.21 and -21 <= level <= -19, "CIS speech bounds")
                lufs.append(level)
                donors.append(record["donor"])
        require(bytes(expected) == bank.chunks[b"HIRC"], "Unexpected non-VO HIRC changes")
        # Some random pools include nested native-only containers. Decode those
        # children too, instead of treating an untouched subpool as a media leaf.
        additional = {}
        pending = list(parents)
        while pending:
            parent = pending.pop()
            children = bank.graph["children_of"][parent]
            require(children, f"Empty random pool {parent}")
            for child in children:
                if child in targets or child in parents:
                    continue
                if bank.graph["kinds"][child] == 5:
                    parents.add(child)
                    pending.append(child)
                else:
                    additional[child] = checked_wem(bank, child, after)
        for child, pcm in B.decode_many(additional, BLOBS).items():
            require(dbfs(pcm) >= -55 and np.max(abs(pcm))*32768 > 64,
                    f"Silent nested pool sound {child}")
        max_use = max(Counter(map(phrase_key, donors)).values(), default=0)
        require(max_use <= 1 and max_use / count <= .02 and max_use / len(bank.sounds) <= .02
                and len(lufs) <= .16*len(primary),
                "CIS repetition or mechanical share failed")
        report[before.native.bank_names[bid]] = dict(
            bankId=f"0x{bid:016x}", sounds=len(bank.sounds), voSlots=count, pools=len(parents),
            mechanical=count-len(donors), mechanicalShare=1-len(donors)/count,
            verbal=len(donors), maxSingleTauntShare=max_use/count, maxBankShare=max_use/len(bank.sounds),
            maxPerRecording=max_use, offBusSlots=len(off_bus), offBusServos=sorted(targets-primary),
            rms_dBFS=limits(mechanical), speechLUFS=limits(lufs) if lufs else None,
            minPCM16Peak=min(peaks), nativePoolLeaves=len(additional),
            silent=0, placeholders=0, relocated=len(targets))
    require(len(allocated) == sum(len(records) for records in edits["banks"].values()),
            "Relocation count mismatch")
    return report


def verify_voices(after: Sources, delta: Archive, voices: dict, stock: Fingerprints,
                  private: Fingerprints, reserved: set[int]) -> dict:
    """Meter complete, quantized recordings read back from the winning patch."""
    levels, peaks, hashes = [], [], set()

    def measure(wem: bytes, record: dict) -> None:
        h = sha(wem)
        require(wem not in private and wem not in stock and h not in hashes and h == record["sha256"],
                f"Invalid or repeated Republic recording {h}")
        hashes.add(h)
        x, _ = measure_pcm(wem)
        require(len(x) == round(record["targetSeconds"]*RATE), f"Wrong duration {h}")
        level = dsp.lufs(x)
        peak = 20*math.log10(max(dsp.true_peak(x), true_peak_32x(x)))
        require(abs(level + 19) <= .25 and peak <= -1.5, f"VO meter {h}")
        levels.append(level)
        peaks.append(peak)

    for key, record in voices["streams"].items():
        sid = int(key, 16)
        require((sid, STREAM) in delta, f"Missing Republic stream {key}")
        measure(after.get(sid, STREAM), record)
    streams = len(levels)
    speakers = Bank(after.get(voice_id(SPEAKERS)))
    require(streams == 1706 and len(speakers.media) == len(speakers.sounds) == 162
            and speakers.media.keys().isdisjoint(reserved), "Republic voice coverage")
    for oid, sound in speakers.sounds.items():
        record = voices["speakers"][str(oid)]
        mid = speakers.key(oid)
        require(mid == record["mediaId"] == sound["src_id"] == sound["cache_id"] and mid >> 24 == 0x34,
                f"Invalid PA media ID {oid}")
        measure(checked_wem(speakers, oid, after), record)
    return dict(streams=streams, embedded=len(speakers.sounds), lufs=limits(levels),
                truePeak_dBTP=limits(peaks), durationMismatches=0, placeholders=0,
                privateRawHashesChecked=len(private.raw), privateHashOverlap=0, codecOrSizeErrors=0)


def verify_sentry(before: Sources, after: Sources) -> dict:
    sentry, laser = Bank(after.get(SENTRY)), Bank(after.get(LASER))
    stock = Sources({}, before.native)
    native = Bank(stock.get(SENTRY))
    loops = sustain_sounds(sentry)
    require(len(loops) == 16 and loops == sustain_sounds(native) and BEAMS <= loops, "Sentry loop routing")
    for o in loops - BEAMS:
        require(sentry.wem(o, after) == native.wem(o, stock), f"Modified native sustain {o}")
    for o in LASER_SHARED:
        require(sentry.graph["payloads"][o] == laser.graph["payloads"][o] and sentry.wem(o) == laser.wem(o),
                f"Competing LAS-98 definition {o}")
    return dict(sharedOids=sorted(LASER_SHARED), preservedNativeLoopOids=sorted(loops-BEAMS),
                beamLoopSamples={str(o): loop_bounds(sentry.wem(o)) for o in sorted(BEAMS)})


def verify_banks(before: Sources, after: Sources, delta: Archive, interceptor: list[str],
                 eagle: dict, rifle: dict, private: Fingerprints, cache_moves: dict, pump_moves: dict) -> None:
    streams = {k for k, kind in delta if kind == STREAM}
    require(len(streams) == 1711 and film.INTRO_AUDIO[0] not in streams, "Unexpected audio delta")
    for sid in EAGLE_STREAMS:
        require(sha(after.get(sid, STREAM)) == eagle["sha256"], f"Wrong Eagle stream {sid:x}")
    for key in interceptor:
        sid = int(key, 16)
        pcm, _ = measure_pcm(after.get(sid, STREAM))
        require(sha(before.get(sid, STREAM)).startswith(ROGER)
                and .14 <= len(pcm)/RATE <= .32 and -17.5 <= dbfs(pcm) <= -14.5, "Interceptor cue")
    cyborg = Bank(after.get(CYBORG))
    authored = Bank(before.get(PUMP_GRENADE))
    for bid, kind in delta:
        if kind != BANK:
            continue
        # The pump shares its entire graph with stock, including formerly muted layers.
        old = Bank(before.native.resource(bid, BANK) if bid == PUMP_GRENADE else before.get(bid))
        new = Bank(after.get(bid))
        require(all(w not in private for w in new.media.values()), "Private embedded audio")
        if bid in BOT_SLOTS:
            continue  # Verified by verify_bots, including Interceptor streams.
        if bid == PUMP_GRENADE:
            env = Bank(after.get(ENV_BOTS))
            common = new.sounds.keys() & env.sounds.keys()
            require(len(common) == 11 and all(new.graph["payloads"][o] == env.graph["payloads"][o]
                    and new.wem(o) == env.wem(o) for o in common), "Competing pump and env_bots sounds")
            require(new.media.keys() == {new.key(o) for o in new.sounds}, "Orphaned pump media")
        expected = bytearray(old.chunks[b"HIRC"])
        for oid, j in old.sounds.items():
            wem = checked_wem(new, oid, after)
            offset = j["offset"] + 9
            if bid == STA52 and oid in STA52_SOUNDS:
                record = rifle["sounds"][str(oid)]
                require(sha(wem) == record["sha256"], f"Wrong STA-52 media {oid}")
                struct.pack_into("<I", expected, offset, PCM)
                struct.pack_into("<I", expected, offset+13, len(wem))
                if record["relocated"]:
                    mid = record["mediaId"]
                    struct.pack_into("<II", expected, offset+5, mid, mid)
            elif j["stype"] in (1, 2) and old.sid(oid) in streams:
                struct.pack_into("<I", expected, offset, PCM)
                if oid in cache_moves.get(bid, {}):
                    struct.pack_into("<I", expected, offset+9, cache_moves[bid][oid])
            elif bid == ENV_BOTS and oid in cyborg.sounds:
                require(wem == cyborg.wem(oid), f"Environment media conflict {oid}")
                expected[offset:offset+17] = cyborg.graph["payloads"][oid][:17]
            elif bid == SENTRY and oid in LASER_SHARED:
                expected[offset:offset+17] = new.graph["payloads"][oid][:17]  # verified against LAS-98
            elif bid == voice_id(SPEAKERS) or bid == SENTRY and j["stype"] == 0 and j["plugin"] == PCM:
                mid = new.key(oid)
                require(mid >> 24 == 0x34, f"Unisolated embedded media {bid:x}/{oid}")
                if bid == SENTRY and oid not in BEAMS:
                    require(wem == old.wem(oid), f"Sentry recording changed {oid}")
                struct.pack_into("<IBIII", expected, offset, B.rebase.wem_plugin_for_payload(wem),
                                 0, mid, mid, len(wem))
            elif bid == PUMP_GRENADE and oid in pump_moves:
                mid = pump_moves[oid]
                require(mid >> 24 == 0x34 and wem == authored.wem(oid), f"Changed private pump layer {oid}")
                struct.pack_into("<IBIII", expected, offset, authored.sounds[oid]["plugin"], 0, mid, mid, len(wem))
            else:
                require(wem == old.wem(oid, before), f"Unplanned media change {bid:x}/{oid}")
        require(expected == new.chunks[b"HIRC"], f"Unexpected HIRC change {bid:x}")


def intro_check(before: Sources, after: Sources, delta: Archive) -> dict:
    resources = {k: after.files[k].parts()[int(k in (film.MOVIE, film.INTRO_AUDIO))]
                 for k in (film.INTRO_AUDIO, film.INTRO_BANK, film.MOVIE, film.CAPTIONS)}
    report = film.intro_summary(resources, False)
    bank = Bank(resources[film.INTRO_BANK])
    original = before.get(*film.INTRO_BANK)
    require(sha(bank.raw) == INTRO_BANK_SHA and bank.raw == original, "Cutscene bank pin changed")
    streams = {(bank.sid(o), STREAM) for o in bank.sounds}
    require(len(streams) == 74, "Missing pinned cutscene streams")
    protected = set(resources) | streams | {(A.murmur64("content/audio/cutscenes_sfx"), BANK)}
    require(not protected.intersection(delta), "Cutscenes or their shared SFX streams overridden")
    require(all(after.get(*k) == before.get(*k) for k in streams), "Changed cutscene media")
    return dict(report, originalBankSha256=sha(original), candidateBankSha256=sha(bank.raw),
                legacyWholeBankPinMatches=sha(bank.raw) == INTRO_BANK_SHA, preservedStreams=len(streams))


REV2_STREAM_SHA = "83cc88200b5c81201dd6b6aba64a07a9211319842d54533a1d6700703bd5c2ea"
APPROVED_NON_PUMP_SHA = "e8ecbcca4429b19adfc371de49d3235c97c59372f39e25829be47054afe0ecc1"
REV2_PROVENANCE_SHA = "1b7c47e61984574885e4a47391e9b6ed4b976696a8809da10908f92c760fa2c6"


def bank_media_digest(banks: dict[int, bytes]) -> str:
    """Pin complete banks, including HIRC, DIDX and DATA."""
    pinned = {bid: sha(raw) for bid, raw in banks.items()}
    return sha(json.dumps(pinned, sort_keys=True, separators=(",", ":")).encode())


def approved_audio(before: Sources, occupied: set[int]) -> tuple:
    """Read only verified Rev 2 recordings. Recompute addresses from r52 on every invocation."""
    require(digest(patch(61).with_suffix(".patch_61.stream")) == REV2_STREAM_SHA,
            "Unapproved patch_61 stream companion")
    delta = V.archive(patch(61))
    # The pump is reconstructed from native and r52, never from a staged copy.
    banks = {bid: item.parts()[0] for (bid, kind), item in delta.items() if kind == BANK and bid != PUMP_GRENADE}
    streams = {sid: item.parts()[1] for (sid, kind), item in delta.items() if kind == STREAM}
    require(bank_media_digest(banks) == APPROVED_NON_PUMP_SHA, "Unapproved patch_61 bank media")
    audio = json.loads((OUT / "build_report.json").read_bytes())["audio"]
    provenance = (audio["cisProvenance"], audio["environment"], audio["voices"],
                  audio["eagle"], audio["weapons"]["sta52"])
    require(sha(json.dumps(provenance, sort_keys=True, separators=(",", ":")).encode()) == REV2_PROVENANCE_SHA,
            "Unapproved audio provenance")
    for bid, raw in banks.items():
        if bid == SENTRY:
            continue  # Reconstructed by sync_sentry.
        bank = Bank(raw)
        occupied.update(bank.media)
        rewritten = [o for o, j in bank.sounds.items() if j["stype"] in (1, 2) and bank.sid(o) in streams]
        if rewritten:
            prior = Bank(before.get(bid))
            banks[bid] = set_stream_caches(bank, {o: prior.sounds[o]["cache_id"] for o in rewritten})
    # Reserve the same intermediate IDs as sync_environment on a cold build.
    occupied.update(audio["environment"]["mutedOwnerMoves"][f"{PUMP_GRENADE:016x}"].values())
    return banks, streams, *provenance


def build_audio(ctx: Inputs) -> dict:
    audit = json.loads(AUDIT.read_bytes())
    stock = native_voices(ctx.native, audit)
    private = private_hashes()
    previous = {mode: Sources(ctx.full if mode == MODES[0] else ctx.stack(mode), ctx.native)
                for mode in MODES}
    for mode, src in previous.items():
        voice_audit(src, audit, stock, mode, candidate=False)
    before = previous["clonedivers"]
    logging.info("Audited 27 native VO banks in both modes. Reserving media and HIRC IDs")
    reserved, shared_media = media_namespace(ctx)
    occupied = reserved.copy()
    approved = None
    if patch(61).is_file():
        logging.info("Reusing the approved recordings without synthesis")
        banks, streams, edits, sync, voices, eagle, rifle = approved_audio(before, occupied)
        approved = Bank(banks[SENTRY])
    else:
        banks, streams, edits = build_bots(before, occupied, private)
        sync = sync_environment(ctx, before, banks, occupied)
        vo_banks, vo_streams, voices = build_voices(before, stock, private, audit, occupied)
        require(not banks.keys() & vo_banks.keys() and not streams.keys() & vo_streams.keys(), "Audio collision")
        banks.update(vo_banks)
        streams.update(vo_streams)
        eagle_banks, eagle_streams, eagle = sync_eagle(before)
        banks.update(eagle_banks)
        streams.update(eagle_streams)
        banks[STA52], rifle = lift_sta52(before, occupied, shared_media)
    banks[SENTRY] = sync_sentry(before, occupied, approved)
    banks[PUMP_GRENADE], pump_moves, restored = sync_pump(ctx, before, occupied)
    cache_moves = isolate_stream_caches(ctx, banks, streams, occupied)
    require(len(banks) == 24 and len(streams) == 1711, "Unexpected patch_61 inventory")
    require(bank_media_digest({b: raw for b, raw in banks.items() if b != PUMP_GRENADE}) == APPROVED_NON_PUMP_SHA,
            "A bank outside the pump launcher changed")
    logging.info("Writing patch_61 with %d banks and %d streams", len(banks), len(streams))
    B.write_patch(patch(61), banks, streams)
    require(digest(patch(61).with_suffix(".patch_61.stream")) == REV2_STREAM_SHA, "Stream bytes changed")
    delta = V.archive(patch(61))
    checks = {}
    intro = {}
    for mode, prior in previous.items():
        after = Sources(prior.files | delta, ctx.native)
        for bid in banks:
            require(prior.get(bid) == before.get(bid), f"Mode-dependent bank {bid:016x}")
        checks[mode] = voice_audit(after, audit, stock, mode, candidate=True)
        pinned = intro_check(prior, after, delta)
        require(not intro or intro == pinned, "Intro differs between modes")
        intro = pinned
    leaks = sum(entry["vanillaAfter"] for mode in checks.values()
                for name, entry in mode.items() if name not in RETAINED)
    require(leaks == 0, "Vanilla speech in an unpinned VO bank")
    after = Sources(before.files | delta, ctx.native)
    bots = verify_bots(before, after, reserved, edits, sync, cache_moves)
    sentry = verify_sentry(before, after)
    verify_banks(before, after, delta, edits["interceptorStreams"], eagle, rifle, private, cache_moves, pump_moves)
    nodes = verify_parameter_nodes(ctx, delta)
    logging.info("Verified parameter nodes across %d stacks of 437 banks", len(nodes))
    stats = verify_voices(after, delta, voices, stock, private, reserved)
    logging.info("Metered %d streams and %d PA sounds. Comparing 180 selections",
                 stats["streams"], stats["embedded"])
    coverage, variants = audio_coverage(ctx, delta, private)
    logging.info("Checking weapon media and events")
    sanity = weapon_sanity(after, variants, delta)
    sanity["sta52"] = rifle
    require(sanity["playableEvents"] == 2851 and sanity["brokenMappings"] == 0, "Weapon event coverage")
    save(OUT / "p1_3_weapon_audio_sanity.json", sanity)
    return dict(banks=len(banks), streams=len(streams), retained=sorted(RETAINED),
                bankMediaSha256=bank_media_digest(banks), streamSha256=REV2_STREAM_SHA,
                streamCacheMoves={f"{bid:016x}": moves for bid, moves in cache_moves.items()},
                pump=dict(privateEvent=PUMP_PRIVATE_EVENT, privateMedia=pump_moves,
                          sharedEvent=PUMP_SHARED_EVENT, restoredSharedOids=restored),
                parameterNodes=nodes,
                automaton=bots, cisProvenance=edits, reservedMediaIds=len(reserved),
                vanillaAudit=checks, replacements=VOICE_COUNTS, voices=voices, normalization=stats,
                intro=intro, eagle=eagle, sentry=sentry, environment=sync, vanillaTargetLeaks=leaks, coverage=coverage,
                weapons={k: v for k, v in sanity.items() if k != "banks"})


def reuse_verified_audio() -> dict:
    """r54 has no audio authoring step. Fail closed on a missing or modified input."""
    source = R53 / "patches/audio" / stem(61)
    pins = [(212432308, "84524f1e2062d6d4a258bce02ddee26520b2bc9268fbe6b96260b1f1396b3ab7"),
            (328093184, "83cc88200b5c81201dd6b6aba64a07a9211319842d54533a1d6700703bd5c2ea"),
            (0, sha(b""))]
    report = R53 / "build_report.json"
    require(digest(report) == "011f1cb8315190653690013494b3935164da43fdab1fdee67c629d280d2b4805",
            "Unrecognized r53 audio provenance")
    prior = json.loads(report.read_bytes())
    require(prior["passed"] and prior["nativeIndexSha256"] == digest(INDEX) and
            prior["voiceAuditSha256"] == digest(AUDIT) and prior["catalog"]["sha256"] == digest(BASE),
            "r53 build inputs changed")
    files = list(zip(companions(source), companions(patch(61)), pins, strict=True))
    sanity = R53 / "p1_3_weapon_audio_sanity.json"
    files.append((sanity, OUT / sanity.name, (148217, prior["weaponReportSha256"])))
    for path, _, (size, h) in files:
        require(path.stat().st_size == size and digest(path) == h, f"Unapproved r53 audio input {path}")
    patch(61).parent.mkdir(parents=True, exist_ok=True)
    for path, target, (size, h) in files:
        if not target.exists() or target.stat().st_size != size or digest(target) != h:
            shutil.copyfile(path, target)
        require(target.stat().st_size == size and digest(target) == h, f"Bad audio copy {target}")
    return prior["audio"]


# Reflected ship material channels
BASE_METAL, XY_AO_ROUGH, EMISSIVE, OPACITY = 0x848BA63B, 0x1D57DCF3, 0xCA6F2CF1, 0xCBDE381B
GLOW, GLOW_NORMAL = 0xE67AC0C7, 0x4C567810
DROP_MAT = 0x795B0D480A3467D9
DROP_COLOR, DROP_NORMAL = 0xF1013B1E44A1E3CE, 0xEC7669A7EC4F46F2
EXTERIOR, VISTA, FLEET = 0x0C6567F9E37920E1, 0x7DCB6F44AF36ADA1, 0xBB3881DB2F8D8164
PROVIDENCE = 0xC950A1AAAF6FE111
PROV_COLOR, PROV_NORMAL = 0xF7986BA5D22B2F60, 0xD9D503EBA35A6254
LUCREHULK = sky.LUCREHULK_UID
PACKAGE = sky.SKYBOX_PACKAGE_ID, sky.PACKAGE_T
WHITE = 0xE3D8E8A7257C83FB
PLATES = {"cis_hull_grey": (171, 180, 190), "cis_blue_stripe": (56, 96, 144),
          "cis_dark_trench": (69, 81, 99)}
HANGAR = "cis_hangar_glow"
LUCRE_MATS = {name: sky.murmur64a(f"clonedivers/skybox/v1/mat/{name}") for name in (*PLATES, HANGAR)}
VISTA_MAT = sky.murmur64a("clonedivers/r54/vista/hull")
VISTA_BASE = sky.murmur64a("clonedivers/r54/vista/base_color_metal")
VISTA_GLOW = sky.murmur64a("clonedivers/r54/vista/emissive")
VISTA_ASSETS = {(VISTA_MAT, MAT), (VISTA_BASE, TEX), (VISTA_GLOW, TEX)}
VISTA_GAIN = .08
# First OBB contact is at 0.545365 in fd79e835b48fa133. Half scale leaves >11 m.
VISTA_SCALE = .5
VISTA_MAPS = {BASE_METAL: VISTA_BASE, XY_AO_ROUGH: DROP_NORMAL,
              EMISSIVE: VISTA_GLOW, OPACITY: 0xD3FD0375D0D8036A}
VISTA_DEPENDENCIES = {(VISTA_MAT, MAT), (finish.VISTA_SHADER, MAT)} | {(n, TEX) for n in VISTA_MAPS.values()}


def private_texture(name: str) -> int:
    return sky.murmur64a(f"clonedivers/r53/lucrehulk/tex/{name}")


def rebind(parts: Parts, changes: dict[int, int], *, hangar: bool = False) -> P.Generated:
    raw, stream, gpu = parts
    result = bytearray(raw)
    bindings = V.textures(raw)
    require(changes.keys() <= dict(bindings).keys(), "Missing reflected material input")
    for i, (slot_id, _) in enumerate(bindings):
        if slot_id in changes:
            struct.pack_into("<Q", result, 136 + 4*len(bindings) + 8*i, changes[slot_id])
    if hangar:
        require(len(raw) == 1408, "Wrong emissive shader layout")
        struct.pack_into("<f", result, 1372, 6.5)
    return P.Generated((bytes(result), stream, gpu))


def vista_unit(parts: Parts) -> P.Generated:
    """Scale all seven rigid draws about the UNIT pivot without moving bones or sockets."""
    raw, stream, gpu = parts
    result = bytearray(raw)
    table = u(raw, 112)
    count = u(raw, table)
    changed = 0
    for i in range(count):
        offset = table + 4 + 4*count + 8*i
        if struct.unpack_from("<Q", raw, offset)[0] == DROP_MAT:
            struct.pack_into("<Q", result, offset, VISTA_MAT)
            changed += 1
    require(changed == 6, "Unexpected Venator LOD bindings")
    require(mesh.VC.lod_descriptors(raw) == [[6, 5], [4, 5], [3], [2]], "Unexpected vista LOD routes")
    vertices = bytearray(gpu)
    _, world = mesh.graph(raw)
    layouts = ra.table(raw, 92)
    skins = ra.table(raw, 88)
    meshes = ra.table(raw, 100)
    draws = ra.draws(raw)
    require(len(meshes) == 7 and [d[0] for d in draws] == meshes, "Unexpected vista draws")
    spans, points = [], []

    def bounds(at: int, xyz: np.ndarray) -> None:
        low, high = xyz.min(0) - .002, xyz.max(0) + .002
        radius = np.linalg.norm(np.maximum(abs(low), abs(high)))
        struct.pack_into("<7f", result, at, *low, *high, radius)

    for m, group, _ in draws:
        layout = layouts[u(raw, m + 60)]
        count, stride = struct.unpack_from("<II", raw, layout + 352)
        base, span = struct.unpack_from("<II", raw, group + 4)
        start = u(raw, layout + 416) + base * stride
        require(mesh.attributes(raw, layout)[0, 0] == (2, 4) and base + span <= count, "Vista vertex range")
        spans.append((start, start + span * stride))
        xyz = np.ndarray((span, 3), "<f4", vertices, start + 4, (stride, 4))
        skin = skins[u(raw, m + 56)]
        bones, matrix, node = struct.unpack_from("<3I", raw, skin)
        require(bones == 1, "Expected rigid vista skin")
        bind = np.frombuffer(raw, "<f4", 16, skin + matrix).reshape(4, 4)
        frame = bind @ world[u(raw, skin + node)]
        require(np.allclose(frame[:3, :3], np.eye(3)), "Unexpected vista bind orientation")
        # Vertex coordinates are mesh-local. Account for the different LOD offsets
        # before scaling, then undo the translation for the unchanged skin.
        shift = frame[3, :3]
        xyz[:] = (xyz + shift) * VISTA_SCALE - shift
        rest = xyz + shift
        bounds(m + 8, np.vstack((xyz, rest)))
        points.append(rest)
    visual_audit.check_disjoint(spans, len(vertices), "Shared vista vertices")
    for _, _, footer in visual_audit.check_lod_steps(raw, meshes):
        bounds(footer, np.concatenate(points))
    return P.Generated((bytes(result), stream, bytes(vertices)))


def vista_effects(native: ra.Native, drop: Archive) -> Archive:
    """Start from the native packages, never the droids-only Lucrehulk package in patch 35."""
    output = fleet.vista_packages(native, drop, hull=VISTA_MAT, textures=tuple(VISTA_MAPS.values()))
    emitter = fleet.VISTA_EMITTER
    owners = {int(row["archive"], 16) for row in native.providers(emitter)}
    declared = {i for (i, _), ref in output.items() if emitter[::-1] in package_entries(ref.parts()[0])}
    require(declared == owners and len(owners) == 4, "Missing vista emitter declaration")
    raw, stream, gpu = native.parts(emitter)
    old = fleet.VISTA_LINK + struct.pack("<Q", 0x8216F1D57E56DCF3)
    require(raw.count(old) == 1 and raw.index(old) == 864, "Unexpected Venator particle link")
    result = bytearray(raw)
    struct.pack_into("<Q", result, 880, VISTA_MAT)
    output[emitter] = P.Generated((bytes(result), stream, gpu))
    return output


def vista_finish(ctx: Inputs, drop: Archive, proc: subprocess.Popen) -> Archive:
    occupied = {i for i, _ in ctx.keys} | {int(k[:16], 16) for k in ctx.native.index}
    require(not any(i in occupied for i, _ in VISTA_ASSETS), "Vista material or texture collision")
    slots = dict(V.textures(ctx.full[DROP_MAT, MAT].parts()[0]))
    require(slots | {BASE_METAL: VISTA_BASE, EMISSIVE: VISTA_GLOW} == VISTA_MAPS, "Drop shader drift")
    template = ctx.native.resource(finish.VISTA_TEMPLATE, MAT)
    hull = finish.vista_child(template, VISTA_MAPS, VISTA_GAIN)

    # Mode 6 stores two 7-bit alpha endpoints at bit 49 followed by shared P-bits.
    # A = metallic, not R. Keep every RGB bit, selector and mip from the approved hull.
    base, _, chain = drop[DROP_COLOR, TEX].parts()
    blocks = np.frombuffer(chain, "<u8").copy().reshape(-1, 2)
    require(u(base, 320) == 98 and np.all(blocks[:, 0] & 127 == 64), "Expected BC7 mode 6")
    blocks[:, 0] &= ~np.uint64(0x3fff << 49)
    blocks[:, 0] |= np.uint64((9 | (9 << 7)) << 49)  # 18 or 19 / 255

    # In shadow the almost-black window mask carried no hull lighting. Use the
    # actual panel paint and cavity map, with a bounded gain even at white.
    lights = ctx.full[slots[EMISSIVE], TEX].parts()
    paint = pixels(drop[DROP_COLOR, TEX].parts(), 2048)[..., :3]
    ao = pixels(drop[DROP_NORMAL, TEX].parts(), 2048)[..., 2:3] / 255
    windows = pixels(lights, 2048)[..., :3]
    fill = (paint + .6 * (paint - 195)) * ao
    red = paint[..., 0] - paint[..., 1:].max(axis=2) > 22
    fill[red] = paint[red] * (1.27, .86, .88) * ao[red]
    glow = np.maximum(np.clip(fill, 12, 228), windows)
    return {(VISTA_MAT, MAT): P.Generated(hull),
            (VISTA_BASE, TEX): P.Generated((base, b"", blocks.tobytes())),
            (VISTA_GLOW, TEX): texture(lights[0], glow, proc)}


def noise(rng: np.random.Generator, size: int, frequency: int) -> np.ndarray:
    values = rng.standard_normal((frequency, frequency), dtype=np.float32)
    return np.asarray(Image.fromarray(values).resize((size, size), Image.Resampling.BICUBIC))


def ship_finish(pack: Archive, proc: subprocess.Popen, *, republic: bool) -> Archive:
    color, normal, material = ((DROP_COLOR, DROP_NORMAL, DROP_MAT) if republic
                               else (PROV_COLOR, PROV_NORMAL, PROVIDENCE))
    slots = dict(V.textures(pack[material, MAT].parts()[0]))
    require(slots[BASE_METAL] == color and slots[XY_AO_ROUGH] == normal, "Hull material drift")
    if republic:
        for uid in (EXTERIOR, VISTA, FLEET):
            require(material in ra.bindings(pack[uid, UNIT].parts()[0]).values(), f"Drop hull {uid:x}")
        require(slots[OPACITY] == 0xD3FD0375D0D8036A, "Unexpected Venator opacity binding")
    base = pack[color, TEX].parts()
    # Providence supplies an 8K atlas. Start with its 4K level without resampling UVs.
    px = pixels(base, 4096)
    require(px.shape == (4096, 4096, 4), "Missing 4K hull atlas")
    r, g, b = px[..., 0], px[..., 1], px[..., 2]
    light = .25*r + .62*g + .13*b
    rng = np.random.default_rng(material)
    variant = noise(rng, 4096, 19)*2.4 + noise(rng, 4096, 98)*1.75
    # Unequal, staggered panel courses interrupt the repeated grid in the source UVs.
    y = 0
    while y < 4096:
        h = int(rng.integers(35, 119))
        x = int(rng.integers(-150, 0))
        while x < 4096:
            width = int(rng.integers(57, 286))
            variant[y:y+h, max(x, 0):x+width] += rng.uniform(-4., 4.)
            x += width
        y += h
    if republic:
        grey = np.clip(169 + .189*light + variant, 165, 221)
        trim = r - np.maximum(g, b) > 22
        for i, (neutral, paint) in enumerate(((1, 1.08*r+31), (1, .82*g+9), (-2, .84*b+10))):
            px[..., i] = np.where(trim, paint, grey + neutral + .12*(px[..., i] - light))
        px[..., 3] = np.clip(62 + .43*variant, 56, 70)
    else:
        steel = np.clip(91 + .59*light + variant, 80, 216)
        markings = np.maximum(b-r, r-b) > 14
        for i, shift in enumerate((-11, -1, 10)):
            tint = px[..., i] - light
            px[..., i] = np.where(markings, 34+.85*light+1.38*tint+variant, steel+shift+.72*tint)
        px[..., 3] = 60
    albedo = texture(base[0], px, proc)
    del px, r, g, b, variant
    src = pack[normal, TEX].parts()
    normals = pixels(src)
    if republic:
        xy = normals[..., :2].copy()
        xy += .28*(xy - ndimage.gaussian_filter(xy, (.92, .92, 0)))
    else:
        # The old Providence normal is constant. Retain it as the base and emboss
        # the existing panel lines, without inventing a separate UV layout.
        normals = np.array(finish.top(src).resize((2048, 2048)), dtype=np.float32)
        xy = normals[..., :2].copy()
        detail = np.asarray(Image.fromarray(light).resize((2048, 2048), Image.Resampling.LANCZOS))
        detail = ndimage.gaussian_filter(detail, .82)
        xy[..., 0] -= ndimage.sobel(detail, axis=1)*.15
        xy[..., 1] -= ndimage.sobel(detail, axis=0)*.15
    xy -= 127.5
    xy *= np.minimum(1., 114 / np.maximum(1., np.linalg.norm(xy, axis=2, keepdims=True)))
    normals[..., :2] = xy + 127.5
    seams = relief(xy[..., 0], xy[..., 1])
    normals[..., 2] = 253 - 101*seams
    normals[..., 3] = 147 + 17*seams + 4*noise(rng, len(seams), 68)
    mask = texture(src[0], normals, proc, bounds=((0, 0, 152, 138), (255, 255, 255, 168)))
    return {(color, TEX): albedo, (normal, TEX): mask}


def bevels(height: np.ndarray, roughness: np.ndarray) -> np.ndarray:
    softened = ndimage.gaussian_filter(height, 1.1, mode="wrap")
    x = -ndimage.sobel(softened, axis=1, mode="wrap")*.225
    y = -ndimage.sobel(softened, axis=0, mode="wrap")*.225
    cavity = np.maximum(0, ndimage.gaussian_filter(height, 6., mode="wrap") - softened)
    ao = np.clip(251 - cavity*1.12 - 66*relief(x, y), 127, 255)
    return np.stack([128+x, 128+y, ao, roughness], axis=2)


def ring_plating(name: str) -> dict[int, np.ndarray]:
    """Author a common height, paint and lighting layout for each Lucrehulk material."""
    size = 2048
    rng = np.random.default_rng(LUCRE_MATS[name])
    trench = name == "cis_dark_trench"
    tone = Image.new("L", (size, size), 77)
    heights = Image.new("L", tone.size, 37)
    lights = Image.new("RGB", tone.size)
    paint, height, glow = map(ImageDraw.Draw, (tone, heights, lights))
    # Build continuous courses wrapping in U. A few deeply ribbed belts break
    # up the field of overlapping, offset armor plates around the outer ring.
    y = 0
    while y < size:
        row = int(rng.integers(52, 118) if trench else rng.integers(83, 178))
        row = size-y if size-y-row < 66 else row
        x = -int(rng.integers(0, 117))
        while x < size:
            width = int(rng.integers(78, 247) if trench else rng.integers(99, 315))
            value = int(rng.integers(114, 143))
            depth = int(rng.integers(125, 161))
            detail = int(rng.integers(0, 6))
            for origin in (x, x+size if x < 0 else x-size):
                x0, x1 = origin+2, origin+width-2
                y0, y1 = y+2, y+row-2
                shape = [(x0, y0+9), (x0+9, y0), (x1, y0), (x1, y1-6),
                         (x1-6, y1), (x0, y1)]
                paint.polygon(shape, value, outline=value-13)
                height.polygon(shape, depth)
                paint.line((x0+12, y0+2, x1-8, y0+2), value+13, 2)
                if detail < 2:
                    box = (x0+15, y0+12, x0+61, y0+35)
                    paint.rounded_rectangle(box, 5, value-6, value-33, 2)
                    height.rounded_rectangle(box, 5, depth-11, 64, 2)
                    for dx in (19, 48):
                        paint.line((x0+dx, y0+16, x0+dx+7, y0+16), value+20, 2)
                elif detail < 4 or trench:
                    for v in range(12, row-10, 7):
                        paint.line((x1-45, y0+v, x1-13, y0+v), value-38, 4)
                        height.line((x1-45, y0+v, x1-13, y0+v), 52, 4)
                else:
                    paint.line((x0+33, y1-1, x0+33, y0+19, x0+45, y0+7, x1-9, y0+7),
                               value-25, 2)
                    height.line((x0+33, y1-1, x0+33, y0+19, x0+45, y0+7, x1-9, y0+7), 78, 2)
                for dx in range(14, width-9, 36):
                    paint.rectangle((x0+dx, y1-7, x0+dx+2, y1-5), value-35)
            x += width
        y += row
    for y in ((113, 437, 826, 1102, 1567, 1833) if trench else (172, 892, 1611)):
        paint.rectangle((0, y-6, size, y+12), 82)
        height.rectangle((0, y-6, size, y+12), 49)
        for x in range(0, size, 32):
            paint.rectangle((x, y-5, x+21, y+9), int(rng.integers(93, 124)))
            height.rectangle((x, y-5, x+21, y+9), 85)
        paint.line((0, y+12, size, y+12), 165, 2)
        if name != "cis_blue_stripe":
            for x in range(28, size-74, 99):
                if rng.random() < (.74 if trench else .37):
                    color = (96, 197, 252) if rng.random() < .72 else (249, 175, 88)
                    for i in range(int(rng.integers(2, 6))):
                        x0 = x+i*15
                        glow.rectangle((x0, y-3, x0+10, y+5), color)
    if trench:
        # The large bay endcap is a trench draw. Its glow material only covers
        # thin guidance bars, so continue the aperture lights on the endcap.
        for y in (252, 1801):
            for x in range(68, size-320, 501):
                paint.rectangle((x-8, y-10, x+315, y+43), 53)
                height.rectangle((x-8, y-10, x+315, y+43), 27)
                for dx in range(0, 300, 41):
                    glow.rectangle((x+dx, y, x+dx+24, y+12), (136, 217, 251))
                for dx in (0, 94, 188, 282):
                    glow.rectangle((x+dx, y+24, x+dx+18, y+32), (245, 143, 58))
    grain = noise(rng, size, 73)*2.3 + noise(rng, size, 397)*1.25
    field = np.asarray(tone, dtype="f4") - 128
    variation = field*.74 + grain + noise(rng, size, 11)*2
    paint_rgb = variation[..., None] + np.array(PLATES[name], dtype="f4")
    alpha = np.clip(67 - field*.085 + .65*grain, 60, 74)
    base = np.dstack([paint_rgb, alpha])
    normal = bevels(np.asarray(heights, dtype="f4"), 146 - .24*field + 2*grain)
    # Mode 6 shares a low bit with alpha. Black RGB plus opaque alpha becomes
    # (1,1,1) and can illuminate a whole f-stop shader, so keep unlit alpha zero.
    windows = np.asarray(lights)
    emission = np.dstack([windows, (windows.any(axis=2)*255).astype("u1")])
    return {BASE_METAL: base, XY_AO_ROUGH: normal, EMISSIVE: emission}


def hangar_maps() -> dict[int, np.ndarray]:
    """Recessed docking bays, tractor curtains, overhead trusses and deck guides."""
    size = 1024
    canvas = Image.new("RGB", (size, size), (16, 23, 31))
    heights = Image.new("L", canvas.size, 157)
    draw, height = ImageDraw.Draw(canvas), ImageDraw.Draw(heights)
    for y in (0, 512):
        for x in (0, 512):
            box = (x+20, y+52, x+492, y+451)
            draw.rounded_rectangle(box, 39, (8, 16, 27), (66, 62, 52), 9)
            height.rounded_rectangle(box, 39, 27, 209, 9)
            for j in range(9):
                inset = 35 + j*14
                arch = (x+inset, y+66+j*11, x+512-inset, y+434-j*9)
                draw.rounded_rectangle(arch, 28, outline=(21+j, 38+j*2, 58+j*3), width=4)
                height.rounded_rectangle(arch, 28, outline=105, width=4)
            for i in range(54, 467, 44):
                draw.rectangle((x+i, y+89, x+i+18, y+96), (196, 156, 78))
                draw.rectangle((x+i, y+378, x+i+12, y+384), (76, 172, 218))
            for dx in (48, 160, 352, 464):
                draw.line((x+dx, y+434, x+150+dx*.41, y+317), (124, 100, 53), 5)
            for dx in (49, 455):
                draw.rectangle((x+dx, y+129, x+dx+7, y+361), (51, 149, 195))
                height.rectangle((x+dx, y+129, x+dx+7, y+361), 171)
            for dx in range(133, 392, 38):
                draw.rectangle((x+dx, y+213, x+dx+16, y+227), (116, 185, 217))
    # The exposed guide strips sample V around -0.25 and +/-0.114.
    for y in (0, 512):
        for off in (0, 139, 373):
            for x in range(0, 1024, 83):
                draw.rectangle((x, y+off, x+65, y+10+off), (104, 137, 193))
                draw.rectangle((x+6, y+off+2, x+53, y+off+8), (146, 166, 189))
    # Center the openings on the unit's V=0 aperture seam.
    color = np.roll(np.asarray(canvas.convert("RGBA")), -256, axis=0)
    for y in (256, 768):
        color[y-10:y, :, :3] = color[y:y+10, :, :3][::-1]
    h = np.roll(np.asarray(heights, dtype="f4"), -256, axis=0)
    return {GLOW: color, GLOW_NORMAL: bevels(h, np.full_like(h, 149))}


# Native ship hub fc5b6bff0db90aab. The terminal uses three stacked UV
# states. The deck lettering is baked into the color, relief AND cutout maps.
SCREEN = 0x4C30B489B5B546D6
DECK, DECK_SURFACE, DECK_MASK = 0x5DF043BB85A25B7F, 0x9A80728A86C24772, 0x1330AF4FAC1A36E6
BADGE, BADGE_NORMAL, BADGE_ORM = 0x7D809052318DA695, 0x61ED5F5A6415F8F5, 0x99D1F3A1CB777821
BANNER, BANNER_SURFACE = 0x8C7AC08E1655CF08, 0x2CFF0D9839AFA44C
OFFICER_BODY, OFFICER_MAT = 0xCDCA29C351EA71D8, 0xC71C8AE9167F25FD
UNIFORM, UNIFORM_MRA, UNIFORM_NORMAL = 0x8B9FEC9B9DBB2332, 0x3570DB2B85566643, 0xF343CE8CBB17E7DA
BRIDGE_SLOTS = {
    0x4431736E5E027221: {0x4DC19F08: SCREEN},
    0xCAA11A77535112A1: {0x4DC19F08: SCREEN},
    0x31AA68AA6E132C53: {BASE_METAL: DECK, XY_AO_ROUGH: DECK_SURFACE, OPACITY: DECK_MASK},
    0x35B4869B1F7A4B06: {0xAC652E43: BADGE, 0xCAED6CD6: BADGE_NORMAL, 0x756F6FA6: BADGE_ORM},
    0x73FA0698D1CE999A: {BASE_METAL: BANNER, XY_AO_ROUGH: BANNER_SURFACE},
    OFFICER_MAT: {0xAC652E43: UNIFORM, 0x756F6FA6: UNIFORM_MRA, 0xCAED6CD6: UNIFORM_NORMAL},
}
BRIDGE_MAPS = {tid for slots in BRIDGE_SLOTS.values() for tid in slots.values()}
ADMIRAL_UNIT, HEAD, HELMET = 0x15678E360612B805, 0x8C5570C9, 0xFCAED6596DCD3C5C
ARC, EYES = 0x387F271C7F49614F, 0xE9CFF95FE581D17A
CREW = {ARC: 0xC1AEA4AEA3BC6D6B, 0x7862870BC9822EEB: 0x73C3F34D1CC2F297,
        0x7DEB6FAAB1224BF7: 0x1BCAA4B99FDC51B7}


def insignia(pack: Archive) -> Image.Image:
    # Match the eight-spoke Republic seal already on the r53 bridge.
    mask = finish.top(pack[0x6EA9F955C85861FA, TEX].parts()).getchannel("R")
    return mask.crop(mask.getbbox())


def stamp(image: Image.Image, mask: Image.Image, xy: tuple, size: int, color) -> None:
    x, y = xy
    image.paste(color, (x-size//2, y-size//2, x+size//2, y+size//2),
                mask.resize((size, size), Image.Resampling.LANCZOS))


def fleet_command(pack: Archive, seal: Image.Image) -> Image.Image:
    """Author all atlas cells from blank plates, including the console strip."""
    cyan, white, amber = (90, 218, 255), (210, 249, 255), (255, 184, 71)
    line = (47, 143, 206)
    y, x = np.ogrid[:682, :2048]
    falloff = np.exp(-((x-1024)/1000)**2 - ((y-341)/425)**2)
    grid = (x % 64 == 0) | ((y-21) % 64 == 0)
    blue = np.array([4, 20, 57]) + falloff[..., None]*[5, 42, 80] + grid[..., None]*[4, 20, 29]
    plate = Image.fromarray(blue.astype("uint8"))
    wall = plate.copy()
    draw = ImageDraw.Draw(wall)
    for cx in (318, 1730):
        for r in (181, 206):
            draw.ellipse((cx-r, 341-r, cx+r, 341+r), outline=line, width=2)
        for angle in range(0, 360, 5):
            vec = np.array([math.cos(math.radians(angle)), math.sin(math.radians(angle))])
            tick = 22 if angle % 45 == 0 else 7
            draw.line([tuple((cx, 341) + r*vec) for r in (207, 207+tick)], cyan, 3)
    stamp(wall, seal, (318, 341), 314, white)

    # Make the tactical plot from the actual vista mesh and stripe, including
    # the twin bridge towers. Keep the silhouette legible on the small tiers.
    ship = np.asarray(pbr(pack, VISTA, (226, 356), (180, 90), aa=2))
    alpha = ship[..., 3]
    edge = ndimage.maximum_filter(alpha, 7) > alpha
    strength = ship[..., 1:2].astype("f4")/225
    hologram = (strength*[59, 178, 221] + [5, 20, 40]).clip(0, 255).astype("u1")
    hologram[ship[..., 0].astype("i2") - ship[..., 1] > 40] = amber
    hologram[edge] = white
    wall.paste(Image.fromarray(hologram), (1617, 163), Image.fromarray(ndimage.maximum_filter(alpha, 7)))
    for cx, cy in ((1590, 245), (1870, 245), (1590, 426), (1870, 426)):
        draw.line([(cx-9, cy+7), (cx, cy-9), (cx+9, cy+7)], amber, 5)
    label(wall, (1024, 282), "REPUBLIC", 194, white, font="seguibl", anchor="mm")
    label(wall, (1024, 445), "FLEET COMMAND", 106, cyan, font="seguibl", anchor="mm")
    for y0 in (106, 576):
        draw.line((120, y0, 1928, y0), line, 2)
        for x0 in (120, 1844):
            draw.line((x0, y0, x0+84, y0), cyan, 5)
        for x0 in range(576, 1473, 56):
            draw.line((x0, y0-5, x0, y0+5), cyan, 2)
    for x0, title in ((120, "GAR   /   NAVAL OPERATIONS"), (1558, "VENATOR   /   FORMATION")):
        label(wall, (x0, 68), title, 27, cyan, font="consolab", anchor="lm")
    label(wall, (1024, 613), "O P E N   C I R C L E   F L E E T     /     S E C T O R   0 7",
          24, cyan, font="consolab", anchor="mm")
    selected = wall.copy()
    ImageDraw.Draw(selected).rectangle((82, 20, 1965, 662), outline=amber, width=10)
    console = plate.copy()
    stamp(console, seal, (1024, 341), 380, cyan)
    for x0 in (290, 1236):
        ImageDraw.Draw(console).line((x0, 341, x0+522, 341), line, 4)
    atlas = Image.new("RGB", (2048, 2048))
    for offset, state in ((0, wall), (682, selected), (1364, console)):
        atlas.paste(state, (0, offset))
    atlas.paste(plate.crop((0, 680, 2048, 682)), (0, 2046))
    return atlas


def bridge_plates(seal: Image.Image) -> tuple[Image.Image, Image.Image, Image.Image]:
    """Pixel extents come from the terminal, deck, bay and banner mesh UVs."""
    amber, red, white = (247, 182, 60, 255), (182, 40, 38, 255), (221, 222, 213, 255)
    deck = Image.new("RGBA", (1024, 1024), (70, 78, 82, 0))
    draw = ImageDraw.Draw(deck)
    # The threshold is one 1024-wide strip. The two lateral bay signs share
    # the bottom row, so keep a full gutter between them through the mip chain.
    stamp(deck, seal, (512, 384), 94, amber)
    for cx, cy, first, count in ((512, 384, 82, 8), (256, 896, 36, 4), (768, 896, 36, 4)):
        for side in (-1, 1):
            for i in range(count):
                start = first + i*52
                draw.polygon([(cx + side*(start+x), cy+y) for x, y in
                              ((0, -36), (34, -36), (12, 36), (-22, 36))],
                             amber if i >= count-2 else red)
    label(deck, (512, 506), "FLEET CONTROL", 93, amber, font="seguibl", anchor="mm")
    label(deck, (256, 634), "ARMORY", 94, amber, font="seguibl", anchor="mm")

    badge = Image.new("RGBA", deck.size, (184, 126, 36, 0))
    stamp(badge, seal, (228, 464), 424, amber)
    for text, left, width in (("1", 17, 88), ("2", 280, 208)):
        digit = Image.new("L", (320, 320))
        label(digit, (160, 150), text, 350, 255, font="seguibl", anchor="mm")
        cut = digit.crop(digit.getbbox()).resize((width, 268), Image.Resampling.LANCZOS)
        badge.paste(amber, (left, 722, left+width, 990), cut)
    for x, y, title in ((237, 100, "GAR"), (746, 100, "REPUBLIC"), (742, 308, "BAY  01")):
        label(badge, (x, y), title, 96, amber, font="seguibl", anchor="mm")
    for y, title in ((495, "KEEP CLEAR"), (597, "LAUNCH ZONE")):
        label(badge, (742, y), title, 58, white, font="seguibl", anchor="mm")

    banner = Image.new("RGBA", deck.size, (40, 53, 73, 4))
    draw = ImageDraw.Draw(banner)
    for x in (22, 226, 268, 478):
        draw.rectangle((x, 0, x+22, 1023), fill=(151, 39, 40, 18))
        draw.line((x+11, 0, x+11, 1023), (221, 164, 62, 58), 4)
    stamp(banner, seal, (389, 820), 150, (230, 229, 216, 28))
    return deck, badge, banner


def officer_uniform(original: Image.Image, seal: Image.Image) -> Image.Image:
    """Recolor the hub-only officer atlas while preserving cloth grain and seams."""
    rgb = np.asarray(original.convert("RGB"), dtype="f4")
    luma = rgb.mean(axis=2)
    cloth = luma[..., None]*[.98, 1.16, 1.41]
    yellow = (rgb[..., 0] > 65) & (rgb[..., 1] > rgb[..., 2]+38)
    cloth[yellow] = rgb[yellow, :1] * [.76, .88, .96]
    result = Image.fromarray(np.clip(cloth, 0, 255).astype("u1"))
    draw = ImageDraw.Draw(result)
    ink, pearl, cobalt = (23, 34, 48), (219, 227, 233), (56, 106, 159)
    draw.rounded_rectangle((297, 1654, 463, 1767), radius=14, fill=ink, outline=cobalt, width=6)
    stamp(result, seal, (380, 1710), 86, pearl)
    for x in (311, 431):
        for y in (1674, 1696, 1718, 1740):
            draw.rectangle((x, y, x+18, y+9), fill=pearl if y == 1674 else cobalt)
    # Follow the tapered UV islands. The sleeve uses the remaining corners.
    draw.polygon([(1696, 1090), (1703, 1054), (1827, 1015), (1886, 1015),
                  (1886, 1202), (1827, 1202), (1703, 1166), (1696, 1128)], fill=cobalt)
    draw.polygon([(1938, 721), (2047, 721), (2047, 800), (2027, 963),
                  (1955, 963), (1938, 800)], fill=cobalt)
    for delta in (0, 18):
        draw.rectangle((1800+delta, 1030-delta//3, 1808+delta, 1189+delta//3), fill=pearl)
        draw.rectangle((1938, 746+delta, 2047, 753+delta), fill=pearl)
    return result


def bridge_textures(ctx: Inputs, drop: Archive, proc: subprocess.Popen) -> Archive:
    seal = insignia(ctx.full)
    wall = fleet_command(ctx.full | drop, seal)
    deck, badge, banner = bridge_plates(seal)

    def encode(tid: int, image, fmt: int = 98) -> P.Generated:
        return texture(ctx.native.resource(tid, TEX), np.asarray(image, dtype="f4"), proc, fmt)

    def surface(image: Image.Image) -> np.ndarray:
        height = ndimage.gaussian_filter(np.asarray(image.getchannel("A"), dtype="f4")/255, 1.2)
        dy, dx = np.gradient(height)
        return np.stack([128-46*dx, 128-46*dy, 255-36*np.hypot(dx, dy), 162+28*height], axis=2)

    opacity = deck.getchannel("A")
    relief_map = surface(deck)
    deck.putalpha(18)  # The separate BC4 cutout carries coverage. Paint is dielectric.
    raised = surface(badge)
    orm = np.stack([raised[..., 3]*.1, raised[..., 3], raised[..., 2], np.zeros_like(raised[..., 3])], axis=2)

    def original(tid: int) -> Image.Image:
        parts = tuple(ctx.native.resource(tid, TEX, lane) for lane in range(3))
        require(V.dimensions(parts[0])[:2] == (2048, 2048), "Unexpected uniform atlas")
        return finish.top(parts)

    uniform = officer_uniform(original(UNIFORM), seal)
    # Clear the old buckle in both the MRA and tangent normal. Keep the
    # raised perimeter of the panel, belt hardware and cloth folds intact.
    mra, normal = original(UNIFORM_MRA), original(UNIFORM_NORMAL)
    for image, value in ((mra, (22, 148, 249, 255)), (normal, (128, 128, 0, 255))):
        ImageDraw.Draw(image).rounded_rectangle((296, 1667, 455, 1750), radius=10, fill=value)
    return {(SCREEN, TEX): encode(SCREEN, wall),
            (UNIFORM, TEX): encode(UNIFORM, uniform),
            (UNIFORM_MRA, TEX): encode(UNIFORM_MRA, mra),
            (UNIFORM_NORMAL, TEX): encode(UNIFORM_NORMAL, normal, 83),
            (DECK, TEX): encode(DECK, deck),
            (DECK_SURFACE, TEX): encode(DECK_SURFACE, relief_map),
            (DECK_MASK, TEX): P.Generated(finish.opacity_chain(ctx.native.resource(DECK_MASK, TEX), opacity, proc)),
            (BADGE, TEX): encode(BADGE, badge),
            (BADGE_NORMAL, TEX): encode(BADGE_NORMAL, raised, 83),
            (BADGE_ORM, TEX): encode(BADGE_ORM, orm),
            (BANNER, TEX): encode(BANNER, banner),
            (BANNER_SURFACE, TEX): encode(BANNER_SURFACE, surface(banner))}


def arc_helmet(parts: Parts) -> P.Generated:
    """Match the disabled face groups. Keep the skeleton and all GPU offsets."""
    raw, stream, gpu = parts
    eyes, = [group for _, group, mat in ra.draws(raw) if mat == EYES]
    require(u(raw, eyes+16) == 2280, "Unexpected ARC eye draw")
    result = bytearray(raw)
    struct.pack_into("<I", result, eyes+16, 0)
    return P.Generated((bytes(result), stream, gpu))


def check_crew(ctx: Inputs, pack: Archive, tier: str) -> dict:
    root = ctx.native.resource(ADMIRAL_UNIT, UNIT)
    rig = visual_audit.unit(root, weapon=True)
    require(not rig["errors"] and not rig["meshes"] and not rig["maps"], "Unexpected admiral rig")
    names, world = mesh.graph(root)
    pivot = world[names == HEAD]
    require(len(pivot) == 1, "Admiral head pivot")
    body = ctx.native.resource(OFFICER_BODY, UNIT)
    names, world = mesh.graph(body)
    require(OFFICER_MAT in ra.bindings(body).values() and
            not visual_audit.unit(body, weapon=True)["errors"] and
            np.count_nonzero(names == HEAD) == 1 and np.allclose(world[names == HEAD], pivot, atol=1e-6),
            "Unexpected officer uniform rig")
    # Shared native geometry has larger bind tables. Measure the palette
    # actually supplied to each draw, including lower detail meshes.
    palettes = [at + u(body, at+12) for at in ra.table(body, 88)]
    width = max(u(body, table+8+8*i) for table in palettes for i in range(u(body, table)))
    require(width <= 60, "Oversized officer draw palette")
    uniform = dict(unit=f"{OFFICER_BODY:016x}", maxPalette=width)
    result = {}
    for uid, accessory in CREW.items():
        parts = pack[uid, UNIT].parts() if uid == ARC else ctx.unit(uid, 34, tier)
        raw, _, gpu = parts
        info = visual_audit.unit(raw, weapon=True)
        width = max(map(len, info["maps"]), default=0)
        require(not info["errors"] and width <= 60, "Invalid officer parent or skin")
        draws = ra.draws(raw)
        require(sorted(d[2] for d in draws) == sorted([HELMET, accessory]), "Unexpected face draw")
        visual_audit.check_draws(raw, gpu)
        names, world = mesh.graph(raw)
        require(np.count_nonzero(names == HEAD) == 1 and
                np.allclose(world[names == HEAD], pivot, atol=1e-6), "Mismatched head pivot")
        for draw in draws:
            surface = mesh.load_group(parts, *draw)
            require(np.allclose(surface.weights.sum(axis=1), 1) and
                    np.all(surface.joints[surface.weights > 0] == HEAD), "Helmet skin or socket")
        result[f"{uid:016x}"] = dict(maxSkin=width, nodes=info["nodes"],
                                    materials=[f"{d[2]:016x}" for d in draws])
    return dict(admiral=f"{ADMIRAL_UNIT:016x}", nodes=rig["nodes"], uniform=uniform, heads=result)


def package_entries(raw: bytes) -> list[tuple[int, int]]:
    entries = list(struct.iter_unpack("<QQ", raw[16:]))
    require(len(entries) == u(raw, 8) and len(entries) == len(set(entries)), "Bad skybox package")
    return entries


def extend_package(parts: Parts, assets: set[Key]) -> P.Generated:
    raw, stream, gpu = parts
    entries = set(package_entries(raw)) | {(kind, rid) for rid, kind in assets}
    header = bytearray(raw[:16])
    struct.pack_into("<I", header, 8, len(entries))
    body = b"".join(struct.pack("<QQ", *key) for key in sorted(entries))
    return P.Generated((bytes(header) + body, stream, gpu))


def lucrehulk(ctx: Inputs, proc: subprocess.Popen) -> Archive:
    pack = ctx.full
    bindings = set(ra.bindings(pack[LUCREHULK, UNIT].parts()[0]).values())
    require(set(LUCRE_MATS.values()) <= bindings, "Missing CIS material")
    occupied = {i for i, _ in ctx.keys} | {int(k[:16], 16) for k in ctx.native.index}
    output = {}
    for style, mat in LUCRE_MATS.items():
        original = pack[mat, MAT].parts()
        slots = dict(V.textures(original[0]))
        ids = {}
        for channel, image in (hangar_maps() if style == HANGAR else ring_plating(style)).items():
            tid = private_texture(f"{style}/{channel:08x}")
            require(tid not in occupied, f"Private CIS texture collision {tid:016x}")
            ids[channel] = tid
            occupied.add(tid)
            raw = pack[slots[channel], TEX].parts()[0]
            limits_by_channel = {BASE_METAL: ((0, 0, 0, 60), (255, 255, 255, 74)),
                                 XY_AO_ROUGH: ((0, 0, 127, 130), (255, 255, 255, 166))}
            output[tid, TEX] = texture(raw, image, proc, bounds=limits_by_channel.get(channel))
        output[mat, MAT] = rebind(original, ids, hangar=style == HANGAR)
    output[PACKAGE] = extend_package(pack[PACKAGE].parts(), {k for k in output if k[1] == TEX})
    return output


def check_ships(pack: Archive, tier: str, original: Archive) -> dict:
    entries = package_entries(pack[PACKAGE].parts()[0])
    old_entries = package_entries(original[PACKAGE].parts()[0])
    private = set()
    details = {}
    limit = finish.PROFILES[tier][0] or 4096

    def inspect(tid: int, size: int) -> np.ndarray:
        parts = pack[tid, TEX].parts()
        info = V.check(parts)
        target = min(limit, size)
        require((info["dxgi"], info["width"], info["height"], info["mips"]) ==
                (98, target, target, target.bit_length()), f"Bad hull DDS {tier}/{tid:016x}")
        return np.asarray(finish.top(parts))

    for style, mat in LUCRE_MATS.items():
        raw = pack[mat, MAT].parts()[0]
        slots = dict(V.textures(raw))
        channels = (GLOW, GLOW_NORMAL) if style == HANGAR else (BASE_METAL, XY_AO_ROUGH, EMISSIVE)
        for channel in channels:
            tid = private_texture(f"{style}/{channel:08x}")
            require(slots[channel] == tid, "Shared or missing CIS channel")
            private.add((TEX, tid))
            px = inspect(tid, 1024 if style == HANGAR else 2048)
            if channel == BASE_METAL:
                require(58 <= px[..., 3].min() <= px[..., 3].max() <= 76, "CIS metal")
            if channel == XY_AO_ROUGH:
                require(125 <= px[..., 2].min() < 240 and
                        128 <= px[..., 3].min() <= px[..., 3].max() <= 168, "CIS relief")
            if channel == EMISSIVE:
                fraction = float(np.mean(np.any(px[..., :3] > 3, axis=2)))
                require(fraction < .05 and (fraction > 0) == (style != "cis_blue_stripe"),
                        "Unexpected CIS emissive coverage")
                details[style] = dict(viewportFraction=fraction)
        if style == HANGAR:
            require(struct.unpack_from("<f", raw, 1372)[0] == 6.5, "Hangar intensity")
        else:
            require(slots[OPACITY] == WHITE, "Opaque Lucrehulk mask changed")
    vista = {(kind, rid) for rid, kind in VISTA_DEPENDENCIES}
    require(len(private) == 11 and entries == sorted(set(old_entries) | private | vista),
            "Skybox package dependencies")
    for tid, size in ((DROP_NORMAL, 4096), (PROV_NORMAL, 2048)):
        px = inspect(tid, size)
        require(150 <= px[..., 2].min() < 246 and 134 <= px[..., 3].min() <= px[..., 3].max() <= 170,
                f"Roughness or AO {tid:x}")
    color = inspect(DROP_COLOR, 4096)
    vista_raw = pack[VISTA_MAT, MAT].parts()[0]
    expected = dict(V.textures(original[DROP_MAT, MAT].parts()[0]))
    expected.update({BASE_METAL: VISTA_BASE, EMISSIVE: VISTA_GLOW})
    require(dict(V.textures(vista_raw)) == expected and
            math.isclose(struct.unpack_from("<f", vista_raw, finish.vista_gain_offset(vista_raw))[0],
                         VISTA_GAIN, abs_tol=1e-7),
            "Vista shader or emission multiplier changed")
    vista_color = inspect(VISTA_BASE, 4096)
    require(np.array_equal(vista_color[..., :3], color[..., :3]) and
            18 <= vista_color[..., 3].min() <= vista_color[..., 3].max() <= 19, "Vista paint or metallic")
    glow = inspect(VISTA_GLOW, 2048)
    require(160 < np.median(glow[..., 1]) < 215, "Vista shadow fill")
    rgb = color[..., :3].astype(np.int16)
    red = rgb[..., 0] - np.maximum(rgb[..., 1], rgb[..., 2]) > 22
    p5 = float(np.percentile(rgb[~red].mean(axis=1), 5))
    require(p5 >= 168 and red.mean() >= .035 and 54 <= color[..., 3].min() <= color[..., 3].max() <= 72,
            "Drop hull albedo, trim or metallic")
    prov = inspect(PROV_COLOR, 4096)
    require(abs(prov[..., 3].mean() - 60) < 2, "Providence metallic")
    return dict(packageEntries=len(entries), privateTextures=sorted(f"{i:016x}" for _, i in private),
                vista=dict(material=f"{VISTA_MAT:016x}", maxMetallic=float(vista_color[..., 3].max())/255,
                           emissionGain=VISTA_GAIN, medianGreen=int(np.median(glow[..., 1]))),
                lucrehulk=details, dropGreyP5=round(p5, 2), redFraction=round(float(red.mean()), 5),
                dropMetallic=round(float(color[..., 3].mean()), 3),
                providenceMetallic=round(float(prov[..., 3].mean()), 3))


R53_VISUALS = "c22a46e31a3678e03d0f4032a96e1e25cd48f0076f34490a01e2eb721a1adc8c"
APPROVED_VISUALS = "54251975561d8f2fbe278fb230f77c63a88cc65694c9debe6e887e4fae23b56d"
VISTA_PROOF = "clones_r54_skybox_and_bridge_proof.png"
TIER_PROOF = "clones_r54_five_tiers.png"
APPROVED_PROOFS = {
    VISTA_PROOF: "a2b5aa094bc7884cf4fdbdd29c4eb7e9965086782c006299bbe3b922a44a9837",
    TIER_PROOF: "06a776886f8aaf319c8726fce10137052005e70c6626318aa489651d05361ec9",
    "lucrehulk_and_drop_hull_r53.png": "1a617b1012938a8e0b6530bcd2321662dc65b27f98631bb7091bd81291554cf9",
    "aat_wreck_fix_r53.png": "85a834cc8e883067e2d8786d430f489fb5b44b807ae5fef3736242d8e300e139",
}


def visual_digest(root: Path = OUT) -> str:
    """Pin the 45 approved companions independently of the mutable catalog."""
    return A.R.fingerprint({p.relative_to(root).as_posix(): digest(p)
                            for tier in PROFILES for n in (62, 63, 64)
                            for p in companions(root / "patches" / tier / stem(n))})


def r53_visual(n: int, tier: str) -> Archive:
    return V.archive(R53 / "patches" / tier / stem(n))


def check_delta(*archives: Archive) -> dict:
    """Inspect every physical resource, including overrides hidden by a later slot."""
    counts = Counter()
    for archive in archives:
        for (rid, kind), item in archive.items():
            if kind == UNIT:
                raw, _, gpu = item.parts()
                info = visual_audit.unit(raw, weapon=True)
                width = max(map(len, info["maps"]), default=0)
                require(not info["errors"] and width <= 60, f"Delta hierarchy or skin {rid:016x}")
                visual_audit.check_draws(raw, gpu)
                counts["units"] += 1
                counts["maxSkin"] = max(counts["maxSkin"], width)
            if kind != TEX:
                continue
            parts = item.parts()
            fmt = V.check(parts)["dxgi"]
            raw, stream, gpu = parts
            chain = stream or gpu
            counts["textures"] += 1
            if fmt == 98:
                modes = np.frombuffer(chain, "u1")[::16]
                counts["bc7Blocks"] += len(modes)
                counts["invalidBC7"] += int(np.count_nonzero(modes == 0))
            start = 0
            for w, h, n in V.levels(raw):
                counts["mips"] += 1
                if fmt not in (80, 83):  # BC4 and BC5 cannot encode RGB magenta.
                    image = dds.decode(chain[start:start+n], w, h, fmt)
                    rgba = np.asarray(image).view("<u4")
                    counts["magenta"] += int(np.count_nonzero(rgba & 0xffffff == 0xff00ff))
                start += n
            require(not counts["magenta"] and not counts["invalidBC7"], f"Bad delta texture {rid:016x}")
    return dict(counts)


def build_visuals(ctx: Inputs, *, rebuild: bool = False) -> dict:
    require(visual_digest(R53) == R53_VISUALS, "Approved r53 companions changed")
    manifest = json.loads(WRECK_MANIFEST.read_bytes())
    require(manifest["gameBuild"] == "25480438" and set(manifest["profiles"]) == set(PROFILES),
            "Wrong #97 AAT bundle")
    native = ctx.native.resource(TURRET, UNIT)
    for mid, slots in BRIDGE_SLOTS.items():
        actual = dict(V.textures(ctx.native.resource(mid, MAT)))
        require(slots.items() <= actual.items(), f"Ship hub texture binding changed {mid:016x}")
    levels = ra.Native()
    drop = r53_visual(62, "full")
    effects = vista_effects(levels, drop)
    if rebuild:
        with encoder() as proc:
            drop |= vista_finish(ctx, drop, proc) | bridge_textures(ctx, drop, proc) | effects
    report, turrets, maps, crew, checks, clearance = {}, {}, {}, {}, {}, {}
    for tier in PROFILES:
        wrecks = stage_wrecks(tier, manifest, rebuild=rebuild)
        old = turret_source(ctx, tier)
        cis = r53_visual(64, tier)
        vista = vista_unit(ctx.unit(VISTA, 34, tier))
        helmet = arc_helmet(ctx.unit(ARC, 34, tier))
        if rebuild:
            drop[VISTA, UNIT] = vista
            drop[ARC, UNIT] = helmet
            a = write_visual(patch(62, tier), drop, tier)
            package = extend_package(cis[PACKAGE].parts(), VISTA_DEPENDENCIES)
            b = write_visual(patch(64, tier), cis | {PACKAGE: package})
        else:
            a, b = V.archive(patch(62, tier)), V.archive(patch(64, tier))
        require(a[VISTA, UNIT].parts() == vista.parts() and a[ARC, UNIT].parts() == helmet.parts(),
                "Tier-specific unit mismatch")
        require(all(a[k].parts() == v.parts() for k, v in effects.items()), "Vista package or emitter drift")
        clearance[tier] = fleet.vista_clearance(a[VISTA, UNIT].parts(), levels,
                                                material=VISTA_MAT, scale=VISTA_SCALE)
        checks[tier] = check_delta(a, wrecks, b)
        require(b.keys() == cis.keys() and all(b[k].parts() == v.parts() for k, v in cis.items() if k != PACKAGE),
                "r53 CIS or AAT payload changed")
        for k, v in r53_visual(62, tier).items():
            require(a[k].parts() == v.parts(), "r53 close-drop texture changed")
        crew[tier] = check_crew(ctx, a, tier)
        require(wrecks.keys() & b.keys() == {(TURRET, UNIT), (DIFFUSE, TEX)} and
                AAT_KEYS <= b.keys(), "Unexpected #97 override")
        turrets[tier] = check_turret(b[TURRET, UNIT].parts(), old, native)
        maps[tier] = check_aat_maps(b)
        report[tier] = check_ships(a | b, tier, ctx.full)
        logging.info("Verified %s vista, bridge, crew, close-drop, CIS and AAT archives", tier)
    require(visual_digest(OUT) == APPROVED_VISUALS, "Approved visual triplets changed")
    return dict(tiers=report, turrets=turrets, aatMaps=maps, crew=crew, deltaChecks=checks, vistaClearance=clearance,
                bridgeTextures=sorted(f"{k:016x}" for k in BRIDGE_MAPS),
                sharedWrecks=dict(slot=63, resources=manifest["resources"],
                                  overriddenBy64=[f"{k:016x}" for k in (TURRET, DIFFUSE)]))


def check_catalog(doc: dict) -> dict:
    original = base_catalog()["pack"]
    pack = doc["pack"]
    entries = pack["files"]
    require(pack["version"] == VERSION and pack["gameBuild"] == "25480438" and
            pack["totalSize"] == sum(e["size"] for e in entries), "Catalog metadata")
    require(entries[:len(original["files"])] == original["files"] and
            len(entries) == len(original["files"]) + 48, "r52 entries changed")
    require({slot(e["name"]) for e in entries} == set(range(65)), "Missing authored slot")
    require(all(not e["url"] or e["url"].startswith(
        "https://github.com/owendavidgoode/clonedivers/releases/download/pack-") for e in entries),
        "Unexpected catalog host or repository")
    counts = Counter()
    candidate_hash = cache(digest)

    @cache
    def vista_stack(tier: str, droids: bool) -> int:
        # The selected triplet hashes below pin these bytes even when the launcher
        # renumbers the slots. The later CIS package must retain all six dependencies.
        always = V.archive(patch(62, tier))
        packages = {key for key in always if key[1] == sky.PACKAGE_T}
        require(len(packages) == 8 and PACKAGE in packages, "Missing always-on vista package")
        optional = V.archive(patch(63, tier)) | V.archive(patch(64, tier)) if droids else {}
        require(always.keys() & optional.keys() == ({PACKAGE} if droids else set()), "Vista override")
        active = always | optional
        raw = active[VISTA_MAT, MAT].parts()[0]
        require(dict(V.textures(raw)) == VISTA_MAPS and
                active[fleet.VISTA_EMITTER].parts()[0][864:888] == fleet.VISTA_LINK + struct.pack("<Q", VISTA_MAT),
                "Wrong selected vista material")
        required = {(kind, rid) for rid, kind in VISTA_DEPENDENCIES | {(VISTA, UNIT)}}
        for key in packages:
            require(required <= set(package_entries(active[key].parts()[0])), f"Incomplete vista package {key[0]:016x}")
        return len(packages)

    checked = 0
    for profile, mode, options in A.enumerate_180_selectors(False):
        active = A.selection_entries(pack, profile, mode, options)
        counts[len(active)//3] += 1
        require(sorted(e["name"] for e in active) ==
                sorted(stem(i) + s for i in range(len(active)//3) for s in P.SUFFIXES),
                f"Noncontiguous effective stack {profile}/{mode}/{options}")
        inherited = A.selection_entries(original, profile, mode, options)
        require(active[:len(inherited)] == inherited, "Inherited effective slots changed")
        new = active[len(inherited):]
        wanted = [61, 62] + ([63, 64] if "droids" in options else [])
        require(len(new) == len(wanted)*3, "Incorrect delta selection")
        for i, number in enumerate(wanted):
            folder = "audio" if number == 61 else profile
            for j, path in enumerate(companions(patch(number, folder))):
                e = new[3*i+j]
                require(e["sha256"] == candidate_hash(path) and e["size"] == path.stat().st_size
                        and e["url"] == (URL + e["sha256"] if e["size"] else ""),
                        f"Selected wrong triplet {profile}/{mode}/{options}")
        checked += vista_stack(profile, "droids" in options)
    require(sum(counts.values()) == 180 and checked == 180 * 8, "Missing selectors")
    return dict(authoredSlots=65, missingSlots=0, selectors=180, vistaPackagesChecked=checked,
                effectiveSlotCounts={str(k): v for k, v in sorted(counts.items())})


def make_catalog() -> tuple[dict, dict]:
    doc = base_catalog()
    pack = doc["pack"]
    pack.update(version=VERSION, statusNotes="Clonedivers 2.5.5 pack for HellForge build 25480438 across all 5 texture profiles.",
                notes="Updated overhead Venator lighting, Republic Fleet Command displays, deck markings and "
                      "clone helmets. Includes updated weapon audio, capital ship plating, AAT wrecks and roster options.")
    folder = BLOBS
    folder.mkdir(parents=True, exist_ok=True)
    new = []
    expected_blobs = set()
    for number in (61, 62, 63, 64):
        for tier in (("audio",) if number == 61 else PROFILES):
            for path in companions(patch(number, tier)):
                info = file_info(path)
                h = info["sha256"]
                blob = folder / h
                if info["size"] or number == 63:  # #97 also ships its empty Full stream by hash.
                    expected_blobs.add(h)
                    if not blob.exists():
                        shutil.copyfile(path, blob)
                    require(digest(blob) == h, f"Bad blob {h}")
                entry = dict(info, modes=MODES, url=URL+h if info["size"] else "")
                if number != 61:
                    entry["textureProfiles"] = [tier]
                if number in (63, 64):
                    entry["option"] = "droids"
                new.append(entry)
    pack["files"].extend(new)
    pack["totalSize"] = sum(e["size"] for e in pack["files"])
    selectors = check_catalog(doc)
    save(CATALOG, doc)
    for blob in folder.iterdir():
        if blob.name not in expected_blobs:
            require(blob.is_file() and re.fullmatch("[0-9a-f]{64}", blob.name)
                    and digest(blob) == blob.name, f"Unexpected file in blob store {blob}")
            blob.unlink()
    require({p.name for p in folder.iterdir()} == expected_blobs, "Delta blob set mismatch")
    return selectors, dict(files=new, sha256=digest(CATALOG), size=pack["totalSize"])


# Offline proof sheets. Use the repo's depth rasterizer with the reflected shader
# slots, tangent normals and a metallic/roughness GGX lighting pass.
def proof_surfaces(pack: Archive, uid: int) -> list[mesh.Surface]:
    parts = pack[uid, UNIT].parts()
    if uid in (TURRET, HULL, DETACHED):
        return mesh.surfaces(parts, strict=uid in (TURRET, DETACHED))
    if uid == DESTROYED:
        # Four shadow LODs precede the destroyed chassis's first visible mesh.
        return mesh.surfaces(parts, lod=4)
    raw = parts[0]
    draws = ra.draws(raw)
    if uid in (EXTERIOR, VISTA):
        # The generic LOD filter omits the 141-flagged hull and returns a 12-face proxy.
        draws = [max((d for d in draws if d[2] in (DROP_MAT, VISTA_MAT)), key=lambda d: u(raw, d[1]+16))]
    else:
        draws = [d for d in draws if u(raw, d[0]+36) == 137]
    return [mesh.load_group(parts, *draw) for draw in draws]


def material_pixels(pack: Archive, mat: int, uv: np.ndarray, footprint: np.ndarray) -> tuple:
    raw = pack[mat, MAT].parts()[0]
    slots = dict(V.textures(raw))

    def sample(channel: int) -> np.ndarray:
        header, stream, gpu = pack[slots[channel], TEX].parts()
        levels = V.levels(header)
        w = levels[0][0]
        lod = np.floor(np.log2(np.maximum(1., footprint*w))).clip(0, len(levels)-1).astype(int)
        result = np.zeros((len(uv), 4), dtype=np.float32)
        for level in np.unique(lod):
            mask = lod == level
            width, height, n = levels[level]
            start = sum(t[2] for t in levels[:level])
            data = (stream or gpu)[start:start+n]
            pixels = np.asarray(dds.decode(data, width, height, u(header, 320)))
            pos = uv[mask] * [width, height] - .5
            x, y = np.floor(pos).astype(int).T
            fx, fy = (pos - np.floor(pos)).astype("f4").T
            for i, dx in enumerate((1-fx, fx)):
                for j, dy in enumerate((1-fy, fy)):
                    result[mask] += pixels[(y+j) % height, (x+i) % width] * (dx*dy)[:, None]
        return result / 255.

    if BASE_METAL in slots:
        paint, relief_map, glow = sample(BASE_METAL), sample(XY_AO_ROUGH), sample(EMISSIVE)
        gain = struct.unpack_from("<f", raw, finish.vista_gain_offset(raw) if mat == VISTA_MAT else 476)[0]
        return (paint[:, :3], relief_map[:, :2], paint[:, 3], relief_map[:, 3],
                relief_map[:, 2], glow[:, :3]**2.2 * gain)
    if V.MASK in slots:
        orm = sample(V.MASK)
        return (sample(V.DIFFUSE)[:, :3], sample(V.NORMAL)[:, :2],
                orm[:, 0], orm[:, 1], orm[:, 2], np.zeros((len(uv), 3)))
    require(len(raw) == 1408, f"Unknown proof material {mat:x}")
    base, normal = sample(GLOW)[:, :3], sample(GLOW_NORMAL)[:, :2]
    color = np.frombuffer(raw, "<f4", 3, 1324)
    tint = np.frombuffer(raw, "<f4", 3, 1344)
    intensity, rough, metal = (struct.unpack_from("<f", raw, off)[0] for off in (1372, 1336, 1388))
    return (base*tint, normal, np.full(len(uv), metal), np.full(len(uv), rough), np.ones(len(uv)),
            base**2.2 * intensity * color)


def shade(n: np.ndarray, paint: np.ndarray, metal: np.ndarray, rough: np.ndarray,
          ao: np.ndarray, emission: np.ndarray, *, acid: bool = False) -> np.ndarray:
    base = np.clip(paint, 0, 1)**2.2
    metallic = metal[:, None]
    f0 = .04*(1-metallic) + base*metallic
    diffuse = base*(1-metallic)
    a2 = rough[:, None].clip(.14, 1)**4
    nv = np.clip(n[:, 2:3], .02, 1.)
    # Same light for both ships/revisions. No ambient or reflection probe
    # for the acid scene, just a grazing key and the compiled emission maps.
    if acid:
        light = np.zeros_like(diffuse)
        lights = (((-.55, .95, .45), (.94, 1.48, 1.60)),)
    else:
        light = (.22*diffuse + .065*f0) * ao[:, None]
        lights = (((-.45, .75, .61), (3.8, 3.64, 3.25)),
                  ((.72, -.36, .45), (1.02, 1.36, 1.87)),
                  ((.33, .57, -.64), (2.48, 3.12, 4.0)))
    for direction, color in lights:
        ray = mesh.normalize(np.asarray(direction))
        half = mesh.normalize(ray + [0, 0, 1])
        nl = np.clip(n @ ray, 0, 1)[:, None]
        nh = np.clip(n @ half, 0, 1)[:, None]
        fresnel = f0 + (1-f0)*(1-half[2])**5
        distribution = a2 / (math.pi*((a2-1)*nh**2 + 1)**2)
        visibility = .5 / np.maximum(nl*np.sqrt(nv**2*(1-a2)+a2) + nv*np.sqrt(nl**2*(1-a2)+a2), 1e-6)
        specular = distribution * visibility * fresnel
        light += ((1-fresnel)*diffuse/math.pi + specular)*nl*color*(.45+.55*ao[:, None])
    light = np.maximum(0., light + emission)
    return np.clip((light / (1 + .52*light))**(1/2.2)*255, 0, 255).astype("u1")


def pbr(pack: Archive, uid: int, size: tuple[int, int], pose: tuple[float, float],
        *, zoom: float = 1., focus: tuple[float, float] = (.5, .5), aa: int = 2,
        acid: bool = False) -> Image.Image:
    parts = proof_surfaces(pack, uid)
    width, height = (v*aa for v in size)
    yaw, pitch = map(math.radians, pose)
    forward = np.array([math.sin(yaw)*math.cos(pitch), math.cos(yaw)*math.cos(pitch), math.sin(pitch)])
    side = np.array([-math.cos(yaw), math.sin(yaw), 0])
    basis = np.column_stack([side, np.cross(forward, side), forward])
    points = np.concatenate([s.xyz for s in parts]) @ basis
    normals = np.concatenate([s.normal for s in parts]) @ basis
    uv = np.concatenate([s.uv[:, 0] for s in parts]).astype(float)
    offsets = np.cumsum([0] + [len(s.xyz) for s in parts])
    faces = np.concatenate([s.faces + off for s, off in zip(parts, offsets)])
    mats = np.repeat(np.array([s.material for s in parts], dtype=np.uint64), [len(s.faces) for s in parts])
    points[:, 1] *= -1
    span = np.ptp(points[:, :2], axis=0)
    points[:, :2] -= points[:, :2].min(axis=0) + span*focus
    points[:, :2] *= min([width, height]/span)*.935*zoom
    points[:, :2] += [width/2, height/2]
    keep, ids, weights = render.raster(points, faces, width, height)
    require(len(ids) > 0, "Empty proof render")
    # Derive the UV frame per triangle, retaining mirrored UV islands.
    pos = points[faces]
    pos[..., 1] *= -1
    e1, e2 = pos[:, 1] - pos[:, 0], pos[:, 2] - pos[:, 0]
    depth_scale = min([width, height]/span)*.935*zoom
    e1[:, 2] *= depth_scale
    e2[:, 2] *= depth_scale
    st = uv[faces]
    d1, d2 = st[:, 1] - st[:, 0], st[:, 2] - st[:, 0]
    det = d1[:, 0]*d2[:, 1] - d1[:, 1]*d2[:, 0]
    sign = np.sign(det)[:, None]
    tangent = mesh.normalize((e1*d2[:, 1:2] - e2*d1[:, 1:2])*sign)
    bitangent = mesh.normalize((e2*d1[:, :1] - e1*d2[:, :1])*sign)
    area = abs(e1[:, 0]*e2[:, 1] - e1[:, 1]*e2[:, 0])
    footprint = np.sqrt(abs(det)/np.maximum(area, 1e-8))
    canvas = np.zeros((height*width, 4), "u1")
    indices = np.flatnonzero(keep)
    for mat in np.unique(mats[ids]):
        mask = mats[ids] == mat
        face_ids = ids[mask]
        tri = faces[face_ids]
        bary = weights[mask]
        n = mesh.normalize(np.einsum("ij,ijk->ik", bary, normals[tri]))
        n[n[:, 2] < 0] *= -1
        coord = np.einsum("ij,ijk->ik", bary, uv[tri])
        color, normal, metal, rough, ao, glow = material_pixels(pack, int(mat), coord, footprint[face_ids])
        xy = normal*2 - 1
        t = tangent[face_ids]
        t = mesh.normalize(t - n*np.sum(n*t, axis=1, keepdims=True))
        b = np.cross(n, t)
        b *= np.sign(np.sum(b*bitangent[face_ids], axis=1, keepdims=True))
        z = np.sqrt(np.clip(1 - np.sum(xy*xy, axis=1, keepdims=True), .001, 1))
        n = mesh.normalize(z*n + xy[:, :1]*t + xy[:, 1:]*b)
        canvas[indices[mask], :3] = shade(n, color, metal, rough, ao, glow, acid=acid)
        canvas[indices[mask], 3] = 255
    image = Image.fromarray(canvas.reshape(height, width, 4))
    return image.resize(size, Image.Resampling.LANCZOS)


@contextmanager
def decoder_directory() -> Iterator[str]:
    """Use the workspace's inherited ACL. Python 3.13 mkdtemp uses owner-only mode."""
    import uuid
    path = BLOBS / f"vgmstream-{uuid.uuid4().hex}"
    path.mkdir()
    try:
        yield str(path)
    finally:
        for f in path.iterdir():
            if f.name.endswith((".wem", ".wem.wav")) or f.name == "peaks.json":
                f.unlink()
        path.rmdir()


def verify_wwise(ctx: Inputs) -> dict:
    from types import SimpleNamespace
    from unittest.mock import patch as override

    # Only substitute the temporary-directory provider. The repo verifier, decoder,
    # thresholds, hash comparisons and selector enumeration run unchanged.
    with decoder_directory() as work, override.object(
            B.rebase, "tempfile", SimpleNamespace(TemporaryDirectory=decoder_directory)):
        result = A.verify_catalog(CATALOG, [BLOBS, CACHE, *ROOTS], ctx.native, Path(work) / "peaks.json")
    result.pop("elapsedSeconds")
    save(OUT / "wwise_verification.json", result)
    require(result["passed"] and len(result["selectionHashes"]) == result["selectorTierCombinationsChecked"] == 180
            and result["uniqueAudioStacksAudited"] == 30
            and len(result["aggregateIssueCounts"]) == 10 and not any(result["aggregateIssueCounts"].values()),
            f"Wwise audit failed {result['aggregateIssueCounts']}, see wwise_verification.json")
    return {k: v for k, v in result.items() if k not in ("stackReports", "selectionHashes")}


INK = (228, 235, 241)
MUTED = (152, 171, 189)
GOLD = (244, 180, 92)
ICE = (120, 209, 236)


def label(sheet: Image.Image, xy: tuple, text: str, size: int = 20, color: tuple | int = INK,
          *, font: str = "seguisb", anchor: str = "la") -> None:
    require(text.isascii() and "?" not in text, "Unexpected proof caption glyph")
    face = ImageFont.truetype(f"C:/Windows/Fonts/{font}.ttf", size)
    ImageDraw.Draw(sheet).text(xy, text, fill=color, font=face, anchor=anchor)


def proof_header(title: str, number: str) -> Image.Image:
    sheet = Image.new("RGB", (1920, 1080), (8, 14, 22))
    draw = ImageDraw.Draw(sheet)
    draw.rectangle((44, 32, 50, 85), GOLD)
    label(sheet, (68, 25), title, 43)
    label(sheet, (1876, 28), f"CLONEDIVERS    /    {number}    /    {VERSION}", 22, ICE,
          font="consolab", anchor="ra")
    label(sheet, (1876, 58), "Build 25480438    /    Full tier    /    Offline PBR render", 19, MUTED, anchor="ra")
    draw.line((44, 105, 1876, 105), (52, 70, 88))
    return sheet


def panel(sheet: Image.Image, rect: tuple, pack: Archive, uid: int, pose: tuple, **kwargs) -> None:
    x, y, w, h = rect
    obj = pbr(pack, uid, (w, h), pose, **kwargs)
    iy, ix = np.ogrid[:h, :w]
    g = np.clip(1.05 - ((ix/w-.48)**2 + (iy/h-.45)**2)*1.9, 0, 1)
    background = Image.fromarray((np.array([10, 18, 27]) + g[..., None]*[17, 24, 32]).astype("u1"))
    background.paste(obj, (0, 0), obj)
    sheet.paste(background, (x, y))


def ship_sheet(previous: Archive, current: Archive) -> Image.Image:
    sheet = proof_header("Capital ship plating", "01")
    for x, uid, title, view, focus, zoom in (
            (44, EXTERIOR, "Venator   /   Close drop", (60, 27), (.485, .62), 3.15),
            (972, LUCREHULK, "Lucrehulk   /   Inner ring", (25, 24), (.51, .91), 7.9)):
        label(sheet, (x, 118), title, 27)
        label(sheet, (x+904, 127), f"UNIT  {uid:016X}", 18, MUTED, font="consola", anchor="ra")
        panel(sheet, (x, 170, 904, 436), current, uid, view)
        for i, (pack, name) in enumerate(((previous, "R52"), (current, "R54"))):
            left = x + i*458
            panel(sheet, (left, 620, 446, 302), pack, uid, view, focus=focus, zoom=zoom)
            ImageDraw.Draw(sheet).rectangle((left, 620, left+66, 655), (11, 22, 32))
            label(sheet, (left+13, 627), name, 21, ICE if i else MUTED, font="consolab")
    label(sheet, (44, 942), "Satin durasteel with retained crimson trim", 24, GOLD)
    label(sheet, (972, 942), "Staggered armor, lit viewports and bay guides", 24, GOLD)
    label(sheet, (44, 981), "4K BC7   /   Metallic 0.24   /   Panel seams in the occlusion channel", 19, MUTED)
    label(sheet, (972, 981), "2K BC7 plating   /   1K hangar maps   /   Emissive intensity 6.5", 19, MUTED)
    label(sheet, (44, 1034), "Matched cameras and lights   /   Compiled UNIT geometry and decoded texture mips", 17,
          MUTED, font="consola")
    return sheet


def aat_sheet(current: Archive) -> Image.Image:
    sheet = proof_header("AAT turret, hull and wrecks", "02")
    label(sheet, (742, 30), f"35-node turret   /   UNIT  {TURRET:016X}", 18, MUTED, font="consola")
    label(sheet, (742, 60), f"Live hull        /   UNIT  {HULL:016X}", 18, MUTED, font="consola")
    for col, (name, turret, chassis) in enumerate((
            ("Top", (90, 87), (90, 87)), ("Side", (87, 9), (83, 6)),
            ("Underside", (91, -62), (90, -68)))):
        x = 44 + col*616
        label(sheet, (x, 114), name, 26)
        panel(sheet, (x, 156, 600, 199), current, TURRET, turret)
        panel(sheet, (x, 367, 600, 300), current, HULL, chassis)
    for x, title, uid, pose in ((44, "Detached turret", DETACHED, (64, 29)),
                                (660, "Destroyed chassis", DESTROYED, (135, 28))):
        label(sheet, (x, 683), title, 24, GOLD)
        label(sheet, (x, 1037), f"UNIT  {uid:016X}   /   {len(mesh.graph(current[uid, UNIT].parts()[0])[0])} nodes",
              17, MUTED, font="consola")
        panel(sheet, (x, 727, 600, 294), current, uid, pose)
    label(sheet, (1276, 683), "4K surface maps", 24, GOLD)
    label(sheet, (1876, 688), "BC7 color and ORM   /   BC5 normals", 18, MUTED, anchor="ra")
    for i, (tid, name) in enumerate(((DIFFUSE, "Sand paint"), (ORM, "Metal / roughness / AO"),
                                     (NORMAL, "Normal XY"))):
        top = finish.top(V.cap(current[tid, TEX].parts(), 1024))
        crop = top.crop((370, 477, 970, 547)).convert("RGB")
        if tid == NORMAL:
            crop = Image.merge("RGB", (crop.getchannel(0), crop.getchannel(1), Image.new("L", crop.size, 255)))
        y = 727 + i*102
        sheet.paste(crop, (1276, y))
        ImageDraw.Draw(sheet).line((1276, y+35, 1875, y+35), ICE)
        label(sheet, (1276, y+71), name, 17, MUTED)
    label(sheet, (1276, 1035), "Mirror seam at V = 0.5", 18, ICE)
    return sheet


def hull_luma(image: Image.Image) -> np.ndarray:
    pixels = np.asarray(image)
    return pixels[pixels[..., 3] >= 254, :3] @ [.2126, .7152, .0722]


def deck_preview(pack: Archive) -> Image.Image:
    """Show the decoded cutout on steel, with the original atlas row order."""
    raw, stream, gpu = pack[DECK_MASK, TEX].parts()
    w, h, n = V.levels(raw)[0]
    coverage = Image.frombytes("L", (w, h), (stream or gpu)[:n], "bcn", 4)
    paint = finish.top(pack[DECK, TEX].parts()).convert("RGB")
    plate = Image.new("RGB", (w, h), (47, 56, 65))
    plate.paste(paint, mask=coverage)
    return plate


def officer_surface(native: A.NativeAudioBaseline) -> mesh.Surface:
    """Read the officer's native external GeometryGroup for the offline portrait."""
    unit = bytearray(native.resource(OFFICER_BODY, UNIT))
    provider = struct.unpack_from("<Q", unit, 16)[0]
    kind = 0xC4F0F4BE7FB0C8D6
    group = native.resource(provider, kind)
    owners = [struct.unpack_from("<Q", group, 24+16*i)[0] for i in range(u(group, 8))]
    root = u(group, 16+16*len(owners)+4*owners.index(OFFICER_BODY))
    count = u(group, root)
    # Join the full-detail descriptor to its external layout by mesh name.
    names = [u(group, root+4+4*i) for i in range(count)]
    body = 0x4C3A8F75
    at = root + u(group, root+4+4*(count+names.index(body)))
    layout = ra.table(group, 12)[u(group, at)]
    draw = at + u(group, at+44)
    slot = u(group, at+u(group, at+28)+4*u(group, draw))
    require(u(group, at+40) == 1 and ra.bindings(unit)[slot] == OFFICER_MAT, "Officer body draw")
    meshes = ra.table(unit, 100)
    mesh_id, = [m for i, m in enumerate(meshes) if u(unit, u(unit, 100)+4+4*(len(meshes)+i)) == body]
    # Adapt the in-memory view to load_group. No UNIT or native geometry is written.
    struct.pack_into("<I", unit, 92, len(unit))
    struct.pack_into("<I", unit, mesh_id+60, 0)
    unit += struct.pack("<II", 1, 8) + group[layout:layout+448]
    offset = len(unit)
    unit += group[draw:draw+24]
    parts = bytes(unit), b"", native.resource(provider, kind, 2)
    surface = mesh.load_group(parts, mesh_id, offset, OFFICER_MAT)
    require(np.max(abs(surface.weights.sum(axis=1)-1)) < .002 and
            len(np.unique(surface.joints[surface.weights > 0])) <= 60 and
            surface.xyz[:, 2].max() < 1.66, "Officer skin or unexpected head geometry")
    return surface


def skybox_bridge_sheet(old: Archive, pack: Archive, native: A.NativeAudioBaseline) -> Image.Image:
    sheet = Image.new("RGB", (1920, 1380), (9, 16, 25))
    draw = ImageDraw.Draw(sheet)
    label(sheet, (44, 24), "Venator lighting and Republic bridge", 44)
    label(sheet, (1876, 29), f"CLONEDIVERS   /   {VERSION}   /   25480438", 23,
          ICE, font="consolab", anchor="ra")
    label(sheet, (1876, 63), "Full tier    /    Offline render from compiled assets", 19, MUTED, anchor="ra")
    draw.line((44, 107, 1876, 107), (52, 70, 88))
    y, x = np.ogrid[:360, :904]
    halo = np.exp(-((x-225)/565)**2 - ((y-325)/258)**2)
    clouds = np.sin((x-1.7*y)/80 + .6*np.cos(y/40)) * 3
    sky_color = [9, 29, 32] + halo[..., None]*[22, 62, 45] + clouds[..., None]
    sky_panel = Image.fromarray(sky_color.astype("u1"))
    for x0, revision, files in ((44, "r53", old), (972, "r54", pack)):
        slot = sky_panel.copy()
        republic = pbr(files, VISTA, (440, 332), (35, -49), acid=True)
        cis = pbr(files, LUCREHULK, (436, 314), (-53, -31), acid=True)
        slot.paste(republic, (8, 10), republic)
        slot.paste(cis, (453, 25), cis)
        sheet.paste(slot, (x0, 173))
        label(sheet, (x0, 124), revision + "    /    Acid sky    +    zero ambient", 26,
              GOLD if files is old else ICE)
        median = np.median(hull_luma(republic))
        label(sheet, (x0+904, 130), f"Venator median luma    {median:.0f} / 255", 20,
              MUTED, anchor="ra")
    label(sheet, (44, 548), "Venator at left, CIS Lucrehulk at right. Matched light and framing for comparison. "
          "The r54 Venator is half the original length in the sky. Luma excludes the sky.", 20, MUTED)

    for x0, revision, files in ((44, "r53", old), (508, "r54", pack)):
        label(sheet, (x0, 604), revision + "    /    Daylight", 24, ICE)
        panel(sheet, (x0, 648, 440, 268), files, VISTA, (125, 45))
    label(sheet, (972, 604), "Officer and crew    /    Helmet fit in bind pose", 24, ICE)
    body = officer_surface(native)
    portraits = pack | {(OFFICER_MAT, MAT): P.Generated((native.resource(OFFICER_MAT, MAT), b"", b""))}
    for index, uid in enumerate(CREW):
        parts = pack[uid, UNIT].parts()
        surfaces = [mesh.load_group(parts, *d) for d in ra.draws(parts[0])]
        tile = render.render([body, *surfaces], portraits, (592, 536), (0, 0, 1.60), .80,
                             yaw=(32, 0, -32)[index])[0]
        sheet.paste(tile.resize((296, 268), Image.Resampling.LANCZOS), (972+index*304, 648))

    label(sheet, (44, 945), "Bridge terminal    /    Wall display", 24, ICE)
    screen = finish.top(pack[SCREEN, TEX].parts())
    sheet.paste(screen.crop((0, 0, 2048, 682)).resize((1008, 336), Image.Resampling.LANCZOS), (44, 990))
    label(sheet, (1076, 945), "Deck stencils    /    Color and opacity", 24, ICE)
    floor = deck_preview(pack)
    for i, row in enumerate((320, 448, 576, 832)):
        width = 512 if row == 576 else 1024
        tile = floor.crop((0, row, width, row+128))
        tile = tile.resize((width*5//8, 80), Image.Resampling.LANCZOS)
        draw.rectangle((1076, 990+85*i, 1875, 1069+85*i), (47, 56, 65))
        sheet.paste(tile, (1476-tile.width//2, 990+85*i))
    return sheet


def tier_sheet(ctx: Inputs) -> Image.Image:
    """Render both independent Venator buffers and each shipped mip chain."""
    page = Image.new("RGB", (2080, 1648), (9, 16, 25))
    draw = ImageDraw.Draw(page)
    label(page, (42, 26), "Overhead ships and bridge finishes at five resolutions", 43)
    label(page, (2038, 30), f"CLONEDIVERS   /   {VERSION}", 23, ICE, font="consolab", anchor="ra")
    label(page, (42, 88), "Compiled hulls and bridge textures at matched exposure. "
          "The first two ship views use zero ambient light.", 22, MUTED)
    for x, title in ((42, "Profile"), (206, "Venator"), (468, "Lucrehulk"), (730, "Daylight"),
                     (992, "Fleet Command"), (1545, "Deck markings"), (1828, "Officer fit")):
        label(page, (x, 151), title, 22, ICE)
    body = officer_surface(ctx.native)
    suit = P.Generated((ctx.native.resource(OFFICER_MAT, MAT), b"", b""))
    for i, tier in enumerate(PROFILES):
        pack = ctx.full | V.archive(patch(62, tier)) | V.archive(patch(64, tier))
        y = 213 + 218 * i
        draw.line((42, y-18, 2038, y-18), (52, 70, 88))
        label(page, (42, y+40), ("Full", "Lighter", "1024", "512", "256")[i], 28, GOLD)
        hull = pbr(pack, VISTA, (251, 182), (35, -49), acid=True)
        label(page, (42, y+90), f"Luma  {np.median(hull_luma(hull)):.0f}", 19, MUTED)
        for x, view in ((206, hull), (468, pbr(pack, LUCREHULK, (251, 182), (-53, -31), acid=True))):
            draw.rectangle((x, y, x+250, y+181), (16, 52, 50))
            page.paste(view, (x, y), view)
        panel(page, (730, y, 251, 182), pack, VISTA, (125, 45))
        wall = finish.top(pack[SCREEN, TEX].parts()).convert("RGB")
        page.paste(wall.crop((0, 0, wall.width, wall.height//3)).resize((540, 182), Image.Resampling.LANCZOS),
                   (992, y))
        deck = deck_preview(pack)
        for j, top in enumerate((320, 448, 576, 832)):
            width = 512 if top == 576 else 1024
            tile = deck.crop(tuple(v * deck.width // 1024 for v in (0, top, width, top+128)))
            tile = tile.resize((width*270//1024, 41), Image.Resampling.LANCZOS)
            draw.rectangle((1545, y+46*j, 1814, y+46*j+40), (47, 56, 65))
            page.paste(tile, (1680-tile.width//2, y+46*j))
        parts = pack[tuple(CREW)[i % len(CREW)], UNIT].parts()
        helmet = [mesh.load_group(parts, *d) for d in ra.draws(parts[0])]
        portrait = render.render([body, *helmet], pack | {(OFFICER_MAT, MAT): suit}, (420, 364),
                                 (0, 0, 1.60), .8, yaw=(-23, 15, 0, -12, 20)[i])[0]
        page.paste(portrait.resize((210, 182), Image.Resampling.LANCZOS), (1828, y))
    draw.line((42, 1285, 2038, 1285), (52, 70, 88))
    full = V.archive(patch(62, "full"))
    for x, title, tid, box, width in (
            (42, "Terminal selection", SCREEN, (0, 683, 2048, 1365), 619),
            (678, "Lower console", SCREEN, (0, 1365, 2048, 2048), 619),
            (1315, "Bulkhead emblem", BADGE, (0, 237, 450, 687), 206),
            (1550, "Banner", BANNER, (263, 694, 515, 946), 206),
            (1785, "Uniform", UNIFORM, (249, 1582, 501, 1834), 206)):
        label(page, (x, 1309), title, 22, ICE)
        source = finish.top(full[tid, TEX].parts()).crop(box)
        if tid == BADGE:
            tile = Image.new("RGB", source.size, (34, 40, 48))
            tile.paste(source, mask=source.getchannel("A"))
        else:
            tile = source.convert("RGB")
        page.paste(tile.resize((width, 206), Image.Resampling.LANCZOS), (x, 1358))
    label(page, (42, 1589), "Offline render from build 25480438. Luma is the median of opaque hull pixels "
          "on a 0 to 255 scale. Officer helmets are shown in bind pose.", 19, MUTED)
    return page


def proofs(ctx: Inputs, *, rebuild: bool = False) -> dict:
    directory = OUT / "proofs"
    if rebuild:
        directory.mkdir(parents=True, exist_ok=True)
        old = ctx.full | r53_visual(62, "full") | r53_visual(64, "full")
        pack = ctx.full | V.archive(patch(62, "full")) | V.archive(patch(63, "full")) | V.archive(patch(64, "full"))
        ship_sheet(ctx.full, pack).save(directory / "lucrehulk_and_drop_hull_r53.png", "PNG")
        aat_sheet(pack).save(directory / "aat_wreck_fix_r53.png", "PNG")
        skybox_bridge_sheet(old, pack, ctx.native).save(directory / VISTA_PROOF, "PNG")
        tier_sheet(ctx).save(directory / TIER_PROOF, "PNG")
    hashes = {}
    for name, approved in APPROVED_PROOFS.items():
        path = directory / name
        with Image.open(path) as image:
            expected = {VISTA_PROOF: (1920, 1380), TIER_PROOF: (2080, 1648)}.get(name, (1920, 1080))
            require(image.format == "PNG" and image.size == expected, "Proof format or dimensions changed")
            image.verify()
        hashes[name] = digest(path)
        require(hashes[name] == approved, f"Approved proof changed {name}")
    return hashes


def build(*, rebuild_visuals: bool = False) -> dict:
    logging.info("Opening pinned r53 resources and verifying the approved Wwise triplet")
    audio = reuse_verified_audio()
    ctx = Inputs()
    visuals = build_visuals(ctx, rebuild=rebuild_visuals)
    pictures = proofs(ctx, rebuild=rebuild_visuals)
    BLOBS.mkdir(parents=True, exist_ok=True)
    selectors, catalog = make_catalog()
    logging.info("Checking Wwise routes and preflight across all 180 selections")
    wwise = verify_wwise(ctx)
    passed = audio["weapons"]["passed"] and wwise["passed"]
    result = dict(version=VERSION, gameBuild="25480438", modes=MODES, profiles=PROFILES,
                  passed=passed, status="PASSED" if passed else "BLOCKED",
                  evidence="static checks only", sourceCatalogSha256=digest(BASE),
                  voiceAuditSha256=digest(AUDIT), nativeIndexSha256=digest(INDEX),
                  catalog=catalog, selectors=selectors, audio=audio, audioReusedFrom="2026.12.20-r53", visuals=visuals,
                  proofs=pictures, wwise=wwise, weaponReportSha256=digest(OUT / "p1_3_weapon_audio_sanity.json"),
                  sharedManifestSha256=digest(WRECK_MANIFEST))
    save(OUT / "build_report.json", result)
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rebuild-visuals", action="store_true",
                        help="Re-encode visual triplets and render proofs even if staged. Audio is always pinned.")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO,
                        format="%(asctime)s %(levelname)s %(message)s")
    try:
        result = build(rebuild_visuals=args.rebuild_visuals or not patch(62, "full").exists())
    except KeyboardInterrupt:
        return 130
    except OSError as exc:
        logging.error("Blocked at %s", exc)
        return 1
    logging.info("%s %s %s", result["status"], CATALOG, result["catalog"]["sha256"])
    if not result["passed"]:
        logging.error("Full-clip weapon RMS exceptions %s", result["audio"]["weapons"]["fullClipExceptions"])
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
