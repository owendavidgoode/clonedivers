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

    for side in (-1.0, 1.0):
        tag = "stbd" if side > 0 else "port"
        stripe_sec: list[list[Vec3]] = []
        for y, x_in, x_out in [
            (-160.0, 34.0, 68.0),
            ( -65.0, 28.0, 56.0),
            (  40.0, 20.0, 40.0),
            ( 140.0, 11.0, 23.0),
            ( 212.0,  4.0,  9.5),
        ]:
            zi = hull_deck_z(x_in, y)
            zo = hull_deck_z(x_out, y)
            xi, xo = side * x_in, side * x_out
            if side > 0:
                stripe_sec.append([(xi, y, zi - 0.5), (xo, y, zo - 0.5), (xo, y, zo + 1.8), (xi, y, zi + 1.8)])
            else:
                stripe_sec.append([(xo, y, zo - 0.5), (xi, y, zi - 0.5), (xi, y, zi + 1.8), (xo, y, zo + 1.8)])
        m.add_loft(
            stripe_sec,
            "rep_crimson",
            f"crimson_deck_stripe_{tag}",
            cap_start="rep_crimson",
            cap_end="rep_crimson",
        )

        # Open-Circle Fleet gold emblem block on forward-mid dorsal shoulder
        yb0, yb1 = 52.0, 86.0
        xb0, xb1 = 44.0, 58.0
        zm = hull_deck_z(0.5 * (xb0 + xb1), 0.5 * (yb0 + yb1)) + 2.2
        m.add_box(
            side * 0.5 * (xb0 + xb1),
            0.5 * (yb0 + yb1),
            zm,
            0.5 * (xb1 - xb0),
            0.5 * (yb1 - yb0),
            1.6,
            "rep_gold",
            f"open_circle_badge_{tag}",
        )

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
    m.add_box(
        0.0,
        -129.0,
        91.5,
        54.0,
        15.0,
        6.0,
        "rep_hull_grey",
        "bridge_hammerhead_wings",
        top_material="rep_crimson",
        front_material="rep_bridge_glow",
        back_material="rep_dark_trench",
    )
    m.add_box(0.0, -131.0, 100.5, 18.0, 9.0, 3.5, "rep_hull_grey", "bridge_crown")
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

    return m


def make_lucrehulk_mesh() -> SkyboxMesh:
    """Build CIS Lucrehulk-class Battleship (~840 m C-shaped split torus + central Core Ship)."""
    m = SkyboxMesh()

    phi_start = math.radians(32.0)
    phi_end = math.radians(328.0)
    n_seg = 28
    r_in, r_out = 252.0, 418.0
    r_mid_in, r_mid_out = 278.0, 392.0
    z_deck = 45.0
    z_lip = 16.0
    z_trench = 10.0

    profile_rz = [
        (r_mid_in,  z_deck),
        (r_mid_out, z_deck),
        (r_out,     z_lip),
        (r_out - 12.0,  z_trench),
        (r_out - 12.0, -z_trench),
        (r_out,    -z_lip),
        (r_mid_out, -z_deck),
        (r_mid_in,  -z_deck),
        (r_in,     -z_lip),
        (r_in + 14.0,   0.0),
        (r_in,      z_lip),
    ]

    def ring_section(phi: float, scale_r: float = 1.0, scale_z: float = 1.0) -> list[Vec3]:
        sp, cp = math.sin(phi), math.cos(phi)
        pts: list[Vec3] = []
        for r, z in profile_rz:
            rr = 335.0 + (r - 335.0) * scale_r
            pts.append((rr * sp, rr * cp, z * scale_z))
        return pts

    phis = [phi_start + (phi_end - phi_start) * i / n_seg for i in range(n_seg + 1)]
    ring_sections = [ring_section(p) for p in phis]

    for si in range(n_seg):
        is_blue_band = (si % 4 == 1)
        bevel_mat = "cis_blue_stripe" if is_blue_band else "cis_hull_grey"
        side_mats = [
            "cis_hull_grey",
            bevel_mat,
            "cis_dark_trench",
            "cis_dark_trench",
            "cis_dark_trench",
            bevel_mat,
            "cis_hull_grey",
            "cis_hull_grey",
            "cis_hangar_glow",
            "cis_hangar_glow",
            bevel_mat,
        ]
        m.add_loft(
            [ring_sections[si], ring_sections[si + 1]],
            side_mats,
            f"outer_ring_seg_{si}",
            cap_start="cis_dark_trench" if si == 0 else None,
            cap_end="cis_dark_trench" if si == n_seg - 1 else None,
        )

    for ri in range(2, n_seg, 4):
        p_center = phis[ri]
        s_lo = ring_section(p_center - 0.022, scale_r=1.06, scale_z=1.12)
        s_hi = ring_section(p_center + 0.022, scale_r=1.06, scale_z=1.12)
        m.add_loft(
            [s_lo, s_hi],
            "cis_dark_trench",
            f"ring_armor_rib_{ri}",
            cap_start="cis_hull_grey",
            cap_end="cis_hull_grey",
        )

    for side in (-1.0, 1.0):
        tag = "stbd" if side > 0 else "port"
        mand_secs: list[list[Vec3]] = []
        for y, xc, hw, hz in [
            (255.0, 182.0, 56.0, 42.0),
            (345.0, 168.0, 50.0, 38.0),
            (422.0, 156.0, 40.0, 31.0),
            (442.0, 152.0, 28.0, 22.0),
        ]:
            x0, x1 = side * (xc - hw), side * (xc + hw)
            xl, xr = (x0, x1) if x0 < x1 else (x1, x0)
            mand_secs.append([
                (xl + 8.0, y,  hz),
                (xr - 8.0, y,  hz),
                (xr,       y,  12.0),
                (xr,       y, -12.0),
                (xr - 8.0, y, -hz),
                (xl + 8.0, y, -hz),
                (xl,       y, -12.0),
                (xl,       y,  12.0),
            ])
        inward_glow = "cis_hangar_glow"
        mand_mats = [
            "cis_blue_stripe",
            "cis_hull_grey",
            "cis_dark_trench" if side > 0 else inward_glow,
            "cis_hull_grey",
            "cis_hull_grey",
            "cis_hull_grey",
            inward_glow if side > 0 else "cis_dark_trench",
            "cis_hull_grey",
        ]
        m.add_loft(
            mand_secs,
            mand_mats,
            f"forward_mandible_{tag}",
            cap_start="cis_dark_trench",
            cap_end="cis_hangar_glow",
        )

    core_center = (0.0, -15.0, 0.0)
    core_rings = [
        (-120.0,  26.0),
        (-104.0,  64.0),
        ( -78.0,  94.0),
        ( -46.0, 113.0),
        ( -16.0, 121.0),
        ( -12.0, 108.0),
        (  12.0, 108.0),
        (  16.0, 121.0),
        (  46.0, 113.0),
        (  78.0,  94.0),
        ( 104.0,  64.0),
        ( 120.0,  28.0),
    ]
    core_band_mats = {
        2: "cis_blue_stripe",
        4: "cis_dark_trench",
        5: "cis_hangar_glow",
        6: "cis_dark_trench",
        8: "cis_blue_stripe",
    }
    m.add_lathe(
        core_rings,
        "z",
        core_center,
        "cis_hull_grey",
        "central_core_sphere",
        segments=24,
        band_materials=core_band_mats,
    )

    m.add_lathe(
        [(-142.0, 14.0), (-132.0, 34.0), (-118.0, 42.0)],
        "z",
        core_center,
        "cis_dark_trench",
        "core_ventral_reactor",
        segments=14,
        cap_lo_mat="cis_engine_glow",
    )

    m.add_box(0.0, -192.0, 0.0, 44.0, 74.0, 24.0, "cis_hull_grey", "docking_arm_aft", top_material="cis_blue_stripe")
    m.add_box(-186.0, -15.0, 0.0, 76.0, 30.0, 20.0, "cis_hull_grey", "docking_arm_port", top_material="cis_dark_trench")
    m.add_box( 186.0, -15.0, 0.0, 76.0, 30.0, 20.0, "cis_hull_grey", "docking_arm_stbd", top_material="cis_dark_trench")

    m.add_lathe(
        [(116.0, 30.0), (144.0, 22.0), (156.0, 32.0), (168.0, 20.0), (174.0, 8.0)],
        "z",
        core_center,
        "cis_hull_grey",
        "core_command_citadel",
        segments=10,
        band_materials={1: "cis_hangar_glow", 2: "cis_blue_stripe"},
    )
    for side in (-1.0, 1.0):
        m.add_box(
            side * 9.0,
            -15.0,
            188.0,
            2.2,
            2.6,
            16.0,
            "cis_hull_grey",
            f"core_sensor_spire_{'stbd' if side > 0 else 'port'}",
        )

    for idx, deg in enumerate((156.0, 164.0, 172.0, 180.0, 188.0, 196.0, 204.0)):
        ang = math.radians(deg)
        sp, cp = math.sin(ang), math.cos(ang)
        r_base = 414.0
        bx, by = r_base * sp, r_base * cp
        rad_bell = 22.0 if deg == 180.0 else 16.0
        m.add_lathe(
            [(by - 28.0, rad_bell), (by - 8.0, rad_bell * 0.85), (by + 4.0, rad_bell * 0.75)],
            "y",
            (bx, 0.0, 0.0),
            "cis_dark_trench",
            f"lucrehulk_engine_bell_{idx}",
            segments=12,
            cap_lo_mat="cis_engine_glow",
        )
        m.add_lathe(
            [(by - 36.0, rad_bell * 0.45), (by - 26.0, rad_bell * 0.82)],
            "y",
            (bx, 0.0, 0.0),
            "cis_engine_glow",
            f"lucrehulk_engine_core_{idx}",
            segments=10,
            cap_lo_mat="cis_engine_glow",
            cap_hi_mat="cis_engine_glow",
        )

    return m


def make_bolt_mesh(bolt_material: str) -> SkyboxMesh:
    """Build an elongated 96 m HDR turbolaser broadside bolt oriented along +Y."""
    m = SkyboxMesh()
    m.add_lathe(
        [
            (-48.0, 1.4),
            (-34.0, 4.6),
            (  0.0, 5.8),
            ( 34.0, 4.8),
            ( 48.0, 1.6),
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
    """Build a 44 m 3D multi-spike starburst hull impact flash."""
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
    return m
