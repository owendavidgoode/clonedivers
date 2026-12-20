"""Compile skinned garment surfaces while retaining native hierarchies, sockets and physics."""
from __future__ import annotations

import struct

import numpy as np

from r70_assets import Archive, P, Parts, UNIT, bindings, cpu, require, table, u
import imperial_pack as native
import r70_mesh as M
from r70_mesh import Surface, VC, normalize, thin

VERTEX = np.dtype([("color", "u1", 4), ("xyz", "<f4", 3), ("nt", "<u4"),
                   ("uv", "<f2", (3, 2)), ("weights", "<f2", 4), ("ids", "u1", 4)])
VISIBLE = (9, 11, 265, 267)
DRAW = VISIBLE + (2, 10)


def layout_template(pack: Archive) -> bytes:
    raw = cpu(pack[0x8cbcdfdb0508f727, UNIT])
    pos = table(raw, 92)[-1]
    require(M.attributes(raw, pos) == {
        (5, 0): (4, 0), (0, 0): (2, 4), (1, 0): (30, 16),
        (4, 0): (33, 20), (4, 1): (33, 24), (4, 2): (33, 28),
        (7, 0): (35, 32), (6, 0): (28, 40)}, "AC-2 vertex declaration changed")
    return raw[pos:pos + 448]


def packed_frame(surface: Surface) -> np.ndarray:
    """Stingray OCT10 normal, diamond10 UV tangent and mirrored bitangent sign."""
    indices = surface.faces
    a, b, c = surface.xyz[indices].astype(float).transpose(1, 0, 2)
    x, y, z = surface.uv[indices, 0].astype(float).transpose(1, 0, 2)
    e1, e2 = b - a, c - a
    d1, d2 = y - x, z - x
    det = d1[:, 0] * d2[:, 1] - d1[:, 1] * d2[:, 0]
    area = np.linalg.norm(np.cross(e1, e2), axis=1)
    scale = np.divide(area, det, out=np.zeros_like(area), where=abs(det) >= 1e-12)[:, None]

    def accumulate(tri: np.ndarray) -> np.ndarray:
        summed = np.zeros(surface.xyz.shape)
        for v in indices.T:
            np.add.at(summed, v, tri * scale)
        return summed

    t = accumulate(e1 * d2[:, 1:] - e2 * d1[:, 1:])
    bt = accumulate(e2 * d1[:, :1] - e1 * d2[:, :1])
    bits = M.pack_normals(surface.normal)
    n = M.normals(bits).astype(float)
    x, y, z = n.T
    zero = np.zeros_like(x)
    use_y = (abs(z) < abs(y)) ^ (abs(abs(x) - 1) < 1e-6)
    base = normalize(np.where(use_y[:, None], np.stack((y, -x, zero), axis=1),
                              np.stack((z, zero, -x), axis=1)))
    tangent = t - n * np.sum(n * t, axis=1, keepdims=True)
    t = np.where(np.linalg.norm(tangent, axis=1, keepdims=True) < 1e-10, base, normalize(tangent))
    cos = np.sum(t * base, axis=1)
    sin = np.sum(t * np.cross(base, n), axis=1)
    fraction = cos / (abs(cos) + abs(sin)).clip(1e-10)
    angle = np.where(sin <= 0, fraction + 1, 3 - fraction) * .25
    rotation = np.floor(np.clip(angle, 0, 1) * 1023 + .5).astype("<u4")
    sign = np.where(np.sum(np.cross(n, t) * bt, axis=1) < 0, 3, 0).astype("<u4")
    return bits | (rotation << 20) | (sign << 30)


def aligned_append(buffer: bytearray, block: bytes, alignment: int) -> int:
    buffer.extend(bytes(-len(buffer) % alignment))
    at = len(buffer)
    buffer.extend(block)
    return at


def append_tables(raw: bytes, blocks: dict[int, bytes]) -> bytes:
    out = bytearray(raw)
    for field, block in blocks.items():
        struct.pack_into("<I", out, field, aligned_append(out, block, 16))
    return bytes(out)


def mesh_table(raw: bytes, records: list[bytes]) -> bytes:
    n = len(table(raw, 100))
    names = struct.unpack_from(f"<{n}I", raw, u(raw, 100) + 4 + 4 * n)
    return native.B.pointer_table(records, names)


def lod_table(raw: bytes, points: np.ndarray | None, *, garment: bool = False) -> bytes:
    """Keep ship thresholds intact. Garments cover the bridge camera through the last draw."""
    records = []
    for pos in table(raw, 48):
        feet, levels = struct.unpack_from("<II", raw, pos + 12)
        row = bytearray(raw[pos:pos + 20 + 4 * (feet + levels)])
        groups = []
        for i in range(levels):
            at = pos + u(row, 20 + 4 * i)
            count = u(raw, at + 8)
            groups.append(raw[at:at + 12 + 4 * count])
        first = next((i for i, block in enumerate(groups) if u(block, 8)), 0)
        for i, block in enumerate(groups):
            struct.pack_into("<I", row, 20 + 4 * i, len(row))
            high, low = struct.unpack_from("<ff", block)
            if garment:
                if i <= first:
                    high = max(high, 100.)
                if i < first:
                    low = max(struct.unpack_from("<f", groups[i + 1])[0], 100.)
                if i == levels - 1 and u(block, 8):
                    low = 0.
            row.extend(struct.pack("<ff", high, low) + groups[max(i, first)][8:])
        for i in range(feet):
            field = 20 + 4 * (levels + i)
            start = pos + u(row, field)
            struct.pack_into("<I", row, field, len(row))
            box = struct.unpack_from("<7f", raw, start)
            if points is not None:
                box = native.box(box, points)
            row.extend(struct.pack("<7f", *box) + raw[start + 28:start + 40])
        records.append(bytes(row))
    require(records, "Missing LOD record")
    return native.B.pointer_table(records)


def encode(raw: bytes, surfaces: list[Surface], layout: bytes, gpu: bytearray,
           canonical_world: dict[int, np.ndarray] | None = None) -> tuple:
    """Store each surface in its own 16-bit draw, with one exact target joint palette."""
    names, world = M.graph(raw)
    joints = np.unique(np.concatenate([s.joints[s.weights > 0] for s in surfaces]))
    require(0 < len(joints) <= 64, "Skin palette capacity")
    nodes = []
    for joint in joints:
        matches = np.flatnonzero(names == joint)
        require(len(matches) == 1, f"Missing or ambiguous target joint {joint:08x}")
        nodes.append(matches[0])
    n = len(nodes)
    # An exported scene pose is not necessarily the player's bind pose. Resolve
    # by joint name, retaining the unit's own basis for local helpers and ships.
    rest = world[nodes] if canonical_world is None else np.stack([
        canonical_world.get(int(names[i]), world[i]) for i in nodes])
    binds = np.linalg.inv(rest.astype(float)).astype("<f4")
    if canonical_world is not None:
        require(np.allclose(binds @ rest, np.eye(4), atol=1e-5, rtol=0), "Invalid inverse bind")
    header = (struct.pack("<4I", n, 16, 16 + 64 * n, 16 + 68 * n) + binds.tobytes()
              + np.asarray(nodes, "<u4").tobytes())
    skin = native.skin_record(header, 0, [tuple(range(n))])

    slots = list(dict.fromkeys(s.material for s in surfaces))
    vertices, indices, rows = bytearray(), bytearray(), []
    for s in surfaces:
        require(0 < len(s.xyz) <= 65535 and s.faces.size and s.faces.shape[1] == 3
                and s.faces.min() >= 0 and s.faces.max() < len(s.xyz), "Surface index bounds")
        require(np.isfinite(s.xyz).all() and np.isfinite(s.uv).all()
                and np.isfinite(s.normal).all() and np.linalg.norm(s.normal, axis=1).min() > .9,
                "Invalid vertex data")
        require(np.isfinite(s.weights).all() and s.weights.min() >= 0
                and s.weights.sum(1).min() > 0, "Invalid source weights")
        v = np.zeros(len(s.xyz), VERTEX)
        v["color"], v["xyz"], v["nt"], v["uv"] = s.color, s.xyz, packed_frame(s), s.uv
        mask = s.weights > 0
        v["ids"][mask] = np.searchsorted(joints, s.joints[mask])
        v["weights"] = s.weights / s.weights.sum(axis=1, keepdims=True)
        require(np.isfinite(v["uv"]).all() and np.isfinite(v["xyz"]).all(), "Vertex overflow")
        rows.append((slots.index(s.material), len(vertices) // VERTEX.itemsize, len(v),
                     len(indices) // 2, s.faces.size, 0))
        vertices.extend(v.tobytes())
        indices.extend(s.faces.astype("<u2").tobytes())

    la = bytearray(layout)
    struct.pack_into("<2I", la, 352, len(vertices) // VERTEX.itemsize, VERTEX.itemsize)
    struct.pack_into("<2I", la, 392, len(indices) // 2, 0)
    struct.pack_into("<4I", la, 416, aligned_append(gpu, vertices, 64), len(vertices),
                     aligned_append(gpu, indices, 64), len(indices))
    return bytes(la), skin, rows, slots


def helpers(parts: Parts, stock: bytes) -> Parts:
    """Make the inherited type-0 box and hull records as strict as the live draws.

    Keep their format, graph and triangles. A few r69 records have an index
    span from before UV splitting, or a dummy weight stored in every lane.
    """
    raw, stream, gpu = parts
    main, gpu = bytearray(raw), bytearray(gpu)
    for m in table(raw, 100):
        if u(raw, m + 36) != 0:
            continue
        for j, row in enumerate(native.groups(raw, m)):
            if not row[4]:
                continue
            gr = m + u(raw, m + 124) + 24 * j
            la = table(raw, 92)[u(raw, m + 60)]
            nv, stride = struct.unpack_from("<II", raw, la + 352)
            vo, vb, io, ib = struct.unpack_from("<4I", raw, la + 416)
            size = nv * stride
            if size != vb:
                require(0 < vb - size < 16 and not any(gpu[vo + size:vo + vb]), "Hull padding")
                struct.pack_into("<I", main, la + 420, size)
            width = u(raw, la + 396)
            ix = np.frombuffer(gpu, "<u4" if width else "<u2", row[4], io + (2 << width) * row[3])
            if ix.max() >= row[2]:
                require(row[1] == 0 and row[2] == 439 and ix.max() + 1 == nv and nv in (521, 529),
                        "Unexpected UV split")
                struct.pack_into("<I", main, gr + 8, nv)
            if u(raw, m + 56) == 0xffffffff:
                continue
            fmt, off = M.attributes(raw, la)[7, 0]
            if fmt == 0:
                w = np.ndarray(nv, "<f4", gpu, vo + off, (stride,))
                w[w == 0] = 1
            elif fmt in (33, 35):
                # The left KX helper uses two half floats. Six vertices
                # repeat a single valid bone ID but assign it zero weight.
                lanes = 2 if fmt == 33 else 4
                w = np.ndarray((nv, lanes), "<f2", gpu, vo + off, (stride, 2))
                mask = (w == 0).all(1) | (w == 1).all(1)
                w[mask] = 0
                w[mask, 0] = 1
            elif fmt == 29:
                w = np.ndarray(nv, "<u4", gpu, vo + off, (stride,))
                w[(w & 0x3fffffff) == 0] |= 1023
            if fmt in (29, 33):
                # Arm helpers can retain the original clavicle translation.
                si = table(raw, 88)[u(raw, m + 56)]
                n, mo, bo, _ = struct.unpack_from("<4I", raw, si)
                world = M.graph(raw)[1][np.frombuffer(raw, "<u4", n, si + bo)]
                bind = np.frombuffer(main, "<f4", n * 16, si + mo).reshape(n, 4, 4)
                rest = bind @ world
                if n == 8 and P.sha(stock) in {
                    "4cfe190d3ed47d7dd74392e9aada38172dc492170de1dbb162b131ec205d91a2",
                    "98af6da1eae2d0104740c10f920d9df3f61d2c05e81f7100c482e6edcc163cb4",
                }:
                    # TG-8's two left bells have the same 1.11 degree clavicle
                    # yaw in joints 5..7. Restore those binds on the helper copy.
                    delta = np.linalg.inv(rest[0]) @ rest[5:]
                    expected = [[.99981, .0194, 0, 0], [-.0194, .99981, 0, 0],
                                [0, 0, 1, 0], [.00004, .0014, 0, 1]]
                    require(np.allclose(delta, expected, atol=1e-5), "TG-8 helper basis")
                    bind[5:] = rest[0] @ np.linalg.inv(world[5:].astype(float))
                    rest = bind @ world
                if not np.allclose(rest, rest[0], atol=3e-5):
                    require(np.max(abs(rest - rest[0])) < .015, "Helper pose drift")
                    bind[:] = rest[0] @ np.linalg.inv(world.astype(float))
    result = bytes(main), stream, bytes(gpu)
    require(P.unit_safe(result, stock), "Changed native nonvisual data")
    return result


def rest_graph(raw: bytes, skin: bytes, canonical_world: dict[int, np.ndarray]) -> bytes:
    """Keep strict rest-space readers in sync with the player's inverse binds.

    O-3 exports a posed left arm. A few collars also export a rotated head.
    Only replace a divergent skeletal branch, never the kit or mesh hierarchy.
    """
    names, world = M.graph(raw)
    count, mo, bo = struct.unpack_from("<3I", skin)
    nodes = np.frombuffer(skin, "<u4", count, bo)
    binds = np.frombuffer(skin, "<f4", count * 16, mo).reshape(-1, 4, 4)
    frames = binds @ world[nodes]
    if np.allclose(frames, frames[0], atol=1e-5, rtol=0):
        return raw

    base, n = u(raw, 52), len(names)
    graph = bytearray(raw[base:base + 16 + 136 * n])
    parents = np.frombuffer(graph, "<u4", n, 16 + 128 * n) >> 16
    local = np.frombuffer(graph, "<f4", n * 16, 16).reshape(n, 16)
    rest = np.frombuffer(graph, "<f4", n * 16, 16 + 64 * n).reshape(n, 4, 4)
    changed = set()
    roots = thin("boss"), thin("head")
    for i, (name, parent) in enumerate(zip(names, parents, strict=True)):
        if name not in roots and parent not in changed:
            continue
        target = canonical_world.get(int(name))
        if target is None or np.allclose(target, world[i], atol=1e-5, rtol=0):
            continue
        require(parent < i and np.allclose(local[i, 12:15], 1), "Unexpected skeletal parent or scale")
        relative = target @ np.linalg.inv(rest[parent].astype(float))
        local[i, :9], local[i, 9:12] = relative[:3, :3].ravel(), relative[3, :3]
        rest[i] = target
        changed.add(i)
    require(np.allclose(binds @ rest[nodes], np.eye(4), atol=1e-5, rtol=0), "Unresolved garment pose")
    return append_tables(raw, {52: graph})


def shoulder_lods(raw: bytes, medic: bytes) -> bytes:
    """TR-117 lacks the CM-14 culling box. Their other four meshes and bind graphs match."""
    a, b = M.graph(raw), M.graph(medic)
    target, donor = table(raw, 100), table(medic, 100)
    require(np.array_equal(a[0], b[0]) and np.allclose(a[1], b[1], atol=1e-6)
            and [u(raw, m + 40) for m in target] == [u(medic, m + 40) for m in donor[1:]]
            and [u(raw, m + 36) for m in target] == [2, 1, 1, 1]
            and [u(medic, m + 36) for m in donor] == [0, 2, 9, 9, 9]
            and not table(raw, 48) and VC.lod_descriptors(medic) == [[4], [3], [2]],
            "Mismatched left shoulder graphs")
    pos, = table(medic, 48)
    require(struct.unpack_from("<II", medic, pos + 12) == (1, 3)
            and u(medic, pos + 32) == 84, "Changed CM-14 LOD record")
    lod = bytearray(medic[pos:pos + 124])
    for i in range(3):
        struct.pack_into("<I", lod, u(lod, 20 + i * 4) + 12, 3 - i)
    meshes = []
    for m, paired in zip(target, donor[1:], strict=True):
        row = bytearray(native.mesh_record(raw, m, native.keys(raw, m), native.groups(raw, m)))
        struct.pack_into("<I", row, 36, u(medic, paired + 36))
        meshes.append(bytes(row))
    return append_tables(raw, {48: native.B.pointer_table([lod]), 100: mesh_table(raw, meshes)})


def compile_garment(stock: Parts, surfaces: list[Surface], layout: bytes,
                    canonical_world: dict[int, np.ndarray] | None = None) -> Parts:
    """Share the serialized visual buffer across the original character draw distances."""
    raw, stream, old = stock
    require(not stream and not any(raw[16:24]), "External garment geometry")
    meshes = table(raw, 100)
    require({u(raw, m + 36) for m in meshes} <= set(DRAW + (0, 256)), "Unexpected garment type")
    levels = VC.lod_descriptors(raw)
    require(levels and all(len(v) <= 1 for v in levels), "Ambiguous LOD draw selection")
    if not surfaces:
        # An overlay UNIT must remain selectable, but must not draw a second arm/torso.
        cleaned = []
        for m in meshes:
            groups = native.groups(raw, m)
            if u(raw, m + 36) in DRAW:
                groups = [row[:4] + (0, row[5]) for row in groups]
            cleaned.append(native.mesh_record(raw, m, native.keys(raw, m), groups))
        # Helpers can need a corrected layout length or bind transform.
        # Always isolate their tables from the retained original prefix.
        skins = [native.skin_record(raw, at, native.remaps(raw, at)) for at in table(raw, 88)]
        layouts = [raw[at:at + 448] for at in table(raw, 92)]
        out = append_tables(raw, {48: lod_table(raw, None, garment=True),
                                  88: native.B.pointer_table(skins), 92: native.B.pointer_table(layouts),
                                  100: mesh_table(raw, cleaned)})
        parts = out, b"", old
        return helpers(parts, raw)

    gpu = bytearray()
    la, skin, rows, materials = encode(raw, surfaces, layout, gpu, canonical_world=canonical_world)
    if canonical_world is not None:
        raw = rest_graph(raw, skin, canonical_world)
    points = np.concatenate([s.xyz for s in surfaces])
    mapping = {thin(f"empire_r70_{mat:016x}"): mat for mat in materials}
    require(len(mapping) == len(materials), "Material slot collision")
    layouts, skins, records = [la], [skin], []
    for m in meshes:
        if u(raw, m + 36) in DRAW:
            box = native.box(struct.unpack_from("<7f", raw, m + 8), points)
            mesh = bytearray(native.mesh_record(raw, m, tuple(mapping)[:len(materials)], rows, box))
            si = li = 0
        else:
            # The non-rendering box/hull is still referenced by the native hierarchy.
            slots = native.keys(raw, m)
            for slot in slots:
                if slot in bindings(raw):
                    require(slot not in mapping or mapping[slot] == bindings(raw)[slot], "Slot collision")
                    mapping[slot] = bindings(raw)[slot]
            mesh = bytearray(native.mesh_record(raw, m, slots, native.groups(raw, m)))
            si, li = struct.unpack_from("<ii", raw, m + 56)
            if si >= 0:
                sa = table(raw, 88)[si]
                si = len(skins)
                skins.append(native.skin_record(raw, sa, native.remaps(raw, sa)))
            at = table(raw, 92)[li]
            copy = bytearray(raw[at:at + 448])
            for field in (416, 424):
                start, size = struct.unpack_from("<II", copy, field)
                require(start + size <= len(old), "Helper draw extent")
                struct.pack_into("<I", copy, field, aligned_append(gpu, old[start:start + size], 64))
            li = len(layouts)
            layouts.append(bytes(copy))
        struct.pack_into("<ii", mesh, 56, si, li)
        records.append(bytes(mesh))
    count = len(mapping)
    out = append_tables(raw, {
        48: lod_table(raw, points, garment=True), 88: native.B.pointer_table(skins),
        92: native.B.pointer_table(layouts), 100: mesh_table(raw, records),
        112: struct.pack(f"<I{count}I{count}Q", count, *mapping, *mapping.values())})
    parts = helpers((out, b"", bytes(gpu)), stock[0])
    require(next(level for level in VC.lod_descriptors(out) if level), "No visible LOD")
    decoded = M.surfaces(parts, strict=True)
    require(len(decoded) == len(surfaces), "Lost garment group")
    # Strict decoding already verifies one common frame for the entire palette.
    # AC-2, for example, exports every joint 0.137 mm above the player origin.
    # Compare the readback in the same frame without baking that offset into the IBM.
    offset = np.zeros(3)
    if canonical_world is not None:
        names, world = M.graph(out)
        node = u(skin, u(skin, 8))
        rest = canonical_world.get(int(names[node]), world[node])
        offset = world[node, 3, :3] - rest[3, :3]
        require(np.linalg.norm(offset) < .001, "Unexpected garment origin")
    for s, check in zip(surfaces, decoded, strict=True):
        require(check.material == s.material and np.array_equal(check.faces, s.faces)
                and np.allclose(check.xyz, s.xyz + offset, atol=2e-5)
                and np.min(np.sum(check.normal * s.normal, axis=1)) > .9999, "Garment round trip")
    return parts
