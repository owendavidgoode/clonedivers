"""Small garment details in bind-space metres. No skeleton edits or simulation data."""
from __future__ import annotations

from dataclasses import replace

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components

from r70_assets import require
from r70_mesh import Surface, normalize, thin


def rx(angle: float) -> np.ndarray:
    a = np.radians(angle)
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def rz(angle: float) -> np.ndarray:
    a = np.radians(angle)
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def rigid(surface: Surface, bone: str | int) -> Surface:
    weights = np.zeros_like(surface.weights)
    joints = np.zeros_like(surface.joints)
    weights[:, 0], joints[:, 0] = 1, thin(bone) if isinstance(bone, str) else int(bone)
    return replace(surface, weights=weights, joints=joints)


def anchor(s: Surface) -> Surface:
    """Rigidly attach a separate hard part to its most influential joint."""
    bones, index = np.unique(s.joints, return_inverse=True)
    influence = np.bincount(index.ravel(), weights=s.weights.ravel())
    return rigid(s, int(bones[influence.argmax()]))


def between(s: Surface, low: str, high: str, alpha: np.ndarray) -> Surface:
    s = rigid(s, low)
    a = np.clip(alpha, 0, 1)
    s.joints[:, 1] = thin(high)
    s.weights[:, 0], s.weights[:, 1] = 1 - a, a
    return s


def islands(s: Surface) -> list[Surface]:
    """Weld only for classification, keeping normal/UV seam vertices independent."""
    _, rep = np.unique(np.rint(s.xyz * 10000).astype(int), axis=0, return_inverse=True)
    tri = rep[s.faces]
    x = tri.ravel()
    y = np.roll(tri, 1, axis=1).ravel()
    n, label = connected_components(coo_matrix((np.ones(len(x)), (x, y))), directed=False)
    return [s.subset(label[tri[:, 0]] == i) for i in range(n)]


def merge(parts: list[Surface]) -> list[Surface]:
    result = []
    for mat in dict.fromkeys(s.material for s in parts):
        group = [s for s in parts if s.material == mat]
        offsets = np.cumsum([0] + [len(s.xyz) for s in group])
        faces = np.concatenate([s.faces + k for s, k in zip(group, offsets)])

        def join(attr):
            return np.concatenate([getattr(s, attr) for s in group])

        result.append(Surface(mat, join("xyz"), join("normal"), join("uv"), faces,
                              join("weights"), join("joints"), join("color")))
    return result


def split_creases(s: Surface) -> Surface:
    """Retain smooth authored normals. Split corners that span a hard return or visor lip."""
    a, b, c = s.xyz.astype("<f4")[s.faces].astype(float).transpose(1, 0, 2)
    face = np.cross(b - a, c - a)
    face /= np.linalg.norm(face, axis=1, keepdims=True)
    normal = s.normal.copy()
    bad = np.einsum("ik,ijk->ij", face, normal[s.faces]) < .76
    if not bad.any():
        return s
    # Prefer a common vertex normal wherever every incident face agrees.
    mean = np.zeros_like(normal)
    np.add.at(mean, s.faces, face[:, None, :])
    mean = normalize(mean)
    share = np.zeros(len(normal), bool)
    share[s.faces[bad]] = True
    share[s.faces[np.einsum("ik,ijk->ij", face, mean[s.faces]) < .76]] = False
    normal[share] = mean[share]
    f, corner = np.nonzero(bad & ~share[s.faces])
    if not len(f):
        return replace(s, normal=normal)
    # Duplicate only the failing corners. The UVs and skin weights at the
    # two sides of a crease must still match exactly during animation.
    ids = np.r_[np.arange(len(normal)), s.faces[f, corner]]
    faces = s.faces.copy()
    faces[f, corner] = len(normal) + np.arange(len(f))
    split = Surface(s.material, s.xyz[ids], np.vstack((normal, face[f])), s.uv[ids],
                    faces, s.weights[ids], s.joints[ids], s.color[ids])
    return split.subset(np.ones(len(faces), bool))


def loft(points: np.ndarray, mat: int, bone: str, closed: bool = True,
         caps: bool = True, tiles: tuple = (2, 1)) -> Surface:
    """Ordered horizontal rings, CCW from above. Split the UV seam and lid normals."""
    rows, count = points.shape[:2]
    if closed:
        around = np.roll(points, -1, axis=1) - np.roll(points, 1, axis=1)
    else:
        around = np.gradient(points, axis=1)
    n = normalize(np.cross(around, np.gradient(points, axis=0)))
    columns = count + int(closed)
    walk = np.arange(columns) % count
    xyz = points[:, walk].reshape(-1, 3)
    norms = n[:, walk].reshape(-1, 3)
    uv = np.stack(np.meshgrid(np.linspace(0, tiles[0], columns),
                              np.linspace(0, tiles[1], rows)), axis=2).reshape(-1, 2)
    start = np.arange(rows * columns).reshape(rows, columns)[:-1, :-1].ravel()
    faces = [np.stack((start, start + 1, start + columns), axis=1),
             np.stack((start + 1, start + columns + 1, start + columns), axis=1)]
    if caps:
        require(closed, "Lids on open panel")
        for i in (0, -1):
            ring = points[i]
            center = ring.mean(axis=0)
            v = len(xyz)
            a = v + np.arange(count)
            b = v + (np.arange(count) + 1) % count
            faces.append(np.stack([b if i == 0 else a, a if i == 0 else b, np.full(count, v + count)], axis=1))
            axis = normalize(np.cross(ring - center, np.roll(ring, -1, axis=0) - center).mean(axis=0))
            xyz = np.vstack([xyz, ring, center])
            norms = np.vstack([norms, np.tile(axis if i else -axis, (count + 1, 1))])
            uv = np.vstack([uv, ring[:, :2] * 4, center[:2] * 4])
    require(np.linalg.norm(norms, axis=1).min() > .9, "Degenerate loft")
    shape = np.zeros((len(xyz), 4), dtype=np.float32)
    obj = Surface(mat, xyz, norms, np.repeat(uv[:, None, :], 3, axis=1), np.concatenate(faces),
                  shape, shape.astype(np.uint32), np.full(shape.shape, 255, np.uint8))
    return rigid(obj, bone)


def rounds(profile: list, mat: int, bone: str, sides: int = 40,
           center: tuple = (0, 0), caps: bool = True) -> Surface:
    a = np.linspace(0, np.pi * 2, sides, endpoint=False)
    points = [np.stack([np.cos(a) * x + center[0], np.sin(a) * y + center[1],
                        a * 0 + z], axis=1) for z, x, y in profile]
    return loft(np.array(points), mat, bone, caps=caps)


def lined(points: np.ndarray, outer: int, inner: int, edge: int, bone: str,
          depth: float = .003) -> list[Surface]:
    """An open panel with an offset, reverse-wound lining and four sewn edges."""
    face = loft(points, outer, bone, closed=False, caps=False)
    inside = points - depth * face.normal.reshape(points.shape)
    back = loft(inside[:, ::-1], inner, bone, closed=False, caps=False)
    layers = np.stack([inside, points])
    hems = [layers[:, 0], layers[:, :, -1], layers[:, -1, ::-1], layers[:, ::-1, 0]]
    return [face, back, *(loft(hem, edge, bone, closed=False, caps=False) for hem in hems)]


def box(center: tuple, size: tuple, radius: float, mat: int, bone: str,
        yaw: float = 0, tilt: float = 0) -> Surface:
    """Rounded hard case, with two chamfer bands either side of the flat walls."""
    x, y, z = np.asarray(size) * .5
    r = min(radius, .92 * min(x, y, z))
    rings = []
    for height, cr in [(-z, .1), (-z + r * .27, .7), (-z + r, 1),
                       (z - r, 1), (z - r * .27, .7), (z, .1)]:
        corners = []
        for i, (u, v) in enumerate([(1, 1), (-1, 1), (-1, -1), (1, -1)]):
            for a in np.linspace(i, i + 1, 5) * np.pi / 2:
                corners.append([(x - r) * u + r * cr * np.cos(a),
                                (y - r) * v + r * cr * np.sin(a), height])
        rings.append(corners)
    return loft(np.array(rings), mat, bone).move(rz(yaw) @ rx(tilt), np.zeros(3), np.array(center))


def tube(path: list, radii: list, mat: int, bone: str, sides: int = 16) -> Surface:
    center = np.asarray(path, float)
    axes = normalize(np.gradient(center, axis=0))
    ref = np.eye(3)[np.argmin(abs(axes[0]))]
    a = np.linspace(0, np.pi * 2, sides, endpoint=False)[:, None]
    rings = []
    for p, axis, radius in zip(center, axes, radii, strict=True):
        ref = normalize(ref - axis * (ref @ axis))
        other = np.cross(axis, ref)
        rings.append(p + (np.cos(a) * ref + np.sin(a) * other) * radius)
    return loft(np.array(rings), mat, bone)


def seal(mat: int, top: float = 1.671, root: str = "neck", sides: int = 48) -> Surface:
    """Rounded annular ribs with a smooth inset cuff inside the armor neckline."""
    profile = [(1.524, .064, .058), (1.563, .069, .065), (1.572, .074, .070)]
    for h in np.linspace(1.576, top - .011, 7):
        for dz, r in ((0, .076), (.0025, .079), (.006, .079), (.009, .076)):
            profile.append((h + dz, r, r * .958))
    profile.append((top, .076, .076 * .958))
    s = rounds(profile, mat, "head", sides, center=(0, -.023))
    return between(s, root, "head", (s.xyz[:, 2] - 1.553) / .10)


def lining(shell: Surface, mat: int, sides: int = 64) -> Surface:
    """Tuck a curved black rubber skirt under the lower lip, following its varying height."""
    a = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    p = shell.xyz - [0, -.017, 0]
    radial = np.linalg.norm(p[:, :2], axis=1)
    angle = np.arctan2(p[:, 1], p[:, 0])
    z, outer = [], []
    for t in a:
        use = (np.cos(angle - t) > .992) & (radial > .082)
        require(use.any(), "Missing helmet perimeter")
        h = p[use, 2].min()
        z.append(h)
        outer.append(np.percentile(radial[use & (p[:, 2] < h + .028)], 70))

    def blur(values: list) -> np.ndarray:
        return (2 * np.array(values) + np.roll(values, 1) + np.roll(values, -1)) / 4

    z = blur(z)
    r = blur(outer)
    rings = []
    for radius, height in [(r * 0 + .069, z * .32 + 1.598 * .68 - .006),
                           (r * .82, z - .006), (r * .936, z - .004),
                           (r * .951, z + .003), (r * .91, z + .015),
                           (r * .83, z + .037)]:
        rings.append(np.stack([radius * np.cos(a), radius * np.sin(a) - .017, height], axis=1))
    return loft(np.array(rings), mat, "head")
