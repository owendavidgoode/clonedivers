"""Rebuild the three r69 destroyer visual tables, keeping the original units and flight rigs."""
from __future__ import annotations

from dataclasses import replace
import struct

import numpy as np
from scipy.spatial import ConvexHull

import r70_compile as C
import r70_mesh as M
from r70_assets import Archive, MAT, Native, Parts, P, UNIT, bindings, require, table, u
from r70_motion import EXTERIOR, VISTA, FLEET
from r70_shape import islands, merge, rigid

HULL = 0xB3D46A6558AB7BDE
BRIDGE_HULL = 0xA0B8AD1E9D1049BF
ENGINES = 0x80C9A26670D38A4D
WINDOWS = 0xF9592BCCBA149799
VISTA_SCALE = 1.17
LEVELS = (6, 4, 3, 2)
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


def fleet_draws(old: Parts, levels: list[M.Surface]) -> dict:
    """Separate the lit hull from windows and shadow passes, using the authored LOD meshes."""
    hull, motors, lights = [surface(old, 9, gi) for gi in range(3)]
    require(hull.material == BRIDGE_HULL and lights.material == WINDOWS, "Fleet materials")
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
    meshes = []
    for s in levels:
        match = rigid(s.move(matrix[:3].T, np.zeros(3), matrix[3]), "cog001_jnt")
        meshes.append(repair(replace(match, material=hull.material,
                                     uv=np.repeat(match.uv[:, :1], 3, axis=1))))
    full, medium, low, distant = meshes
    motors = glow(motors)
    return {0: [distant], 1: [distant], 2: [low], 3: [medium],
            5: [distant, motors, lights], 6: [low, motors, lights], 7: [medium, motors, lights],
            8: [full, motors], 9: [full, motors], 10: [lights]}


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


def repack(source: Parts, control: Parts, draws: dict, layout: bytes) -> Parts:
    raw, stream, old = source
    require(not stream, "Streamed ship geometry")
    meshes = table(raw, 100)
    stock = table(control[0], 100)
    require(len(meshes) == len(stock), "Native mesh count")
    surfaces = {id(s): s for group in draws.values() for s in group}
    gpu = bytearray()
    la, skin, rows, _ = C.encode(raw, list(surfaces.values()), layout, gpu)
    require(u(la, 352) <= 65535, "Combined ship vertex count")
    buffers = dict(zip(surfaces, rows, strict=True))
    layouts, skins, records = [la], [skin], []
    names = bindings(raw)
    for i, m in enumerate(meshes):
        slots = C.native.keys(raw, m)
        box = None
        if i in draws:
            parts = draws[i]
            points = np.concatenate([s.xyz for s in parts])
            box = C.native.box(struct.unpack_from("<7f", raw, m + 8), points)
            slots = tuple(next(k for k in slots if names[k] == s.material) for s in parts)
            groups = [(j, *buffers[id(s)][1:]) for j, s in enumerate(parts)]
            si = li = 0
        else:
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
                li = len(layouts)
                layouts.append(block)
        row = bytearray(C.native.mesh_record(raw, m, slots, groups, box))
        require(u(raw, m + 40) == u(control[0], stock[i] + 40), "Mesh identity changed")
        struct.pack_into("<I", row, 36, u(control[0], stock[i] + 36))
        struct.pack_into("<II", row, 56, si, li)
        records.append(bytes(row))
    points = np.concatenate([s.xyz for s in surfaces.values()])
    # The native vista attaches g_destroyer_engines to LOD0/1. r69 inherited the exterior
    # light descriptor here instead, leaving the independent glow array in the wrong space.
    out = C.append_tables(raw, {48: C.lod_table(control[0], points),
                                88: C.native.B.pointer_table(skins),
                                92: C.native.B.pointer_table(layouts),
                                100: C.mesh_table(raw, records)})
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
    descriptors = C.VC.lod_descriptors(raw)
    require(descriptors == C.VC.lod_descriptors(control[0]), "Ship LOD bindings")
    if name != FLEET:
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
            if s.material in (HULL, BRIDGE_HULL):
                worst = min(worst, float(corner_normals(s)[1].min()))
            if s.material in (HULL, BRIDGE_HULL, ENGINES, WINDOWS):
                in_box(struct.unpack_from("<7f", raw, mesh + 8), s.xyz)
                points.append(s.xyz)
            grouped[i].append(s)
    require(worst > .48, "Inverted or smoothed-through hull normal")
    xyz = np.concatenate(points)
    for lod in table(raw, 48):
        for i in range(u(raw, lod + 12)):
            foot = lod + u(raw, lod + 20 + 4 * (u(raw, lod + 16) + i))
            in_box(struct.unpack_from("<7f", raw, foot), xyz)
    levels = []
    for desc in descriptors:
        visible = [s for i in desc if u(raw, table(raw, 100)[i] + 36) != 14 for s in grouped[i]]
        body = [s for s in visible if s.material in (HULL, BRIDGE_HULL)]
        require(len(body) == 1, "Duplicated or missing hull")
        if name == FLEET:
            require(sum(s.material == WINDOWS for s in visible) == 1 and
                    sum(s.material == ENGINES for s in visible) == 1, "Duplicate fleet lights")
        levels.append(dict(descriptors=desc, faces=len(body[0].faces),
                           lengthMetres=float(np.ptp(body[0].xyz[:, 1]))))
    return dict(levels=levels, gpuBytes=len(payload[2]), minCornerDot=worst,
                bounds=[xyz.min(0).tolist(), xyz.max(0).tolist()])


def in_box(box, points):
    require((points.min(0) >= box[:3]).all() and (points.max(0) <= box[3:6]).all()
            and np.linalg.norm(points, axis=1).max() <= box[6], "Culling bound missed a vertex")


def resources(native: Native, pack: Archive) -> tuple[dict, dict]:
    old = {n: pack[n, UNIT].parts() for n in FINGERPRINTS}
    require(all(P.sha(ps[0]) == FINGERPRINTS[n] for n, ps in old.items()), "Different r69 ships")
    levels = [surface(old[EXTERIOR], i) for i in LEVELS]
    exterior = {i: [repair(s)] for i, s in zip(LEVELS, levels, strict=True)}
    exterior[1] = [glow(surface(old[EXTERIOR], 1))]
    vista = {i: [s.move(np.eye(3) * VISTA_SCALE, np.zeros(3)) for s in g]
             for i, g in exterior.items()}
    changes, report = {}, {}
    for n, draws in [(EXTERIOR, exterior), (VISTA, vista), (FLEET, fleet_draws(old[FLEET], levels))]:
        control = native.parts((n, UNIT))
        payload = repack(old[n], control, draws, C.layout_template(pack))
        stats = validate(payload, control, n)
        stats["oldGpuBytes"] = len(old[n][2])
        stats["scale"] = VISTA_SCALE if n == VISTA else 1.
        report[f"{n:016x}"] = stats
        changes[n, UNIT] = P.Generated(payload)
    # Use the active DX12 child layout on the seven high-gain engine glows. Their only
    # three r69 UNIT consumers are above. Leave window intensity and all roots alone.
    consumers = {n for (n, t), ref in pack.items() if t == UNIT and ENGINES in bindings(C.cpu(ref)).values()}
    require(consumers == set(old), "More units share the engine material")
    shader, _, _ = pack[WINDOWS, MAT].parts()
    source, _, _ = pack[ENGINES, MAT].parts()
    require(len(shader) == len(source) == 208 and shader[4:-16] == source[4:-16]
            and u(shader, 0) == 0x120, "Engine shader layout")
    changes[ENGINES, MAT] = P.Generated((shader[:-16] + struct.pack("<f", 12.) + source[-12:], b"", b""))
    return changes, report
