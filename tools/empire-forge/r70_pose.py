"""Independently articulate bind-space readbacks with pivots from the captured player skeleton."""
from dataclasses import replace
from functools import lru_cache

import numpy as np

from r70_assets import FORGE, P, V, require
from r70_mesh import Surface, normalize, thin
from r70_shape import rx, rz


@lru_cache(maxsize=1)
def reference():
    path = FORGE / "lego-compact-basis-provenance-astra/inputs/parent-skeleton.json"
    require(V.digest(path) == "0f18126731ee6a0d66315882244efa672133b50129211c5952c9831fabb35972",
            "Unknown player reference rig")
    rows = P.read(path)["nodes"]
    pivots = {r["name"]: np.asarray(r["world_rest"])[:3, 3] for r in rows if r["name"]}
    parents = {int(row["hash32"], 16): int(rows[row["parent"]]["hash32"], 16) for row in rows}
    return pivots, parents


@lru_cache(maxsize=3)
def transforms(posture: str) -> dict:
    """Isolated rotations for inspection. These are not captured game animation frames."""
    pivots, parents = reference()
    changes = {}

    def rotate(name: str, rotation: np.ndarray, parent: np.ndarray):
        local = np.eye(4)
        pivot = pivots[name]
        local[:3, :3] = rotation
        local[:3, 3] = pivot - rotation @ pivot
        changes[thin(name)] = parent @ local
        return changes[thin(name)]

    for side, d in (("l_", -1), ("r_", 1)):
        angle, bend = {"relaxed": (48, -19), "raised": (24, 70), "step": (44, 34)}[posture]
        a = np.radians(angle * d)
        y = np.array([[np.cos(a), 0, np.sin(a)], [0, 1, 0], [-np.sin(a), 0, np.cos(a)]])
        shoulder = rotate(side + "shoulder", y, np.eye(4))
        rotate(side + "elbow", y.T @ rx(bend) @ y, shoulder)
        if posture == "step":
            thigh = rotate(side + "thigh", rx(38 if d < 0 else -15), np.eye(4))
            rotate(side + "knee", rx(-57 if d < 0 else -8), thigh)
    if posture == "raised":
        rotate("head", rz(28) @ rx(9), np.eye(4))
    for key in parents:
        cursor = key
        while cursor not in changes and cursor != parents[cursor]:
            cursor = parents[cursor]
        changes[key] = changes.get(cursor, np.eye(4))
    return changes


def pose(parts: list[Surface], posture: str) -> list[Surface]:
    transforms_by_name = transforms(posture)
    result = []
    for s in parts:
        bones, index = np.unique(s.joints, return_inverse=True)
        matrix = np.array([transforms_by_name.get(bone, np.eye(4)) for bone in bones])
        blends = np.einsum("ij,ijkl->ikl", s.weights / s.weights.sum(axis=1, keepdims=True),
                           matrix[index.reshape(s.joints.shape)])
        points = np.einsum("nij,nj->ni", blends[:, :3, :3], s.xyz) + blends[:, :3, 3]
        normals = normalize(np.einsum("nij,nj->ni", blends[:, :3, :3], s.normal))
        result.append(replace(s, xyz=points, normal=normals))
    return result
