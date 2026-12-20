"""Check assembled selectors after alias resolution, including both body builds and shared sleeves."""
from __future__ import annotations

from functools import lru_cache

import numpy as np

import r70_assets as A
import r70_finish as F
import r70_mesh as M
import r70_pose as B
import r70_render as R
import r70_roster as O
import r70_shape as H
from r70_assets import P, UNIT, require

POSES = ("relaxed", "raised", "step")
GUARDS = {"30e54b57": ("royal", 21), "fde8f657": ("shadow", 30)}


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
    for k in ("d11da85b",):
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
        ):
            for t in slots:
                for s in get(k, t, b):
                    for island in H.islands(s):
                        if k not in ("1d60fc90", "d2c578e1"):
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
                robeClearance=[guard(get, k, b) for k in GUARDS for b in O.BOTH],
                postureTests=len(POSES) * len(report), armorBuilds=sum("hands" in v for v in report.values()),
                helmets=sum("hands" not in v for v in report.values()))


def edge_error(s, posture):
    def edges(xyz):
        tri = xyz[s.faces]
        return np.linalg.norm(tri - np.roll(tri, 1, axis=1), axis=2)
    return float(np.max(np.abs(edges(B.pose([s], posture)[0].xyz) - edges(s.xyz))))


def guard(get, kit: str, body: int) -> dict:
    """The open tabard exposes the knees. Check its split, leg weights and rear cape separately."""
    tag, tabard = GUARDS[kit]
    cloth, plate = F.uid(tag + "-cloak"), F.uid(tag + "-plate")
    slots = {slot: get(kit, slot, body) for slot in (20, tabard, 40, 50, 61, 71, 80, 90)}

    def panels(slot):
        outer, = [s for s in slots[slot] if s.material == cloth]
        return H.islands(outer)

    plates = 0
    for slot in (20, 40, 50, 61, 71, 80, 90):
        shell, = [s for s in slots[slot] if s.material == plate]
        for island in H.islands(shell):
            # The Royal Guard's lean neck seal shares the lacquer material.
            if slot == 20 and island.xyz[:, 2].min() > 1.55 and M.thin("head") in island.joints:
                continue
            require(max(edge_error(island, p) for p in POSES) < .0005, f"Flexing Guard plate {kit}/{slot}")
            plates += 1
    cape, yoke = sorted(panels(20), key=lambda s: s.xyz[:, 2].min())
    require(cape.xyz[:, 1].max() < 0 and cape.xyz[:, 2].min() < .45 and
            cape.xyz[:, 2].max() > 1.4 and yoke.xyz[:, 2].max() > 1.55, "Missing Guard train or yoke")
    split = panels(tabard)
    require(len(split) == 4, "Missing front or rear Guard panel")
    strides = []
    for side, sign, slot in (("l_", -1, 40), ("r_", 1, 50)):
        pair = [s for s in split if (s.xyz[:, 0] * sign > 0).all()]
        side_robe, = panels(slot)
        require(len(pair) == 2 and {np.sign(s.xyz[:, 1].mean()) for s in pair} == {-1, 1},
                f"Unsplit Guard tabard {kit}/{side}")
        for panel in [*pair, side_robe]:
            joints = set(panel.joints[panel.weights > 0])
            expected = {M.thin("hips"), M.thin(side + "thigh")}
            if panel is side_robe:
                expected.add(M.thin(side + "knee"))
            require(joints == expected, f"Guard robe weights {kit}/{side}")
            stepped = B.pose([panel], "step")[0].xyz
            movement = (stepped - panel.xyz)[panel.xyz[:, 2] < .7, 1].mean()
            require(.03 < -sign * movement < .30 and edge_error(panel, "step") < .025
                    and (stepped[:, 0] * sign > 0).all(), f"Guard step distortion {kit}/{side}")
            strides.append(float(movement))

    # Test only the cape's actual footprint, so exposed greaves below the hem are allowed.
    pieces = B.pose([cape] + slots[40] + slots[50], "step")
    xyz = points(pieces)
    require(np.isfinite(xyz).all() and abs(xyz).max() < 2, f"Guard step overflow {kit}")
    offsets = np.cumsum([0] + [len(s.xyz) for s in pieces])
    faces = np.concatenate([s.faces + off for s, off in zip(pieces, offsets)])
    rear = xyz[:, [0, 2, 1]] * [320, 320, -1] + [172, -109, 0]
    footprint = R.raster(rear, cape.faces, 344, 380)[0]
    mask, ids, _ = R.raster(rear, faces, 344, 380)
    exposed = int(np.sum(footprint[mask] & (ids >= len(cape.faces))))
    require(footprint.any() and not exposed, f"Guard leg through cape {kit}/{body} {exposed}")
    return dict(kit=kit, body=body, plates=plates, stepPanelTravelMetres=strides,
                rearCapePixels=int(footprint.sum()), exposedPixelsThroughCape=exposed)
