#!/usr/bin/env python3
"""Procedural Star Wars skybox meshes for Helldivers 2 build 25480438.

Coordinate convention matches Stingray skybox UNIT `0x0f3f333c23700d53`:
  +X = starboard (right)
  +Y = forward (bow)
  +Z = dorsal (up)
All face windings are right-handed outward (`(p1 - p0) x (p2 - p0)` points out),
with 2D ear-clipping triangulation for concave cross-section caps.
"""
from __future__ import annotations

from collections import Counter
from dataclasses import dataclass, field
import math

Vec3 = tuple[float, float, float]
Vec2 = tuple[float, float]


def v_add(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def v_sub(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def v_scale(a: Vec3, s: float) -> Vec3:
    return (a[0] * s, a[1] * s, a[2] * s)


def v_dot(a: Vec3, b: Vec3) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def v_cross(a: Vec3, b: Vec3) -> Vec3:
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def v_norm(a: Vec3) -> Vec3:
    length = math.sqrt(v_dot(a, a))
    if length < 1e-12:
        raise ValueError(f"Zero-length vector {a}")
    return (a[0] / length, a[1] / length, a[2] / length)


def v_centroid(pts: list[Vec3]) -> Vec3:
    inv = 1.0 / len(pts)
    return (
        sum(p[0] for p in pts) * inv,
        sum(p[1] for p in pts) * inv,
        sum(p[2] for p in pts) * inv,
    )


def _newell_normal(pts: list[Vec3]) -> Vec3:
    """Compute signed area-weighted polygon normal via Newell's method (safe for concave rings)."""
    nx, ny, nz = 0.0, 0.0, 0.0
    m = len(pts)
    for i in range(m):
        c = pts[i]
        nxt = pts[(i + 1) % m]
        nx += (c[1] - nxt[1]) * (c[2] + nxt[2])
        ny += (c[2] - nxt[2]) * (c[0] + nxt[0])
        nz += (c[0] - nxt[0]) * (c[1] + nxt[1])
    return v_norm((nx, ny, nz))


def _cross2d(a: Vec2, b: Vec2, c: Vec2) -> float:
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def _point_in_tri2d(p: Vec2, a: Vec2, b: Vec2, c: Vec2) -> bool:
    c1 = _cross2d(a, b, p)
    c2 = _cross2d(b, c, p)
    c3 = _cross2d(c, a, p)
    return c1 >= -1e-9 and c2 >= -1e-9 and c3 >= -1e-9


def _ear_clip_polygon(pts: list[Vec3], normal: Vec3, component: str) -> list[tuple[int, int, int]]:
    """Triangulate a planar 3D polygon (convex or concave) with positive winding along `normal`."""
    m = len(pts)
    if m == 3:
        return [(0, 1, 2)]

    # Orthonormal 2D basis (u, v) in polygon plane such that u x v == normal
    ref = (1.0, 0.0, 0.0) if abs(normal[0]) < 0.8 else (0.0, 1.0, 0.0)
    u_axis = v_norm(v_cross(ref, normal))
    v_axis = v_cross(normal, u_axis)
    uv: list[Vec2] = [(v_dot(p, u_axis), v_dot(p, v_axis)) for p in pts]

    rem = list(range(m))
    tris: list[tuple[int, int, int]] = []
    while len(rem) > 3:
        best_pos = -1
        best_area = -1.0
        rlen = len(rem)
        for pos in range(rlen):
            i_prev = rem[(pos - 1) % rlen]
            i_curr = rem[pos]
            i_next = rem[(pos + 1) % rlen]
            area2 = _cross2d(uv[i_prev], uv[i_curr], uv[i_next])
            if area2 <= 1e-8:
                continue
            a, b, c = uv[i_prev], uv[i_curr], uv[i_next]
            blocked = False
            for other in rem:
                if other in (i_prev, i_curr, i_next):
                    continue
                if _point_in_tri2d(uv[other], a, b, c):
                    blocked = True
                    break
            if not blocked and area2 > best_area:
                best_area = area2
                best_pos = pos
        if best_pos < 0:
            raise ValueError(f"Ear-clipping failed on polygon in {component}")
        rlen = len(rem)
        tris.append((rem[(best_pos - 1) % rlen], rem[best_pos], rem[(best_pos + 1) % rlen]))
        rem.pop(best_pos)

    tris.append((rem[0], rem[1], rem[2]))
    return tris


@dataclass
class SkyboxMesh:
    positions: list[Vec3] = field(default_factory=list)
    normals: list[Vec3] = field(default_factory=list)
    faces: list[dict] = field(default_factory=list)

    def smooth_curves(self) -> None:
        """Average coincident normals across shallow joins, preserving armor creases."""
        at_position: dict[Vec3, list[int]] = {}
        for i, pos in enumerate(self.positions):
            at_position.setdefault(tuple(round(v, 5) for v in pos), []).append(i)
        old = list(self.normals)
        for indices in at_position.values():
            for i in indices:
                neighbors = [old[j] for j in indices if v_dot(old[i], old[j]) > 0.86]
                self.normals[i] = v_norm(tuple(sum(n[k] for n in neighbors) for k in range(3)))

    def add_beveled_deck(self, cx: float, cy: float, z: float, hx: float, hy: float,
                         height: float, material: str, component: str) -> None:
        """An armored octagonal deck with sloped upper perimeter."""
        rings = []
        for zz, scale in ((z, 1.0), (z + height, 0.83)):
            xx, yy = hx * scale, hy * scale
            cut = min(xx, yy) * 0.28
            rings.append([(cx + x, cy + y, zz) for x, y in
                          ((-xx + cut, -yy), (xx - cut, -yy), (xx, -yy + cut),
                           (xx, yy - cut), (xx - cut, yy), (-xx + cut, yy),
                           (-xx, yy - cut), (-xx, -yy + cut))])
        self.add_loft(rings, material, component, cap_start=material, cap_end=material)

    def add_poly(
        self,
        pts: list[Vec3],
        material: str,
        component: str,
        *,
        outward_hint: Vec3 | None = None,
    ) -> None:
        if len(pts) < 3:
            raise ValueError(f"Polygon in {component} has < 3 points")
        ordered = list(pts)
        n = _newell_normal(ordered)
        if outward_hint is not None and v_dot(n, outward_hint) < 0.0:
            ordered.reverse()
            n = (-n[0], -n[1], -n[2])
        local_tris = _ear_clip_polygon(ordered, n, component)
        base = len(self.positions)
        self.positions.extend(ordered)
        self.normals.extend([n] * len(ordered))
        for a, b, c in local_tris:
            i0, i1, i2 = base + a, base + b, base + c
            tri_n = v_cross(
                v_sub(self.positions[i1], self.positions[i0]),
                v_sub(self.positions[i2], self.positions[i0]),
            )
            tri_len = math.sqrt(v_dot(tri_n, tri_n))
            if tri_len < 1e-9:
                raise ValueError(f"Degenerate triangle in {component}")
            tri_unit = (tri_n[0] / tri_len, tri_n[1] / tri_len, tri_n[2] / tri_len)
            if v_dot(tri_unit, n) <= 0.05:
                raise ValueError(
                    f"Inverted or folded triangle in {component}: dot={v_dot(tri_unit, n):.4f}"
                )
            self.faces.append(
                {"indices": (i0, i1, i2), "material": material, "component": component}
            )

    def add_box(
        self,
        cx: float,
        cy: float,
        cz: float,
        hx: float,
        hy: float,
        hz: float,
        material: str,
        component: str,
        *,
        top_material: str | None = None,
        front_material: str | None = None,
        back_material: str | None = None,
    ) -> None:
        if hx <= 0 or hy <= 0 or hz <= 0:
            raise ValueError(f"Non-positive box half-extents in {component}")
        x0, x1 = cx - hx, cx + hx
        y0, y1 = cy - hy, cy + hy
        z0, z1 = cz - hz, cz + hz
        self.add_poly(
            [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)],
            top_material or material,
            component,
            outward_hint=(0.0, 0.0, 1.0),
        )
        self.add_poly(
            [(x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0)],
            material,
            component,
            outward_hint=(0.0, 0.0, -1.0),
        )
        self.add_poly(
            [(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)],
            material,
            component,
            outward_hint=(1.0, 0.0, 0.0),
        )
        self.add_poly(
            [(x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1)],
            material,
            component,
            outward_hint=(-1.0, 0.0, 0.0),
        )
        self.add_poly(
            [(x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1)],
            front_material or material,
            component,
            outward_hint=(0.0, 1.0, 0.0),
        )
        self.add_poly(
            [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)],
            back_material or material,
            component,
            outward_hint=(0.0, -1.0, 0.0),
        )

    def add_loft(
        self,
        sections: list[list[Vec3]],
        materials_per_side: list[str] | str,
        component: str,
        *,
        cap_start: str | None = None,
        cap_end: str | None = None,
    ) -> None:
        if len(sections) < 2:
            raise ValueError("Loft requires >= 2 sections")
        ring_len = len(sections[0])
        if ring_len < 3 or any(len(s) != ring_len for s in sections):
            raise ValueError("Inconsistent loft section vertex counts")
        side_mats = (
            [materials_per_side] * ring_len
            if isinstance(materials_per_side, str)
            else list(materials_per_side)
        )
        if len(side_mats) != ring_len:
            raise ValueError("side_mats length mismatch")

        c_first = v_centroid(sections[0])
        c_last = v_centroid(sections[-1])
        axis_dir = v_sub(c_last, c_first)
        if cap_start is not None:
            self.add_poly(
                sections[0],
                cap_start,
                component,
                outward_hint=(-axis_dir[0], -axis_dir[1], -axis_dir[2]),
            )
        for s0, s1 in zip(sections, sections[1:]):
            mid_center = v_scale(v_add(v_centroid(s0), v_centroid(s1)), 0.5)
            for i in range(ring_len):
                j = (i + 1) % ring_len
                quad = [s0[i], s0[j], s1[j], s1[i]]
                q_center = v_centroid(quad)
                hint = v_sub(q_center, mid_center)
                self.add_poly(quad, side_mats[i], component, outward_hint=hint)
        if cap_end is not None:
            self.add_poly(sections[-1], cap_end, component, outward_hint=axis_dir)

    def add_lathe(
        self,
        rings: list[tuple[float, float]],
        axis: str,
        center: Vec3,
        material: str,
        component: str,
        segments: int = 16,
        *,
        cap_lo_mat: str | None = None,
        cap_hi_mat: str | None = None,
        band_materials: dict[int, str] | None = None,
    ) -> None:
        if axis not in ("x", "y", "z") or segments < 3 or len(rings) < 2:
            raise ValueError("Invalid lathe parameters")
        if any(r <= 0.0 for _, r in rings):
            raise ValueError("Lathe ring radii must be > 0")
        if any(a[0] >= b[0] for a, b in zip(rings, rings[1:])):
            raise ValueError("Lathe axial coordinates must strictly increase")

        def pt(at: float, rad: float, ang: float) -> Vec3:
            c, s = rad * math.cos(ang), rad * math.sin(ang)
            if axis == "z":
                loc = (c, s, at)
            elif axis == "y":
                loc = (c, at, -s)
            else:
                loc = (at, c, s)
            return v_add(center, loc)

        ax_vec = {"x": (1.0, 0.0, 0.0), "y": (0.0, 1.0, 0.0), "z": (0.0, 0.0, 1.0)}[axis]
        neg_ax = (-ax_vec[0], -ax_vec[1], -ax_vec[2])
        circles = [
            [pt(at, rad, k * math.tau / segments) for k in range(segments)]
            for at, rad in rings
        ]
        self.add_poly(circles[0], cap_lo_mat or material, component, outward_hint=neg_ax)
        for bi, (lo, hi) in enumerate(zip(circles, circles[1:])):
            bmat = (band_materials or {}).get(bi, material)
            mid_c = v_scale(v_add(v_centroid(lo), v_centroid(hi)), 0.5)
            for k in range(segments):
                kn = (k + 1) % segments
                quad = [lo[k], lo[kn], hi[kn], hi[k]]
                hint = v_sub(v_centroid(quad), mid_c)
                self.add_poly(quad, bmat, component, outward_hint=hint)
        self.add_poly(circles[-1], cap_hi_mat or material, component, outward_hint=ax_vec)


def validate_skybox_mesh(mesh: SkyboxMesh, name: str) -> dict:
    if not mesh.faces or len(mesh.positions) != len(mesh.normals):
        raise ValueError(f"{name}: empty geometry or position/normal mismatch")
    if len(mesh.positions) > 65535:
        raise ValueError(f"{name}: vertex count {len(mesh.positions)} exceeds uint16 IB limit")
    for p in mesh.positions:
        if not all(math.isfinite(v) for v in p):
            raise ValueError(f"{name}: non-finite position {p}")
    for n in mesh.normals:
        if not all(math.isfinite(v) for v in n) or abs(v_dot(n, n) - 1.0) > 1e-4:
            raise ValueError(f"{name}: invalid unit normal {n}")
    min_normal_dot = 1.0
    for face in mesh.faces:
        i0, i1, i2 = face["indices"]
        if len({i0, i1, i2}) != 3 or max(i0, i1, i2) >= len(mesh.positions) or min(i0, i1, i2) < 0:
            raise ValueError(f"{name}: invalid triangle indices {(i0, i1, i2)}")
        tn = v_cross(
            v_sub(mesh.positions[i1], mesh.positions[i0]),
            v_sub(mesh.positions[i2], mesh.positions[i0]),
        )
        tn_len = math.sqrt(v_dot(tn, tn))
        if tn_len < 1e-9:
            raise ValueError(f"{name}: degenerate triangle in {face['component']}")
        tn_unit = (tn[0] / tn_len, tn[1] / tn_len, tn[2] / tn_len)
        for vi in (i0, i1, i2):
            nd = v_dot(tn_unit, mesh.normals[vi])
            if nd <= 0.05:
                raise ValueError(
                    f"{name}: inverted triangle normal in {face['component']} (dot={nd:.4f})"
                )
            if nd < min_normal_dot:
                min_normal_dot = nd
    mins = [min(p[k] for p in mesh.positions) for k in range(3)]
    maxs = [max(p[k] for p in mesh.positions) for k in range(3)]
    mats = Counter(f["material"] for f in mesh.faces)
    comps = Counter(f["component"] for f in mesh.faces)
    return {
        "name": name,
        "vertices": len(mesh.positions),
        "triangles": len(mesh.faces),
        "minFaceNormalDot": round(min_normal_dot, 6),
        "boundsMinM": [round(x, 2) for x in mins],
        "boundsMaxM": [round(x, 2) for x in maxs],
        "materials": dict(mats),
        "components": dict(comps),
    }


def make_acclamator_mesh() -> SkyboxMesh:
    """Build Republic Acclamator-class Assault Ship (~480 m length, ~276 m wide wedge)."""
    m = SkyboxMesh()

    stations = [
        # (y, w_outer, w_inner, t_h, z_top, z_bot)
        (-218.0, 106.0,  99.0, 10.0, 26.0, -20.0),
        (-168.0, 138.0, 130.0, 12.0, 34.0, -28.0),
        ( -70.0, 108.0, 101.0, 10.5, 31.0, -25.0),
        (  35.0,  74.0,  68.0,  8.5, 25.0, -20.0),
        ( 135.0,  41.0,  37.0,  6.5, 17.5, -14.0),
        ( 215.0,  14.5,  12.5,  4.0,  9.5,  -7.5),
        ( 256.0,   2.8,   2.2,  1.8,  3.2,  -2.6),
    ]
    hull_sections: list[list[Vec3]] = []
    for y, wo, wi, th, zt, zb in stations:
        hull_sections.append([
            (0.0, y, zt),
            (wo, y, th),
            (wi, y, th * 0.55),
            (wi, y, -th * 0.55),
            (wo, y, -th),
            (0.0, y, zb),
            (-wo, y, -th),
            (-wi, y, -th * 0.55),
            (-wi, y, th * 0.55),
            (-wo, y, th),
        ])
    hull_side_mats = [
        "rep_hull_grey",    # 0->1 stbd dorsal slope
        "rep_dark_trench",  # 1->2 stbd trench roof
        "rep_dark_trench",  # 2->3 stbd trench wall
        "rep_dark_trench",  # 3->4 stbd trench floor
        "rep_hull_grey",    # 4->5 stbd ventral slope
        "rep_hull_grey",    # 5->6 port ventral slope
        "rep_dark_trench",  # 6->7 port trench floor
        "rep_dark_trench",  # 7->8 port trench wall
        "rep_dark_trench",  # 8->9 port trench roof
        "rep_hull_grey",    # 9->0 port dorsal slope
    ]
    m.add_loft(
        hull_sections,
        hull_side_mats,
        "main_wedge_hull",
        cap_start="rep_dark_trench",
        cap_end="rep_crimson",
    )

    # Ventral troop-transport landing bay pod
    m.add_loft(
        [
            [(-34.0, -135.0, -22.0), (34.0, -135.0, -22.0), (24.0, -135.0, -35.0), (-24.0, -135.0, -35.0)],
            [(-28.0,   45.0, -18.0), (28.0,   45.0, -18.0), (18.0,   45.0, -31.0), (-18.0,   45.0, -31.0)],
            [(-14.0,  125.0, -13.0), (14.0,  125.0, -13.0), ( 9.0,  125.0, -20.0), ( -9.0,  125.0, -20.0)],
        ],
        "rep_hull_grey",
        "ventral_troop_keel",
        cap_start="rep_dark_trench",
        cap_end="rep_hull_grey",
    )

    # Raised central dorsal spine superstructure
    m.add_loft(
        [
            [(-22.0, -182.0, 28.0), (22.0, -182.0, 28.0), (16.0, -182.0, 42.0), (-16.0, -182.0, 42.0)],
            [(-19.0,  -40.0, 27.0), (19.0,  -40.0, 27.0), (13.0,  -40.0, 40.0), (-13.0,  -40.0, 40.0)],
            [(-12.0,   95.0, 19.0), (12.0,   95.0, 19.0), ( 8.0,   95.0, 29.0), ( -8.0,   95.0, 29.0)],
            [( -6.0,  175.0, 12.0), ( 6.0,  175.0, 12.0), ( 4.0,  175.0, 18.0), ( -4.0,  175.0, 18.0)],
        ],
        ["rep_crimson", "rep_hull_grey", "rep_crimson", "rep_hull_grey"],
        "dorsal_spine",
        cap_start="rep_dark_trench",
        cap_end="rep_crimson",
    )

    # Republic crimson dorsal fleet stripes along port & starboard sloped decks
    def hull_deck_z(x_abs: float, y: float) -> float:
        for s0, s1 in zip(stations, stations[1:]):
            if s0[0] <= y <= s1[0]:
                u = (y - s0[0]) / (s1[0] - s0[0])
                wo = s0[1] + u * (s1[1] - s0[1])
                th = s0[3] + u * (s1[3] - s0[3])
                zt = s0[4] + u * (s1[4] - s0[4])
                frac = min(1.0, x_abs / max(wo, 1.0))
                return zt + frac * (th - zt)
        return 12.0

    # Separate armor tiles follow the wedge slope; seams and raised edges provide
    # actual silhouette/shadow detail even when the distant LOD has no normal map.
    for side in (-1.0, 1.0):
        for row, y0 in enumerate((-145.0, -95.0, -45.0, 5.0, 55.0, 105.0, 155.0)):
            y1 = y0 + 38.0
            width = next(
                a[1] + (b[1] - a[1]) * ((y1 - a[0]) / (b[0] - a[0]))
                for a, b in zip(stations, stations[1:]) if a[0] <= y1 <= b[0]
            )
            for col in range(3):
                x0 = 0.30 * width + col * 0.20 * width
                x1 = x0 + 0.16 * width
                sections = []
                for y in (y0, y1):
                    xa, xb = sorted((side * x0, side * x1))
                    za, zb = hull_deck_z(abs(xa), y), hull_deck_z(abs(xb), y)
                    sections.append([(xa, y, za + 0.5), (xb, y, zb + 0.5),
                                     (xb, y, zb + 1.5), (xa, y, za + 1.5)])
                m.add_loft(sections, "rep_hull_grey", f"deck_armor_{side}_{row}_{col}",
                           cap_start="rep_dark_trench", cap_end="rep_dark_trench")

    # Crimson bow flash arrowhead
    m.add_loft(
        [
            [(-13.0, 212.0,  6.0), (13.0, 212.0,  6.0), (10.0, 212.0, 12.2), (-10.0, 212.0, 12.2)],
            [( -3.0, 253.0,  1.5), ( 3.0, 253.0,  1.5), ( 2.2, 253.0,  4.8), ( -2.2, 253.0,  4.8)],
        ],
        "rep_crimson",
        "bow_crimson_flash",
        cap_start="rep_crimson",
        cap_end="rep_crimson",
    )

    # Single tall Acclamator dorsal command island & wide hammerhead bridge wings
    m.add_loft(
        [
            [(-20.0, -162.0, 38.0), (20.0, -162.0, 38.0), (20.0, -104.0, 38.0), (-20.0, -104.0, 38.0)],
            [(-15.0, -154.0, 66.0), (15.0, -154.0, 66.0), (15.0, -110.0, 66.0), (-15.0, -110.0, 66.0)],
            [(-12.5, -148.0, 86.0), (12.5, -148.0, 86.0), (12.5, -114.0, 86.0), (-12.5, -114.0, 86.0)],
        ],
        ["rep_dark_trench", "rep_hull_grey", "rep_crimson", "rep_hull_grey"],
        "command_island_neck",
        cap_start="rep_hull_grey",
        cap_end="rep_hull_grey",
    )
    m.add_beveled_deck(0.0, -129.0, 85.5, 54.0, 18.0, 11.0,
                       "rep_hull_grey", "armored_bridge_wings")
    m.add_beveled_deck(0.0, -131.0, 96.5, 24.0, 12.0, 7.0,
                       "rep_hull_grey", "bridge_crown")
    # Tiered aft dorsal shoulders break the broad flat wedge into armor masses.
    for side in (-1.0, 1.0):
        m.add_beveled_deck(side * 56.0, -144.0, 24.0, 28.0, 37.0, 11.0,
                           "rep_hull_grey", f"aft_shoulders_{side}")
        m.add_beveled_deck(side * 51.0, -137.0, 35.0, 17.0, 24.0, 6.0,
                           "rep_dark_trench", f"shoulder_vent_{side}")
        for vent in range(6):
            m.add_box(side * 51.0, -154.0 + vent * 6.0, 41.5,
                      13.0, 1.0, 0.7, "rep_hull_grey", f"vent_louvre_{side}_{vent}")
    # Individual inset windows retain a readable bridge instead of a solid glowing bar.
    for window in range(-7, 8):
        m.add_box(window * 5.5, -113.8, 92.0, 0.65, 0.15, 0.28,
                  "rep_bridge_glow", f"bridge_window_{window + 7}")
    for side in (-1.0, 1.0):
        m.add_box(
            side * 12.0,
            -133.0,
            108.0,
            1.4,
            1.8,
            6.0,
            "rep_hull_grey",
            f"sensor_mast_{'stbd' if side > 0 else 'port'}",
        )

    # 6 flank quad-turbolaser turret barbettes (3 port, 3 starboard)
    for idx, (ty, tx, tz) in enumerate([
        (-125.0, 98.0, 18.0),
        ( -45.0, 82.0, 17.0),
        (  30.0, 60.0, 15.0),
    ]):
        for side in (-1.0, 1.0):
            m.add_lathe(
                [(0.0, 6.8), (4.5, 5.2), (6.5, 3.4)],
                "z",
                (side * tx, ty, tz),
                "rep_dark_trench",
                f"turbolaser_barbette_{idx}_{'s' if side > 0 else 'p'}",
                segments=8,
                cap_hi_mat="rep_hull_grey",
            )

    # Hull-edge machinery, armored casemates and individually recessed windows.
    for side in (-1., 1.):
        for row, (y, x, z) in enumerate(((-142.,128.,8.),(-107.,119.,8.),(-72.,107.,7.),
                                        (-37.,95.,6.),(-2.,84.,5.),(33.,73.,4.))):
            m.add_box(side*x,y,z,2.,11.,2.5,'rep_dark_trench',f'flank_machinery_{side}_{row}')
            for rib in (-1.,0.,1.):
                m.add_box(side*(x+2.),y+rib*7.,z,.6,.8,2.7,'rep_hull_grey',f'flank_rib_{side}_{row}_{rib}')
        for idx,(y,x,z) in enumerate(((-125.,98.,18.),(-45.,82.,17.),(30.,60.,15.))):
            m.add_beveled_deck(side*x,y,z+6.,5.,6.,3.,'rep_hull_grey',f'turret_casemate_{side}_{idx}')
            for barrel in (-1.,1.):
                m.add_box(side*x+barrel*1.5,y+7.,z+9.,.5,7.,.5,'rep_dark_trench',f'turret_barrel_{side}_{idx}_{barrel}')

    # Stern thruster shroud & 4 glowing cyan-blue sublight drive nozzles
    m.add_box(
        0.0,
        -222.0,
        2.0,
        92.0,
        5.5,
        14.0,
        "rep_dark_trench",
        "stern_engine_housing",
    )
    for idx, (ex, ez, r_outer, length) in enumerate([
        (-34.0, 2.0, 17.5, 22.0),
        ( 34.0, 2.0, 17.5, 22.0),
        (-74.0, 1.0, 11.5, 18.0),
        ( 74.0, 1.0, 11.5, 18.0),
    ]):
        m.add_lathe(
            [(-222.0 - length, r_outer), (-222.0 - length * 0.35, r_outer * 0.88), (-220.0, r_outer * 0.78)],
            "y",
            (ex, 0.0, ez),
            "rep_dark_trench",
            f"engine_bell_{idx}",
            segments=14,
            cap_lo_mat="rep_engine_blue",
        )
        m.add_lathe(
            [(-222.0 - length - 7.0, r_outer * 0.42), (-222.0 - length + 1.0, r_outer * 0.80)],
            "y",
            (ex, 0.0, ez),
            "rep_engine_blue",
            f"engine_glow_core_{idx}",
            segments=12,
            cap_lo_mat="rep_engine_blue",
            cap_hi_mat="rep_engine_blue",
        )

    m.smooth_curves()
    return m


def make_lucrehulk_mesh() -> SkyboxMesh:
    """Armored split-disk carrier with spherical core, recessed bays and low bridge.

    Silhouette reference: Lucasfilm's Trade Federation Battleship Databank image.
    This is authored geometry, not a reproduction of a licensed source mesh.
    """
    m = SkyboxMesh()
    n_seg = 96
    phis = [math.radians(32.0 + 296.0 * i / n_seg) for i in range(n_seg + 1)]
    # Broad sloping deck, thin equatorial machinery trench and flattened shoulders.
    # Unlike an elliptical torus, these plates read as the carrier's armored disk.
    profile = [(252., 8.), (267., 24.), (304., 34.), (361., 31.),
               (401., 20.), (418., 8.), (418., -8.), (401., -20.),
               (361., -31.), (304., -34.), (267., -24.), (252., -8.)]
    def section(phi: float) -> list[Vec3]:
        return [(r * math.sin(phi), r * math.cos(phi), z) for r, z in profile]
    for i in range(n_seg):
        mats = ['cis_hull_grey'] * len(profile)
        mats[5] = mats[11] = 'cis_dark_trench'
        # Limited aft shoulder paint; no repeated full-width blue candy stripes.
        if 42 <= i <= 45 or 50 <= i <= 53:
            mats[2] = 'cis_blue_stripe'
        m.add_loft([section(phis[i]), section(phis[i + 1])], mats,
                   f'outer_ring_seg_{i}',
                   cap_start='cis_dark_trench' if i == 0 else None,
                   cap_end='cis_dark_trench' if i == n_seg - 1 else None)

    def patch(a: float, b: float, r0: float, r1: float, z0: float, z1: float,
              material: str, component: str) -> None:
        m.add_poly([(r * math.sin(t), r * math.cos(t), z)
                    for t, r, z in ((a,r0,z0),(a,r1,z1),(b,r1,z1),(b,r0,z0))],
                   material, component, outward_hint=(0.,0.,1.))
    # Individual armor leaves with gaps, service channels and raised machinery.
    # Stagger two radial rows instead of placing stripes across the entire tube.
    for i in range(1, n_seg - 2, 3):
        a, b = phis[i] + .004, phis[i + 2] - .004
        patch(a,b,274.,301.,27.,35.,'cis_hull_grey',f'ring_deck_inner_{i}')
        patch(a+.008,b-.008,311.,356.,35.,33.,'cis_hull_grey',f'ring_deck_outer_{i}')
        patch(a,b,369.,392.,29.,23.,'cis_dark_trench',f'ring_service_channel_{i}')
        # Narrow hull rails subdivide each recessed machinery strip.
        for k in range(3):
            aa = a + (b-a) * (k+.12)/3
            bb = aa + (b-a)*.12
            patch(aa,bb,369.,392.,30.,24.,'cis_hull_grey',f'ring_service_rail_{i}_{k}')
    for i in range(4,n_seg-3,8):
        angle=phis[i]
        x,y=343.*math.sin(angle),343.*math.cos(angle)
        m.add_beveled_deck(x,y,32.,7.,9.,4.,'cis_hull_grey',f'ring_turret_base_{i}')
        m.add_box(x,y+5.,37.,1.1,7.,.8,'cis_dark_trench',f'ring_turret_barrel_{i}')
        # Inner wall dark bay recess, a small lit sill, never a luminous bay-sized cap.
        aa,bb=angle-.034,angle+.034
        pts=[(251.*math.sin(t),251.*math.cos(t),z)
             for t,z in ((aa,-6.),(bb,-6.),(bb,6.),(aa,6.))]
        m.add_poly(pts,'cis_dark_trench',f'inner_hangar_{i}',
                   outward_hint=(-math.sin(angle),-math.cos(angle),0.))
        pts=[(250.8*math.sin(t),250.8*math.cos(t),z)
             for t,z in ((aa,-4.5),(bb,-4.5),(bb,-4.),(aa,-4.))]
        m.add_poly(pts,'cis_hangar_glow',f'inner_hangar_sill_{i}',
                   outward_hint=(-math.sin(angle),-math.cos(angle),0.))

    # Docking claws continue the ring ends, with separate armored roof/floor and
    # recessed front apertures. Opaque dark faces replace the previous huge lamps.
    for side in (-1.,1.):
        def claw_section(y: float, xc: float, width: float, height: float) -> list[Vec3]:
            xl,xr=sorted((side*(xc-width),side*(xc+width)))
            return [(xl+5.,y,height),(xr-5.,y,height),(xr,y,height-7.),
                    (xr,y,-height+7.),(xr-5.,y,-height),(xl+5.,y,-height),
                    (xl,y,-height+7.),(xl,y,height-7.)]
        m.add_loft([claw_section(270.,183.,49.,26.),
                    claw_section(316.,168.,45.,24.),
                    claw_section(359.,152.,39.,20.)],
                   ['cis_hull_grey','cis_hull_grey','cis_dark_trench','cis_hull_grey',
                    'cis_hull_grey','cis_hull_grey','cis_dark_trench','cis_hull_grey'],
                   f'forward_mandible_{side}',cap_start='cis_hull_grey',cap_end='cis_dark_trench')
        x=side*152.
        m.add_box(x,360.,17.,34.,3.,3.,'cis_hull_grey',f'docking_mouth_roof_{side}')
        m.add_box(x,360.,-17.,34.,3.,3.,'cis_hull_grey',f'docking_mouth_floor_{side}')
        for edge in (-1.,1.):
            m.add_box(x+edge*32.,360.,0.,3.,3.,17.,'cis_hull_grey',f'docking_mouth_jamb_{side}_{edge}')
        for light in (-1.,1.):
            m.add_box(x+light*20.,359.3,-12.,3.,.12,.35,'cis_hangar_glow',f'docking_guide_{side}_{light}')
        for j in range(4):
            m.add_beveled_deck(side*(175.-j*5.),285.+j*17.,27.-j*1.5,
                               17.,5.,2.,'cis_hull_grey',f'claw_armor_{side}_{j}')

    # Keep the characteristic sphere, but remove the broad horizontal blue/black
    # belts. Narrow panel joints and isolated longitudinal paint patches remain.
    core_center=(0.,-15.,0.)
    core_rings=[(float(z),math.sqrt(130.**2-z*z)) for z in range(-125,126,10)]
    m.add_lathe(core_rings,'z',core_center,'cis_hull_grey','central_core_sphere',segments=64)
    for face in m.faces:
        if face['component'] != 'central_core_sphere':
            continue
        p=v_centroid([m.positions[k] for k in face['indices']])
        angle=math.atan2(p[0],p[1]+15.)
        if 30.<p[2]<85. and (.30<angle<.46 or -2.84<angle<-2.68):
            face['material']='cis_blue_stripe'
    # Very thin equatorial docking collar: engineering detail, not a broad belt.
    m.add_lathe([(-3.,130.2),(-1.,131.),(1.,131.),(3.,130.2)],'z',core_center,
                'cis_dark_trench','core_equatorial_joint',segments=64)
    for z in (-62.,62.):
        rr=math.sqrt(130.**2-z*z)+.5
        m.add_lathe([(z-.4,rr),(z+.4,rr)],'z',core_center,
                    'cis_dark_trench',f'core_panel_joint_{z}',segments=64)
    # Squat armored navigation cap integrated into the sphere. No stacked pawn
    # silhouette, bright circumferential bridge or tall paired sensor spires.
    m.add_lathe([(118.,39.),(127.,32.),(132.,23.),(134.,12.)],'z',core_center,
                'cis_hull_grey','core_command_cap',segments=32)
    for j in range(9):
        ang=math.radians(-50.+j*12.5)
        x,y=32.*math.sin(ang),-15.+32.*math.cos(ang)
        m.add_box(x,y,127.,.65,.22,.25,'cis_hangar_glow',f'core_bridge_window_{j}')
    m.add_lathe([(-135.,16.),(-125.,34.),(-116.,42.)],'z',core_center,
                'cis_dark_trench','core_ventral_reactor',segments=20)
    # Three structural docking necks with layered armor and exposed service slots.
    for side in (-1.,1.):
        m.add_beveled_deck(side*188.,-15.,-14.,71.,20.,28.,'cis_hull_grey',f'docking_arm_{side}')
        for j in range(5):
            m.add_box(side*(143.+j*21.),-15.,15.,4.,14.,1.5,
                      'cis_dark_trench',f'docking_arm_service_{side}_{j}')
    m.add_beveled_deck(0.,-192.,-15.,32.,69.,30.,'cis_hull_grey','docking_arm_aft')
    for j in range(5):
        m.add_box(0.,-147.-j*22.,16.,26.,3.,1.2,'cis_dark_trench',f'aft_neck_vent_{j}')
    for idx,deg in enumerate((156.,164.,172.,180.,188.,196.,204.)):
        ang=math.radians(deg)
        bx,by=414.*math.sin(ang),414.*math.cos(ang)
        rad=18. if deg==180. else 13.
        m.add_lathe([(by-22.,rad),(by-7.,rad*.85),(by+3.,rad*.75)],'y',(bx,0.,0.),
                    'cis_dark_trench',f'lucrehulk_engine_bell_{idx}',segments=16,
                    cap_lo_mat='cis_engine_glow')
    m.smooth_curves()
    return m


def make_bolt_mesh(bolt_material: str) -> SkyboxMesh:
    """Build a thin 32 m turbolaser broadside bolt oriented along +Y."""
    m = SkyboxMesh()
    m.add_lathe(
        [
            (-16.0, 0.18),
            (-11.0, 0.55),
            (  0.0, 0.72),
            ( 11.0, 0.55),
            ( 16.0, 0.18),
        ],
        "y",
        (0.0, 0.0, 0.0),
        bolt_material,
        "turbolaser_spindle",
        segments=10,
        cap_lo_mat=bolt_material,
        cap_hi_mat=bolt_material,
    )
    return m


def make_hull_flash_mesh() -> SkyboxMesh:
    """Build an 11 m 3D multi-spike starburst hull impact flash."""
    m = SkyboxMesh()
    m.add_lathe(
        [(-11.0, 3.0), (-5.0, 9.5), (5.0, 9.5), (11.0, 3.0)],
        "z",
        (0.0, 0.0, 0.0),
        "flash_gold",
        "flash_core",
        segments=10,
    )
    for axis in ("x", "y", "z"):
        m.add_lathe(
            [(-22.0, 1.2), (-6.0, 4.8), (6.0, 4.8), (22.0, 1.2)],
            axis,
            (0.0, 0.0, 0.0),
            "flash_gold",
            f"flash_spike_{axis}",
            segments=6,
        )
    m.positions = [v_scale(p, 0.25) for p in m.positions]
    return m


def make_arquitens_mesh() -> SkyboxMesh:
    """Build Imperial Arquitens-class Light Command Cruiser (~230 m twin-prong escort)."""
    m = SkyboxMesh()
    aft_stations = [
        (-114.0, 34.0, 30.0, 6.5, 16.0, -13.0),
        ( -72.0, 38.0, 33.5, 7.5, 18.5, -15.0),
        (  -8.0, 30.0, 26.5, 6.2, 15.0, -12.0),
        (  28.0, 24.0, 21.0, 5.2, 12.5, -10.0),
    ]
    aft_rings = [
        [(0.0, y, zt), (wo, y, th), (wi, y, th * 0.5), (wi, y, -th * 0.5), (wo, y, -th),
         (0.0, y, zb), (-wo, y, -th), (-wi, y, -th * 0.5), (-wi, y, th * 0.5), (-wo, y, th)]
        for y, wo, wi, th, zt, zb in aft_stations
    ]
    aft_mats = [
        "imp_hull_grey", "imp_dark_trench", "imp_dark_trench", "imp_dark_trench",
        "imp_hull_grey", "imp_hull_grey",
        "imp_dark_trench", "imp_dark_trench", "imp_dark_trench", "imp_hull_grey",
    ]
    m.add_loft(aft_rings, aft_mats, "main_aft_hull", cap_start="imp_dark_trench", cap_end="imp_dark_trench")

    # Twin forward mandibles framing the central launch & cargo notch
    for side in (-1.0, 1.0):
        prong_rings = []
        for y, x_in, x_out, hz in (
            ( 26.0,  5.5, 23.5,  8.5),
            ( 68.0,  6.5, 16.5,  6.2),
            (102.0,  7.2, 10.8,  3.8),
            (116.0,  7.6,  8.9,  2.1),
        ):
            xl, xr = sorted((side * x_in, side * x_out))
            xm = 0.5 * (xl + xr)
            prong_rings.append([
                (xm, y, hz), (xr, y, hz * 0.45), (xr, y, -hz * 0.45),
                (xm, y, -hz), (xl, y, -hz * 0.55), (xl, y, hz * 0.55),
            ])
        m.add_loft(
            prong_rings,
            ["imp_hull_grey", "imp_dark_trench", "imp_hull_grey", "imp_hull_grey", "imp_dark_trench", "imp_hull_grey"],
            f"forward_prong_{side}",
            cap_start="imp_hull_grey",
            cap_end="imp_dark_trench",
        )

    # Stepped Imperial dorsal citadel & forward command bridge
    m.add_beveled_deck(0.0, -48.0, 16.0, 17.0, 34.0, 7.5, "imp_hull_grey", "dorsal_citadel_tier1")
    m.add_beveled_deck(0.0, -56.0, 23.5, 11.5, 18.0, 6.0, "imp_hull_grey", "dorsal_citadel_tier2")
    m.add_loft(
        [
            [(-5.0, -64.0, 29.0), (5.0, -64.0, 29.0), (5.0, -48.0, 29.0), (-5.0, -48.0, 29.0)],
            [(-3.8, -62.0, 38.0), (3.8, -62.0, 38.0), (3.8, -50.0, 38.0), (-3.8, -50.0, 38.0)],
        ],
        "imp_dark_trench",
        "command_tower_neck",
        cap_start="imp_hull_grey",
        cap_end="imp_hull_grey",
    )
    m.add_beveled_deck(0.0, -55.0, 37.8, 12.0, 5.5, 4.2, "imp_hull_grey", "command_bridge_head")
    for w in range(-3, 4):
        m.add_box(w * 2.4, -49.4, 39.8, 0.55, 0.14, 0.25, "imp_bridge_glow", f"bridge_slit_{w + 3}")

    # Four quad-laser flank barbettes (2 dorsal, 2 ventral)
    for idx, (ty, tx) in enumerate(((-32.0, 22.0), (10.0, 18.0))):
        for side in (-1.0, 1.0):
            m.add_beveled_deck(side * tx, ty, 11.5, 3.4, 4.0, 2.2, "imp_hull_grey", f"dorsal_turret_{side}_{idx}")
            m.add_box(side * tx, ty + 3.8, 13.4, 0.9, 3.4, 0.35, "imp_dark_trench", f"dorsal_barrel_{side}_{idx}")

    # Three Imperial sublight ion drive bells (1 large central + 2 outboard)
    for idx, (ex, rad, length) in enumerate(((0.0, 8.8, 14.0), (-21.0, 6.2, 11.5), (21.0, 6.2, 11.5))):
        m.add_lathe(
            [(-114.0 - length, rad), (-114.0 - length * 0.35, rad * 0.88), (-113.0, rad * 0.80)],
            "y",
            (ex, 0.0, 1.0),
            "imp_dark_trench",
            f"ion_bell_{idx}",
            segments=12,
            cap_lo_mat="imp_ion_glow",
        )
    m.smooth_curves()
    return m


def make_mc80_mesh() -> SkyboxMesh:
    """Build Rebel Alliance MC80 Mon Calamari Star Cruiser (~456 m sculpted hull)."""
    m = SkyboxMesh()
    n_ring = 16
    stations = [
        (-224.0, 22.0, 14.0, -3.0),
        (-188.0, 48.0, 29.0, -2.0),
        (-130.0, 72.0, 41.0,  0.0),
        ( -55.0, 78.0, 45.0,  2.0),
        (  30.0, 71.0, 40.0,  2.0),
        ( 108.0, 54.0, 30.0,  1.0),
        ( 172.0, 32.0, 18.0,  0.0),
        ( 214.0, 13.0,  8.0, -1.0),
        ( 228.0,  4.0,  2.6, -1.0),
    ]
    sections: list[list[Vec3]] = []
    for y, rx, rz, zc in stations:
        ring: list[Vec3] = []
        for k in range(n_ring):
            ang = k * math.tau / n_ring
            ca, sa = math.cos(ang), math.sin(ang)
            # Flattened ventral keel and sculpted organic dorsal spine
            z_mod = 1.06 if sa > 0.0 else 0.82
            x_mod = 1.0 + 0.06 * math.cos(2.0 * ang)
            ring.append((rx * ca * x_mod, y, zc + rz * sa * z_mod))
        sections.append(ring)
    side_mats = ["reb_hull_ivory"] * n_ring
    side_mats[0] = side_mats[n_ring // 2] = "reb_dark_trench"
    side_mats[2] = side_mats[n_ring // 2 - 2] = "reb_crimson"
    m.add_loft(sections, side_mats, "mc80_primary_hull", cap_start="reb_dark_trench", cap_end="reb_hull_ivory")

    # Organic blister pods (shield projectors, flank hangars, dorsal/ventral command pods)
    blisters = [
        ( 0.0,  -28.0,  42.0, 26.0, 62.0, 13.0, "reb_hull_ivory", "dorsal_spine_blister"),
        ( 0.0,   64.0,  34.0, 18.0, 44.0, 10.0, "reb_crimson",    "forward_command_blister"),
        ( 0.0,  -40.0, -34.0, 20.0, 48.0, 11.0, "reb_hull_ivory", "ventral_sensor_pod"),
        (-68.0, -35.0,   3.0, 18.0, 56.0, 14.0, "reb_hull_ivory", "port_wing_pod"),
        ( 68.0, -35.0,   3.0, 18.0, 56.0, 14.0, "reb_hull_ivory", "stbd_wing_pod"),
        (-52.0,  72.0,   4.0, 13.0, 36.0,  9.5, "reb_hull_ivory", "port_fwd_blister"),
        ( 52.0,  72.0,   4.0, 13.0, 36.0,  9.5, "reb_hull_ivory", "stbd_fwd_blister"),
    ]
    for bx, by, bz, rx, ry, rz, bmat, bname in blisters:
        pod_rings = []
        for frac, scale in ((-1.0, 0.28), (-0.55, 0.82), (0.0, 1.0), (0.55, 0.82), (1.0, 0.28)):
            pod_rings.append([
                (bx + rx * scale * math.cos(k * math.tau / 12),
                 by + ry * frac,
                 bz + rz * scale * math.sin(k * math.tau / 12))
                for k in range(12)
            ])
        m.add_loft(pod_rings, bmat, bname, cap_start=bmat, cap_end=bmat)

    # Recessed flank hangar apertures + warm amber Rebel bridge viewports
    for side in (-1.0, 1.0):
        m.add_box(side * 82.0, -35.0, 3.0, 2.5, 20.0, 4.2, "reb_dark_trench", f"hangar_recess_{side}")
        m.add_box(side * 84.3, -35.0, 1.2, 0.2, 14.0, 0.6, "reb_bridge_glow", f"hangar_guide_{side}")
    for w in range(-3, 4):
        m.add_box(w * 2.8, 102.0, 39.5, 0.65, 0.2, 0.35, "reb_bridge_glow", f"mc80_bridge_window_{w + 3}")

    # 7 aft Mon Calamari sublight drive bells
    for idx, (ex, ez, rad, length) in enumerate((
        (  0.0,  0.0, 12.5, 20.0),
        (-24.0,  5.0, 10.0, 18.0),
        ( 24.0,  5.0, 10.0, 18.0),
        (-22.0, -9.0,  8.5, 16.0),
        ( 22.0, -9.0,  8.5, 16.0),
        (-44.0,  1.0,  7.5, 15.0),
        ( 44.0,  1.0,  7.5, 15.0),
    )):
        m.add_lathe(
            [(-224.0 - length, rad), (-224.0 - length * 0.35, rad * 0.88), (-222.0, rad * 0.78)],
            "y",
            (ex, 0.0, ez),
            "reb_dark_trench",
            f"mc80_engine_{idx}",
            segments=12,
            cap_lo_mat="reb_engine_amber",
        )
    m.smooth_curves()
    return m


def make_nebulon_mesh() -> SkyboxMesh:
    """Build Rebel Alliance EF76 Nebulon-B Escort Frigate (~276 m blade-and-spar frigate)."""
    m = SkyboxMesh()
    # Forward deep vertical blade prow (y = +38 .. +138 m, z = -54 .. +34 m)
    prow_sections = [
        [(-14.0,  38.0,  26.0), (14.0,  38.0,  26.0), (17.0,  38.0,   4.0), ( 9.0,  38.0, -44.0), (-9.0,  38.0, -44.0), (-17.0,  38.0,   4.0)],
        [(-18.0,  76.0,  32.0), (18.0,  76.0,  32.0), (21.0,  76.0,   6.0), (10.5,  76.0, -54.0), (-10.5, 76.0, -54.0), (-21.0,  76.0,   6.0)],
        [(-15.0, 114.0,  28.0), (15.0, 114.0,  28.0), (16.5, 114.0,   5.0), ( 7.5, 114.0, -46.0), ( -7.5,114.0, -46.0), (-16.5, 114.0,   5.0)],
        [( -7.0, 138.0,  18.0), ( 7.0, 138.0,  18.0), ( 8.0, 138.0,   4.0), ( 3.5, 138.0, -24.0), ( -3.5,138.0, -24.0), ( -8.0, 138.0,   4.0)],
    ]
    m.add_loft(
        prow_sections,
        ["reb_hull_ivory", "reb_dark_trench", "reb_hull_ivory", "reb_dark_trench", "reb_hull_ivory", "reb_dark_trench"],
        "forward_blade_hull",
        cap_start="reb_dark_trench",
        cap_end="reb_crimson",
    )
    # Medical / command bridge deck & viewports beneath the forward blade
    m.add_beveled_deck(0.0, 88.0, 32.0, 13.0, 22.0, 6.5, "reb_crimson", "forward_upper_deck")
    m.add_box(0.0, 96.0, -57.5, 2.2, 11.0, 4.5, "reb_dark_trench", "ventral_sensor_fin")
    for w in range(-2, 3):
        m.add_box(w * 2.8, 108.0, -28.0, 0.7, 0.25, 0.45, "reb_bridge_glow", f"medical_bay_window_{w + 2}")

    # Long narrow central connecting spar (y = -72 .. +42 m)
    m.add_box(0.0, -15.0, 8.0, 5.2, 57.0, 5.5, "reb_dark_trench", "connecting_spinal_spar", top_material="reb_hull_ivory")
    for rib in range(-3, 4):
        m.add_box(0.0, -15.0 + rib * 14.0, 8.0, 6.6, 1.8, 6.8, "reb_hull_ivory", f"spar_bulkhead_ring_{rib + 3}")

    # Aft engineering block & drive fin (y = -132 .. -68 m)
    m.add_beveled_deck(0.0, -98.0, -6.0, 24.0, 30.0, 28.0, "reb_hull_ivory", "aft_engineering_hull")
    m.add_box(0.0, -96.0, 27.0, 5.5, 20.0, 9.0, "reb_crimson", "aft_dorsal_stabilizer")
    for idx, (ex, ez, rad) in enumerate((
        (  0.0,  8.0, 7.2),
        (-12.5, 11.0, 5.6),
        ( 12.5, 11.0, 5.6),
        (-12.5,  0.0, 5.4),
        ( 12.5,  0.0, 5.4),
        (  0.0, -5.0, 5.0),
    )):
        m.add_lathe(
            [(-138.0, rad), (-131.0, rad * 0.88), (-126.0, rad * 0.78)],
            "y",
            (ex, 0.0, ez),
            "reb_dark_trench",
            f"nebulon_engine_{idx}",
            segments=10,
            cap_lo_mat="reb_engine_amber",
        )
    m.smooth_curves()
    return m


def make_cr90_mesh() -> SkyboxMesh:
    """Build Rebel Alliance CR90 Corellian Corvette / Blockade Runner (~148 m)."""
    m = SkyboxMesh()
    # Iconic transverse hammerhead bow command module (y = +54 .. +74 m)
    m.add_lathe(
        [(-16.0, 6.2), (-12.5, 8.8), (12.5, 8.8), (16.0, 6.2)],
        "z",
        (0.0, 64.0, 0.0),
        "reb_hull_ivory",
        "hammerhead_central_drum",
        segments=14,
    )
    for side in (-1.0, 1.0):
        m.add_lathe(
            [(side * 6.0 if side > 0 else -22.0, 5.8), (22.0 if side > 0 else -6.0, 5.8)],
            "x",
            (0.0, 64.0, 0.0),
            "reb_crimson" if side > 0 else "reb_hull_ivory",
            f"hammerhead_wing_{side}",
            segments=12,
        )
    for w in range(-2, 3):
        m.add_box(w * 2.4, 72.9, 1.5, 0.65, 0.18, 0.35, "reb_bridge_glow", f"cr90_cockpit_window_{w + 2}")

    # Slender neck, midship fuselage collar, and crimson Rebel Alliance bands
    m.add_lathe(
        [(-42.0, 10.5), (-18.0, 11.8), (14.0, 9.6), (38.0, 6.8), (56.0, 6.2)],
        "y",
        (0.0, 0.0, 0.0),
        "reb_hull_ivory",
        "central_fuselage_spine",
        segments=16,
        band_materials={1: "reb_crimson", 3: "reb_dark_trench"},
    )
    for side in (-1.0, 1.0):
        m.add_box(side * 13.5, -10.0, 0.0, 4.2, 24.0, 4.5, "reb_hull_ivory", f"midship_sponson_{side}")

    # Dorsal & ventral dual-turbolaser towers
    for sign, label in ((1.0, "dorsal"), (-1.0, "ventral")):
        m.add_lathe(
            [(8.0, 4.2), (14.5, 3.1)] if sign > 0 else [(-14.5, 3.1), (-8.0, 4.2)],
            "z",
            (0.0, 12.0, 0.0),
            "reb_dark_trench",
            f"{label}_turret_tower",
            segments=10,
        )

    # Transverse 11-thruster aft engine rack (3x2 + 5x1 Blockade Runner cluster)
    m.add_box(0.0, -49.0, 0.0, 23.0, 7.5, 9.5, "reb_dark_trench", "aft_engine_manifold")
    nozzles = [
        (-18.0,  4.8), (-9.0,  4.8), (0.0,  4.8), (9.0,  4.8), (18.0,  4.8),
        (-18.0, -4.8), (-9.0, -4.8), (0.0, -4.8), (9.0, -4.8), (18.0, -4.8),
        (  0.0,  0.0),
    ]
    for idx, (ex, ez) in enumerate(nozzles):
        m.add_lathe(
            [(-74.0, 3.6), (-64.0, 3.2), (-55.0, 3.0)],
            "y",
            (ex, 0.0, ez),
            "reb_dark_trench",
            f"cr90_thruster_{idx}",
            segments=10,
            cap_lo_mat="reb_engine_amber",
        )
    m.smooth_curves()
    return m


def make_tie_ln_mesh() -> SkyboxMesh:
    """Build Imperial TIE/ln Starfighter (~9.2 m skybox pursuit fighter)."""
    m = SkyboxMesh()
    # Central spherical cockpit ball & forward octagonal viewport bezel
    ball_rings = [(z, math.sqrt(max(0.18, 1.55 ** 2 - z * z))) for z in (-1.45, -1.05, -0.55, 0.0, 0.55, 1.05, 1.45)]
    m.add_lathe(ball_rings, "z", (0.0, 0.0, 0.0), "imp_hull_grey", "tie_cockpit_ball", segments=14)
    m.add_lathe([(1.30, 0.95), (1.68, 0.78)], "y", (0.0, 0.0, 0.0), "imp_dark_trench", "tie_viewport", segments=8)
    for side in (-1.0, 1.0):
        m.add_box(side * 0.42, 1.72, -0.95, 0.09, 0.35, 0.09, "vfx_bolt_green", f"tie_chin_laser_{side}")

    # Twin horizontal wing pylons & vertical hexagonal solar-array panels
    m.add_lathe([(-3.55, 0.42), (3.55, 0.42)], "x", (0.0, 0.0, 0.0), "imp_hull_grey", "tie_wing_spar", segments=10)
    for side in (-1.0, 1.0):
        wx = side * 3.65
        hex_pts_lo = []
        hex_pts_hi = []
        for y, z in ((-3.5, 0.0), (-1.9, 4.4), (1.9, 4.4), (3.5, 0.0), (1.9, -4.4), (-1.9, -4.4)):
            hex_pts_lo.append((wx - 0.14, y, z))
            hex_pts_hi.append((wx + 0.14, y, z))
        m.add_loft(
            [hex_pts_lo, hex_pts_hi],
            "imp_hull_grey",
            f"tie_solar_wing_{side}",
            cap_start="tie_solar_panel",
            cap_end="tie_solar_panel",
        )
        m.add_box(wx, 0.0, 0.0, 0.22, 3.45, 0.22, "imp_hull_grey", f"tie_spoke_horiz_{side}")
        m.add_box(wx, 0.0, 0.0, 0.22, 0.22, 4.35, "imp_hull_grey", f"tie_spoke_vert_{side}")
    return m


def make_xwing_mesh() -> SkyboxMesh:
    """Build Rebel Alliance T-65B X-Wing Starfighter (~12.6 m attack S-foil fighter)."""
    m = SkyboxMesh()
    # Slender tapered hexagonal nose & fuselage spine (-4.8 .. +6.4 m)
    fuselage = [
        [(-0.78, -4.8,  0.58), (0.78, -4.8,  0.58), (0.92, -4.8, -0.52), (-0.92, -4.8, -0.52)],
        [(-0.84, -1.0,  0.66), (0.84, -1.0,  0.66), (0.96, -1.0, -0.56), (-0.96, -1.0, -0.56)],
        [(-0.56,  2.8,  0.44), (0.56,  2.8,  0.44), (0.64,  2.8, -0.40), (-0.64,  2.8, -0.40)],
        [(-0.24,  6.4,  0.20), (0.24,  6.4,  0.20), (0.28,  6.4, -0.20), (-0.28,  6.4, -0.20)],
    ]
    m.add_loft(
        fuselage,
        ["reb_crimson", "reb_hull_ivory", "reb_hull_ivory", "reb_hull_ivory"],
        "xwing_fuselage",
        cap_start="reb_dark_trench",
        cap_end="reb_crimson",
    )
    m.add_beveled_deck(0.0, -0.4, 0.62, 0.52, 1.45, 0.48, "reb_dark_trench", "xwing_canopy")

    # Four deployed S-foils in +/-21 degree attack X-configuration + 4 engines + 4 wingtip cannons
    ang = math.radians(21.0)
    ca, sa = math.cos(ang), math.sin(ang)
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            tag = f"{'s' if sx > 0 else 'p'}{'u' if sz > 0 else 'd'}"
            root_x, root_z = sx * 0.85, sz * 0.30
            tip_x, tip_z = sx * (0.85 + 4.8 * ca), sz * (0.30 + 4.8 * sa)
            foil = [
                [(root_x, -4.4, root_z - 0.09), (root_x, -1.2, root_z - 0.09),
                 (root_x, -1.2, root_z + 0.09), (root_x, -4.4, root_z + 0.09)],
                [(tip_x,  -4.1, tip_z - 0.07),  (tip_x,  -1.9, tip_z - 0.07),
                 (tip_x,  -1.9, tip_z + 0.07),  (tip_x,  -4.1, tip_z + 0.07)],
            ]
            m.add_loft(foil, "reb_hull_ivory", f"s_foil_{tag}", cap_start="reb_hull_ivory", cap_end="reb_crimson")
            # Inboard fusial thrust engine & glowing nozzle
            eng_x, eng_z = sx * (0.85 + 0.95 * ca), sz * (0.30 + 0.95 * sa)
            m.add_lathe(
                [(-5.6, 0.36), (-4.7, 0.42), (-1.4, 0.44), (-1.1, 0.38)],
                "y",
                (eng_x, 0.0, eng_z),
                "reb_hull_ivory",
                f"fusial_engine_{tag}",
                segments=10,
                cap_lo_mat="reb_engine_amber",
                band_materials={0: "reb_dark_trench", 1: "reb_crimson"},
            )
            # Wingtip Taim & Bak KX9 laser cannon
            m.add_lathe(
                [(-4.2, 0.14), (-1.5, 0.12), (2.2, 0.07)],
                "y",
                (tip_x, 0.0, tip_z),
                "reb_dark_trench",
                f"laser_cannon_{tag}",
                segments=8,
                cap_hi_mat="vfx_bolt_red",
            )
    return m
