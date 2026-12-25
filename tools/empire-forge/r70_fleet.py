"""Rebuild the Imperial destroyer fleet, preserving the native flight rigs and LOD routes."""
from __future__ import annotations

from dataclasses import replace
from functools import lru_cache
import struct

import numpy as np
from PIL import Image, ImageFilter
from scipy.spatial import ConvexHull
from scipy.spatial.transform import Rotation

import build_turbolaser_vfx_r55 as fx
import r70_compile as C
import r70_finish as finish
import r70_mesh as M
from r70_assets import Archive, MAT, Native, Parts, P, TEX, UNIT, V, bindings, require, table, u
from r70_motion import EXTERIOR, VISTA, FLEET, separating_axes
from r70_shape import islands, merge, rigid

HULL = 0xB3D46A6558AB7BDE
BRIDGE_HULL = 0xA0B8AD1E9D1049BF
ENGINES = 0x80C9A26670D38A4D
WINDOWS = 0xF9592BCCBA149799
FTL = 0xA2DF9742247E4D2D
PODS = (0x03544419135A9935, 0x26EF7DA30B82246D, 0x35035D21C9B68391)
ISD_TAG = "isd-durasteel-r71/hull"
ISD_HULL = finish.uid(ISD_TAG)
VISTA_TAG = "isd-vista-r72/hull"
ISD_VISTA_HULL = finish.uid(VISTA_TAG)
VISTA_TEXTURE_SOURCE = 0xD35DD4EF7AE66A25
VISTA_SHADER = finish.VISTA_SHADER
VISTA_GAIN = .086
VISTA_MASK = 0x12D4692531C1FD35
VISTA_EMITTER = 0xE8DAF8E422CF5F8B, fx.PARTICLES
VISTA_LINK = struct.pack("<QII", VISTA, 0xBDBD1176, 0)
VISTA_MAPS = {slot: finish.uid(f"{VISTA_TAG}/{slot:08x}")
              for slot in (finish.BASE_METAL, finish.XY_AO_ROUGH, finish.EMISSIVE)}
PACKAGE = M.murmur64("package")
ION = (.62, .82, 1.)
SHIP_ARCHIVES = {"ec0e8f0acb09d2c3", "9aac8a3a538ce3b7", "7ed1f941859987b4",
                 "9e430d763af434c1", "3b2c86dd5b316eb2"}
SHIP_IDS = tuple(struct.pack("<Q", n) for n in (EXTERIOR, VISTA, FLEET, FTL))
LEGACY = tuple(struct.pack("<Q", n) for n in (0x97D7B38F799702A3, 0x8216F1D57E56DCF3))
EWEB_GREEN = 0x0534FF3653CC0CEE
# First orbital box contact is at 0.521477. The bridge jump at 3.219 s
# has only 28.84 m of vertical separation, limiting bridge scale to 0.345.
FLEET_SCALE = .32
VISTA_SCALE = .46
LEVELS = (6, 4, 3, 2)
LEVEL = 0x2A690FD348FE9AC5
FINGERPRINTS = {
    EXTERIOR: "7d1b142036fe8987290cc92e20f58acee87a278869527f4b11fe1a0f3a2e2f35",
    VISTA: "d15cd7e6982e0f67aa2a57ead6c70c897cd0c6e76ed4e3d0515b611a56c96b40",
    FLEET: "a2812db7d012db71a6102471ab92ae66ea79eca912f7ec820edc405ac76d2f42",
}


def surface(parts: Parts, index: int, group: int = 0, strict: bool = False) -> M.Surface:
    raw = parts[0]
    mesh = table(raw, 100)[index]
    at = mesh + u(raw, mesh + 124) + group * 24
    slot = C.native.keys(raw, mesh)[u(raw, at)]
    mat = bindings(raw).get(slot)
    require(mat or (index == 0 and slot == 0x093FC934), "Unbound ship material")
    return M.load_group(parts, mesh, at, mat or 0, strict=strict)


def corner_normals(s: M.Surface) -> tuple:
    a, b, c = s.xyz[s.faces].transpose(1, 0, 2)
    face = M.normalize(np.cross(b - a, c - a))
    return face, (s.normal[s.faces] * face[:, None]).sum(2)


def repair(s: M.Surface) -> M.Surface:
    # The simplified LODs interpolate some normals through a hard edge. Split just those
    # corners, retaining panel seams and every original triangle position and UV.
    normal, dots = corner_normals(s)
    bad = dots < .50
    extra = s.faces[bad]
    indices = np.r_[np.arange(len(s.xyz)), extra]
    faces = s.faces.copy()
    faces[bad] = np.arange(len(extra)) + len(s.xyz)
    normals = np.vstack((s.normal, normal[np.where(bad)[0]]))
    return M.Surface(s.material, s.xyz[indices], normals, s.uv[indices], faces, s.weights[indices],
                     s.joints[indices], s.color[indices]).subset(np.ones(len(faces), bool))


def glow(s: M.Surface) -> M.Surface:
    """Reduce seven convex, uniform-emissive volumes. Preserve the original axial extrema."""
    parts = islands(s)
    require(len(parts) == 7 and s.material == ENGINES, "Unexpected engine array")
    result = []
    i = np.arange(180)
    z = (i + .5) / 90 - 1
    a = i * (np.pi * (3 - np.sqrt(5)))
    d = np.sqrt(1 - z * z)
    rays = np.vstack([np.c_[d * np.cos(a), d * np.sin(a), z], np.eye(3), -np.eye(3)])
    for part in parts:
        ids = np.unique((part.xyz @ rays.T).argmax(0))
        xyz = part.xyz[ids]
        faces = ConvexHull(xyz).simplices.copy()
        a0, b0, c0 = xyz[faces].transpose(1, 0, 2)
        reverse = (np.cross(b0 - a0, c0 - a0) * (a0 - xyz.mean(0))).sum(1) < 0
        faces[reverse] = faces[reverse, ::-1]
        result.append(M.Surface(s.material, xyz, part.normal[ids], part.uv[ids], faces,
                                part.weights[ids], part.joints[ids], part.color[ids]))
    return merge(result)[0]


def plating(s: M.Surface) -> M.Surface:
    # The ship's original secondary UVs and vertex colors are black. The standard
    # three-slot finish uses the same UV0 atlas as the bridge model.
    return repair(replace(s, material=ISD_HULL, uv=np.repeat(s.uv[:, :1], 3, axis=1),
                          color=np.full_like(s.color, 255)))


def fleet_draws(old: Parts, levels: list[M.Surface]) -> tuple[dict, M.Surface]:
    """Fit the common hull frame once. Also return the windows in exterior space."""
    hull, motors, lights = [surface(old, 9, gi) for gi in range(3)]
    require((hull.material, motors.material, lights.material) == (BRIDGE_HULL, ENGINES, WINDOWS),
            "Fleet materials")
    for gi, orig in enumerate((hull, motors, lights)):
        other = surface(old, 10, gi)
        require(np.array_equal(other.xyz, orig.xyz) and np.array_equal(other.faces, orig.faces),
                "Lighting draw is no longer a duplicate")
    require(np.array_equal(hull.uv[:, 0], levels[0].uv[:len(hull.xyz), 0]) and
            np.array_equal(hull.faces, levels[0].faces), "Hulls no longer share UV topology")
    # Opposite native forward axes, same topology. Fit all vertices, including the antenna.
    matrix, _, _, _ = np.linalg.lstsq(np.c_[levels[0].xyz, np.ones(len(hull.xyz))], hull.xyz,
                                     rcond=None)
    require(np.allclose(matrix[:3], np.diag([-.5707, -.5707, .5707]), atol=.0001) and
            np.allclose(levels[0].xyz @ matrix[:3] + matrix[3], hull.xyz, atol=.0001),
            "Fleet hull transform")
    exterior_lights = lights.move(np.linalg.inv(matrix[:3]).T, matrix[3], -matrix[3])
    center = (hull.xyz.min(0) + hull.xyz.max(0)) * .5

    def scale(s: M.Surface) -> M.Surface:
        return rigid(s.move(np.eye(3) * FLEET_SCALE, center), "cog001_jnt")

    full, medium, low, distant = [
        scale(plating(s.move(matrix[:3].T, np.zeros(3), matrix[3]))) for s in levels]
    motors, lights = scale(glow(motors)), scale(lights)
    draws = {0: [distant], 1: [distant], 2: [low], 3: [medium],
             5: [distant, motors, lights], 6: [low, motors, lights], 7: [medium, motors, lights],
             8: [full, motors], 9: [full, motors], 10: [lights]}
    return draws, rigid(exterior_lights, "boss")


def helper(raw: bytes, old: bytes, mesh: int, gpu: bytearray) -> tuple[bytes, list]:
    """Carry over the unrendered native hellpod or culling box using its original local space."""
    la = table(raw, 92)[u(raw, mesh + 60)]
    layout = bytearray(raw[la:la + 448])
    slot, base, count, first, length, palette = C.native.groups(raw, mesh)[0]
    stride = u(layout, 356)
    width = 2 << u(layout, 396)
    vo = u(layout, 416) + stride * base
    io = u(layout, 424) + width * first
    vertices = bytearray(old[vo:vo + count * stride])
    indices = old[io:io + length * width]
    if u(raw, mesh + 40) == 0xFE58F1BB:
        require(stride == 44 and count == 121, "Unexpected g_hellpod")
        v = np.frombuffer(vertices, C.VERTEX)
        require(not v["ids"].any() and (v["weights"] == 1).all(), "Changed helper weights")
        v["weights"][:, 1:] = 0  # r69 assigns the same bone four times, each with weight one
    struct.pack_into("<I", layout, 352, count)
    struct.pack_into("<I", layout, 392, length)
    struct.pack_into("<4I", layout, 416, C.aligned_append(gpu, vertices, 64), len(vertices),
                     C.aligned_append(gpu, indices, 64), len(indices))
    return bytes(layout), [(slot, 0, count, 0, length, palette)]


def material_table(names: dict[int, int]) -> bytes:
    n = len(names)
    return struct.pack(f"<I{n}I{n}Q", n, *names, *names.values())


def repack(source: Parts, control: Parts, draws: dict, layout: bytes) -> Parts:
    raw, stream, old = source
    require(not stream, "Streamed ship geometry")
    meshes = table(raw, 100)
    stock = table(control[0], 100)
    require(len(meshes) == len(stock), "Native mesh count")
    surfaces = {id(s): s for group in draws.values() for s in group}
    gpu = bytearray()
    la, skin, rows, materials = C.encode(raw, list(surfaces.values()), layout, gpu)
    require(u(la, 352) <= 65535, "Combined ship vertex count")
    buffers = dict(zip(surfaces, rows, strict=True))
    layouts, skins, records = [la], [skin], []
    bounds = [s.xyz for s in surfaces.values()]
    original = bindings(raw)
    keys = {mat: M.thin(f"empire_r71_{mat:016x}") for mat in materials}
    names = {key: mat for mat, key in keys.items()}
    require(len(names) == len(materials), "Ship material slot collision")
    for i, m in enumerate(meshes):
        slots = C.native.keys(raw, m)
        box = None
        if i in draws:
            parts = draws[i]
            points = np.concatenate([s.xyz for s in parts])
            box = C.native.box(struct.unpack_from("<7f", raw, m + 8), points)
            slots = tuple(keys[s.material] for s in parts)
            groups = [(j, *buffers[id(s)][1:]) for j, s in enumerate(parts)]
            si = li = 0
        else:
            for slot in slots:
                require(slot not in names, "Ship helper slot collision")
                if slot in original:
                    names[slot] = original[slot]
            si = u(raw, m + 56)
            if si != 0xFFFFFFFF:
                at = table(raw, 88)[si]
                si = len(skins)
                skins.append(C.native.skin_record(raw, at, C.native.remaps(raw, at)))
            if i == 5:
                require(all(g[4] == 0 for g in C.native.groups(raw, m)), "Live exterior lamp")
                groups = [(g[0], 0, 0, 0, 0, g[5]) for g in C.native.groups(raw, m)]
                li = 0
            else:
                require(u(raw, m + 40) in (0xFE58F1BB, 0x178E51EF), "Unknown ship helper")
                block, groups = helper(raw, old, m, gpu)
                # Include the rest pose as well as the original node-local box.
                # The materialless hellpod's native radius is part of its signature.
                xyz = surface(source, i).xyz
                local = struct.unpack_from("<7f", raw, m + 8)
                radius = max(local[6], np.linalg.norm(xyz, axis=1).max() + .002)
                box = (*C.native.box(local, xyz)[:6], radius)
                bounds.append(xyz)
                li = len(layouts)
                layouts.append(block)
        row = bytearray(C.native.mesh_record(raw, m, slots, groups, box))
        require(u(raw, m + 40) == u(control[0], stock[i] + 40), "Mesh identity changed")
        struct.pack_into("<I", row, 36, u(control[0], stock[i] + 36))
        struct.pack_into("<II", row, 56, si, li)
        records.append(bytes(row))
    points = np.concatenate(bounds)
    # The native vista attaches g_destroyer_engines to LOD0/1. r69 inherited the exterior
    # light descriptor here instead, leaving the independent glow array in the wrong space.
    out = C.append_tables(raw, {48: C.lod_table(control[0], points),
                                88: C.native.B.pointer_table(skins),
                                92: C.native.B.pointer_table(layouts),
                                100: C.mesh_table(raw, records), 112: material_table(names)})
    payload = out, b"", bytes(gpu)
    require(P.unit_safe(payload, raw) and P.unit_safe(payload, control[0]), "Unsafe ship rewrite")
    for i, group in draws.items():
        for j, original in enumerate(group):
            restored = surface(payload, i, j, strict=True)
            require(restored.material == original.material and np.array_equal(restored.faces, original.faces)
                    and np.allclose(restored.xyz, original.xyz, atol=.0001), "Ship round trip")
    return payload


def validate(payload: Parts, control: Parts, name: int) -> dict:
    raw = payload[0]
    hull = ISD_VISTA_HULL if name == VISTA else ISD_HULL
    descriptors = C.VC.lod_descriptors(raw)
    require(descriptors == C.VC.lod_descriptors(control[0]), "Ship LOD bindings")
    if name in (EXTERIOR, VISTA):
        require(C.VC.ship_helper_evidence(payload, control, 0x093FC934), "Changed materialless helper")
    grouped = {}
    points = []
    worst = 1.
    for i, mesh in enumerate(table(raw, 100)):
        grouped[i] = []
        for j, row in enumerate(C.native.groups(raw, mesh)):
            if not row[4]:
                continue
            s = surface(payload, i, j, strict=True)
            if s.material == hull:
                worst = min(worst, float(corner_normals(s)[1].min()))
            in_box(struct.unpack_from("<7f", raw, mesh + 8), s.xyz)
            if s.material in (hull, ENGINES, WINDOWS):
                points.append(s.xyz)
            grouped[i].append(s)
    require(worst > .48, "Inverted or smoothed-through hull normal")
    xyz = np.concatenate(points)
    for lod in table(raw, 48):
        for i in range(u(raw, lod + 12)):
            foot = lod + u(raw, lod + 20 + 4 * (u(raw, lod + 16) + i))
            in_box(struct.unpack_from("<7f", raw, foot), xyz)
    levels = []
    for desc in descriptors or [[0]]:
        visible = [s for i in desc if u(raw, table(raw, 100)[i] + 36) != 14 for s in grouped[i]]
        body = [s for s in visible if s.material == hull]
        require(len(body) == 1, "Duplicated or missing hull")
        if name == EXTERIOR:
            # Exterior engines are independent of the native hull LOD list.
            visible.extend(grouped[1])
        if name == FLEET or (name in (EXTERIOR, VISTA) and len(levels) < 2):
            require(sum(s.material == WINDOWS for s in visible) == 1 and
                    sum(s.material == ENGINES for s in visible) == 1, "Duplicate fleet lights")
        if name in (FLEET, FTL):
            require(np.ptp(body[0].xyz[:, 1]) < 205, "Hull exceeds formation slot")
        levels.append(dict(descriptors=desc, faces=len(body[0].faces),
                           lengthMetres=float(np.ptp(body[0].xyz[:, 1]))))
    return dict(levels=levels, gpuBytes=len(payload[2]), minCornerDot=worst,
                bounds=[xyz.min(0).tolist(), xyz.max(0).tolist()])


def in_box(box, points):
    require((points.min(0) >= box[:3]).all() and (points.max(0) <= box[3:6]).all()
            and np.linalg.norm(points, axis=1).max() <= box[6], "Culling bound missed a vertex")


def _pierces(tri: np.ndarray, edges: np.ndarray) -> bool:
    """Strict segment/triangle interiors, excluding shared endpoints and coplanar edges."""
    a, b, c = tri.transpose(1, 0, 2)
    ab, ac = b - a, c - a
    for i in range(3):
        start = edges[:, i]
        ray = edges[:, (i + 1) % 3] - start
        h = np.cross(ray, ac)
        det = (ab * h).sum(1)
        valid = abs(det) > 1e-8
        det = np.where(valid, det, 1.)
        delta = start - a
        x = (delta * h).sum(1) / det
        q = np.cross(delta, ab)
        y, t = (ray * q).sum(1) / det, (ac * q).sum(1) / det
        if (valid & (x > 1e-5) & (y > 1e-5) & (x + y < 1 - 1e-5) & (t > 1e-5) & (t < 1 - 1e-5)).any():
            return True
    return False


def hulls_cross(left: np.ndarray, right: np.ndarray) -> bool:
    """Cull disjoint triangle bounds, then test surviving edges in both directions."""
    lo, hi = left.min(1), left.max(1)
    low, high = right.min(1), right.max(1)
    i, j = np.arange(len(left)), np.arange(len(right))
    while len(i) and len(j):
        size = len(i) + len(j)
        i = i[((hi[i] >= low[j].min(0)) & (lo[i] <= high[j].max(0))).all(1)]
        if not len(i):
            return False
        j = j[((high[j] >= lo[i].min(0)) & (low[j] <= hi[i].max(0))).all(1)]
        if size == len(i) + len(j):
            break
    if not len(j):
        return False
    # Limit the transient pair mask even for a corrupt mesh with extensive overlap.
    for batch in np.array_split(i, 1 + len(i) * len(j) // 100000):
        mask = ((hi[batch, None] >= low[j]) & (lo[batch, None] <= high[j])).all(2)
        x, y = np.nonzero(mask)
        if len(x):
            a, b = left[batch[x]], right[j[y]]
            if _pierces(a, b) or _pierces(b, a):
                return True
    return False


def vista_clearance(parts: Parts, native: Native, *, material: int = ISD_VISTA_HULL,
                    scale: float = VISTA_SCALE) -> dict:
    """Check every placement pair against a box enclosing all four LODs, including mixed LOD pairs."""
    hulls = [surface(parts, i) for i in LEVELS]
    require(all(h.material == material for h in hulls), "Vista hull LOD")
    xyz = np.concatenate([h.xyz for h in hulls]).astype(float)
    center, extent = (xyz.min(0) + xyz.max(0)) / 2, np.ptp(xyz, axis=0) / 2
    require((abs(center) < extent).all(), "Vista pivot outside hull bounds")
    levels = native.mains(LEVEL)
    require(len(levels) == 1921, "Incomplete native LEVEL index")
    report = {}
    token = struct.pack("<Q", VISTA)
    for (name, _), raw in levels.items():
        if token not in raw:
            continue
        offsets = []
        pos = raw.find(token)
        while pos >= 0:
            offsets.append(pos)
            pos = raw.find(token, pos + 8)
        # Ordinary UNIT records start at the ID, with the transform at +16.
        # fd79e835b48fa133 uses the 112-byte secondary placement table instead.
        if u(raw, 4):
            require(all((p - u(raw, 32) - 80) % 96 == 0 and p + 80 <= u(raw, 16)
                        for p in offsets), "Unexpected LEVEL placement")
            shift = 16
        else:
            require(name == 0xFD79E835B48FA133 and (np.diff(offsets) == 112).all(), "Secondary LEVEL layout")
            shift = -88
        poses = np.array([struct.unpack_from("<10f", raw, off + shift) for off in offsets])
        origins, quats, scales = np.split(poses, [3, 7], axis=1)
        require(np.isfinite(poses).all() and (scales > 0).all() and
                np.allclose(np.linalg.norm(quats, axis=1), 1., atol=1e-6), "Invalid LEVEL transform")
        axes = Rotation.from_quat(quats).as_matrix().transpose(0, 2, 1)
        disp = np.einsum("ni,nij->nj", scales * center, axes)
        box = axes * (scales * extent)[:, :, None]
        a, b = np.triu_indices(len(poses), 1)
        limits, gaps = [], []
        for batch in np.array_split(np.arange(len(a)), 1 + len(a) // 4096):
            i, j = a[batch], b[batch]
            directions = separating_axes(axes[i], axes[j])
            dist = np.einsum("ni,nki->nk", origins[i] - origins[j], directions)
            adjust = np.einsum("ni,nki->nk", disp[i] - disp[j], directions)
            radius = sum(abs(np.einsum("nji,nki->nkj", box[x], directions)).sum(2) for x in (i, j))
            gaps.extend(np.where(radius > 0, abs(dist + adjust) - radius, -np.inf).max(1))
            # Scale moves the off-centre hull as well as its extents. Solve the
            # last separating axis to close, then take the first contact over pairs.
            denom = radius - np.sign(dist) * adjust
            limits.extend(np.divide(abs(dist), denom, out=np.zeros_like(dist), where=denom > 0).max(1))
        worst = np.argmin(limits)
        # Independent triangle broad phase in world space, without the OBB rejection.
        centers, radii = origins + disp, abs(box).sum(1)
        near = np.flatnonzero((abs(centers[a] - centers[b]) <= radii[a] + radii[b]).all(1))
        hits = 0
        for k in near:
            left, right = [[((h.xyz * scales[i]) @ axes[i] + origins[i])[h.faces] for h in hulls]
                           for i in (a[k], b[k])]
            if any(hulls_cross(x, y) for x in left for y in right):
                hits += 1
        record = dict(ships=len(poses), pairs=len(a), minOriginMetres=float(np.linalg.norm(
                      origins[a] - origins[b], axis=1).min()), minClearanceMetres=float(min(gaps)),
                      contactScale=float(limits[worst] * scale),
                      limitingOffsets=[offsets[a[worst]], offsets[b[worst]]],
                      obbOverlaps=int(np.count_nonzero(np.array(gaps) <= 0)),
                      triangleCandidates=len(near), triangleLodPairs=len(near) * len(hulls)**2,
                      triangleCrossings=hits)
        require(min(gaps) > 0 and not hits, f"Vista LEVEL {name:016x} intersection {record}")
        report[f"{name:016x}"] = record
    require(sorted(r["ships"] for r in report.values()) == [26, 36, 36, 36, 98, 560], "Vista placement census")
    return dict(levelsScanned=len(levels), levels=report, scale=scale, lods=len(hulls),
                pairs=sum(r["pairs"] for r in report.values()), lengthMetres=float(2 * extent[1]),
                contactScale=min(r["contactScale"] for r in report.values()),
                minClearanceMetres=min(r["minClearanceMetres"] for r in report.values()),
                obbOverlaps=sum(r["obbOverlaps"] for r in report.values()),
                triangleCrossings=sum(r["triangleCrossings"] for r in report.values()))


def distant_ship(control: Parts, low: M.Surface) -> Parts:
    """Keep the native type-129 layout and identity node. The Clones FTL bow is +Y."""
    raw, stream, _ = control
    mesh, = table(raw, 100)
    at, = table(raw, 92)
    require(not stream and not table(raw, 88) and not table(raw, 48)
            and u(raw, mesh + 36) == 129 and u(raw, mesh + 56) == 0xffffffff
            and np.allclose(M.graph(raw)[1][u(raw, mesh + 48)], np.eye(4))
            and M.attributes(raw, at) == {(0, 0): (2, 0), (1, 0): (30, 12), (4, 0): (33, 16)},
            "FTL static layout")
    stock = surface(control, 0)
    center = (low.xyz.min(0) + low.xyz.max(0)) * .5
    target = (stock.xyz.min(0) + stock.xyz.max(0)) * .5
    s = plating(low.move(np.eye(3) * (202. / np.ptp(low.xyz[:, 1])), center, target - center))
    require(len(s.xyz) <= 65535 and s.xyz[s.xyz[:, 2].argmax(), 1] < 0, "FTL hull orientation")
    v = np.empty(len(s.xyz), dtype=[("xyz", "<f4", 3), ("nt", "<u4"), ("uv", "<f2", 2)])
    v["xyz"], v["nt"], v["uv"] = s.xyz, C.packed_frame(s), s.uv[:, 0]
    gpu = bytearray(v.tobytes())
    indices = s.faces.astype("<u2").tobytes()
    layout = bytearray(raw[at:at + 448])
    struct.pack_into("<II", layout, 352, len(v), v.itemsize)
    struct.pack_into("<II", layout, 392, s.faces.size, 0)
    struct.pack_into("<4I", layout, 416, 0, v.nbytes, C.aligned_append(gpu, indices, 64), len(indices))
    slot, = C.native.keys(raw, mesh)
    box = C.native.box((0.,) * 7, s.xyz)
    record = C.native.mesh_record(raw, mesh, (slot,), [(0, 0, len(v), 0, s.faces.size, 0)], box)
    out = C.append_tables(raw, {92: C.native.B.pointer_table([layout]),
                                100: C.mesh_table(raw, [record]), 112: material_table({slot: ISD_HULL})})
    payload = out, stream, bytes(gpu)
    restored = surface(payload, 0, strict=True)
    require(P.unit_safe(payload, raw) and restored.material == ISD_HULL
            and np.array_equal(restored.faces, s.faces) and np.allclose(restored.xyz, s.xyz, atol=1e-5)
            and np.array_equal(restored.uv[:, 0], s.uv[:, 0]), "FTL hull round trip")
    return payload


def hide_pod(control: Parts) -> Parts:
    raw, stream, gpu = control
    records = []
    for mesh in table(raw, 100):
        groups = C.native.groups(raw, mesh)
        if u(raw, mesh + 36) not in (0, 256):
            groups = [row[:4] + (0, row[5]) for row in groups]
        records.append(C.native.mesh_record(raw, mesh, C.native.keys(raw, mesh), groups))
    payload = C.append_tables(raw, {100: C.mesh_table(raw, records)}), stream, gpu
    require(P.unit_safe(payload, raw), "Unsafe cannon pod rewrite")
    return payload


def durasteel(native: Native, pack: Archive, proc) -> dict:
    factory = finish.Finishes(pack, proc)
    template = pack[BRIDGE_HULL, MAT].parts()[0]
    maps = dict(V.textures(template))
    require(len(template) == 416 and maps[V.DIFFUSE] == 0x6EEE27E1E6997433
            and maps[finish.NORMAL] == 0x09EB3D83F1B529C6, "Unexpected bridge hull atlas")
    # Use the atlas paired with this normal map. The exterior BC7 copy has a
    # two-texel horizontal offset at 2048. Fill unused atlas space for distant mips.
    source = finish.top(pack[maps[V.DIFFUSE], TEX].parts()).convert("L")
    image = source.resize((2048, 2048), Image.Resampling.LANCZOS)
    lum = np.asarray(image, np.float32)
    detail = lum - np.asarray(image.filter(ImageFilter.GaussianBlur(1.2)))
    curve = np.interp(np.arange(256), [0, 25, 45, 80, 110, 136, 160, 182, 225, 255],
                      [112, 118, 126, 148, 164, 176, 185, 192, 201, 205]).astype(np.float32)
    value = (curve[np.asarray(image)] + .18 * detail).clip(110, 200)
    value[820:, :] = value[:, 1640:] = 170
    color = np.rint(value[:, :, None] + np.array([-4, 0, 5], np.float32))
    cavity = ((190 - value) / 80).clip(0, 1)
    orm = np.stack([np.full_like(value, 11), 164 + 26 * cavity, 254 - 47 * cavity], axis=2)
    normal = pack[maps[finish.NORMAL], TEX].parts()
    require(V.dimensions(normal[0]) == (2048, 2048, 12, 83, 1) and not normal[1], "Hull BC5 chain")
    tag = f"{ISD_TAG}/{finish.NORMAL:08x}"
    factory.material(ISD_TAG, {
        V.DIFFUSE: factory.texture(ISD_TAG, color),
        finish.ORM: factory.texture(ISD_TAG, np.rint(orm), finish.ORM),
        finish.NORMAL: factory.add(finish.uid(tag), TEX, normal, tag)}, source=BRIDGE_HULL)
    for key in factory.created:
        require(not native.providers(key), f"Native durasteel ID collision {key}")
    return factory.created


def vista_packages(native: Native, pack: Archive, *, hull: int = ISD_VISTA_HULL,
                   textures: tuple[int, ...] = (*VISTA_MAPS.values(), VISTA_MASK)) -> dict:
    """Extend all eight physical providers, leaving unrelated aggregate indexes intact."""
    require(len(set(textures)) == 4, "Expected four VISTA textures")
    dependencies = {(VISTA_SHADER, MAT), (hull, MAT)} | {(n, TEX) for n in textures}
    providers = {int(row["archive"], 16) for row in native.providers((VISTA, UNIT))}
    require(len(providers) == 8, "Unexpected VISTA package coverage")
    changes = {}
    for identity in sorted(providers):
        key = identity, PACKAGE
        raw, stream, gpu = native.parts(key)
        entries = list(struct.iter_unpack("<QQ", raw[16:]))
        require(key not in pack and not stream and not gpu and u(raw, 0) == 1 and (UNIT, VISTA) in entries
                and entries == sorted(set(entries)) and u(raw, 8) == len(entries), f"Package {identity:016x}")
        merged = sorted(set(entries) | {(t, n) for n, t in dependencies})
        header = bytearray(raw[:16])
        struct.pack_into("<I", header, 8, len(merged))
        body = b"".join(struct.pack("<QQ", *row) for row in merged)
        changes[key] = P.Generated((bytes(header) + body, b"", b""))
    return changes


def vista_material(native: Native, pack: Archive, proc) -> dict:
    """Keep r71 UVs and normal detail, using the packed four-map Lucrehulk shader only on VISTA."""
    texture_source = pack[VISTA_TEXTURE_SOURCE, MAT].parts()[0]
    slots = dict(V.textures(texture_source))
    mask, stream, gpu = pack[VISTA_MASK, TEX].parts()
    require(struct.unpack_from("<Q", texture_source, 24)[0] == VISTA_SHADER
            and slots.keys() == {*VISTA_MAPS, finish.OPACITY}
            and V.dimensions(mask) == (1, 1, 1, 61, 1) and not stream and gpu == b"\xff",
            "Unexpected packed shader or opacity mask")
    old = dict(V.textures(pack[ISD_HULL, MAT].parts()[0]))
    base, orm, normal = (np.array(finish.top(pack[old[s], TEX].parts()))
                         for s in (V.DIFFUSE, finish.ORM, finish.NORMAL))
    require(base.shape == orm.shape == normal.shape == (2048, 2048, 4), "Full durasteel maps required")
    base[:, :, 3] = 10  # Dielectric plate, 0.039 metallic.
    normal[:, :, 2:] = orm[:, :, [2, 1]]
    # Emission is additive in linear light. Keep the remap small, bake cavity and relief
    # into the low-light fill and retain a full normal/AO/roughness response in sunlight.
    value = base[:, :, 1].astype(np.float32)
    relief = (normal[:, :, 0].astype(np.float32) - normal[:, :, 1]) * .42
    floor = (202 + (value - 173) * 1.75 + relief) * (orm[:, :, 2] / 245.)
    fill = np.rint(floor[:, :, None] * np.array([.965, 1., 1.035], np.float32)).clip(28, 244)
    factory = finish.Finishes(pack, proc)
    for slot, pixels in ((finish.BASE_METAL, base), (finish.XY_AO_ROUGH, normal), (finish.EMISSIVE, fill)):
        # Retain the shader's per-slot Stingray texture usage, including independent alpha.
        raw = pack[slots[slot], TEX].parts()[0]
        image = Image.fromarray(pixels.astype(np.uint8)).convert("RGBA")
        parts = finish.dds.encode_chain(raw, image, 98, proc)
        factory.add(VISTA_MAPS[slot], TEX, parts, f"{VISTA_TAG}/{slot:08x}")
    template = native.parts((finish.VISTA_TEMPLATE, MAT))[0]
    child = finish.vista_child(template, VISTA_MAPS | {finish.OPACITY: VISTA_MASK}, VISTA_GAIN)
    factory.add(ISD_VISTA_HULL, MAT, child, VISTA_TAG)
    require(not any(native.providers(k) for k in factory.created), "Native VISTA resource collision")
    return factory.created | vista_packages(native, pack)


def vista_resources(native: Native, pack: Archive, proc) -> dict:
    """Rebind the single r71 material slot shared by four LODs without re-exporting geometry."""
    raw, stream, gpu = pack[VISTA, UNIT].parts()
    names = bindings(raw)
    require(list(names.values()).count(ISD_HULL) == 1 and names[0x7C7F9988] == ISD_HULL, "r71 VISTA binding")
    output = bytearray(raw)
    offset = u(raw, 112) + 4 + 4 * len(names) + 8 * list(names).index(0x7C7F9988)
    struct.pack_into("<Q", output, offset, ISD_VISTA_HULL)
    payload = bytes(output), stream, gpu
    validate(payload, native.parts((VISTA, UNIT)), VISTA)
    changes = vista_material(native, pack, proc)
    changes[VISTA, UNIT] = P.Generated(payload)
    effects, _ = ship_particles(native, pack)
    require(effects.keys() == {VISTA_EMITTER}, "Unexpected r71 ship particle changes")
    return changes | effects


@lru_cache(maxsize=2048)
def green_offsets(raw: bytes, stock: bytes) -> tuple[int, ...]:
    graphs = fx.find_color_graphs(raw, stock)
    covered = {p for at, _ in graphs for p in range(at, at + 160, 4)}
    offsets = fx.diff_aligned_rgb_offsets(raw, stock, covered)
    offsets.extend(at + 40 + 12 * j for at, count in graphs for j in range(count))
    return tuple(at for at in offsets for r, g, b in [struct.unpack_from("<3f", raw, at)]
                 if 0 <= r <= 255.5 and 0 <= b <= 255.5 and 1.8 * max(r, b) < g <= 255.5)


def green_keys(raw: bytes, stock: bytes) -> int:
    return len(green_offsets(raw, stock))


def particle_bank(native: Native, pack: Archive) -> dict:
    bank = native.mains(fx.PARTICLES)
    require(len(bank) == 3010, "Incomplete native particle index")
    return bank | {key: ref.parts()[0] for key, ref in pack.items() if key[1] == fx.PARTICLES}


def ship_particles(native: Native, pack: Archive) -> tuple[dict, dict]:
    """Scan every effective particle. An archive can share a particle with other families."""
    changes, report = {}, {}
    stock_bank = native.mains(fx.PARTICLES)
    for key, data in particle_bank(native, pack).items():
        providers = {row["archive"] for row in native.providers(key)}
        stock = stock_bank.get(key, data)
        linked = any(ship in data for ship in SHIP_IDS)
        if not linked and not providers.intersection(SHIP_ARCHIVES):
            continue
        if key[0] == EWEB_GREEN:
            # The pack replaces a shared native ID with the private E-Web bolt.
            # Its exact non-ship payload is required by asset_gate.h.
            require(not linked and key in pack and data != stock, "Unexpected E-Web ship reference")
            continue
        count = green_keys(data, stock)
        stale = sum(data.count(m) for m in LEGACY) if linked else 0
        old_vista = VISTA_LINK + struct.pack("<Q", ISD_HULL)
        if not (count or stale or old_vista in data):
            continue
        # Restore dedicated ship emitters, including the two short bolt substitutes.
        # On a shared effect, edit only the RGB triples and ship material links.
        restored = bool(count and data != stock and not linked and not providers.difference(SHIP_ARCHIVES))
        source = stock if restored else data
        out = bytearray(source)
        if restored:
            for at, size in fx.find_color_graphs(stock):
                for j in range(size):
                    p = at + 40 + 12 * j
                    r, g, b = struct.unpack_from("<3f", stock, p)
                    if r > 1.1 * max(g, b):
                        struct.pack_into("<3f", out, p, *(r * gain for gain in ION))
        for at in green_offsets(source, stock):
            peak = struct.unpack_from("<f", source, at + 4)[0]
            struct.pack_into("<3f", out, at, *(peak * gain for gain in ION))
        if any(ship in out for ship in SHIP_IDS):
            for material in LEGACY:
                out = out.replace(material, struct.pack("<Q", ISD_HULL))
            if old_vista in out:
                require(key == VISTA_EMITTER and out.count(old_vista) == 1 and out.index(old_vista) == 864,
                        "Unexpected vista particle link")
                struct.pack_into("<Q", out, 864 + 16, ISD_VISTA_HULL)
        result = bytes(out)
        require(not green_keys(result, stock), f"Residual green ship light {key[0]:016x}")
        _, stream, gpu = native.parts(key) if restored or key not in pack else pack[key].parts()
        changes[key] = P.Generated((result, stream, gpu))
        report[f"{key[0]:016x}"] = dict(archives=sorted(providers), removedGreenKeys=count,
                                        restoredNativeEmitter=restored, replacedMaterials=stale)
    return changes, report


def resources(native: Native, pack: Archive, proc=None) -> tuple[dict, dict]:
    require(proc is not None, "BC codec required")
    old = {n: pack[n, UNIT].parts() for n in FINGERPRINTS}
    require(all(P.sha(ps[0]) == FINGERPRINTS[n] for n, ps in old.items()), "Different r69 ships")
    levels = [surface(old[EXTERIOR], i) for i in LEVELS]
    require(all(s.material == HULL and (s.uv[:, 0] >= 0).all()
                and (s.uv[:, 0] < [.8, .4]).all() for s in levels), "Unexpected hull UV0")
    fleet, windows = fleet_draws(old[FLEET], levels)
    exterior = {i: [plating(s)] for i, s in zip(LEVELS, levels, strict=True)}
    exterior[1] = [glow(surface(old[EXTERIOR], 1))]
    # Native lighting descriptor is mesh 5 outside and mesh 1 in the mission vista.
    exterior[5] = [windows]
    vista = {i: [s.move(np.eye(3) * VISTA_SCALE, np.zeros(3)) for s in g]
             for i, g in exterior.items()}
    vista[1].extend(vista.pop(5))
    for i in LEVELS:
        vista[i][0] = replace(vista[i][0], material=ISD_VISTA_HULL)
    changes, report = durasteel(native, pack, proc), {}
    changes.update(vista_material(native, pack | changes, proc))
    for n, draws in [(EXTERIOR, exterior), (VISTA, vista), (FLEET, fleet)]:
        control = native.parts((n, UNIT))
        payload = repack(old[n], control, draws, C.layout_template(pack))
        stats = validate(payload, control, n)
        stats["oldGpuBytes"] = len(old[n][2])
        stats["scale"] = {EXTERIOR: 1., VISTA: VISTA_SCALE, FLEET: FLEET_SCALE}[n]
        report[f"{n:016x}"] = stats
        changes[n, UNIT] = P.Generated(payload)
    control = native.parts((FTL, UNIT))
    payload = distant_ship(control, levels[2])
    changes[FTL, UNIT] = P.Generated(payload)
    report[f"{FTL:016x}"] = validate(payload, control, FTL)
    for n in PODS:
        changes[n, UNIT] = P.Generated(hide_pod(native.parts((n, UNIT))))

    # Both emissive children have no texture slots. Keep their DX12 parent and gains.
    consumers = {n for (n, t), ref in pack.items() if t == UNIT and
                 {ENGINES, WINDOWS}.intersection(bindings(C.cpu(ref)).values())}
    require(consumers == set(old), "More units share the ship lights")
    shader, _, _ = pack[WINDOWS, MAT].parts()
    source, _, _ = pack[ENGINES, MAT].parts()
    require(len(shader) == len(source) == 208 and shader[4:-16] == source[4:-16]
            and u(shader, 0) == 0x120, "Engine shader layout")
    for mat, gain, tint in [(ENGINES, 12., ION), (WINDOWS, 4., (.82, .91, 1.))]:
        changes[mat, MAT] = P.Generated((shader[:-16] + struct.pack("<4f", gain, *tint), b"", b""))
    effects, report["particles"] = ship_particles(native, pack)
    changes.update(effects)
    return changes, report


def gcw_skybox_resources(native: Native, pack: Archive, **kwargs) -> tuple[dict, dict]:
    """Delegate Galactic Civil War skybox battle fleet resource compilation to gcw_fleet."""
    import gcw_fleet

    return gcw_fleet.gcw_skybox_resources(native, pack, **kwargs)

