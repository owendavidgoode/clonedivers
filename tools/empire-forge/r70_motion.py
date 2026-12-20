"""Build-25480438 Star Destroyer clip inspection and the isolated additive drift correction."""
from __future__ import annotations

from dataclasses import dataclass
from itertools import combinations
import struct

import numpy as np
from scipy.spatial.transform import Rotation

import r70_assets as A
from r70_mesh import graph, murmur64
from r70_assets import P, UNIT, require, u

EXTERIOR = 0x0C6567F9E37920E1
VISTA = 0x7DCB6F44AF36ADA1
FLEET = 0xBB3881DB2F8D8164
STATE, BONES, ANIM = [murmur64(s) for s in ("state_machine", "bones", "animation")]
IDLE = 0x55A8D3252BB34DDE
IDLE_SHA = "91ed46ff5381042f66a171f426e833462a5feccdda0dcb047f91292a8eb1fd32"
BOSS = 15


@dataclass(frozen=True)
class Position:
    time: float
    offset: int
    packed: bool

    def xyz(self, data: bytes) -> tuple:
        if self.packed:
            return tuple((n - 32767) / 3276.7 for n in struct.unpack_from("<3H", data, self.offset))
        return struct.unpack_from("<3f", data, self.offset)


def transforms(data: bytes, channel: int) -> tuple[float, list[Position], list[Position], list[Position]]:
    """Walk both variable-size transforms and timed channel records, including events."""
    _, count, length, declared, curves, beats = struct.unpack_from("<IIfIII", data)
    require(declared == len(data) and 0 <= channel < count < 2048, "Animation length or channel")
    begin = 26 + 8 * (curves + beats)
    cursor = begin + 2 * ((count * 3 + 15) // 16)
    flags = int.from_bytes(data[begin:cursor], "little")
    keys, rotations, scales = [], [], []
    for i in range(count):
        p, q, s = ((flags >> (3 * i + j)) & 1 for j in range(3))
        if i == channel:
            keys.append(Position(0, cursor, bool(p)))
            rotation = cursor + (6 if p else 12)
            rotations.append(Position(0, rotation, bool(q)))
            scales.append(Position(0, rotation + (4 if q else 16), bool(s)))
        cursor += (6 if p else 12) + (4 if q else 16) + (6 if s else 12)
    cursor += 4 * curves
    while cursor + 2 <= len(data) // 2:
        k, = struct.unpack_from("<H", data, cursor)
        if k == 3:
            require(cursor + 6 == len(data) // 2 and u(data, cursor + 2) == cursor + 2,
                    "Bad animation terminator offset")
            require(data[:12] + bytes(4) + data[16:cursor + 6] == data[cursor + 6:],
                    "Animation copies differ")
            return (length, sorted(keys, key=lambda key: key.time), rotations,
                    sorted(scales, key=lambda key: key.time))
        compressed = k >> 14
        if compressed:
            bone = (k >> 4) & 1023
            time = (((k & 15) << 16) + struct.unpack_from("<H", data, cursor + 2)[0]) / 1000
            start, end = cursor + 4, cursor + (8 if compressed == 3 else 10)
        else:
            require(k in (2, 4, 5, 6), f"Unexpected extended channel {k}")
            bone, time = struct.unpack_from("<If", data, cursor + 2)
            start = cursor + 10
            end = start + {2: 0, 4: 12, 5: 16, 6: 12}[k]
        require(end <= len(data) // 2 and (k == 2 or bone < count), "Invalid animation channel")
        if bone == channel and (compressed == 2 or k == 4):
            keys.append(Position(time, start, compressed == 2))
        if bone == channel and (compressed == 3 or k == 5):
            rotations.append(Position(time, start, compressed == 3))
        if bone == channel and (compressed == 1 or k == 6):
            scales.append(Position(time, start, compressed == 1))
        cursor = end
    raise ValueError("Missing animation terminator")


def track(data: bytes, channel: int) -> tuple[float, list[Position], list[tuple[int, bool]]]:
    duration, keys, rotations, _ = transforms(data, channel)
    return duration, keys, [(key.offset, key.packed) for key in rotations]


def positions(data: bytes, channel: int) -> tuple[float, list[Position]]:
    return track(data, channel)[:2]


def separating_axes(left: np.ndarray, right: np.ndarray) -> np.ndarray:
    """The six face normals and nine edge cross products of two oriented boxes."""
    cross = np.cross(left[..., :, None, :], right[..., None, :, :])
    axes = np.concatenate((left, right, cross.reshape(*left.shape[:-2], 9, 3)), axis=-2)
    length = np.linalg.norm(axes, axis=-1, keepdims=True)
    return np.divide(axes, length, out=np.zeros_like(axes), where=length >= 1e-8)


def _rotation(word: int) -> np.ndarray:
    small = np.array([((word >> shift) & 1023) - 512 for shift in (2, 12, 22)]) * (.75 / 512)
    missing = word & 3
    require(small @ small <= 1, "Invalid packed ship quaternion")
    return Rotation.from_quat(np.insert(np.roll(small, missing), missing, np.sqrt(1 - small @ small))).as_matrix()


@dataclass
class Flight:
    clip: int
    offset: int
    duration: float
    times: set[float]
    parent: np.ndarray
    child: np.ndarray
    scale: np.ndarray
    rotation: np.ndarray
    axes: np.ndarray
    turning: bool
    parent_scale: float = 1.

    @classmethod
    def decode(cls, data: bytes, clip: int, offset: int) -> Flight:
        duration, parent, q, size = transforms(data, 3)
        _, child, r, scale = transforms(data, 4)
        times = {k.time for keys in (parent, q, size, child, r, scale) for k in keys}
        require(min(times) == 0 and duration > 0 and all(k.packed for k in q + r), "Bridge timeline")
        yaw = [u(data, k.offset) for k in q]
        hull = [u(data, k.offset) for k in r]
        parent_scales = {v for key in size for v in key.xyz(data)}
        require(len(set(hull)) == len(parent_scales) == 1 and abs(min(parent_scales) - 1.) < .0003,
                "Variable bridge hull orientation or parent scale")
        rotation = _rotation(yaw[0])
        turning = len(set(yaw)) > 1
        if turning:
            require(all(((v >> 2) & 1023) == v >> 22 == 512 and v & 3 in (1, 3) for v in yaw)
                    and hull[0] == 0x80200803, "Non-yaw bridge rotation")

        def vectors(keys):
            values = np.array([(k.time, *k.xyz(data)) for k in keys])
            require(np.isfinite(values).all() and (np.diff(values[:, 0]) > 0).all(),
                    "Invalid bridge vector or key order")
            return values

        return cls(clip, offset, duration, times, vectors(parent), vectors(child), vectors(scale),
                   rotation, (rotation @ _rotation(hull[0])).T, turning, min(parent_scales))

    def boxes(self, times: np.ndarray, center: np.ndarray, extent: np.ndarray, packed: bool = False) -> tuple:
        def sample(values):
            return np.column_stack([np.interp(times, values[:, 0], col) for col in values[:, 1:].T])

        parent = self.parent_scale if packed else 1.
        scale = parent * sample(self.scale)
        require((scale > 0).all(), "Negative bridge scale")
        origin = sample(self.parent) + parent * sample(self.child) @ self.rotation.T
        return origin + (scale * center) @ self.axes, scale * extent


def sweep(a: Flight, b: Flight, center: np.ndarray, extent: np.ndarray) -> tuple:
    """Certify one signed separating axis over each entire interpolation interval."""
    duration = min(a.duration, b.duration)
    times = np.array(sorted({t for t in a.times | b.times if t < duration} | {duration}))
    # The one turning parent is pure yaw, so its Y projection stays exact throughout.
    axes = np.array([[0., 1., 0.]]) if a.turning or b.turning else separating_axes(a.axes, b.axes)
    axes = axes[axes.any(axis=1)]

    def margins(packed):
        left, x = a.boxes(times, center, extent, packed)
        right, y = b.boxes(times, center, extent, packed)
        dist = (left - right) @ axes.T
        radius = x @ abs(a.axes @ axes.T) + y @ abs(b.axes @ axes.T)
        return np.column_stack((dist - radius, -dist - radius))

    # Cover both a unit parent transform and the literal packed unit scale (0.999786).
    signed = np.minimum(margins(False), margins(True))
    # Translation and positive scale are linear between keys. Taking abs(dist)
    # first would miss ships swapping sides between two perfectly clear samples.
    gaps = np.minimum(signed[:-1], signed[1:]).max(1)
    k = np.argmin(gaps)
    return len(gaps), float(gaps[k]), times[k:k + 2].tolist()


def fleet_clearance(native: A.Native, pack: A.Archive, vertices: np.ndarray) -> dict:
    """Check the simultaneous state groups of build 25480438, in native STATE order."""
    state = native.parts((FLEET, STATE))[0]
    require((FLEET, STATE) not in pack and (FLEET, BONES) not in pack and
            P.sha(state) == "15746fa8b42c27c9d250eba670fa778fe8f18a333dded1588205ec09c8fc77b7",
            "Fleet state ordering changed")
    clips = {}
    for off in range(0, len(state) - 7, 4):
        clip, = struct.unpack_from("<Q", state, off)
        if clip not in clips and native.providers((clip, ANIM)):
            require((clip, ANIM) not in pack, "Overridden fleet animation")
            clips[clip] = off
    require(len(clips) == 116 and clips[0x1AFC2458103347EE] == 38320
            and clips[0xD59D6A5B63E6262F] == 42496, "Fleet clip census")
    # Equal lengths recur in alternate states for the same ship. Slots 29..36
    # interleave two durations. Slot 22 ends early in an otherwise longer group.
    starts = (0, 4, 8, 12, 17, 21, 25, *range(37, 85, 4), *range(87, 107, 4), 112)
    groups = [tuple(range(i, i + 4)) for i in starts] + [(29, 31, 33, 34), (30, 32, 35, 36), (85, 86)]
    active = {i for group in groups for i in group}
    require(set(range(116)) - active == {16, 107, 108, 109, 110, 111}, "Fleet state grouping")
    flights = {i: Flight.decode(native.parts((clip, ANIM))[0], clip, off)
               for i, (clip, off) in enumerate(clips.items()) if i in active}
    center, extent = (vertices.min(0) + vertices.max(0)) / 2, np.ptp(vertices, axis=0) / 2
    tests = []
    for group in groups:
        require(len({flights[i].duration for i in group if i != 22}) == 1, "Unequal fleet quartet")
        for i, j in combinations(group, 2):
            a, b = flights[i], flights[j]
            intervals, gap, window = sweep(a, b, center, extent)
            require(gap > 0, f"Fleet intersection {a.clip:016x} {b.clip:016x} at {window}, bound {gap}")
            tests.append(dict(clips=[f"{a.clip:016x}", f"{b.clip:016x}"], offsets=[a.offset, b.offset],
                              intervals=intervals, minClearanceMetres=gap, interval=window))
    require(len(tests) == 163, "Fleet pair coverage")
    return dict(stateClips=len(clips), synchronizedClips=len(active), groups=len(groups), pairs=len(tests),
                stateGroups=[[f"{flights[i].clip:016x}" for i in group] for group in groups],
                parentScales=sorted({1.} | {f.parent_scale for f in flights.values()}),
                intervals=sum(row["intervals"] for row in tests), hullCrossings=0,
                closest=min(tests, key=lambda row: row["minClearanceMetres"]),
                jumpPair=next(row for row in tests if row["offsets"] == [38320, 42496]))


def bridge_path(data: bytes, hull_rotations: list[tuple[int, bool]]) -> dict | None:
    """Project translation onto the rotated bow, in the bridge parent's frame."""
    duration, keys, rotations = track(data, 3)
    xyz = np.array([key.xyz(data) for key in keys])
    require(np.isfinite(xyz).all(), "Nonfinite bridge path")
    span = np.ptp(xyz, axis=0)
    if span.max() < .025:
        return None
    delta = xyz[-1] - xyz[0]
    result = dict(channel=3, seconds=duration, deltaMetres=delta.tolist(), rotations=len(rotations))
    if max(span[0], span[2]) < .025:
        return dict(**result, motion="vertical")
    require(len(rotations) == len(hull_rotations) == 1 and rotations[0][1] and hull_rotations[0][1]
            and u(data, hull_rotations[0][0]) == 0x80200803, "Unexpected bridge orientation")
    # Only the constant, Y-only packed quaternions used by these three paths.
    value = u(data, rotations[0][0])
    omitted = value & 3
    require(omitted in (1, 3) and (value >> 2) & 1023 == value >> 22 == 512, "Unexpected bridge tilt")
    small = (((value >> 12) & 1023) - 512) * (.75 / 512)
    large = np.sqrt(1 - small * small)
    y, w = (large, small) if omitted == 1 else (small, large)
    bow = np.array([2 * y * w, 0., 1 - 2 * y * y])
    steps = np.diff(xyz, axis=0) @ bow
    alignment = float(delta @ bow / np.linalg.norm(delta))
    require(alignment > .99999 and steps.min() >= -.001, "Bridge translation opposes bow")
    return dict(**result, motion="bow-first", yawWord=f"{value:08x}", bow=bow.tolist(),
                alignment=alignment, sternMetres=float(np.maximum(-steps, 0.).sum()))


def no_reverse(data: bytes) -> bytes:
    """Hold local Y at additive rest. Keep lateral drift, yaw, events and every other track."""
    require(P.sha(data) == IDLE_SHA, "Unexpected spacebattle idle source")
    length, keys = positions(data, BOSS)
    require(abs(length - 20.733333) < .0001 and len(keys) == 353 and
            sum(k.packed for k in keys) == 17, "Unexpected idle key structure")
    new = bytearray(data)
    for k in keys:
        for bank in (0, len(data) // 2):
            if k.packed:
                struct.pack_into("<H", new, bank + k.offset + 2, 32767)
            else:
                struct.pack_into("<f", new, bank + k.offset + 4, 0.)
    check(data, new)
    return bytes(new)


def check(before: bytes, after: bytes) -> None:
    """Byte-for-byte inverse proof, independent of the output writer."""
    require(P.sha(before) == IDLE_SHA, "Wrong original idle")
    duration, keys = positions(before, BOSS)
    require(positions(after, BOSS) == (duration, keys), "Changed idle timing or encoding")
    restored = bytearray(after)
    for k in keys:
        x, _, z = k.xyz(before)
        require(k.xyz(after) == (x, 0, z), "Changed lateral or vertical drift, or nonzero Y")
        width = 2 if k.packed else 4
        for bank in (0, len(after) // 2):
            at = bank + k.offset + width
            restored[at:at + width] = before[at:at + width]
    require(restored == before, "Unexpected animation byte change")


def resources(native: A.Native, pack: A.Archive) -> tuple[dict, dict]:
    states = [int(k[:16], 16) for k in native.index if k.endswith(f".{STATE:016x}")]
    animations = {int(k[:16], 16) for k in native.index if k.endswith(f".{ANIM:016x}")}
    owners = set()
    for state in states:
        key = state, STATE
        data = (pack[key].parts() if key in pack else native.parts(key))[0]
        if struct.pack("<Q", IDLE) in data:
            owners.add(state)
    require(owners == {EXTERIOR} and len(states) == 443, "Idle owner set changed")
    require(len(native.providers((IDLE, ANIM))) == 1 and (IDLE, ANIM) not in pack,
            "Ambiguous idle animation")
    records = {}
    for name, joint, count in [(EXTERIOR, "boss", 14), (FLEET, "cog001_jnt", 116)]:
        raw = pack[name, UNIT].parts()[0]
        state = native.parts((name, STATE))[0]
        bones = native.parts((name, BONES))[0]
        require((name, STATE) not in pack and (name, BONES) not in pack
                and struct.unpack_from("<Q", raw, 32)[0] == name, "Unexpected ship state")
        channels = struct.unpack_from(f"<{u(bones, 0)}I", bones, 8 + u(bones, 4) * 4)
        joint_id = murmur64(joint) >> 32
        index = channels.index(joint_id)
        names, world = graph(raw)
        node = list(names).index(joint_id)
        parent = u(raw, u(raw, 52) + 16 + len(names) * 128 + node * 4) >> 16
        if name == EXTERIOR:
            require(index == BOSS and names[parent] == murmur64("yaw") >> 32
                    and np.allclose(world[parent, :3, :3], np.diag([-1, -1, 1]), atol=1e-5),
                    "Unexpected forward axis")
        else:
            require(index == 4 and channels[3] == names[parent] == 0x13EEFD9C
                    and np.allclose(world[parent, 2, :3], [0, -1, 0], atol=1e-5),
                    "Expected fleet bow on parent +Z")
        clips = {}
        for at in range(0, len(state) - 7, 4):
            clip, = struct.unpack_from("<Q", state, at)
            if clip not in animations or f"{clip:016x}" in clips:
                continue
            require((clip, ANIM) not in pack, "Ship animation already overridden")
            data = native.parts((clip, ANIM))[0]
            length, keys, rotations = track(data, index)
            xyz = np.array([k.xyz(data) for k in keys])
            require(np.isfinite(xyz).all(), "Nonfinite key")
            record = dict(seconds=length, stateOffset=at, sourceSha256=P.sha(data),
                          positionCount=len(keys), spanMetres=np.ptp(xyz, axis=0).tolist(),
                          start=xyz[0].tolist(), end=xyz[-1].tolist(), modified=clip == IDLE)
            if name == EXTERIOR:
                record["positiveLocalYMetres"] = float(np.maximum(0., np.diff(xyz[:, 1])).sum())
                if clip == 0x201155F77AC54EBA:
                    record["note"] = "Short rise with an absolute end pose. Retained for live transition review."
            elif path := bridge_path(data, rotations):
                require(np.ptp(xyz, axis=0).max() < .025, "Unexpected simultaneous bridge and hull travel")
                record["parentTrack"] = path
            clips[f"{clip:016x}"] = record
        if name == FLEET:
            paths = sorted(r["parentTrack"]["motion"] for r in clips.values() if "parentTrack" in r)
            require(paths == ["bow-first"] * 3 + ["vertical"], "Unexpected bridge paths")
        require(len(clips) == count, "Ship clip count changed")
        records[f"{name:016x}"] = dict(stateSha256=P.sha(state), bonesSha256=P.sha(bones),
                                      joint=joint, channel=index, node=node, clips=clips)
    require(not any(pack[VISTA, UNIT].parts()[0][32:40]), "Vista gained a state machine")
    raw, stream, gpu = native.parts((IDLE, ANIM))
    require(not stream and not gpu, "External clip data")
    corrected = no_reverse(raw)
    report = dict(ships=records, statesScanned=len(states), clip=f"{IDLE:016x}",
                  archive=native.providers((IDLE, ANIM))[0]["archive"], axis="boss Y, additive local",
                  outputSha256=P.sha(corrected), rangesAfter=[0., 0.],
                  verification="Both halves parsed. Only local Y changed. Engine-driven motion untested.")
    return {(IDLE, ANIM): P.Generated((corrected, b"", b""))}, report
