#!/usr/bin/env python3
"""Independently read back the isolated stud-blaster archive and render its mesh.

Checks actual packed vertices, skin maps, unchanged native fields, material
providers and shader bytes. A software preview is not game-render acceptance.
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


N = load("stud_check_native", ROOT / "tools/hd2-native-archives.py")
H = load("stud_check_hash", ROOT / "tools/empire-forge/build_turbolaser_vfx_r55.py")
UNIT = 0x3575AABC5F1F9326
SIZES = {0: 4, 2: 12, 28: 4, 30: 4, 33: 4}


def require(ok: bool, message: str) -> None:
    if not ok:
        raise ValueError(message)


def u32(raw: bytes, at: int) -> int:
    return struct.unpack_from("<I", raw, at)[0]


def decode_normal(packed: int) -> tuple[float, ...]:
    x, y = (packed & 1023) * (2 / 1023) - 1, ((packed >> 10) & 1023) * (2 / 1023) - 1
    z = 1 - abs(x) - abs(y)
    if z < 0:
        x, y = (1 - abs(y)) * (1 if x >= 0 else -1), (1 - abs(x)) * (1 if y >= 0 else -1)
    length = math.sqrt(x*x + y*y + z*z)
    return x / length, y / length, z / length


def inspect(raw: bytes, gpu: bytes, stock: bytes, materials: dict[int, tuple], shader: tuple) -> tuple[dict, dict]:
    require(P.unit_safe((raw, b"", gpu), stock), "Native nonvisual fields changed")
    # Stronger than unit_safe: keep the complete original prefix except five
    # append-rebased visual pointers. Includes native rig and all old tables.
    normalized = bytearray(raw[:len(stock)])
    for at in (48, 88, 92, 100, 112):
        normalized[at:at+4] = stock[at:at+4]
    require(bytes(normalized) == stock, "Original byte prefix differs")
    lods = V.lod_descriptors(raw)
    require(lods == V.lod_descriptors(stock), "LOD selections changed")
    maps = V.material_map(raw)
    layouts, meshes, skins = V.pointers(raw, 92), V.pointers(raw, 100), V.pointers(raw, 88)
    original_meshes, original_skins = V.pointers(stock, 100), V.pointers(stock, 88)
    require(len(meshes) == 9 and len(layouts) == 2 and len(skins) == 9, "Mesh structure differs")
    joint_at = u32(stock, 52)
    joint_count = u32(stock, joint_at)
    matrices = [struct.unpack_from("<16f", stock, joint_at + 16 + joint_count * 64 + i * 64) for i in range(joint_count)]
    names = struct.unpack_from(f"<{joint_count}I", stock, joint_at + 16 + joint_count * 132)
    boss = names.index(H.murmur64("boss") >> 32)
    muzzle = matrices[names.index(H.murmur64("attach_muzzle") >> 32)][12:15]
    colors = {}
    for name, expected, roughness in (("black_plastic", (.025, .028, .035), .30), ("red_gem", (.8, .025, .035), .12)):
        mid = H.murmur64("clonedivers/lego_stud_blaster/v1/" + name)
        require(mid in materials, "Private material provider absent")
        main, stream, mgpu = materials[mid]
        require(stream == shader[1] and mgpu == shader[2], "Native shader companion changed")
        count, _, _, variables = H.parse_material_vars(main)
        require(count == 0 and struct.unpack_from("<Q", main, 24)[0] == 0, "Unexpected material dependencies")
        restore = bytearray(main)
        for key, val, kind in (("base_color", expected, 2), ("roughness", (roughness,), 0), ("metallic", (0.,), 0)):
            hits = [(t, off) for _, t, h, off in variables if h == H.murmur64(key) >> 32]
            require(len(hits) == 1 and hits[0][0] == kind, "Material setting type differs")
            off = hits[0][1]
            actual = struct.unpack_from(f"<{len(val)}f", main, off)
            require(all(abs(a-b) < 1e-6 for a, b in zip(actual, val)), "Material color/property differs")
            restore[off:off+4*len(val)] = shader[0][off:off+4*len(val)]
        require(bytes(restore) == shader[0], "Material modified beyond named PBR settings")
        colors[mid] = expected

    decoded, receipts, cull_points = [], [], []
    for mi, at in enumerate(meshes):
        original_at = original_meshes[mi]
        require(raw[at:at+8] == stock[original_at:original_at+8] and raw[at+36:at+56] == stock[original_at+36:original_at+56], "Mesh render frame changed")
        frame = matrices[u32(raw, at + 48)]
        si, li = struct.unpack_from("<2i", raw, at+56)
        require(0 <= si < len(skins) and 0 <= li < len(layouts), "Mesh skin/layout index outside table")
        sat = skins[si]
        count, mo, bo, ro = struct.unpack_from("<4I", raw, sat)
        require(count == 1 and u32(raw, sat + bo) == boss, "Rigid skin does not target native boss")
        bind = struct.unpack_from("<16f", raw, sat+mo)
        osa = original_skins[struct.unpack_from("<i", stock, original_at+56)[0]]
        oc, omo, obo, _ = struct.unpack_from("<4I", stock, osa)
        obi = struct.unpack_from(f"<{oc}I", stock, osa+obo).index(boss)
        require(raw[sat+mo:sat+mo+64] == stock[osa+omo+obi*64:osa+omo+(obi+1)*64], "Original boss bind changed")
        require(bind == frame, "Unexpected bind/mesh transform relationship")
        la = layouts[li]
        attributes, cursor = {}, 0
        for ai in range(u32(raw, la+328)):
            kind, fmt, layer = struct.unpack_from("<3I", raw, la+8+20*ai)
            require(fmt in SIZES, "Unsupported vertex format")
            attributes[kind, layer] = (fmt, cursor)
            cursor += SIZES[fmt]
        vertex_count, stride = struct.unpack_from("<2I", raw, la+352)
        index_count = u32(raw, la+392)
        require(vertex_count > 0 and index_count > 0 and index_count % 3 == 0, "Empty or incomplete geometry buffer")
        vo, vb, io, ib = struct.unpack_from("<4I", raw, la+416)
        require(cursor == stride and vb == vertex_count * stride and ib == index_count * 2, "Packed buffer length differs")
        require(vo+vb <= len(gpu) and io+ib <= len(gpu), "GPU buffer exceeds resource")
        require(attributes[0, 0][0] == 2 and attributes[1, 0][0] == 30 and attributes[7, 0][0] == 0 and attributes[6, 0][0] == 28, "Expected native position/normal/float-weight/bone encoding")
        positions, normals = [], []
        bounds = struct.unpack_from("<6f", raw, at+8)
        for vi in range(vertex_count):
            offset = vo + vi*stride
            p = struct.unpack_from("<3f", gpu, offset+attributes[0, 0][1])
            require(all(math.isfinite(v) and bounds[k]-1e-6 <= v <= bounds[k+3]+1e-6 for k, v in enumerate(p)), "Vertex outside finite mesh bounds")
            require(struct.unpack_from("<f", gpu, offset+attributes[7, 0][1])[0] == 1.0, "Rigid weight differs")
            require(gpu[offset+attributes[6, 0][1]:offset+attributes[6, 0][1]+4] == bytes(4), "Bone selector outside single-bone palette")
            positions.append(tuple(p[k] + frame[12+k] for k in range(3)))
            # The v1 builder promises a conservative LOD box in either frame.
            cull_points.extend((p, positions[-1]))
            normals.append(decode_normal(u32(gpu, offset+attributes[1, 0][1])))
        nm, mat_off = struct.unpack_from("<2I", raw, at+104)
        keys = struct.unpack_from(f"<{nm}I", raw, at+mat_off)
        ng, go = struct.unpack_from("<2I", raw, at+120)
        require(ng == (1 if mi < 4 else 2), "Unexpected draw group count")
        faces, spans = [], []
        for gi in range(ng):
            material, base, vc, start, length, palette = struct.unpack_from("<6I", raw, at+go+24*gi)
            require(material < len(keys) and keys[material] in maps, "Unbound draw material")
            require(length > 0 and vc > 0 and start+length <= index_count
                    and base+vc <= vertex_count and length % 3 == 0, "Empty draw group or outside buffer")
            spans.append((start, start+length))
            remaps = u32(raw, sat+ro)
            require(palette < remaps, "Skin palette outside table")
            roff, rc = struct.unpack_from("<2I", raw, sat+ro+4+8*palette)
            require(rc == 1 and u32(raw, sat+ro+roff) == 0, "Skin remap outside native boss")
            indices = struct.unpack_from(f"<{length}H", gpu, io+2*start)
            require(all(i < vc for i in indices), "Index outside group")
            mid = maps[keys[material]]
            require(mi < 4 or mid in colors, "Visible draw lacks private material")
            faces += [{"indices": [base+x for x in indices[t:t+3]], "material": f"{mid:016x}"} for t in range(0, length, 3)]
        next_index = 0
        for start, end in sorted(spans):
            require(start == next_index, "Draw groups overlap or leave uncovered indices")
            next_index = end
        require(next_index == index_count, "Draw groups omit trailing indices")
        decoded.append({"positions": positions, "normals": normals, "triangles": faces})
        receipts.append({"mesh": mi, "triangles": len(faces), "vertices": len(positions), "bossBindExact": True})
    require(all(d["positions"] == decoded[0]["positions"] for d in decoded), "LOD/shadow geometry positions differ")
    topology = [[face['indices'] for face in d['triangles']] for d in decoded]
    require(all(indices == topology[0] for indices in topology), "LOD/shadow triangle topology differs")
    require(all(d['triangles'] == decoded[4]['triangles'] for d in decoded[4:]), "Visible LOD materials differ")
    cull_min = tuple(min(point[k] for point in cull_points) for k in range(3))
    cull_max = tuple(max(point[k] for point in cull_points) for k in range(3))
    footer_count = 0
    # V.lod_descriptors above validates footer offsets and record boundaries.
    for lod in V.pointers(raw, 48):
        footers, levels = struct.unpack_from('<2I', raw, lod+12)
        for index in range(footers):
            footer = lod + u32(raw, lod+20+4*levels+4*index)
            box = struct.unpack_from('<6f', raw, footer)
            require(all(math.isfinite(value) for value in box), "LOD culling box is nonfinite")
            require(all(box[k]-1e-6 <= cull_min[k] and box[k+3]+1e-6 >= cull_max[k]
                        for k in range(3)), "LOD culling box excludes candidate geometry")
            footer_count += 1
    require(footer_count > 0, "No candidate LOD culling boxes")
    visible = decoded[-1]
    front = [p for p in visible["positions"] if abs(p[1]-muzzle[1]) < 1e-6]
    require(bool(front), "No geometry at native muzzle plane")
    center = tuple((min(p[k] for p in front) + max(p[k] for p in front))/2 for k in range(3))
    require(max(abs(a-b) for a, b in zip(center, muzzle)) < 1e-6, "Stud tip differs from native muzzle")
    return {"prefixPreserved": True, "lodSelectionsExact": True, "meshes": receipts,
            "muzzleCenterM": center, "muzzleErrorM": max(abs(a-b) for a, b in zip(center, muzzle)),
            "completeDrawCoverage": True, "triangleTopologyExactAcrossLods": True,
            "conservativeLodBoxesChecked": footer_count,
            "privateShaderCopiesExactExceptPbrSettings": True, "runtimeAccepted": False}, {
                **visible, "colors": {f"{k:016x}": v for k, v in colors.items()}}


def preview(mesh: dict, path: Path) -> None:
    from PIL import Image, ImageDraw
    image = Image.new("RGB", (1200, 650), (233, 236, 240))
    draw = ImageDraw.Draw(image)
    for panel, (az, el, title) in enumerate(((2.5, .35, "Packed candidate: perspective"), (math.pi/2, 0., "Packed candidate: side"))):
        u = (math.cos(az), math.sin(az), 0.)
        v = (-math.sin(az)*math.sin(el), math.cos(az)*math.sin(el), math.cos(el))
        w = (math.sin(az)*math.cos(el), -math.cos(az)*math.cos(el), math.sin(el))
        dot = lambda a, b: sum(x*y for x, y in zip(a, b))
        points = [(dot(p, u), dot(p, v), dot(p, w)) for p in mesh["positions"]]
        cx, cy = ((min(p[k] for p in points)+max(p[k] for p in points))/2 for k in (0, 1))
        for face in sorted(mesh["triangles"], key=lambda f: sum(points[i][2] for i in f["indices"])):
            indices = face["indices"]
            n = mesh["normals"][indices[0]]
            light = .43 + .57*abs(dot(n, (-.35, -.45, .82)))
            # PBR factors are linear; encode the preview into an sRGB image.
            base = mesh["colors"][face["material"]]
            linear = [min(1., max(0., c*light)) for c in base]
            color = tuple(round(255*(12.92*c if c <= .0031308 else 1.055*c**(1/2.4)-.055)) for c in linear)
            polygon = [(300+600*panel+(points[i][0]-cx)*1450, 320-(points[i][1]-cy)*1450) for i in indices]
            draw.polygon(polygon, fill=color)
        draw.text((35+600*panel, 35), title, fill=(25, 30, 40))
    draw.text((35, 590), "Read back from patch_1100 GPU, skin maps and material uniforms. Software preview; live render not accepted.", fill=(25, 30, 40))
    image.save(path)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--native-data", type=Path, default=Path("D:/HellForge/game/data"))
    parser.add_argument("--index", type=Path, default=Path("D:/ClaudeWork/empire-forge/native-index-25480438.json"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--preview", action="store_true")
    args = parser.parse_args()
    H.verify_native_build(args.native_data)
    index = json.loads(args.index.read_text())
    native = N.NativeSlim(args.native_data)
    native.chunk = functools.lru_cache(maxsize=8)(native.chunk)
    provider = index["70cd11d0bb7dbd9e.eac0b497876adedf"][0]
    shader = native.resource(provider["archive"], 0x70cd11d0bb7dbd9e, V.MATERIAL)[1]
    stock = native.resource("99f20df1c4cf885a", UNIT, P.UNIT)[1][0]
    require(hashlib.sha256(stock).hexdigest() == "33dd97e509e0351ca74789efb932e94bff0af74ec4c1cab9a7094f5e93f4abd3", "Native P-19 pin differs")
    resources = {row[:2]: P.Resource(args.archive, row, tuple(args.archive.with_name(args.archive.name+s) for s in P.SUFFIXES)).parts() for row in P.directory(args.archive)}
    require(len(resources) == 3 and (UNIT, P.UNIT) in resources, "Candidate resource set differs")
    raw, stream, gpu = resources[UNIT, P.UNIT]
    require(not stream, "Unexpected UNIT stream")
    materials = {key[0]: parts for key, parts in resources.items() if key[1] == V.MATERIAL}
    require(all(f"{key:016x}.{V.MATERIAL:016x}" not in index for key in materials), "Material is not private")
    report, mesh = inspect(raw, gpu, stock, materials, shader)
    controls = []
    for name in ("controller_change", "bad_index", "missing_material", "invalid_bone_selector"):
        changed_raw, changed_gpu = bytearray(raw), bytearray(gpu)
        changed_mats = dict(materials)
        if name == "controller_change":
            changed_raw[32] ^= 1
        elif name == "bad_index":
            la = V.pointers(raw, 92)[0]
            struct.pack_into("<H", changed_gpu, u32(raw, la+424), 65535)
        elif name == "missing_material":
            changed_mats.pop(next(iter(changed_mats)))
        else:
            la = V.pointers(raw, 92)[0]
            changed_gpu[u32(raw, la+416)+32] = 1
        try:
            inspect(bytes(changed_raw), bytes(changed_gpu), stock, changed_mats, shader)
        except ValueError as error:
            controls.append({"name": name, "rejected": True, "error": str(error)})
        else:
            raise ValueError(f"Negative control incorrectly accepted: {name}")
    report["negativeControls"] = controls
    report["archive"] = str(args.archive.resolve())
    report["filePins"] = {args.archive.name+s: hashlib.sha256(args.archive.with_name(args.archive.name+s).read_bytes()).hexdigest() for s in P.SUFFIXES}
    args.out.mkdir(parents=True, exist_ok=False)
    (args.out / "readback.json").write_text(json.dumps(report, indent=2)+"\n")
    (args.out / "decoded-mesh.json").write_text(json.dumps(mesh)+"\n")
    if args.preview:
        preview(mesh, args.out / "packed-preview.png")
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
