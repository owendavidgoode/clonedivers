"""Stingray 25480438 skinned geometry in bind space, with graph names as joint IDs."""
from __future__ import annotations

from dataclasses import dataclass, replace
import struct

import numpy as np

from r70_assets import Parts, bindings, require, table, u
import verify_candidate as VC
from build_turbolaser_vfx_r55 import murmur64

WIDTH = {0: 4, 1: 8, 2: 12, 4: 4, 24: 16, 28: 4, 29: 4, 30: 4, 33: 4, 35: 8}


def thin(name: str) -> int:
    return murmur64(name) >> 32


def normalize(a: np.ndarray) -> np.ndarray:
    return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-10)


def graph(raw: bytes) -> tuple[np.ndarray, np.ndarray]:
    base = u(raw, 52)
    count = u(raw, base)
    require(0 < count <= 65535 and base + 16 + count * 136 <= len(raw), "Graph extent")
    matrices = np.frombuffer(raw, "<f4", count * 16, base + 16 + count * 64)
    names = np.frombuffer(raw, "<u4", count, base + 16 + count * 132)
    return names, matrices.reshape(count, 4, 4)


def octahedral(xy: np.ndarray) -> np.ndarray:
    s = np.where(xy >= 0, 1, -1)
    return (1 - np.abs(xy[:, ::-1])) * s


def normals(bits: np.ndarray) -> np.ndarray:
    xy = np.column_stack((bits & 1023, (bits >> 10) & 1023)) / 511.5 - 1
    z = 1 - np.abs(xy).sum(axis=1)
    xy[z < 0] = octahedral(xy[z < 0])
    return normalize(np.column_stack((xy, z))).astype(np.float32)


def pack_normals(vectors: np.ndarray) -> np.ndarray:
    xy = vectors[:, :2] / np.abs(vectors).sum(axis=1, keepdims=True).clip(1e-10)
    fold = vectors[:, 2] < 0
    xy[fold] = octahedral(xy[fold])
    xy = np.rint((xy + 1) * 511.5).astype("<u4")
    return xy[:, 0] | (xy[:, 1] << 10)


@dataclass
class Surface:
    material: int
    xyz: np.ndarray
    normal: np.ndarray
    uv: np.ndarray
    faces: np.ndarray
    weights: np.ndarray
    joints: np.ndarray
    color: np.ndarray

    def subset(self, mask: np.ndarray) -> Surface:
        indices, faces = np.unique(self.faces[mask].ravel(), return_inverse=True)
        return Surface(self.material, self.xyz[indices], self.normal[indices], self.uv[indices],
                       faces.reshape(-1, 3), self.weights[indices], self.joints[indices], self.color[indices])

    def move(self, matrix: np.ndarray, pivot: np.ndarray, delta: np.ndarray | float = 0) -> Surface:
        return replace(self, xyz=(self.xyz - pivot) @ matrix.T + pivot + delta,
                       normal=normalize(self.normal @ np.linalg.inv(matrix)))


def attributes(raw: bytes, la: int) -> dict:
    attrs = {}
    pos = 0
    for i in range(u(raw, la + 328)):
        channel, fmt, layer = struct.unpack_from("<3I", raw, la + 8 + 20 * i)
        attrs[channel, layer] = fmt, pos
        pos += WIDTH[fmt]
    require(pos == u(raw, la + 356), "Vertex stride")
    return attrs


def load_group(parts: Parts, mesh: int, group: int, material: int, *, strict: bool = False) -> Surface:
    raw, _, gpu = parts
    names, world = graph(raw)
    la = table(raw, 92)[u(raw, mesh + 60)]
    attrs = attributes(raw, la)
    nv, stride = struct.unpack_from("<II", raw, la + 352)
    ni, wide = struct.unpack_from("<II", raw, la + 392)
    vo, vb, io, ib = struct.unpack_from("<4I", raw, la + 416)
    # Several r69 buffers include up to 15 zero bytes before the index array.
    padding = vb - nv * stride
    require(wide in (0, 1) and (padding == 0 or (not strict and 0 < padding < 16
            and not any(gpu[vo + nv * stride:vo + vb]))) and ni * (2 << wide) == ib
            and vo + vb <= len(gpu) and io + ib <= len(gpu), "Vertex/index buffer extents")
    _, base, span, first, size, palette = struct.unpack_from("<6I", raw, group)
    require(size % 3 == 0 and first + size <= ni and base + span <= nv, "Group extent")
    ix = np.frombuffer(gpu, "<u4" if wide else "<u2", size, io + (2 << wide) * first)
    used, faces = np.unique(ix, return_inverse=True)
    require(len(used) and used[-1] < span, "Index outside vertex group")
    refs = used.astype(np.int64) + base

    def field(channel: int, dtype: str, count: int, layer: int = 0) -> np.ndarray:
        offset = attrs[channel, layer][1]
        return np.ndarray((nv, count), dtype, gpu, vo + offset, (stride, np.dtype(dtype).itemsize))[refs]

    require(attrs[0, 0][0] == 2 and attrs[1, 0][0] == 30, "Vertex format")
    xyz = field(0, "<f4", 3)
    norm = normals(field(1, "<u4", 1)[:, 0])
    uv = []
    for layer in range(3):
        if (4, layer) in attrs:
            uv.append(field(4, {1: "<f4", 33: "<f2"}[attrs[4, layer][0]], 2, layer))
        else:
            uv.append(uv[0] if uv else np.zeros((len(xyz), 2)))
    color = (field(5, "u1", 4) if (5, 0) in attrs else np.full((len(xyz), 4), 255, "u1"))
    weights = np.zeros((len(xyz), 4), dtype=np.float32)
    joints = np.zeros((len(xyz), 4), dtype=np.uint32)
    si = u(raw, mesh + 56)
    frame = world[u(raw, mesh + 48)]
    if si == 0xffffffff:
        joints[:, 0] = names[u(raw, mesh + 48)]
        weights[:, 0] = 1
    else:
        skin = table(raw, 88)[si]
        nb, mo, bo, ro = struct.unpack_from("<4I", raw, skin)
        node = np.frombuffer(raw, "<u4", nb, skin + bo)
        require(node.max() < len(names) and palette < u(raw, skin + ro), "Skin node/palette")
        offset, count = struct.unpack_from("<II", raw, skin + ro + 4 + 8 * palette)
        mapping = np.frombuffer(raw, "<u4", count, skin + ro + offset)
        require(0 < count <= 64 and mapping.max() < nb, "Joint map")
        fmt = attrs[7, 0][0]
        if fmt == 29:
            packed = field(7, "<u4", 1)
            weights[:, :3] = ((packed >> [0, 10, 20]) & 1023) / 1023
        else:
            n = {0: 1, 33: 2, 35: 4}[fmt]
            weights[:, :n] = field(7, "<f4" if n == 1 else "<f2", n)
        ids = field(6, "u1", 4)
        active = weights > 0
        require(np.isfinite(weights).all() and weights.min() >= 0 and active.any()
                and ids[active].max() < count, "Invalid weighted index")
        # A skinned vertex is in inverse-bind space. The mesh node itself
        # can be in centimetres (KDM-500), or translated (left KX forearm).
        bind = np.frombuffer(raw, "<f4", nb * 16, skin + mo).reshape(nb, 4, 4)
        transforms = bind @ world[node]
        indices = mapping[ids[active]]
        frame = transforms[indices[0]]
        if strict:
            require(ids.max() < count and np.max(abs(weights.sum(axis=1) - 1)) < .002,
                    "Unnormalized weights or out-of-range index")
            require(np.allclose(transforms, frame, atol=3e-5), "Rest-space mismatch")
        joints[active] = names[node[indices]]
        if not np.allclose(transforms[np.unique(indices)], frame, atol=3e-5):
            blends = np.zeros((len(xyz), 4, 4), dtype=np.float32)
            np.add.at(blends, np.where(active)[0], transforms[indices] * weights[active][:, None, None])
            xyz = np.einsum("ni,nij->nj", xyz, blends[:, :3, :3]) + blends[:, 3, :3]
            norm = np.einsum("ni,nij->nj", norm, blends[:, :3, :3])
            frame = np.eye(4)
    points = xyz @ frame[:3, :3] + frame[3, :3]
    directions = normalize(norm @ np.linalg.inv(frame[:3, :3]).T)
    result = Surface(material, points, directions, np.stack(uv, axis=1).astype(np.float32),
                     faces.reshape(-1, 3), weights, joints, color)
    require(np.isfinite(points).all() and np.isfinite(result.uv).all(), "Nonfinite draw")
    return result


def surfaces(parts: Parts, lod: int = 0, *, strict: bool = False) -> list[Surface]:
    raw = parts[0]
    meshes = table(raw, 100)
    levels = [level for level in VC.lod_descriptors(raw) if level]
    names = bindings(raw)
    result = []
    for index in levels[min(lod, len(levels) - 1)] if levels else range(len(meshes)):
        mesh = meshes[index]
        if u(raw, mesh + 36) not in (9, 11, 265, 267):
            continue
        for i in range(u(raw, mesh + 120)):
            g = mesh + u(raw, mesh + 124) + 24 * i
            if u(raw, g + 16):
                mat = names[u(raw, mesh + u(raw, mesh + 108) + 4 * u(raw, g))]
                result.append(load_group(parts, mesh, g, mat, strict=strict))
    return result
