"""Self-contained Stormtrooper headgear for the admiral at the Galactic War table."""
from __future__ import annotations

from dataclasses import replace
from itertools import product
import struct

import numpy as np

import r70_assets as A
import r70_compile as C
import r70_finish as F
import r70_fleet as fleet
import r70_mesh as M
import r70_shape as shape
import r71_pelican as pelican
import visual_asset_audit as audit
from r70_assets import MAT, TEX, UNIT, P, V, require, table, u

ADMIRAL = 0x15678E360612B805
HUB = 0xFC5B6BFF0DB90AAB, fleet.PACKAGE
GENERIC = 0x9579D47B23904246
FIRE_SUPPORT = 0x5A646EEE21712C8E
SHELL = 0xE9CB891806505886
UNDERSUIT = 0xA1A65EF1E52E2326
ANCHOR = 0x4C3A8F75
GROUP = 0xDDF83B892394E370, M.murmur64("geometry_group")
HEAD, NECK, CHEST = M.thin("head"), M.thin("neck"), M.thin("chest")
SLOTS = {M.thin("stormtrooper_helmet"): SHELL, M.thin("neck_seal"): UNDERSUIT}

# Heights and elliptical half-width, back and front in the actor's bind frame (metres).
# The interchangeable face includes a flared neck down to z=1.495. End the seal inside
# the chin. A full oval above that height would cut through the recessed cheek pieces.
PROFILE = np.array([
    (1.481, .088, -.097, .080), (1.507, .110, -.112, .092),
    (1.526, .128, -.125, .081), (1.541, .134, -.126, .074),
    (1.555, .134, -.133, .063), (1.574, .131, -.139, .058),
    (1.590, .126, -.137, .060), (1.601, .121, -.124, .067),
    (1.610, .112, -.119, .091), (1.620, .096, -.108, .125),
    (1.640, .085, -.091, .128), (1.665, .090, -.090, .134)])


def lining() -> M.Surface:
    rings = []
    angles = np.arange(64) * (2 * np.pi / 64)
    ribs = [(z + dz, extra) for z in np.arange(1.530, 1.613, .011)
            for dz, extra in ((0., 0.), (.003, .0016), (.007, .0016), (.010, 0.))]
    for z, extra in sorted(ribs + [(z, 0.) for z in PROFILE[:, 0]]):
        w, back, front = (np.interp(z, PROFILE[:, 0], v) for v in PROFILE.T[1:])
        ridge = extra * np.sin(angles) ** 2
        rings.append(np.stack([(w + ridge) * np.cos(angles),
                               (front + back) / 2 + ((front - back) / 2 + ridge) * np.sin(angles),
                               np.full_like(angles, z)], axis=1))
    # The lower edge of the facial mesh follows the chest. Spinning the entire
    # collar with the head exposes skin behind the ears when the officer nods.
    inner = shape.loft(np.array(rings), UNDERSUIT, "chest")
    height = inner.xyz[:, 2]
    bands = [1.56, 1.59, 1.604, 1.618, 1.65]
    flex = np.interp(height, bands, [0, .1, .3, .65, 1])
    head = np.interp(height, bands, [0, 0, .01, .14, 1])
    inner.joints[:, :3] = [CHEST, NECK, HEAD]
    inner.weights[:, :3] = np.column_stack((1-flex, flex-head, head))
    return inner


def surfaces(parts: A.Parts) -> list[M.Surface]:
    # Native always-on type 3 has no garment LOD descriptors.
    return [M.load_group(parts, mesh, group, material, strict=True)
            for mesh, group, material in A.draws(parts[0])]


def check(parts: A.Parts, stock: bytes) -> dict:
    raw, stream, gpu = parts
    embedded = stock[:16] + bytes(8) + stock[24:]
    require(not stream and gpu and raw[16:24] == bytes(8) and P.unit_safe(parts, embedded)
            and raw[:16] == stock[:16] and raw[24:88] == stock[24:88]
            and raw[116:len(stock)] == stock[116:], "Officer hierarchy or attachment drift")
    pelican.check_parents(raw)
    report = audit.unit(raw)
    names, frames = M.graph(raw)
    require(not report["errors"] and report["nodes"] == 84 and report["meshes"] == [[82, 82]]
            and names[82] == ANCHOR and A.bindings(raw) == A.bindings(stock) | SLOTS,
            "Invalid admiral node or material")
    mesh, = table(raw, 100)
    require(struct.unpack_from("<6I", raw, mesh + 36) == (3, ANCHOR, 82, 82, 0, 0)
            and u(raw, mesh + 60) == 0 and len(table(raw, 92)) == 1, "Invalid admiral mesh")
    skin, = table(raw, 88)
    count, offset, nodes = struct.unpack_from("<3I", raw, skin)
    mapping = np.frombuffer(raw, "<u4", count, skin + nodes)
    binds = np.frombuffer(raw, "<f4", count * 16, skin + offset).reshape(-1, 4, 4)
    require(count == 3 and set(mapping) == {20, 74, 75} and set(names[mapping]) == {CHEST, HEAD, NECK}
            and C.native.remaps(raw, skin) == [(0, 1, 2)], "Officer skin palette")
    error = float(np.abs(binds @ frames[mapping] - np.eye(4)).max())
    require(error < 1e-5, "Officer inverse bind error")
    helmet, seal = surfaces(parts)
    require(helmet.material == SHELL and set(helmet.joints[helmet.weights > 0]) == {HEAD}
            and seal.material == UNDERSUIT and set(seal.joints[seal.weights > 0]) == {CHEST, HEAD, NECK},
            "Wrong helmet or seal attachment")
    uv = seal.uv[:, 0] * 256
    require((uv.min(0) >= [17, 147]).all() and (uv.max(0) <= [62, 168]).all(), "Seal outside undersuit")
    for draw in (helmet, seal):
        fleet.in_box(struct.unpack_from("<7f", raw, mesh + 8), draw.xyz)
    return dict(unit=f"{ADMIRAL:016x}", nodes=len(names), maxSkin=count, invalidParents=0,
                bindError=error, helmetFaces=len(helmet.faces), sealFaces=len(seal.faces),
                attachmentNodes=mapping.tolist(), gpuBytes=len(gpu))


def check_materials(native: A.Native, pack: A.Archive) -> None:
    """Both materials already draw on the adjacent fire-support NPC, independent of player gear."""
    hub = set(struct.iter_unpack("<QQ", native.parts(HUB)[0][16:]))
    crew = M.surfaces(pack[FIRE_SUPPORT, UNIT].parts())
    require(HUB not in pack and {(UNIT, ADMIRAL), (UNIT, FIRE_SUPPORT)} <= hub
            and {s.material for s in crew} == set(SLOTS.values()), "Bridge crew material drift")
    for material in SLOTS.values():
        raw = V.cpu(pack[material, MAT])
        root, = struct.unpack_from("<Q", raw, 24)
        slots = dict(V.textures(raw))
        require(root == 0x7712EE7808E0EC50 and slots.keys() == {V.DIFFUSE, F.NORMAL, F.ORM}
                and all((n, TEX) in pack for n in slots.values()), "Officer material closure")
    atlas = dict(V.textures(V.cpu(pack[UNDERSUIT, MAT])))[V.DIFFUSE]
    color = np.asarray(F.top(pack[atlas, TEX].parts()))
    scale = len(color)//256
    swatch = color[145*scale:170*scale, 15*scale:64*scale, :3]
    require(12 < np.median(swatch) < 40 and np.percentile(swatch, 99) < 60, "Undersuit patch changed")


def resource(native: A.Native, pack: A.Archive) -> P.Generated:
    stock, stream, gpu = native.parts((ADMIRAL, UNIT))
    require((stock, stream, gpu) == pack[ADMIRAL, UNIT].parts() and not stream and not gpu
            and struct.unpack_from("<QQ", stock, 8) == (GENERIC, GROUP[0])
            and all(not u(stock, i) for i in (88, 92, 96, 100)), "Unexpected admiral rig")
    template = native.parts((GENERIC, UNIT))[0]
    source, = table(template, 100)
    # The two actors have different helper sockets 78..81. The anchor, head and neck agree.
    common = [*range(78), 82]
    names, frames = M.graph(template)
    target, world = M.graph(stock)
    require(np.array_equal(names[common], target[common])
            and np.allclose(frames[common], world[common], atol=1e-7, rtol=0)
            and u(template, source + 40) == ANCHOR, "Incompatible human mesh anchor")
    check_materials(native, pack)
    helmet, = [s for s in M.surfaces(pack[FIRE_SUPPORT, UNIT].parts()) if s.material == SHELL]
    # Give the longest nose and widest ears clearance without moving the head joint.
    shell = shape.rigid(helmet, "head").move(np.diag([1.035, 1.045, 1.]), np.zeros(3), [0, .007, 0])
    draws = shape.merge([shell, lining(), shape.lining(shell, UNDERSUIT)])
    # Map both seal pieces into the fire-support suit's black textile island, including the caps.
    draws[1].uv[:] = (draws[1].uv * [18, 14] + [26, 154]) / 256
    data = bytearray()
    layout, skin, rows, slots = C.encode(stock, draws, C.layout_template(pack), data)
    require(slots == list(SLOTS.values()), "Unexpected officer group order")
    points = np.concatenate([s.xyz for s in draws])
    bounds = C.native.box(struct.unpack_from("<7f", template, source + 8), points)
    mesh = bytearray(C.native.mesh_record(template, source, tuple(SLOTS), rows, bounds))
    struct.pack_into("<II", mesh, 56, 0, 0)
    pointer = C.native.B.pointer_table
    raw = C.append_tables(stock[:16] + bytes(8) + stock[24:], {
        88: pointer([skin]), 92: pointer([layout]), 96: struct.pack("<4I", 1, 0, 0, 0),
        100: C.mesh_table(template, [mesh]), 112: fleet.material_table(A.bindings(stock) | SLOTS)})
    parts = raw, b"", bytes(data)
    check(parts, stock)
    return P.Generated(parts)


def turn(raw: bytes, yaw: int, pitch: int) -> dict:
    """Synthetic head pose, with one third of the rotation at the neck and the rest at the head."""
    names, frames = M.graph(raw)

    def pivot(joint, fraction):
        i, = np.flatnonzero(names == joint)
        point = frames[i, 3, :3]
        mat = np.eye(4)
        mat[:3, :3] = (shape.rz(yaw*fraction) @ shape.rx(pitch*fraction)).T
        mat[3, :3] = point - point @ mat[:3, :3]
        return mat

    neck = pivot(NECK, 1/3)
    return {CHEST: np.eye(4), NECK: neck, HEAD: pivot(HEAD, 2/3) @ neck}


def pose(surface: M.Surface, transforms: dict) -> M.Surface:
    xyz, normal = np.zeros_like(surface.xyz), np.zeros_like(surface.normal)
    for joint, mat in transforms.items():
        weight = np.where(surface.joints == joint, surface.weights, 0).sum(1, keepdims=True)
        xyz += weight * (surface.xyz @ mat[:3, :3] + mat[3, :3])
        normal += weight * (surface.normal @ mat[:3, :3])
    return replace(surface, xyz=xyz, normal=M.normalize(normal))


def face_vertices(raw: bytes, group: bytes, gpu: bytes, owner: int, transforms: dict) -> np.ndarray:
    """Decode the stock facial skin for fit measurement only. It is never emitted in the patch."""
    face = 0x890435CD
    count = u(group, owner)
    ids = struct.unpack_from(f"<{count}I", group, owner + 4)
    at = owner + u(group, owner + 4 + 4 * (count + ids.index(face)))
    layout = table(group, 12)[u(group, at)]
    attrs = M.attributes(group, layout)
    stride = u(group, layout + 356)
    vo, vb, io, ib = struct.unpack_from("<4I", group, layout + 416)
    require(u(group, layout + 396) == 0 and attrs[0, 0][0] == 2 and attrs[7, 0][0] == 35
            and attrs[6, 0][0] == 28, "Unexpected face layout")
    mesh, = (m for m in table(raw, 100) if u(raw, m + 40) == face)
    skin = table(raw, 88)[u(raw, mesh + 56)]
    bones, matrices, nodes, palettes = struct.unpack_from("<4I", raw, skin)
    binds = np.frombuffer(raw, "<f4", bones * 16, skin + matrices).reshape(-1, 4, 4)
    names, world = M.graph(raw)
    parents = np.frombuffer(raw, "<u2", len(names)*2, u(raw, 52) + 16 + len(names)*128)[1::2]
    motion = np.tile(np.eye(4), (len(names), 1, 1))
    for i, name in enumerate(names):
        require(parents[i] < i or i == 0, "Unordered face rig")
        motion[i] = transforms.get(name, motion[parents[i]])
    frames = binds @ (world @ motion)[np.frombuffer(raw, "<u4", bones, skin + nodes)]
    points = []
    for i in range(u(group, at + 40)):
        g = at + u(group, at + 44) + 24*i
        _, base, span, first, size, palette = struct.unpack_from("<6I", group, g)
        require((base+span)*stride <= vb and 2*(first+size) <= ib and palette < u(raw, skin+palettes),
                "Native face group bounds")
        used = np.unique(np.frombuffer(gpu, "<u2", size, io+2*first))
        require(used.max() < span, "Native face indices")

        def field(channel, width, dtype):
            return np.ndarray((span, width), dtype, gpu, vo+base*stride+attrs[channel, 0][1],
                              (stride, np.dtype(dtype).itemsize))[used]

        xyz, weights, joints = field(0, 3, "<f4"), field(7, 4, "<f2"), field(6, 4, "u1")
        offset, length = struct.unpack_from("<II", raw, skin + palettes + 4 + 8*palette)
        mapping = np.frombuffer(raw, "<u4", length, skin + palettes + offset)
        require(mapping.max() < bones and joints.max() < length and (weights >= 0).all()
                and np.max(abs(weights.sum(1) - 1)) < .002, "Native facial skin")
        transform = np.einsum("ni,nijk->njk", weights.astype("f"), frames[mapping[joints]])
        points.append(np.einsum("ni,nij->nj", xyz, transform[:, :3, :3]) + transform[:, 3, :3])
    return np.concatenate(points)


def check_crew(native: A.Native, pack: A.Archive, parts: A.Parts) -> dict:
    """Depth-test all interchangeable male faces against the serialized shell and ribbed cuff."""
    group, _, gpu = native.parts(GROUP)
    total = u(group, 8)
    owners = {struct.unpack_from("<Q", group, 24+16*i)[0]: u(group, 16 + 16*total + 4*i)
              for i in range(total)}
    crew = {0x5810FA4E5BFA1174, 0xD87D04AACBC0269C, 0xE9B891F3EAA0D606, 0xCDCA29C351EA71D8}
    require(crew <= owners.keys(), "Missing service technician or deck officer")
    heads, candidates = [], []
    for uid, owner in owners.items():
        key = uid, UNIT
        if not native.providers(key):
            continue
        raw = native.parts(key)[0]
        if len(M.graph(raw)[0]) == 179:
            heads.append(uid)
            if struct.unpack_from("<Q", raw, 8)[0] == 0xD5E88ECAE6E36081:
                candidates.append((raw, owner))
        elif uid not in crew:
            continue
        require(key not in pack and not audit.unit(raw)["errors"], f"Altered crew rig {uid:016x}")
        pelican.check_parents(raw)
    require(len(candidates) == 15 and len(heads) >= 25, "Missing native face variants")
    draws = surfaces(parts)
    poses = []
    for yaw, pitch in product((0, -35, 35), (0, -14, 14)):
        transforms = turn(parts[0], yaw, pitch)
        points = np.concatenate([face_vertices(raw, group, gpu, owner, transforms) for raw, owner in candidates])
        require(np.isfinite(points).all(), "Invalid face positions")
        helmet, seal = (pose(s, transforms) for s in draws)
        margins = depth_test(helmet, seal, points)
        poses.append(dict(yaw=yaw, pitch=pitch, minDepthMetres=margins))
    return dict(untouchedCrew=[f"{uid:016x}" for uid in sorted(crew)], nativeHeads=len(heads),
                maleVariants=len(candidates), samples=len(points), exposedVertices=0, poses=poses)


def depth_test(helmet, seal, points):
    gear = np.concatenate([helmet.xyz, seal.xyz])
    faces = np.concatenate([helmet.faces, seal.faces + len(helmet.xyz)])
    margins = {}
    for angle in range(0, 360, 45):
        a = np.deg2rad(angle)
        axes = np.array([[np.cos(a), 0, np.sin(a)], [-np.sin(a), 0, np.cos(a)], [0, 1, 0]])

        def project(vertices):
            view = vertices @ axes
            view[:, :2] = (view[:, :2] + [.25, -1.44]) * 1280
            return view

        shell = project(gear)
        keep, ids, bary = F.raster(shell, faces, 640, 640)
        depth = np.full(keep.size, -np.inf)
        depth[keep] = np.einsum("ij,ij->i", bary, shell[faces[ids], 2])
        samples = project(points)
        x, y = np.rint(samples[:, :2]).astype(int).T
        require(x.min() >= 0 and x.max() < 640 and y.min() >= 0 and y.max() < 640, "Face outside depth map")
        distances = depth[x + y*640] - samples[:, 2]
        require(distances.min() > 0, f"Exposed native face at {angle} degrees")
        margins[str(angle)] = float(distances.min())
    return margins
