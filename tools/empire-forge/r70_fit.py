"""Check assembled selectors after alias resolution, including both body builds and shared sleeves."""
from __future__ import annotations

from functools import lru_cache

import numpy as np

import r70_assets as A
import r70_mesh as M
import r70_pose as B
import r70_render as R
import r70_roster as O
import r70_shape as H
from r70_assets import P, UNIT, require

POSES = ("relaxed", "raised", "step")


def points(surfaces):
    return np.concatenate([s.xyz for s in surfaces])


def glove_count(vertices, d):
    return int((vertices[:, 0] * d > .67).sum())


def test_fit(merged, kits, edits, cache):
    """Cache across identical readback bytes, not across mutable unit IDs or filenames."""
    changed = {k for spec in edits.values() for k in spec["kitIds"]}
    report = {}
    signatures = {}

    @lru_cache(None)
    def measure(n):
        data = merged[n, UNIT].parts()
        fingerprint = P.sha(data[0] + data[2])
        signatures[f"{n:016x}"] = fingerprint
        if fingerprint not in cache:
            parts = M.surfaces(data)
            if not parts:
                cache[fingerprint] = None
                return None
            xyz = points(parts)
            require(np.isfinite(xyz).all() and abs(xyz).max() < 3, f"Exploded rest pose {n:016x}")
            require(max(abs(s.uv).max() for s in parts) < 20, f"Damaged UV projection {n:016x}")
            item = dict(faces=sum(len(s.faces) for s in parts),
                        surfaces={P.sha(np.round(s.xyz, 4).tobytes()) for s in parts if len(s.faces) > 100},
                        gloves=[glove_count(xyz, d) for d in (-1, 1)],
                        hands=[int(sum(((s.joints == M.thin(h)) & (s.weights > .5)).sum()
                                       for s in parts)) for h in ("l_hand", "r_hand")],
                        feet=[int(((xyz[:, 2] < .15) & (xyz[:, 0] * d > 0)).sum()) for d in (-1, 1)])
            for posture in POSES:
                vertices = points(B.pose(parts, posture))
                require(np.isfinite(vertices).all() and abs(vertices).max() < 3, f"Pose overflow {n:016x}")
                item[posture] = np.stack([vertices.min(axis=0), vertices.max(axis=0)])
            cache[fingerprint] = item
        return cache[fingerprint]

    for k in sorted(changed):
        kit = kits[k]
        for b in O.BOTH if kit["kind"] == 0 else (0,):
            assembly = f"{k}/{b}"
            units = sorted(A.units(kit, b))
            live = {n: measure(n) for n in units if measure(n)}
            require(live and sum(len(row["surfaces"]) for row in live.values()) ==
                    len(set().union(*(row["surfaces"] for row in live.values()))),
                    f"Empty selector or duplicate surface {assembly}")
            item = dict(liveUnits=[f"{n:016x}" for n in live], name=kit["name"],
                        faces=sum(r["faces"] for r in live.values()), poseBounds={})
            if kit["kind"] == 0:
                for field in ("hands", "feet"):
                    counts = np.sum([r[field] for r in live.values()], axis=0).tolist()
                    require(min(counts) > 50, f"Missing {field} on {assembly}")
                    item[field] = counts
                for side in (0, 1):
                    providers = [n for n in live if live[n]["gloves"][side] > 40]
                    require(len(providers) == 1, f"Overlapping or absent gloves on {assembly}")
            for posture in POSES:
                bounds = np.stack([r[posture] for r in live.values()])
                lo, hi = bounds[:, 0].min(axis=0), bounds[:, 1].max(axis=0)
                if kit["kind"] == 0:
                    require(lo[2] < .15 and hi[2] > 1.43 and lo[0] < -.27 and hi[0] > .27,
                            f"Torso or limb extent {assembly}")
                else:
                    require(lo[2] < 1.625 and hi[2] > 1.75, f"Helmet extent {assembly}")
                item["poseBounds"][posture] = np.array([lo, hi]).round(5).tolist()
            report[assembly] = item

    def get(k, slot, b):
        return M.surfaces(merged[O.slots(kits[k], b)[slot], UNIT].parts())

    optics = {}
    for k in ("d11da85b", "a8bf0ccb"):
        lenses, = [s for s in get(k, 0, 0) if s.material == 0x96e81fc26d6d5e04]
        optics[k] = O.eye_pitch(lenses)
        require(abs(optics[k]) < .01, "KX downward pitch")

    rigid = 0
    largest = 0
    flexible = {277, 280, 320, 407, 627, 714, 1164, 2557}
    for b in O.BOTH:
        for k, slots in (
            (O.BASE, (20, 30, 31, 41, 51, 61, 71)),
            ("5bb4bbb0", (20, 40, 50)), ("c7a5782f", (30, 40, 50, 61, 71)),
            ("a9a71fe7", (20, 31, 41, 51, 61, 71)), ("f7e6f127", (20, 31, 41, 51, 61, 71)),
            ("ecabadbf", (40, 50, 61, 71)), ("23d0e15c", (40, 50, 61, 71)),
            ("38aa207d", (31, 41, 51, 61, 71, 80)), ("9f73133e", (80,)), ("c9d2ad39", (80,)),
            ("ae5978b1", (30, 40, 50, 60, 70, 80, 90)), ("a45385cd", (60, 61, 70, 71)),
            ("16eeb860", (30, 40, 50, 71)), ("b482b460", (40, 50, 60, 70)),
            ("1d60fc90", (80, 90)), ("d2c578e1", (30, 40, 50, 60, 70, 80, 90)),
            ("fde8f657", (30, 40, 50, 60, 70, 80, 90)),
        ):
            for t in slots:
                for s in get(k, t, b):
                    for island in H.islands(s):
                        if k not in ("1d60fc90", "d2c578e1", "fde8f657"):
                            if len(island.faces) in flexible or s.material == 0x72414b8032c82277:
                                continue
                        if len(island.faces) < 4:
                            continue
                        # Compare all edges under three isolated rotations. Small
                        # residuals can arise from quantized stock weights.
                        error = max(edge_error(island, p) for p in POSES)
                        require(error < .0005, f"Flexing plate {k}/{t} faces={len(island.faces)} {error}")
                        largest = max(largest, error)
                        rigid += 1
    return dict(assemblies=report, unitDigests=signatures, opticalPitchDegrees=optics,
                rigidIslands=rigid, largestRigidEdgeErrorMillimetres=largest * 1000,
                robeClearance=[guard(get, b) for b in O.BOTH],
                postureTests=len(POSES) * len(report), armorBuilds=sum("hands" in v for v in report.values()),
                helmets=sum("hands" not in v for v in report.values()))


def edge_error(s, posture):
    def edges(xyz):
        tri = xyz[s.faces]
        return np.linalg.norm(tri - np.roll(tri, 1, axis=1), axis=2)
    return float(np.max(np.abs(edges(B.pose([s], posture)[0].xyz) - edges(s.xyz))))


def guard(get, b):
    """Sweep the robe in the step pose. Below 34 cm the boot is intentionally exposed."""
    top, = get("30e54b57", 21, b)
    legs = get("30e54b57", 40, b) + get("30e54b57", 50, b)
    garment = [top] + [s for s in legs if s.material == top.material]
    boot = [s for s in legs if s.material != top.material]
    require(len(garment) == 3 and boot, "Missing robe half or boot")
    pieces = B.pose(garment + boot, "step")
    xyz = points(pieces)
    strides = np.cumsum([0] + [len(i.xyz) for i in pieces])
    tri = np.concatenate([s.faces + off for s, off in zip(pieces, strides)])
    threshold = sum(len(s.faces) for s in garment)
    seen = []
    for angle in range(0, 360, 30):
        projected = (xyz @ H.rz(angle))[:, [0, 2, 1]]
        projected[:, :2] = projected[:, :2] * 320 + [172, -109]
        _, ids, _ = R.raster(projected, tri, 344, 282)
        seen.append(int(np.sum(ids >= threshold)))
    require(not any(seen), f"Guard boot through hem {b} {seen}")
    return dict(body=b, stepDegrees=30, exposedPixelsAbove34cm=seen)
