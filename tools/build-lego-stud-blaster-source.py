#!/usr/bin/env python3
"""Author an original megaphone/stud blaster source mesh, without game writes.

Outputs metres in x-right/y-forward/z-up coordinates, flat-shaded OBJ/MTL and
an explicit triangle/normal/material JSON for the existing asset packers.
This is authored geometry only: rig binding, game materials and live fit are
separate gates. Never edits accepted LEGO body proportions.
"""
from __future__ import annotations

import argparse
from collections import Counter
from dataclasses import dataclass, field
import hashlib
import json
import math
from pathlib import Path

Vec3 = tuple[float, float, float]


def sub(a: Vec3, b: Vec3) -> Vec3:
    return tuple(x - y for x, y in zip(a, b, strict=True))


def cross(a: Vec3, b: Vec3) -> Vec3:
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


@dataclass
class Mesh:
    positions: list[Vec3] = field(default_factory=list)
    normals: list[Vec3] = field(default_factory=list)
    faces: list[dict] = field(default_factory=list)

    def face(self, points: list[Vec3], material: str, component: str) -> None:
        n = cross(sub(points[1], points[0]), sub(points[2], points[0]))
        length = math.sqrt(sum(v * v for v in n))
        if length < 1e-12:
            raise ValueError(f"Degenerate face in {component}")
        n = tuple(v / length for v in n)
        base = len(self.positions)
        self.positions.extend(points)
        self.normals.extend([n] * len(points))
        for i in range(1, len(points) - 1):
            self.faces.append({"indices": [base, base + i, base + i + 1],
                               "material": material, "component": component})

    def lathe(self, rings: list[tuple[float, float]], axis: str, center: Vec3,
              material: str, component: str, segments: int = 24) -> None:
        """Closed solid with ordered axial (position,radius) rings and flat caps."""
        if axis not in {"y", "z"} or segments < 3 or len(rings) < 2:
            raise ValueError("Invalid lathe specification")
        if any(radius <= 0 for _, radius in rings):
            raise ValueError("Ring radius must be positive")
        if any(a[0] >= b[0] for a, b in zip(rings, rings[1:])):
            raise ValueError("Ring positions must increase")

        def point(at: float, radius: float, angle: float) -> Vec3:
            x, t = radius * math.cos(angle), radius * math.sin(angle)
            # (x,y,z) bases chosen so positive winding faces along +axis.
            local = (x, at, -t) if axis == "y" else (x, t, at)
            return tuple(a + b for a, b in zip(center, local, strict=True))

        circles = [[point(at, radius, i * math.tau / segments)
                    for i in range(segments)] for at, radius in rings]
        self.face(list(reversed(circles[0])), material, component)
        for lo, hi in zip(circles, circles[1:]):
            for i in range(segments):
                j = (i + 1) % segments
                self.face([lo[i], lo[j], hi[j], hi[i]], material, component)
        self.face(circles[-1], material, component)


def make_mesh() -> Mesh:
    mesh = Mesh()
    # A cylindrical minifigure-style grip and flared loudspeaker barrel. This
    # design is original procedural art; it does not extract a licensed model.
    mesh.lathe([(-.100, .016), (-.095, .020), (.075, .020), (.080, .016)],
               "z", (0, -.030, 0), "black_plastic", "cylindrical_grip")
    mesh.lathe([(-.095, .025), (-.090, .030), (-.015, .030), (.015, .034),
                (.120, .046), (.130, .046)],
               "y", (0, 0, .100), "black_plastic", "megaphone_body")
    mesh.lathe([(.130, .046), (.135, .050), (.145, .050), (.150, .046)],
               "y", (0, 0, .100), "black_plastic", "megaphone_rim")
    # Small neck, faceted jewel and raised stud establish the classic silhouette.
    mesh.lathe([(.146, .029), (.158, .029)], "y", (0, 0, .100),
               "red_gem", "gem_connector", 16)
    mesh.lathe([(.158, .029), (.176, .043), (.190, .043), (.205, .026)],
               "y", (0, 0, .100), "red_gem", "faceted_gem", 8)
    mesh.lathe([(.205, .017), (.216, .017), (.220, .014)],
               "y", (0, 0, .100), "red_gem", "front_stud", 16)
    return mesh


def validate(mesh: Mesh) -> dict:
    if not mesh.faces or len(mesh.positions) != len(mesh.normals):
        raise ValueError("Missing geometry or normals")
    if not all(math.isfinite(v) for p in mesh.positions + mesh.normals for v in p):
        raise ValueError("Nonfinite vertex")
    edge_counts: Counter = Counter()
    edge_directions: Counter = Counter()
    volumes: Counter = Counter()
    for face in mesh.faces:
        points = [mesh.positions[i] for i in face["indices"]]
        normal = cross(sub(points[1], points[0]), sub(points[2], points[0]))
        if sum(v * v for v in normal) < 1e-20:
            raise ValueError("Degenerate triangle")
        component = face["component"]
        volumes[component] += sum(a * b for a, b in zip(points[0], cross(points[1], points[2]))) / 6
        # Weld positions for topological checks while retaining flat shading.
        welded = [tuple(round(v, 9) for v in p) for p in points]
        for a, b in zip(welded, welded[1:] + welded[:1]):
            key = (component, tuple(sorted((a, b))))
            edge_counts[key] += 1
            edge_directions[key] += 1 if a < b else -1
    if (any(n != 2 for n in edge_counts.values())
            or any(n != 0 for n in edge_directions.values())
            or any(v <= 0 for v in volumes.values())):
        raise ValueError("Component is not a closed, outward-wound solid")
    return {"vertices": len(mesh.positions), "triangles": len(mesh.faces),
            "components": dict(Counter(f["component"] for f in mesh.faces)),
            "componentVolumesM3": dict(volumes),
            "boundsM": [[min(p[i] for p in mesh.positions) for i in range(3)],
                        [max(p[i] for p in mesh.positions) for i in range(3)]],
            "closedOutwardComponents": True}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    mesh = make_mesh()
    receipt = validate(mesh)
    args.out.mkdir(parents=True, exist_ok=False)
    obj = ["# Original procedural megaphone + gem-stud blaster; metres",
           "mtllib stud-blaster.mtl"]
    obj += ["v " + " ".join(f"{v:.9f}" for v in p) for p in mesh.positions]
    obj += ["vn " + " ".join(f"{v:.9f}" for v in n) for n in mesh.normals]
    previous = None
    for face in mesh.faces:
        group = (face["component"], face["material"])
        if group != previous:
            obj.extend([f"g {group[0]}", f"usemtl {group[1]}"])
            previous = group
        obj.append("f " + " ".join(f"{i+1}//{i+1}" for i in face["indices"]))
    (args.out / "stud-blaster.obj").write_text("\n".join(obj) + "\n", encoding="utf-8")
    (args.out / "stud-blaster.mtl").write_text(
        "newmtl black_plastic\nKd 0.025 0.028 0.035\nKs 0.35 0.35 0.35\nNs 100\n\n"
        "newmtl red_gem\nKd 0.8 0.025 0.035\nKs 0.8 0.8 0.8\nNs 180\nd 0.88\n",
        encoding="utf-8")
    doc = {"positions": mesh.positions, "normals": mesh.normals, "triangles": mesh.faces}
    (args.out / "stud-blaster.mesh.json").write_text(json.dumps(doc) + "\n", encoding="utf-8")
    receipt.update({"units": "metres", "axes": "x right, y forward, z up",
                    "proposedHost": {"name": "P-19 Redeemer", "item": "ed550938",
                                     "unit": "3575aabc5f1f9326"},
                    "gameAssetBuilt": False, "liveFitAccepted": False,
                    "provenance": "Original procedural geometry, not a recovered donor",
                    "remaining": ["Qualified target rig binding and native muzzle alignment",
                                  "Engine material/UV provider closure", "Archive round-trip",
                                  "Selector, equipped, fire, reload and holster captures"]})
    receipt["files"] = {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                        for p in sorted(args.out.iterdir()) if p.is_file()}
    (args.out / "source-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(receipt, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
