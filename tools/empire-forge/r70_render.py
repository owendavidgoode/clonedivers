"""Offline orthographic depth rasterizer for inspected UNIT buffers. No game or GPU."""
from __future__ import annotations

from functools import lru_cache
import importlib
import math

import numpy as np
from PIL import Image

from r70_assets import Archive, MAT, TEX, V
from r70_mesh import Surface, normalize

dds = importlib.import_module("build-empire-visuals-v25")


@lru_cache(maxsize=28)
def texture(parts: tuple, level: int) -> np.ndarray:
    raw, stream, gpu = parts
    levels = V.levels(raw)
    w, h, length = levels[level]
    start = sum(t[2] for t in levels[:level])
    return np.array(dds.decode((stream or gpu)[start:start + length], w, h, V.u(raw, 320)))[:, :, :3]


def sample(resources: Archive, mat: int, uv: np.ndarray, slot: int = V.DIFFUSE,
           limit: int = 1024) -> np.ndarray:
    if (mat, MAT) in resources:
        src = resources[mat, MAT].parts()[0]
        channels = dict(V.textures(src))
        key = channels.get(slot, channels.get(0xe67ac0c7 if slot == V.DIFFUSE else 0x4c567810))
        if (key, TEX) in resources:
            parts = resources[key, TEX].parts()
            levels = V.levels(parts[0])
            level = next((i for i, (w, h, _) in enumerate(levels) if max(w, h) <= limit), len(levels) - 1)
            pixels = texture(parts, level)
            h, w = pixels.shape[:2]
            loc = np.floor(uv * [w, h]).astype(int)
            return pixels[loc[:, 1] % h, loc[:, 0] % w]
    return np.broadcast_to([96, 99, 103] if slot == V.DIFFUSE else [128, 128, 255], (len(uv), 3))


def raster(points: np.ndarray, faces: np.ndarray, width: int, height: int) -> tuple:
    """Depth-test candidate pixels in bounded batches, keeping barycentrics for UV0."""
    xy = points[faces, :2]
    low = np.maximum(np.ceil(xy.min(axis=1)).astype(int), 0)
    high = np.minimum(np.floor(xy.max(axis=1)).astype(int), [width - 1, height - 1])
    span = np.maximum(high + 1 - low, 0)
    count = span[:, 0] * span[:, 1]
    ends = count.cumsum()
    z = np.full(width * height, -np.inf)
    owner = np.full(z.size, -1)
    weights = np.empty((z.size, 3), np.float32)
    ids = np.arange(len(faces))
    for start in range(0, int(ends[-1]), 350000):
        stop = min(int(ends[-1]), start + 350000)
        a = int(np.searchsorted(ends, start, "right"))
        b = int(np.searchsorted(ends, stop)) + 1
        lengths = count[a:b].copy()
        lengths[0] -= start - (ends[a] - count[a])
        lengths[-1] -= ends[b - 1] - stop
        fi = np.repeat(ids[a:b], lengths)
        offset = np.arange(start, stop) - (ends[fi] - count[fi])
        x = low[fi, 0] + offset % span[fi, 0]
        y = low[fi, 1] + offset // span[fi, 0]
        (x0, y0), (x1, y1), (x2, y2) = xy[fi].transpose(1, 2, 0)
        det = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        det[abs(det) < 1e-7] = np.nan
        alpha = ((y1 - y2) * (x - x2) + (x2 - x1) * (y - y2)) / det
        beta = ((y2 - y0) * (x - x2) + (x0 - x2) * (y - y2)) / det
        valid = (alpha >= 0) & (beta >= 0) & (alpha + beta <= 1)
        index = y[valid] * width + x[valid]
        bary = np.stack([alpha[valid], beta[valid], 1 - alpha[valid] - beta[valid]], axis=1)
        fi = fi[valid]
        depth = np.einsum("ij,ij->i", points[faces[fi], 2], bary)
        np.maximum.at(z, index, depth)
        visible = depth == z[index]
        owner[index[visible]] = fi[visible]
        weights[index[visible]] = bary[visible]
    keep = owner >= 0
    return keep, owner[keep], weights[keep]


def render(parts: list[Surface], resources: Archive, size: tuple[int, int],
           center: tuple, scale: float, yaw: float = 0, pitch: float = 0,
           modes: tuple = ("lit",), background: tuple = (19, 24, 32)) -> list[Image.Image]:
    """Camera on +Y facing the unit. Scale is the visible vertical span in metres."""
    width, height = size
    y, p = math.radians(yaw), math.radians(pitch)
    forward = np.array([math.sin(y) * math.cos(p), math.cos(y) * math.cos(p), math.sin(p)])
    side = np.array([-math.cos(y), math.sin(y), 0])
    up = np.cross(forward, side)
    basis = np.column_stack([side, up, forward])
    xyz = np.concatenate([s.xyz for s in parts])
    n = np.concatenate([s.normal for s in parts]) @ basis
    uv = np.concatenate([s.uv[:, 0] for s in parts])
    offsets = np.cumsum([0] + [len(s.xyz) for s in parts])
    faces = np.concatenate([s.faces + off for s, off in zip(parts, offsets)])
    materials = np.repeat(np.array([s.material for s in parts], dtype=np.uint64),
                          [len(s.faces) for s in parts])
    points = (xyz - center) @ basis
    points[:, :2] = points[:, :2] * [height / scale, -height / scale] + [width / 2, height / 2]
    keep, ids, bary = raster(points, faces, width, height)
    tri = faces[ids]
    normals = normalize(np.einsum("ij,ijk->ik", bary, n[tri]))
    texcoords = np.einsum("ij,ijk->ik", bary, uv[tri])
    color = np.zeros((len(tri), 3))
    for mat in np.unique(materials[ids]):
        mask = materials[ids] == mat
        color[mask] = sample(resources, int(mat), texcoords[mask],
                             limit=2048 if "portrait" in modes or "icon" in modes else 1024)
    images = []
    for mode in modes:
        canvas = np.empty((width * height, 3), dtype=np.uint8)
        canvas[:] = background
        if mode == "albedo":
            rgb = color
        elif mode == "normal":
            rgb = (normals + 1) * 127.5
        elif mode == "silhouette":
            rgb = np.full_like(color, 236)
        elif mode == "portrait":
            def facing(direction):
                return np.maximum(0, normals @ normalize(np.asarray(direction, float)))[:, None]

            key = facing([-.58, .72, .42])
            bounce = facing([.84, .48, -.6])
            fresnel = (1 - abs(normals[:, 2:3])) ** 2
            specular = facing([-.38, .50, 1.08]) ** 46
            rgb = color * ((.30 + key * .94) * [.91, 1., 1.15] + bounce * [.96, .32, .16])
            rgb += specular * [93, 102, 109] + fresnel * [38, 44, 55]
            rgb += facing([-.87, .62, -.28]) ** 3 * [66, 117, 166]
            rgb += facing([.85, .38, -.37]) ** 3 * [227, 87, 30]
            rgb += (materials[ids] == 0x96E81FC26D6D5E04)[:, None] * [122, 213, 255]
        elif mode in ("lit", "clay", "icon"):
            # View-independent model normals with key, fill and a cool rim.
            light = np.maximum(0, normals @ normalize(np.array([-.62, .77, .62])))
            fill = np.maximum(0, normals @ normalize(np.array([.72, .1, .42])))
            rim = np.maximum(0, normals @ normalize(np.array([.32, .75, -.5])))
            spec = np.maximum(0, normals @ normalize(np.array([-.42, .67, 1.4]))) ** 24
            rgb = (np.full_like(color, 155) if mode == "clay" else color) * (.55 + .52 * light + .21 * fill)[:, None]
            rgb += (25 * spec)[:, None] + (115 * rim ** 3)[:, None] * [0.68, .84, 1]
        else:
            raise ValueError(mode)
        canvas[keep] = np.clip(np.rint(rgb), 0, 255)
        image = Image.fromarray(canvas.reshape(height, width, 3))
        if mode in ("portrait", "icon"):
            image.putalpha(Image.fromarray(keep.reshape(height, width)).convert("L"))
        images.append(image)
    return images
