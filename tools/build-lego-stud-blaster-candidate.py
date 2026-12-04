#!/usr/bin/env python3
"""Pack an isolated P-19 cosmetic trial from supported assets and authored mesh.

No installation or manifest edits. Native weapon controllers, rig, IK/muzzle
anchors and LOD selections are preserved. Private untextured materials clone
the supported native base_placeholder shader with named PBR settings only.
"""
from __future__ import annotations

import argparse
import functools
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/empire-forge"))
sys.dont_write_bytecode = True
import empire_port as P
import verify_candidate as V


def load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


N = load("stud_native_assets", ROOT / "tools/hd2-native-archives.py")
S = load("stud_authored_source", ROOT / "tools/build-lego-stud-blaster-source.py")
H = load("stud_material_helpers", ROOT / "tools/empire-forge/build_turbolaser_vfx_r55.py")
UNIT = 0x3575AABC5F1F9326
NATIVE_MAIN_SHA = "33dd97e509e0351ca74789efb932e94bff0af74ec4c1cab9a7094f5e93f4abd3"
NATIVE_GPU_SHA = "86ba76c8cdd5ebe1444c978ce192451ba1170c24172b1c76ec5b518d2baef56d"
BASE_MATERIAL = 0x70CD11D0BB7DBD9E
COLORS = {"black_plastic": (.025, .028, .035), "red_gem": (.8, .025, .035)}
IDENTITY = (1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1.)


def sha(blob: bytes) -> str:
    return hashlib.sha256(blob).hexdigest()


def u32(blob: bytes, at: int) -> int:
    return struct.unpack_from("<I", blob, at)[0]


def pointer_table(records: list[bytes], names: tuple[int, ...] = ()) -> bytes:
    if names and len(names) != len(records):
        raise ValueError("Mesh name count differs")
    out = bytearray(4 + 4 * len(records) + 4 * len(names))
    struct.pack_into("<I", out, 0, len(records))
    if names:
        struct.pack_into(f"<{len(names)}I", out, 4 + 4 * len(records), *names)
    for i, record in enumerate(records):
        out.extend(bytes(-len(out) % 16))
        struct.pack_into("<I", out, 4 + 4 * i, len(out))
        out.extend(record)
    return bytes(out)


def packed_normal(normal: tuple[float, ...]) -> int:
    # Same octahedral 10:10 encoding as build-aim-markers.mts / Filediver.
    length = sum(abs(v) for v in normal)
    x, y = normal[0] / length, normal[1] / length
    if normal[2] < 0:
        x, y = (1 - abs(y)) * (1 if x >= 0 else -1), (1 - abs(x)) * (1 if y >= 0 else -1)
    return round((x + 1) * 1023 / 2) | round((y + 1) * 1023 / 2) << 10


def joint_contract(raw: bytes) -> tuple[dict[str, dict], list[tuple]]:
    at = u32(raw, 52)
    count = u32(raw, at)
    matrices = [struct.unpack_from("<16f", raw, at + 16 + 64 * count + 64 * i) for i in range(count)]
    hashes = struct.unpack_from(f"<{count}I", raw, at + 16 + 132 * count)
    names = {}
    for name in ("boss", "attach_muzzle", "IK_right", "IK_left"):
        matches = [i for i, h in enumerate(hashes) if h == H.murmur64(name) >> 32]
        if len(matches) != 1:
            raise ValueError(f"Expected exactly one native {name} joint")
        i = matches[0]
        names[name] = {"index": i, "matrix": matrices[i], "position": matrices[i][12:15]}
    if matrices[names["boss"]["index"]] != IDENTITY:
        raise ValueError("This candidate requires the reviewed identity boss frame")
    return names, matrices


def build_unit(raw: bytes, mesh: S.Mesh, material_ids: dict[str, int]) -> tuple[bytes, bytes, dict]:
    joints, matrices = joint_contract(raw)
    muzzle = joints["attach_muzzle"]["position"]
    # Tip aligns to the native muzzle in the unchanged weapon coordinate frame.
    shift = (muzzle[0], muzzle[1] - .220, muzzle[2] - .100)
    mesh.positions = [tuple(v + d for v, d in zip(p, shift)) for p in mesh.positions]
    grip_indices = {i for face in mesh.faces if face["component"] == "cylindrical_grip" for i in face["indices"]}
    grip_shift = joints["IK_right"]["position"][1] - (-.030 + shift[1])
    for i in grip_indices:
        x, y, z = mesh.positions[i]
        mesh.positions[i] = (x, y + grip_shift, z)
    S.validate(mesh)

    mesh_at = V.pointers(raw, 100)
    layout_at = V.pointers(raw, 92)
    skin_at = V.pointers(raw, 88)
    if len(mesh_at) != 9 or len(layout_at) != 2 or len(skin_at) != 9:
        raise ValueError("Unexpected native P-19 mesh contract")
    transforms = [matrices[u32(raw, at + 48)] for at in mesh_at]
    first = transforms[0]
    if any(t != first for t in transforms) or first[:12] != IDENTITY[:12] or first[15] != 1:
        raise ValueError("Expected one shared translational mesh frame")
    translation = first[12:15]
    local = [tuple(v - d for v, d in zip(p, translation)) for p in mesh.positions]
    bounds = tuple(min(p[k] for p in local) for k in range(3)) + tuple(max(p[k] for p in local) for k in range(3))
    radius = max(math.sqrt(sum(v * v for v in p)) for p in local) + .01
    indices = [i for material in COLORS for face in mesh.faces if face["material"] == material for i in face["indices"]]
    counts = [sum(3 for face in mesh.faces if face["material"] == name) for name in COLORS]
    gpu = bytearray()
    layouts = []
    expected_sigs = [((0, 2, 0), (1, 30, 0), (4, 33, 0), (4, 33, 1), (4, 33, 2), (7, 0, 0), (6, 28, 0)),
                     ((0, 2, 0), (1, 30, 0), (4, 33, 0), (7, 0, 0), (6, 28, 0))]
    for li, at in enumerate(layout_at):
        signature = tuple(struct.unpack_from("<3I", raw, at + 8 + 20 * i) for i in range(u32(raw, at + 328)))
        if signature != expected_sigs[li]:
            raise ValueError("Unexpected native vertex encoding")
        stride = (36, 28)[li]
        vertices = b"".join(struct.pack("<3fI", *p, packed_normal(n)) + bytes(12 if li == 0 else 4)
                            + struct.pack("<f4B", 1., 0, 0, 0, 0) for p, n in zip(local, mesh.normals, strict=True))
        gpu.extend(bytes(-len(gpu) % 64))
        vo = len(gpu)
        gpu.extend(vertices)
        gpu.extend(bytes(-len(gpu) % 64))
        io = len(gpu)
        gpu.extend(struct.pack(f"<{len(indices)}H", *indices))
        layout = bytearray(raw[at:at + 448])
        for off, val in ((352, len(local)), (356, stride), (392, len(indices)), (396, 0),
                         (416, vo), (420, len(vertices)), (424, io), (428, len(indices) * 2)):
            struct.pack_into("<I", layout, off, val)
        layouts.append(bytes(layout))

    skins, meshes = [], []
    new_keys = [H.murmur64("m_stud_" + name) >> 32 for name in COLORS]
    for mi, at in enumerate(mesh_at):
        si = struct.unpack_from("<i", raw, at + 56)[0]
        sat = skin_at[si]
        n, mo, bo, _ = struct.unpack_from("<4I", raw, sat)
        bones = struct.unpack_from(f"<{n}I", raw, sat + bo)
        bi = bones.index(joints["boss"]["index"])
        bind = raw[sat + mo + 64 * bi:sat + mo + 64 * (bi + 1)]
        if struct.unpack("<16f", bind) != first:
            raise ValueError("Native boss bind differs from shared mesh frame")
        shadow = mi < 4
        groups = 1 if shadow else 2
        remap = struct.pack("<I", groups) + b"".join(struct.pack("<II", 4 + 8 * groups + 4 * i, 1) for i in range(groups)) + bytes(4 * groups)
        skins.append(struct.pack("<4I", 1, 16, 80, 84) + bind + struct.pack("<I", joints["boss"]["index"]) + remap)
        header = bytearray(raw[at:at + 128])
        struct.pack_into("<7f", header, 8, *bounds, radius)
        struct.pack_into("<i", header, 56, mi)
        keys = [u32(raw, at + u32(raw, at + 108))] if shadow else new_keys
        struct.pack_into("<2I", header, 104, len(keys), 128)
        struct.pack_into("<2I", header, 120, groups, 128 + 4 * len(keys))
        group_rows = [(0, 0, len(local), 0, len(indices), 0)] if shadow else [
            (0, 0, len(local), 0, counts[0], 0), (1, 0, len(local), counts[0], counts[1], 1)]
        meshes.append(bytes(header) + struct.pack(f"<{len(keys)}I", *keys) + b"".join(struct.pack("<6I", *g) for g in group_rows))
    names_at = u32(raw, 100)
    names = struct.unpack_from("<9I", raw, names_at + 4 + 4 * 9)
    result = bytearray(raw)

    def append(field: int, blob: bytes) -> None:
        result.extend(bytes(-len(result) % 16))
        struct.pack_into("<I", result, field, len(result))
        result.extend(blob)

    # Append expanded LOD bounds, preserving every level/descriptor reference.
    start = u32(raw, 48)
    end = min(u32(raw, f) for f in (52, 88, 92, 96, 100, 104, 108, 112) if u32(raw, f) > start)
    lod = bytearray(raw[start:end])
    for at in V.pointers(raw, 48):
        footers, levels = struct.unpack_from("<II", raw, at + 12)
        for i in range(footers):
            off = at - start + u32(raw, at + 20 + 4 * levels + 4 * i)
            old = struct.unpack_from("<7f", lod, off)
            # Conservative model-wide box valid in either existing cull frame.
            expanded = tuple(min(old[k], bounds[k], -.4) for k in range(3)) + tuple(max(old[k + 3], bounds[k + 3], .4) for k in range(3))
            struct.pack_into("<7f", lod, off, *expanded, max(old[6], .7))
    append(48, bytes(lod))
    append(88, pointer_table(skins))
    append(92, pointer_table(layouts))
    append(100, pointer_table(meshes, names))
    mapping = V.material_map(raw)
    mapping.update(zip(new_keys, material_ids.values(), strict=True))
    append(112, struct.pack("<I", len(mapping)) + struct.pack(f"<{len(mapping)}I", *mapping)
           + struct.pack(f"<{len(mapping)}Q", *mapping.values()))
    final = bytes(result)
    if not P.unit_safe((final, b"", bytes(gpu)), raw) or V.lod_descriptors(final) != V.lod_descriptors(raw):
        raise ValueError("Native preservation or LOD check failed")
    return final, bytes(gpu), {"joints": joints, "meshFrame": first, "muzzleTipM": muzzle,
                               "gripShiftY": grip_shift, "rigidBone": "boss", "localBounds": bounds,
                               "unitSafe": True, "lodSelectionsExact": True, "nativeRigAndControllersExact": True}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native-data", type=Path, default=Path("D:/HellForge/game/data"))
    parser.add_argument("--index", type=Path, default=Path("D:/ClaudeWork/empire-forge/native-index-25480438.json"))
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    H.verify_native_build(args.native_data)
    if args.out.exists():
        raise ValueError("Choose a fresh candidate output directory")
    index = json.loads(args.index.read_text(encoding="utf-8"))
    native = N.NativeSlim(args.native_data)
    native.chunk = functools.lru_cache(maxsize=8)(native.chunk)

    def stock(identity: int, kind: int) -> tuple[bytes, ...]:
        provider = index[f"{identity:016x}.{kind:016x}"][0]
        return native.resource(provider["archive"], identity, kind)[1]

    original = stock(UNIT, P.UNIT)
    if sha(original[0]) != NATIVE_MAIN_SHA or sha(original[2]) != NATIVE_GPU_SHA or original[1]:
        raise ValueError("Native P-19 source pin differs")
    shader = stock(BASE_MATERIAL, V.MATERIAL)
    nt, _, _, records = H.parse_material_vars(shader[0])
    if nt != 0 or struct.unpack_from("<Q", shader[0], 24)[0] != 0 or not shader[2]:
        raise ValueError("Expected self-contained untextured base shader")
    material_ids, resources, settings_report = {}, {}, {}
    for name, color in COLORS.items():
        identity = H.murmur64("clonedivers/lego_stud_blaster/v1/" + name)
        if f"{identity:016x}.{V.MATERIAL:016x}" in index:
            raise ValueError("Private material collides with a native identity")
        material_ids[name] = identity
        edited = bytearray(shader[0])
        settings = {"base_color": (2, color), "metallic": (0, (0.,)),
                    "roughness": (0, (.30 if name == "black_plastic" else .12,))}
        changed = []
        for setting, (kind, values) in settings.items():
            hits = [(t, at) for _, t, h, at in records if h == H.murmur64(setting) >> 32]
            if len(hits) != 1 or hits[0][0] != kind:
                raise ValueError(f"Missing typed PBR setting {setting}")
            at = hits[0][1]
            struct.pack_into(f"<{len(values)}f", edited, at, *values)
            changed.append({"name": setting, "offset": at, "values": values})
        resources[identity, V.MATERIAL] = P.Generated((bytes(edited), shader[1], shader[2]))
        settings_report[name] = {"resource": f"{identity:016x}", "changes": changed,
                                 "shaderGpuExact": True, "textures": 0}
    mesh = S.make_mesh()
    raw, gpu, contract = build_unit(original[0], mesh, material_ids)
    resources[UNIT, P.UNIT] = P.Generated((raw, b"", gpu))
    args.out.mkdir(parents=True)
    archive = args.out / "9ba626afa44a3aa3.patch_1100"
    P.write_archive(archive, native.read("99f20df1c4cf885a", 0, 72), resources)
    for row in P.directory(archive):
        readback = P.Resource(archive, row, tuple(archive.with_name(archive.name + s) for s in P.SUFFIXES)).parts()
        if readback != resources[row[:2]].parts():
            raise ValueError("Archive payload round-trip differs")
    V.lod_descriptors(raw)
    (args.out / "mesh-world.json").write_text(json.dumps({"positions": mesh.positions, "normals": mesh.normals, "triangles": mesh.faces}) + "\n")
    report = {"candidate": "P-19 original megaphone/stud cosmetic v1", "sourceSha256": sha(Path(__file__).read_bytes()),
              "nativeUnitMainSha256": sha(original[0]), "nativeUnitGpuSha256": sha(original[2]),
              "nativeShader": f"{BASE_MATERIAL:016x}", "nativeShaderPartsSha256": [sha(b) for b in shader],
              "contract": contract, "geometry": S.validate(mesh), "materials": settings_report,
              "resources": [{"id": f"{k[0]:016x}", "type": f"{k[1]:016x}", "partsSha256": [sha(b) for b in v.parts()]} for k, v in resources.items()],
              "files": {p.name: {"bytes": p.stat().st_size, "sha256": sha(p.read_bytes())} for p in args.out.iterdir() if p.is_file()},
              "archiveRoundTrip": True, "installed": False, "runtimeAccepted": False,
              "limitations": ["Opaque glossy red stud; transparency not implemented", "Weapon reload remains native; mesh is rigid to boss",
                              "Native shader skin/layout rendering and hand fit require live acceptance", "Mode text label remains existing P-19 replacement until visual acceptance"]}
    (args.out / "candidate-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"files": report["files"], "contract": contract, "runtimeAccepted": False}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
