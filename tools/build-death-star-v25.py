"""Replace the orbital clan_station model in a standalone Empire overlay."""

import argparse
import functools
import json
import math
import operator
import runpy
import struct
from collections import Counter
from pathlib import Path

import numpy as np

shared = runpy.run_path(str(Path(__file__).with_name("build-lego-stud-blaster-v25.py")))
B, M = shared["B"], shared["M"]
Assets = shared["Assets"]
STATION = 0xAD933A8D2FE8134E
# Linear RGB, from lighter armor panels to the equatorial trench.
COLORS = ((0.29, 0.31, 0.34), (0.20, 0.22, 0.245), (0.12, 0.13, 0.15), (0.023, 0.028, 0.037))
PREFIX = "empire/v25/orbital_station/"


def surface() -> tuple[np.ndarray, np.ndarray, list[list[int]]]:
    # Rings meet at a single vertex at each pole. Recess the collector into the
    # shell itself so the dish has neither a hidden backplate nor coplanar faces.
    segments, bands = 224, 112
    points, distances = [], []
    dish_row = 74
    tilt = math.pi * (dish_row / bands - 0.5)
    axis = np.array([0, -math.cos(tilt), math.sin(tilt)])
    for j in range(bands + 1):
        lat = math.pi * (j / bands - 0.5)
        r = math.cos(lat)
        for i in range(1 if j in (0, bands) else segments):
            lon = i * math.tau / segments
            z = math.sin(lat)
            x, y = r * math.sin(lon), -r * math.cos(lon)
            angle = math.acos(max(-1.0, min(1.0, z * math.sin(tilt) - y * math.cos(tilt))))
            # Project whole grid rings onto the bowl, then blend back to
            # latitude bands outside its lip. This keeps the rim circular.
            ring = max(min(i, segments - i), abs(j - dish_row))
            if 0 < ring < 18:
                tangent = (np.array([x, y, z]) - math.cos(angle) * axis) / math.sin(angle)
                angle += min(1.0, (18 - ring) / 5) * (ring * 0.0275 - angle)
                x, y, z = math.cos(angle) * axis + math.sin(angle) * tangent
            radius = 976.0
            if ring < 12:
                radius -= 139 * (1 - (angle / 0.33) ** 2)
                if ring < 2:
                    radius += 36
            elif ring <= 13:
                radius += 8
            elif j == bands // 2:
                radius -= 36
            elif j % 8 == 0 or i % 16 == 0:
                radius -= 4
            points.append((x * radius, y * radius, z * radius))
            distances.append(ring)

    def vertex(j: int, i: int) -> int:
        if j == 0:
            return 0
        return len(points) - 1 if j == bands else 1 + (j - 1) * segments + i % segments

    groups = [[] for _ in COLORS]
    for j in range(bands):
        for i in range(segments):
            a, b, c, d = vertex(j, i), vertex(j, i + 1), vertex(j + 1, i + 1), vertex(j + 1, i)
            ring = max(distances[k] for k in (a, b, c, d))
            if ring <= 13:
                material = 3 if ring in (1, 2, 11) else 2 if ring < 12 else 0
            elif j in (bands // 2 - 1, bands // 2):
                material = 3
            elif j % 8 == 0 or (i + 3 * (j // 4)) % 23 == 0:
                material = 2
            else:
                material = ((j // 2) * 17 + (i // 5) * 13 + j // 9) % 5 < 2
            if a != b:
                groups[material].extend((a, b, c))
            if c != d:
                groups[material].extend((a, c, d))
    vertices = np.array(points)
    triangles = np.array(functools.reduce(operator.iadd, groups, [])).reshape(-1, 3)
    a, b, c = vertices[triangles].transpose(1, 0, 2)
    faces = np.cross(b - a, c - a)
    if len(vertices) > 65535 or np.any(np.sum(a * faces, axis=1) <= 0):
        raise ValueError("Index overflow or invalid winding")
    edges = Counter((int(i), int(j)) for face in triangles for i, j in zip(face, np.roll(face, -1)))
    if any(n != 1 or (j, i) not in edges for (i, j), n in edges.items()):
        raise ValueError("Station shell is open")
    normals = np.zeros_like(vertices)
    for col in range(3):
        np.add.at(normals, triangles[:, col], faces)
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    return vertices, normals, groups


def build(assets: Assets, out: Path) -> None:
    native = assets.stock(STATION, B.P.UNIT)
    shared["production"]["verify_parts"](
        "orbital station",
        native,
        (
            "69850eaaa9d65ec7761aace38bd106c0a38a8c5bf8d0b9587756a6707f5f736b",
            M.sha(b""),
            "24a15b3f2fa4795a61ccdb38dcb13ac6f9c52ab7c3bb4b33f16b5e623a0c833a",
        ),
    )
    raw = native[0]
    bones = assets.stock(STATION, 0x18DEAD01056B72E9)[0]
    if not all(n in bones for n in (b"clan_station\0", b"g_clan_station\0", b"ring\0", b"door_01\0")):
        raise ValueError("Unknown station rig")
    vertices, normals, groups = surface()
    count = len(vertices)
    indices = functools.reduce(operator.iadd, groups, [])
    packed = b"".join(
        struct.pack("<4B3fI4ef4B", 0, 0, 0, 255, *p, B.packed_normal(n), 0, 0, 0, 0, 1.0, 0, 0, 0, 0)
        for p, n in zip(vertices, normals, strict=True)
    )
    io = (len(packed) + 63) & ~63
    gpu = packed.ljust(io, b"\0") + struct.pack(f"<{len(indices)}H", *indices)
    (la,) = B.V.pointers(raw, 92)
    layout = bytearray(raw[la : la + 448])
    expected_attrs = [(5, 4, 0), (0, 2, 0), (1, 30, 0), (4, 33, 0), (4, 33, 1), (7, 0, 0), (6, 28, 0)]
    if (
        B.u32(layout, 356) != 36
        or B.u32(layout, 328) != 7
        or [struct.unpack_from("<3I", layout, 8 + 20 * j) for j in range(7)] != expected_attrs
    ):
        raise ValueError("Unexpected vertex attributes")
    native_vo = B.u32(layout, 416)
    if B.u32(layout, 352) == 0 or native[2][native_vo : native_vo + 4] != bytes((0, 0, 0, 255)):
        raise ValueError("Unexpected native leading vertex bytes")
    mesh_ptrs = B.V.pointers(raw, 100)
    if B.V.lod_descriptors(raw) != [[1]] or len(mesh_ptrs) != 2 or B.u32(raw, mesh_ptrs[0] + 36) != 2:
        raise ValueError("Unexpected native station LOD or shadow mesh contract")
    for offset, value in (
        (352, count),
        (392, len(indices)),
        (416, 0),
        (420, len(packed)),
        (424, io),
        (428, 2 * len(indices)),
    ):
        struct.pack_into("<I", layout, offset, value)
    unit = bytearray(raw)

    def append(field: int, blob: bytes) -> None:
        unit.extend(bytes(-len(unit) % 16))
        struct.pack_into("<I", unit, field, len(unit))
        unit.extend(blob)

    append(92, B.pointer_table([layout]))
    material_map = {0x63F5AACD: B.V.material_map(raw)[0x63F5AACD]}
    resources = {}
    external = {(material_map[0x63F5AACD], B.V.MATERIAL)}
    for i, color in enumerate(COLORS):
        key = B.H.murmur64(f"m_station_panel_{i}") >> 32
        mid = B.H.murmur64(PREFIX + str(i))
        material_map[key] = mid
        parts = assets.glass(
            {"base_color": color, "opacity": (1.0,), "roughness": (0.69,), "metallic": (0.36,)}
        )
        external.update((tex, M.TEXTURE) for tex, _ in M.texture_bindings(parts[0]).values())
        resources[mid, B.V.MATERIAL] = B.P.Generated(parts)
    dependencies = shared["production"]["verify_closure"](resources, sorted(external), assets.index)
    append(112, struct.pack("<I5I5Q", len(material_map), *material_map, *material_map.values()))
    meshes, skins = [], []
    for mi, at in enumerate(B.V.pointers(raw, 100)):
        # Preserve the original shadow and render nodes, bind both to the
        # identity root. The old ring and door animation must not tear the hull.
        head = bytearray(raw[at : at + 128])
        sat = B.V.pointers(raw, 88)[B.u32(head, 56)]
        if (
            B.u32(raw, sat + B.u32(raw, sat + 8)) != 4
            or struct.unpack_from("<16f", raw, sat + 16) != B.IDENTITY
        ):
            raise ValueError("Station root bind differs")
        keys = list(material_map)[1:] if mi else [0x63F5AACD]
        draws = groups if mi else [indices]
        n = len(keys)
        remap = (
            struct.pack("<I", n)
            + b"".join(struct.pack("<II", 4 + 8 * n + 4 * i, 1) for i in range(n))
            + bytes(n * 4)
        )
        skins.append(struct.pack("<4I16fI", 1, 16, 80, 84, *B.IDENTITY, 4) + remap)
        struct.pack_into("<i", head, 56, mi)
        struct.pack_into("<2I", head, 104, n, 128)
        struct.pack_into("<2I", head, 120, n, 128 + n * 4)
        cursor = 0
        records = bytearray(struct.pack(f"<{n}I", *keys))
        for gi, draw in enumerate(draws):
            records.extend(struct.pack("<6I", gi, 0, count, cursor, len(draw), gi))
            cursor += len(draw)
        meshes.append(bytes(head + records))
    append(88, B.pointer_table(skins))
    append(100, B.pointer_table(meshes, struct.unpack_from("<2I", raw, B.u32(raw, 100) + 12)))
    result = (bytes(unit), b"", gpu)
    if not B.P.unit_safe(result, raw) or B.V.lod_descriptors(unit) != B.V.lod_descriptors(raw):
        raise ValueError("Native unit contract changed")
    (la,) = B.V.pointers(unit, 92)
    vo, vb, io, ib = struct.unpack_from("<4I", unit, la + 416)
    actual = np.ndarray((count, 3), dtype="<f4", buffer=gpu, offset=vo + 4, strides=(36, 4))
    if (
        vb != 36 * count
        or not np.allclose(vertices, actual, atol=0.0001)
        or list(struct.unpack_from(f"<{ib // 2}H", gpu, io)) != indices
    ):
        raise ValueError("Geometry readback failed")
    for at in B.V.pointers(unit, 100):
        box = struct.unpack_from("<7f", unit, at + 8)
        if (
            np.any(actual < box[:3])
            or np.any(actual > box[3:6])
            or np.linalg.norm(actual, axis=1).max() > box[6]
        ):
            raise ValueError("Station exceeds original bounds")
    resources[STATION, B.P.UNIT] = B.P.Generated(result)
    archive = assets.archive(STATION, B.P.UNIT)
    hashes = shared["write_checked"](out, 1101, assets.native.read(archive, 0, 72), resources)
    report = {
        "unit": f"{STATION:x}",
        "nativeArchive": archive,
        "bones": ["clan_station", "ring", "door_01"],
        "nativeBundles": assets.pin,
        "rigPreserved": True,
        "root": 4,
        "vertices": count,
        "triangles": len(indices) // 3,
        "drawTriangles": [len(g) // 3 for g in groups],
        "dishLatitude": 29,
        "closed": True,
        "dependencies": dependencies,
        "files": hashes,
        "liveVerified": False,
    }
    (out / "station.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(hashes, count, len(indices) // 3)


# Empire PCM takes verified by transcribing the actual 25480438 bridge streams.
# Each tuple is (caption, event, source, PCM WEM digest), never a duration match.
SHIPMASTER = 0xF59E87F892529121
ADMIRAL = 0x794AD9C6BCF5F66D
LINES = {
    SHIPMASTER: (
        (
            0x2E7FE7E6,
            3399470681,
            273105885,
            "a9c100c497d607cff53de7d4a17df9edd7a874252e98343781b84ca10afeb2d6",
        ),
        (
            0x490C96AB,
            2788284982,
            759138069,
            "171f8d0062dd264ea02ebaab031437801309a065f06f2a779720265d9f0eafdf",
        ),
        (
            0xB435750D,
            4209635896,
            567711133,
            "ee919c6df4f4585c4209641a5d120e50a8b26d5d449cbe5d620165a1b9b69c59",
        ),
        (
            0x1A73503A,
            1033888823,
            981722904,
            "f31be424de649f653790edb67dbe23946c5a7d57d62c08a33132608004d7391f",
        ),
    ),
    ADMIRAL: (
        (
            0xF42D4623,
            2665411008,
            508618272,
            "4284fdf50779f5cc4914a7d2ce0fae1615d6c04ed3a2ed31a39f31a333e3b184",
        ),
    ),
}


def route(bank: bytes, event: int, codec: int) -> tuple[int, int, int]:
    chunks = runpy.run_path(str(Path(__file__).with_name("build-frv-hover-audio.py")))["chunks"]
    h = chunks(bank)[b"HIRC"]
    at = 4
    objects = {}
    for _ in range(B.u32(h, 0)):
        kind, size, key = struct.unpack_from("<BII", h, at)
        objects[key] = (kind, h[at + 9 : at + 5 + size])
        at += 5 + size
    if at != len(h) or len(objects) != B.u32(h, 0):
        raise ValueError("Unexpected voice hierarchy")
    kind, v = objects[event]
    if kind != 4 or len(v) != 5 or v[0] != 1:
        raise ValueError("Ambiguous bridge event")
    act = B.u32(v, 1)
    kind, v = objects[act]
    if kind != 3 or struct.unpack_from("<H", v)[0] != 0x403:
        raise ValueError("Not a direct play action")
    sound = B.u32(v, 2)
    kind, v = objects[sound]
    if kind != 2 or B.u32(v, 0) != codec or v[4] != 2:
        raise ValueError("Wrong voice codec or stream type")
    return act, sound, B.u32(v, 5)


def voices(assets: Assets, source: Path, out: Path) -> None:
    from scipy.signal import butter, sosfilt

    bank_type, stream_type = 0x535A7BD3E650D799, 0x504B55235D21440E
    files = tuple(source.with_name(source.name + x) for x in B.P.SUFFIXES)
    directory = B.P.directory(source)
    rows = {r[:2]: r for r in directory}
    if len(rows) != len(directory):
        raise ValueError("Duplicate voice resources")

    def read(key: int, kind: int) -> tuple:
        return B.P.Resource(source, rows[key, kind], files).parts()

    resources, results, banks = {}, [], {}
    for bank_id, lines in LINES.items():
        bank = read(bank_id, bank_type)[0]
        native = assets.stock(bank_id, bank_type)[0]
        banks[f"{bank_id:016x}"] = M.sha(bank)
        for caption, event, media, pin in lines:
            action, sound, src = route(bank, event, 0x10001)
            if src != media or route(native, event, 0x40001)[2] != media:
                raise ValueError("Bridge source differs from the supported route")
            key = B.H.murmur64(f"content/audio/us/{src}")
            main, wem, gpu = read(key, stream_type)
            if (
                M.sha(wem) != pin
                or len(main) != 12
                or B.u32(main, 8) != len(wem)
                or gpu
                or struct.unpack_from("<HHI", wem, 20) != (0xFFFE, 1, 48000)
                or wem[56:60] != b"data"
                or B.u32(wem, 60) != len(wem) - 64
            ):
                raise ValueError("Unsupported Empire PCM recording")
            # Mild intercom coloration. Retain a dry path for consonants and
            # match the original RMS without changing sample count or prefetch.
            x = np.frombuffer(wem, "<i2", offset=64) / 32768.0
            radio = sosfilt(butter(2, [170, 5600], btype="bandpass", fs=48000, output="sos"), x)
            y = 0.47 * x + 0.53 * radio
            y *= min(np.linalg.norm(x) / np.linalg.norm(y), 0.94 / np.max(np.abs(y)))
            edited = wem[:64] + np.rint(y * 32767).astype("<i2").tobytes()
            if len(edited) != len(wem) or edited == wem or not np.isfinite(y).all():
                raise ValueError("Invalid processed voice")
            resources[key, stream_type] = B.P.Generated((main, edited, gpu))
            results.append(
                {
                    "caption": f"{caption:08x}",
                    "bank": f"{bank_id:016x}",
                    "event": event,
                    "action": action,
                    "sound": sound,
                    "source": src,
                    "stream": f"{key:016x}",
                    "inputSha256": pin,
                    "outputSha256": M.sha(edited),
                    "seconds": len(x) / 48000,
                }
            )
    if len(resources) != 5:
        raise ValueError("Shared or missing VO stream")
    with source.open("rb") as f:
        hashes = shared["write_checked"](out, 1102, f.read(72), resources)
    report = {
        "files": hashes,
        "lines": results,
        "requiredEmpirePcmBanks": banks,
        "input": str(source),
        "liveVerified": False,
        "codecMismatches": 0,
    }
    (out / "voices.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(hashes)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("native-data", "index", "out", "empire-voices"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    assets = Assets(args.native_data, args.index)
    build(assets, args.out)
    voices(assets, args.empire_voices, args.out / "vo")
