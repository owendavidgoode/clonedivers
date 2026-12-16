"""Offline P-19 candidate, with private native-shader instances and GPU readback."""

import argparse
import functools
import json
import math
import runpy
import struct
from pathlib import Path

production = runpy.run_path(str(Path(__file__).with_name("build-lego-stud-blaster-production.py")))
B, M = production["B"], production["M"]
GLASS = 0xFDE0D8CB17821DC0
GEM = {
    "base_color": (0.86, 0.015, 0.024),
    "emissive_tint": (1.0, 0.012, 0.021),
    "emissive_intensity": (4.0,),
    "opacity": (0.74,),
    "metallic": (0.0,),
    "roughness": (0.13,),
}


def megaphone() -> B.S.Mesh:
    mesh = B.S.Mesh()

    def body(name: str, rings: list, z: float = 0.100) -> None:
        mesh.lathe(rings, "y", (0, 0, z), "black_plastic", name, 32)

    # The existing packer locates this grip at IK_right and the stud at attach_muzzle.
    mesh.lathe(
        [(-0.085, 0.018), (-0.082, 0.022), (-0.075, 0.022), (-0.073, 0.020), (0.077, 0.020)],
        "z",
        (0, -0.030, 0),
        "black_plastic",
        "cylindrical_grip",
    )
    body("rear_cylinder", [(-0.142, 0.030), (-0.138, 0.035), (-0.098, 0.035), (-0.095, 0.032)])
    body("bell_lip", [(-0.101, 0.053), (-0.098, 0.057), (-0.086, 0.057), (-0.083, 0.053)])
    body("reversed_cone", [(-0.089, 0.053), (-0.072, 0.053), (0.073, 0.027), (0.092, 0.027)])
    body("barrel", [(0.083, 0.029), (0.089, 0.032), (0.139, 0.032), (0.144, 0.029)])
    body("collar", [(0.134, 0.036), (0.137, 0.039), (0.150, 0.039), (0.153, 0.036)])
    for y, low in ((-0.052, 0.140), (0.056, 0.123)):
        mesh.lathe([(low, 0.009), (0.176, 0.009)], "z", (0, y, 0), "black_plastic", f"post_{y}")
    body("carry_handle", [(-0.065, 0.008), (-0.060, 0.012), (0.064, 0.012), (0.069, 0.008)], 0.174)
    mesh.lathe(
        [(0.149, 0.030), (0.158, 0.030), (0.166, 0.044), (0.191, 0.044), (0.202, 0.030)],
        "y",
        (0, 0, 0.100),
        "red_gem",
        "faceted_gem",
        12,
    )
    mesh.lathe(
        [(0.201, 0.018), (0.217, 0.018), (0.220, 0.015)], "y", (0, 0, 0.100), "red_gem", "front_stud", 24
    )
    return mesh


def shader(raw: bytes, values: dict) -> bytes:
    edited = bytearray(raw)
    fields = {h: (kind, offset) for _, kind, h, offset in B.H.parse_material_vars(raw)[3]}
    for key, vector in values.items():
        kind, offset = fields[B.H.murmur64(key) >> 32]
        if kind != len(vector) - 1:
            raise ValueError(f"Unexpected shader input type for {key}")
        struct.pack_into(f"<{len(vector)}f", edited, offset, *vector)
    return bytes(edited)


def write_checked(out: Path, slot: int, header: bytes, resources: dict) -> dict:
    out.mkdir(parents=True, exist_ok=False)
    path = out / production["archive_name"](slot)
    B.P.write_archive(path, header, resources)
    files = tuple(path.with_name(path.name + ext) for ext in B.P.SUFFIXES)
    rows = B.P.directory(path)
    if len(rows) != len(resources) or {r[:2] for r in rows} != resources.keys():
        raise ValueError("Archive resource inventory changed")
    for row in rows:
        if B.P.Resource(path, row, files).parts() != resources[row[:2]].parts():
            raise ValueError("Archive round-trip failed")
    return {f.name: M.sha(f.read_bytes()) for f in files}


class Assets:
    def __init__(self, data: Path, index: Path) -> None:
        self.pin = B.H.verify_native_build(data)
        self.native = B.N.NativeSlim(data)
        self.native.chunk = functools.lru_cache(maxsize=4)(self.native.chunk)
        self.index = json.loads(index.read_bytes())

    def archive(self, identity: int, kind: int) -> str:
        return self.index[f"{identity:016x}.{kind:016x}"][0]["archive"]

    def stock(self, identity: int, kind: int) -> tuple:
        return self.native.resource(self.archive(identity, kind), identity, kind)[1]

    def glass(self, values: dict) -> tuple:
        raw, stream, gpu = self.stock(GLASS, B.V.MATERIAL)
        production["verify_parts"](
            "glass",
            (raw, stream, gpu),
            (
                "8b85c2d0832cfb30960c773549ed3e662d2a9e3a7cf76e44ecdb968949eed701",
                M.sha(b""),
                "8126fdcbb95e8f6e0ea21c36a1f24ec0cb87ecc212060420187d7e2cc7b5ac9c",
            ),
        )
        return shader(raw, values), stream, gpu


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("native-data", "index", "out"):
        parser.add_argument("--" + arg, required=True, type=Path)
    args = parser.parse_args()
    assets = Assets(args.native_data, args.index)
    preview = json.loads((B.ROOT / "build-inputs/weapon-preview-units.json").read_bytes())
    if preview["units"][f"{B.UNIT:016x}"] != ["P-19 Redeemer"]:
        raise ValueError("Unexpected preview selector")
    stock = assets.stock(B.UNIT, B.P.UNIT)
    mesh = megaphone()
    resources, report = production["compose"](
        stock,
        assets.stock(M.NATIVE_MATERIAL, B.V.MATERIAL),
        assets.stock(M.NATIVE_LUT, M.TEXTURE),
        assets.stock(M.NATIVE_PARENT, B.V.MATERIAL),
        mesh=mesh,
    )
    report["topology"] = B.S.validate(mesh)
    old = report["styles"].pop("red_gem")
    del resources[int(old["lut"], 16), M.TEXTURE], resources[int(old["material"], 16), B.V.MATERIAL]
    gem = B.H.murmur64("clonedivers/lego_stud_blaster/v25/gem")
    glass = assets.glass(GEM)
    resources[gem, B.V.MATERIAL] = B.P.Generated(glass)
    raw, _, gpu = resources[B.UNIT, B.P.UNIT].parts()
    mapping = B.V.material_map(raw)
    table = B.u32(raw, 112)
    unit = bytearray(raw)
    struct.pack_into("<Q", unit, table + 4 + 4 * len(mapping) + 8 * list(mapping).index(M.DRAW_KEYS[1]), gem)
    raw = bytes(unit)
    resources[B.UNIT, B.P.UNIT] = B.P.Generated((raw, b"", gpu))
    external = report.pop("externalResourceKeys")
    external.extend((i, M.TEXTURE) for i, _ in M.texture_bindings(glass[0]).values())
    report["dependencies"] = production["verify_closure"](resources, external, assets.index)
    if not B.P.unit_safe((raw, b"", gpu), stock[0]) or B.V.material_map(raw)[M.DRAW_KEYS[1]] != gem:
        raise ValueError("Unsafe rig or missing gem")
    frame = report["geometry"]["meshFrame"][12:15]
    for la in B.V.pointers(raw, 92):
        count, stride = struct.unpack_from("<II", raw, la + 352)
        vo, vb, io, ib = struct.unpack_from("<4I", raw, la + 416)
        if count != len(mesh.positions) or vb != count * stride or ib != 6 * len(mesh.faces):
            raise ValueError("Unexpected GPU extents")
        indices = list(struct.unpack_from(f"<{ib // 2}H", gpu, io))
        if indices != [
            i for name in B.COLORS for f in mesh.faces if f["material"] == name for i in f["indices"]
        ]:
            raise ValueError("Index buffer mismatch")
        actual = [
            tuple(x + y for x, y in zip(struct.unpack_from("<3f", gpu, vo + j * stride), frame))
            for j in range(count)
        ]
        if any(math.dist(v, w) > 1e-6 for v, w in zip(actual, mesh.positions)):
            raise ValueError("Model frame mismatch")
    for at in B.V.pointers(raw, 100)[4:]:
        n, off, _, _, ng, go = struct.unpack_from("<6I", raw, at + 104)
        if (n, ng) != (2, 2) or struct.unpack_from("<2I", raw, at + off) != M.DRAW_KEYS:
            raise ValueError("Draw material order changed")
        if struct.unpack_from("<6I", raw, at + go + 24)[0] != 1:
            raise ValueError("Gem draw disabled")

    def center(component: str, axis: int) -> float:
        coords = [actual[i][axis] for f in mesh.faces if f["component"] == component for i in f["indices"]]
        return (max(coords) + min(coords)) / 2

    tip = (center("front_stud", 0), max(v[1] for v in actual), center("front_stud", 2))
    joints = report["geometry"]["joints"]
    errors = {
        "tip": math.dist(tip, joints["attach_muzzle"]["position"]),
        "gripY": abs(center("cylindrical_grip", 1) - joints["IK_right"]["position"][1]),
    }
    if max(errors.values()) > 1e-6:
        raise ValueError("Anchor mismatch")
    report.update(
        selector="P-19 Redeemer",
        anchorErrorsM=errors,
        nativeBundles=assets.pin,
        liveVerified=False,
        gem={"id": f"{gem:016x}", "shaderSource": f"{GLASS:016x}", "inputs": GEM},
    )
    header = assets.native.read(assets.archive(B.UNIT, B.P.UNIT), 0, 72)
    report["files"] = write_checked(args.out, 1100, header, resources)
    (args.out / "geometry-material.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(report["files"], errors)


if __name__ == "__main__":
    main()
