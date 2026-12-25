#!/usr/bin/env python3
"""Compile procedural Star Wars skybox UNITs, MATERIALs, and TEXTUREs for HD2 25480438.

Clones native static skybox UNIT `0x0f3f333c23700d53` so `empire_port.unit_safe`
passes 100%, embeds inline 64-byte-aligned VB/IB buffers in `.gpu_resources`
(`UNIT+0x10 == 0`), sets `(-1500..1500 m, r=2600 m)` bounds on BOTH `@48` LODData
and `@100` MeshObject, and binds self-contained private PBR/emissive materials.
"""
from __future__ import annotations

import hashlib
import math
from pathlib import Path
import struct
import sys
from typing import Any

TOOLS_DIR = Path(__file__).resolve().parents[1]
if str(TOOLS_DIR / "empire-forge") not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR / "empire-forge"))
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import empire_port as P  # noqa: E402
import verify_candidate as VC  # noqa: E402
from clonewars_v23.skybox_meshes import (  # noqa: E402
    SkyboxMesh,
    make_acclamator_mesh,
    make_arquitens_mesh,
    make_bolt_mesh,
    make_cr90_mesh,
    make_hull_flash_mesh,
    make_lucrehulk_mesh,
    make_mc80_mesh,
    make_nebulon_mesh,
    make_tie_ln_mesh,
    make_xwing_mesh,
    validate_skybox_mesh,
)
from clonewars_v23.hull_surfaces import mip_chain, panel_rgba, rgba_main, surface_uv

MASK64 = (1 << 64) - 1
MIX64 = 0xC6A4A7935BD1E995

UNIT_T = P.UNIT
MAT_T = VC.MATERIAL
TEX_T = VC.TEXTURE
PACKAGE_T = 0xAD9C6D9ED1E5E77A
M_COLLISION = 0x84B327056BAF1C6D
TEMPLATE_SKYBOX_UNIT = 0x0F3F333C23700D53
TEMPLATE_EMIS_MAT = 0x77D4A56077478FE3
TEMPLATE_1X1_TEX = 0xF4EF9BEF746C4944
SKYBOX_PACKAGE_ID = 0xD7C2E611770FA32F

SKYBOX_BOUNDS_BOX = (-1500.0, -1500.0, -1500.0, 1500.0, 1500.0, 1500.0)
SKYBOX_BOUNDS_RAD = 2600.0


def murmur64a(text: str) -> int:
    data = text.encode("utf-8")
    h = (len(data) * MIX64) & MASK64
    n8 = (len(data) // 8) * 8
    for (word,) in struct.iter_unpack("<Q", data[:n8]):
        word = (word * MIX64) & MASK64
        word ^= word >> 47
        h = ((h ^ ((word * MIX64) & MASK64)) * MIX64) & MASK64
    if n8 != len(data):
        h = ((h ^ int.from_bytes(data[n8:], "little")) * MIX64) & MASK64
    h ^= h >> 47
    h = (h * MIX64) & MASK64
    return h ^ (h >> 47)


ACCLAMATOR_UID = murmur64a("clonedivers/skybox/v1/acclamator")
LUCREHULK_UID = murmur64a("clonedivers/skybox/v1/lucrehulk")
BOLT_BLUE_UID = murmur64a("clonedivers/skybox/v1/bolt_blue")
BOLT_RED_UID = murmur64a("clonedivers/skybox/v1/bolt_red")
BOLT_GREEN_UID = murmur64a("clonedivers/skybox/v1/bolt_green")
HULL_FLASH_UID = murmur64a("clonedivers/skybox/v1/hull_flash")
ARQUITENS_UID = murmur64a("clonedivers/skybox/v1/arquitens")
MC80_UID = murmur64a("clonedivers/skybox/v1/mc80")
NEBULON_UID = murmur64a("clonedivers/skybox/v1/nebulon")
CR90_UID = murmur64a("clonedivers/skybox/v1/cr90")
TIE_LN_UID = murmur64a("clonedivers/skybox/v1/tie_ln")
XWING_UID = murmur64a("clonedivers/skybox/v1/xwing")

NATIVE_VISTA_TEMPLATE_MAT = 0x488165054EC0B8AF
NATIVE_VISTA_SHADER_MAT = 0xC6042E3403385D40
NATIVE_VISTA_MASK_TEX = 0x12D4692531C1FD35
NATIVE_EMIS_CHILD_MAT = 0x36F0C0CA89596F7B
NATIVE_EMIS_ROOT_MAT = 0xEF050126EEDC3E05

SKYBOX_UNIT_NAMES = {
    "acclamator": ("clonedivers/skybox/v1/acclamator", ACCLAMATOR_UID),
    "lucrehulk": ("clonedivers/skybox/v1/lucrehulk", LUCREHULK_UID),
    "bolt_blue": ("clonedivers/skybox/v1/bolt_blue", BOLT_BLUE_UID),
    "bolt_red": ("clonedivers/skybox/v1/bolt_red", BOLT_RED_UID),
    "bolt_green": ("clonedivers/skybox/v1/bolt_green", BOLT_GREEN_UID),
    "hull_flash": ("clonedivers/skybox/v1/hull_flash", HULL_FLASH_UID),
    "arquitens": ("clonedivers/skybox/v1/arquitens", ARQUITENS_UID),
    "mc80": ("clonedivers/skybox/v1/mc80", MC80_UID),
    "nebulon": ("clonedivers/skybox/v1/nebulon", NEBULON_UID),
    "cr90": ("clonedivers/skybox/v1/cr90", CR90_UID),
    "tie_ln": ("clonedivers/skybox/v1/tie_ln", TIE_LN_UID),
    "xwing": ("clonedivers/skybox/v1/xwing", XWING_UID),
}

GCW_MATERIAL_STYLES: dict[str, dict[str, Any]] = {
    "imp_hull_grey": {
        "kind": "vista",
        "rgba8": (176, 181, 188, 255),
        "roughness": 0.42,
        "metallic": 0.06,
        "ao": 236,
        "fill_rgb": (172, 178, 186),
        "gain": 0.086,
    },
    "imp_dark_trench": {
        "kind": "vista",
        "rgba8": (68, 73, 80, 255),
        "roughness": 0.58,
        "metallic": 0.12,
        "ao": 196,
        "fill_rgb": (64, 70, 78),
        "gain": 0.072,
    },
    "tie_solar_panel": {
        "kind": "vista",
        "rgba8": (28, 31, 38, 255),
        "roughness": 0.34,
        "metallic": 0.16,
        "ao": 188,
        "fill_rgb": (30, 34, 42),
        "gain": 0.065,
    },
    "reb_hull_ivory": {
        "kind": "vista",
        "rgba8": (208, 202, 190, 255),
        "roughness": 0.46,
        "metallic": 0.05,
        "ao": 238,
        "fill_rgb": (204, 198, 186),
        "gain": 0.088,
    },
    "reb_crimson": {
        "kind": "vista",
        "rgba8": (166, 44, 38, 255),
        "roughness": 0.40,
        "metallic": 0.06,
        "ao": 232,
        "fill_rgb": (164, 46, 40),
        "gain": 0.086,
    },
    "reb_dark_trench": {
        "kind": "vista",
        "rgba8": (74, 72, 70, 255),
        "roughness": 0.56,
        "metallic": 0.12,
        "ao": 196,
        "fill_rgb": (70, 68, 66),
        "gain": 0.072,
    },
    "imp_bridge_glow": {
        "kind": "emissive",
        "gain": 4.5,
        "tint": (0.82, 0.91, 1.0),
    },
    "imp_ion_glow": {
        "kind": "emissive",
        "gain": 12.0,
        "tint": (0.62, 0.82, 1.0),
    },
    "reb_bridge_glow": {
        "kind": "emissive",
        "gain": 4.5,
        "tint": (1.0, 0.82, 0.48),
    },
    "reb_engine_amber": {
        "kind": "emissive",
        "gain": 13.5,
        "tint": (1.0, 0.54, 0.22),
    },
    "vfx_bolt_green": {
        "kind": "emissive",
        "gain": 22.0,
        "tint": (0.14, 1.0, 0.24),
    },
    "vfx_bolt_red": {
        "kind": "emissive",
        "gain": 22.0,
        "tint": (1.0, 0.12, 0.08),
    },
    "flash_gold": {
        "kind": "emissive",
        "gain": 24.0,
        "tint": (1.0, 0.78, 0.28),
    },
}

# Material style palette:
#   rgba8: 1x1 DXGI_FORMAT_R8G8B8A8_UNORM albedo texel
#   tint: linear RGB multiplier (`0xc3befbff`)
#   roughness / metallic: PBR surface response (`0x38dae7bd` / `0x6a0b8014`)
#   emis_rgb / emis_int: emissive color (`0xc985395a`) and intensity (`0x02f6dc5b`)
MATERIAL_STYLES: dict[str, dict[str, Any]] = {
    # Republic Acclamator palette
    "rep_hull_grey": {
        "rgba8": (214, 212, 206, 255),
        "tint": (0.86, 0.85, 0.82),
        "roughness": 0.44,
        "metallic": 0.28,
        "emis_rgb": (0.78, 0.77, 0.74),
        "emis_int": 0.55,
    },
    "rep_crimson": {
        "rgba8": (168, 28, 32, 255),
        "tint": (0.76, 0.08, 0.09),
        "roughness": 0.38,
        "metallic": 0.18,
        "emis_rgb": (0.85, 0.10, 0.11),
        "emis_int": 0.85,
    },
    "rep_gold": {
        "rgba8": (218, 172, 54, 255),
        "tint": (0.90, 0.66, 0.16),
        "roughness": 0.32,
        "metallic": 0.52,
        "emis_rgb": (0.95, 0.70, 0.18),
        "emis_int": 0.80,
    },
    "rep_dark_trench": {
        "rgba8": (68, 72, 78, 255),
        "tint": (0.22, 0.24, 0.27),
        "roughness": 0.56,
        "metallic": 0.42,
        "emis_rgb": (0.18, 0.22, 0.28),
        "emis_int": 0.25,
    },
    "rep_bridge_glow": {
        "rgba8": (255, 240, 196, 255),
        "tint": (1.0, 0.94, 0.76),
        "roughness": 0.18,
        "metallic": 0.05,
        "emis_rgb": (1.0, 0.88, 0.58),
        "emis_int": 42.0,
    },
    "rep_engine_blue": {
        "rgba8": (140, 228, 255, 255),
        "tint": (0.55, 0.90, 1.0),
        "roughness": 0.10,
        "metallic": 0.0,
        "emis_rgb": (0.16, 0.72, 1.0),
        "emis_int": 165.0,
    },
    # CIS Lucrehulk palette
    "cis_hull_grey": {
        "rgba8": (166, 176, 190, 255),
        "tint": (0.64, 0.69, 0.76),
        "roughness": 0.42,
        "metallic": 0.38,
        "emis_rgb": (0.56, 0.62, 0.70),
        "emis_int": 0.52,
    },
    "cis_blue_stripe": {
        "rgba8": (70, 89, 110, 255),
        "tint": (0.16, 0.34, 0.68),
        "roughness": 0.38,
        "metallic": 0.30,
        "emis_rgb": (0.18, 0.40, 0.82),
        "emis_int": 0.85,
    },
    "cis_dark_trench": {
        "rgba8": (58, 64, 76, 255),
        "tint": (0.18, 0.21, 0.26),
        "roughness": 0.54,
        "metallic": 0.46,
        "emis_rgb": (0.16, 0.20, 0.28),
        "emis_int": 0.25,
    },
    "cis_hangar_glow": {
        "rgba8": (255, 206, 124, 255),
        "tint": (1.0, 0.78, 0.42),
        "roughness": 0.16,
        "metallic": 0.05,
        "emis_rgb": (1.0, 0.68, 0.24),
        "emis_int": 55.0,
    },
    "cis_engine_glow": {
        "rgba8": (165, 215, 255, 255),
        "tint": (0.65, 0.85, 1.0),
        "roughness": 0.10,
        "metallic": 0.0,
        "emis_rgb": (0.30, 0.68, 1.0),
        "emis_int": 160.0,
    },
    # Combat VFX (turbolaser bolts & hull impact flash)
    "vfx_bolt_blue": {
        "rgba8": (160, 238, 255, 255),
        "tint": (0.65, 0.94, 1.0),
        "roughness": 0.05,
        "metallic": 0.0,
        "emis_rgb": (0.12, 0.68, 1.0),
        "emis_int": 230.0,
    },
    "vfx_bolt_red": {
        "rgba8": (255, 110, 96, 255),
        "tint": (1.0, 0.35, 0.28),
        "roughness": 0.05,
        "metallic": 0.0,
        "emis_rgb": (1.0, 0.10, 0.06),
        "emis_int": 230.0,
    },
    "flash_gold": {
        "rgba8": (255, 232, 168, 255),
        "tint": (1.0, 0.90, 0.62),
        "roughness": 0.05,
        "metallic": 0.0,
        "emis_rgb": (1.0, 0.76, 0.28),
        "emis_int": 250.0,
    },
}


def packed_oct_normal(normal: tuple[float, float, float]) -> int:
    """Pack unit normal into Stingray 10:10 octahedral uint32."""
    l1 = abs(normal[0]) + abs(normal[1]) + abs(normal[2])
    if l1 < 1e-12:
        raise ValueError("Zero normal in packed_oct_normal")
    x, y = normal[0] / l1, normal[1] / l1
    if normal[2] < 0.0:
        x, y = (
            (1.0 - abs(y)) * (1.0 if x >= 0.0 else -1.0),
            (1.0 - abs(x)) * (1.0 if y >= 0.0 else -1.0),
        )
    qx = max(0, min(1023, round((x + 1.0) * 1023.0 / 2.0)))
    qy = max(0, min(1023, round((y + 1.0) * 1023.0 / 2.0)))
    return qx | (qy << 10)


def unpack_oct_normal(word: int) -> tuple[float, float, float]:
    """Decode Stingray 10:10 octahedral uint32 back to unit float3 normal."""
    qx = word & 0x3FF
    qy = (word >> 10) & 0x3FF
    ox = (qx / 1023.0) * 2.0 - 1.0
    oy = (qy / 1023.0) * 2.0 - 1.0
    oz = 1.0 - abs(ox) - abs(oy)
    if oz < 0.0:
        nx = (1.0 - abs(oy)) * (1.0 if ox >= 0.0 else -1.0)
        ny = (1.0 - abs(ox)) * (1.0 if oy >= 0.0 else -1.0)
        ox, oy = nx, ny
    ln = math.sqrt(ox * ox + oy * oy + oz * oz)
    if ln < 1e-12:
        raise ValueError(f"Degenerate unpacked octahedral normal 0x{word:08x}")
    return (ox / ln, oy / ln, oz / ln)


def _pack_pointer_table(records: list[bytes]) -> bytes:
    count = len(records)
    out = bytearray(4 + 4 * count)
    struct.pack_into("<I", out, 0, count)
    for idx, rec in enumerate(records):
        out.extend(bytes(-len(out) % 16))
        struct.pack_into("<I", out, 4 + 4 * idx, len(out))
        out.extend(rec)
    return bytes(out)


def _pack_mesh_info_table(records: list[bytes], name_hashes: list[int]) -> bytes:
    count = len(records)
    if len(name_hashes) != count:
        raise ValueError("MeshObject count vs name_hashes mismatch")
    out = bytearray(4 + 8 * count)
    struct.pack_into("<I", out, 0, count)
    struct.pack_into(f"<{count}I", out, 4 + 4 * count, *name_hashes)
    for idx, rec in enumerate(records):
        out.extend(bytes(-len(out) % 16))
        struct.pack_into("<I", out, 4 + 4 * idx, len(out))
        out.extend(rec)
    return bytes(out)


def build_private_materials_and_textures(
    template_emis_mat: bytes,
    template_1x1_tex_main: bytes,
    native_index: dict[str, Any],
    existing_keys: set[tuple[int, int]],
    template_hull_material: bytes | None = None,
    hull_texture_categories: dict[int, int] | None = None,
) -> tuple[dict[str, int], dict[tuple[int, int], P.Generated], set[tuple[int, int]]]:
    """Synthesize private skybox MATERIALs and 1x1 RGBA8 TEXTUREs from patch_35 templates."""
    if (
        len(template_1x1_tex_main) != 340
        or template_1x1_tex_main[192:196] != b"DDS "
        or template_1x1_tex_main[276:280] != b"DX10"
        or struct.unpack_from("<II", template_1x1_tex_main, 204) != (1, 1)
        or struct.unpack_from("<I", template_1x1_tex_main, 320)[0] != 28
    ):
        raise ValueError("Expected 1x1 DXGI_FORMAT_R8G8B8A8_UNORM DDS template")

    if len(template_emis_mat) != 1408:
        raise ValueError(f"Expected 1408-byte template_emis_mat, got {len(template_emis_mat)}")
    parent_shader = struct.unpack_from("<Q", template_emis_mat, 24)[0]
    if parent_shader != 0xEF9B3FC2FC1BA61E:
        raise ValueError(f"Unexpected template shader parent 0x{parent_shader:016x}")

    tcnt = struct.unpack_from("<I", template_emis_mat, 64)[0]
    tex_slot_offsets: dict[int, int] = {}
    retained_native_deps: set[tuple[int, int]] = {(parent_shader, MAT_T), (M_COLLISION, MAT_T)}
    for i in range(tcnt):
        k = struct.unpack_from("<I", template_emis_mat, 136 + 4 * i)[0]
        off = 136 + 4 * tcnt + 8 * i
        tid = struct.unpack_from("<Q", template_emis_mat, off)[0]
        tex_slot_offsets[k] = off
        if k not in (0x4C567810, 0xE67AC0C7) and tid:
            retained_native_deps.add((tid, TEX_T))

    for req_k in (0x4C567810, 0x90B84A53, 0xE67AC0C7):
        if req_k not in tex_slot_offsets:
            raise ValueError(f"Missing texture slot 0x{req_k:08x} in template material")

    resources: dict[tuple[int, int], P.Generated] = {}

    def _register_tex(label: str, rgba: tuple[int, int, int, int]) -> int:
        tid = murmur64a(f"clonedivers/skybox/v1/tex/{label}")
        if f"{tid:016x}.{TEX_T:016x}" in native_index or (tid, TEX_T) in existing_keys:
            raise ValueError(f"Private texture collision for {label}: 0x{tid:016x}")
        resources[(tid, TEX_T)] = P.Generated((template_1x1_tex_main, b"", struct.pack("<4B", *rgba)))
        return tid

    flat_normal_tid = _register_tex("flat_normal", (128, 128, 255, 255))
    white_mask_tid = _register_tex("white_mask", (255, 255, 255, 255))

    hull_styles = {'rep_hull_grey', 'rep_crimson', 'rep_gold', 'rep_dark_trench',
                   'cis_hull_grey', 'cis_blue_stripe', 'cis_dark_trench'}
    hull_slot_offsets: dict[int, int] = {}
    black_tid = 0
    if template_hull_material is not None:
        # Actual textured Providence/Venator hull shader, with reflected semantic names.
        if len(template_hull_material) != 480 or struct.unpack_from('<Q', template_hull_material, 24)[0] != 0xC6042E3403385D40:
            raise ValueError('Expected reviewed textured hull material')
        hnt = struct.unpack_from('<I', template_hull_material, 64)[0]
        if hnt != 4:
            raise ValueError('Hull texture slot count differs')
        for i in range(hnt):
            key = struct.unpack_from('<I', template_hull_material, 136 + 4 * i)[0]
            hull_slot_offsets[key] = 136 + 4 * hnt + 8 * i
        if set(hull_slot_offsets) != {0x848BA63B, 0x1D57DCF3, 0xCA6F2CF1, 0xCBDE381B}:
            raise ValueError('Hull reflected texture slots differ')
        if hull_texture_categories is None or set(hull_texture_categories) != set(hull_slot_offsets):
            raise ValueError('Exact donor hull texture categories are required')
        retained_native_deps.add((0xC6042E3403385D40, MAT_T))
        black_tid = murmur64a('clonedivers/skybox/v2/tex/no_emission')
        if f'{black_tid:016x}.{TEX_T:016x}' in native_index or (black_tid, TEX_T) in existing_keys:
            raise ValueError('Private no-emission texture identity collision')
        resources[black_tid, TEX_T] = P.Generated((rgba_main(hull_texture_categories[0xCA6F2CF1], 1, 1, 1), b'', bytes(4)))
        resources[flat_normal_tid, TEX_T] = P.Generated((rgba_main(hull_texture_categories[0x1D57DCF3], 1, 1, 1), b'', bytes((128, 128, 255, 255))))
        resources[white_mask_tid, TEX_T] = P.Generated((rgba_main(hull_texture_categories[0xCBDE381B], 1, 1, 1), b'', bytes((255, 255, 255, 255))))

    mat_ids_by_style: dict[str, int] = {}
    for style_name, spec in sorted(MATERIAL_STYLES.items()):
        albedo_tid = _register_tex(f"{style_name}_albedo", spec["rgba8"])
        mid = murmur64a(f"clonedivers/skybox/v1/mat/{style_name}")
        if f"{mid:016x}.{MAT_T:016x}" in native_index or (mid, MAT_T) in existing_keys:
            raise ValueError(f"Private material collision for {style_name}: 0x{mid:016x}")

        if template_hull_material is not None and style_name in hull_styles:
            pixels, mips = mip_chain(panel_rgba(spec['rgba8'], spec['metallic']), 256, 256)
            category = hull_texture_categories[0x848BA63B]
            resources[albedo_tid, TEX_T] = P.Generated((rgba_main(category, 256, 256, mips), b'', pixels))
            mbuf = bytearray(template_hull_material)
            # Reflected shader names: base_color_metal, normal_xy_ao_rough,
            # emissive_f_stop_10_intensity, opacity_clip. Armor has zero emission.
            for key, texture in ((0x848BA63B, albedo_tid), (0x1D57DCF3, flat_normal_tid),
                                 (0xCA6F2CF1, black_tid), (0xCBDE381B, white_mask_tid)):
                struct.pack_into('<Q', mbuf, hull_slot_offsets[key], texture)
            resources[mid, MAT_T] = P.Generated((bytes(mbuf), b'', b''))
            mat_ids_by_style[style_name] = mid
            continue

        mbuf = bytearray(template_emis_mat)
        # Preserve the template's opaque-black illuminate_data (0x90B84A53).
        # The hull no-emission texture has zero alpha and would disable tinting.
        struct.pack_into("<Q", mbuf, tex_slot_offsets[0x4C567810], flat_normal_tid)
        struct.pack_into("<Q", mbuf, tex_slot_offsets[0xE67AC0C7], albedo_tid)

        # Verified uniform offsets in 0x77d4a56077478fe3 (1408 B):
        #   1324: vec3 emissive_color (0xc985395a)
        #   1336: f32  roughness      (0x38dae7bd)
        #   1344: vec3 albedo_tint    (0xc3befbff)
        #   1372: f32  emissive_int   (0x02f6dc5b)
        #   1388: f32  metallic       (0x6a0b8014)
        struct.pack_into("<3f", mbuf, 1324, *spec["emis_rgb"])
        struct.pack_into("<f", mbuf, 1336, float(spec["roughness"]))
        struct.pack_into("<3f", mbuf, 1344, *spec["tint"])
        # The failed live frame clipped broad hulls; restrict this shader to light/VFX.
        intensity = float(spec['emis_int'])
        if template_hull_material is not None:
            if style_name.startswith(('vfx_', 'flash_')):
                intensity = min(intensity, 30.0)
            elif style_name == 'cis_hangar_glow':
                intensity = 1.5
            elif style_name == 'rep_bridge_glow':
                intensity = 6.0
            elif not style_name.startswith(('vfx_', 'flash_')):
                intensity = min(intensity, 24.0)
        struct.pack_into("<f", mbuf, 1372, intensity)
        struct.pack_into("<f", mbuf, 1388, float(spec["metallic"]))

        resources[(mid, MAT_T)] = P.Generated((bytes(mbuf), b"", b""))
        mat_ids_by_style[style_name] = mid

    return mat_ids_by_style, resources, retained_native_deps


def compile_skybox_unit(
    stk_prov_main: bytes,
    v7_prov_main: bytes,
    v7_prov_gpu: bytes,
    mesh: SkyboxMesh,
    mat_ids_by_style: dict[str, int],
    unit_label: str,
    textured_hull: bool = False,
) -> tuple[bytes, bytes, dict[str, Any]]:
    """Compile a procedural SkyboxMesh onto native static skybox header `stk_prov_main`."""
    geom_info = validate_skybox_mesh(mesh, unit_label)

    # Extract layout[0] (24v/36i helper collision box) and layout[1] template from v7_prov
    v7_lps = VC.pointers(v7_prov_main, 92)
    v7_mps = VC.pointers(v7_prov_main, 100)
    if len(v7_lps) != 2 or len(v7_mps) != 2:
        raise ValueError("Unexpected v7_prov layout/mesh count")

    lay0_tmpl = bytearray(v7_prov_main[v7_lps[0] : v7_lps[0] + 448])
    lay1_tmpl = bytearray(v7_prov_main[v7_lps[1] : v7_lps[1] + 448])
    vc0, st0 = struct.unpack_from("<II", lay0_tmpl, 352)
    ic0, _ = struct.unpack_from("<II", lay0_tmpl, 392)
    vo0, vb0, io0, ib0 = struct.unpack_from("<4I", lay0_tmpl, 416)
    if (vc0, st0, ic0, vb0, ib0) != (24, 32, 36, 24 * 32, 36 * 2):
        raise ValueError("Unexpected v7_prov layout[0] helper geometry")
    if vo0 + vb0 > len(v7_prov_gpu) or io0 + ib0 > len(v7_prov_gpu):
        raise ValueError("v7_prov layout[0] VB/IB slice exceeds v7_prov_gpu length")

    # Order triangles deterministically by style name so each style forms 1 contiguous IB group
    used_styles = sorted({f["material"] for f in mesh.faces})
    for st in used_styles:
        if st not in mat_ids_by_style:
            raise ValueError(f"{unit_label}: unknown material style {st}")

    indices: list[int] = []
    groups: list[tuple[int, int, int, int, int, int]] = []
    thin_keys: list[int] = []
    vc1 = len(mesh.positions)
    for gi, st in enumerate(used_styles):
        tk = (murmur64a(f"m_sky_{unit_label}_{st}") >> 32) & 0xFFFFFFFF
        if tk in thin_keys or tk == 0xE9871763:
            raise ValueError(f"{unit_label}: duplicate 32-bit material thin key 0x{tk:08x}")
        thin_keys.append(tk)
        start_idx = len(indices)
        for face in mesh.faces:
            if face["material"] == st:
                indices.extend(face["indices"])
        cnt_idx = len(indices) - start_idx
        if cnt_idx <= 0 or cnt_idx % 3 != 0:
            raise ValueError(f"{unit_label}: invalid group index count {cnt_idx} for {st}")
        groups.append((gi, 0, vc1, start_idx, cnt_idx, gi))

    # Pack 32-byte unskinned vertices: RGBA8(4) + float3 pos(12) + oct10_10 normal(4) + 3x f16x2 UV(12)
    components = {}
    for face in mesh.faces:
        for index in face['indices']:
            components[index] = face['component']
    vertices = []
    uv_set = set()
    for i, (p, n) in enumerate(zip(mesh.positions, mesh.normals, strict=True)):
        uv = surface_uv(p, n, components[i]) if textured_hull else (0.5, 0.5)
        uv_set.add(uv)
        vertices.append(struct.pack('<4B3fI6e', 255, 255, 255, 255, *p, packed_oct_normal(n), *uv, *uv, *uv))
    vbytes1 = b''.join(vertices)
    ibytes1 = struct.pack(f"<{len(indices)}H", *indices)

    gpu = bytearray()
    gpu.extend(v7_prov_gpu[vo0 : vo0 + vb0])
    gpu.extend(bytes(-len(gpu) % 64))
    new_io0 = len(gpu)
    gpu.extend(v7_prov_gpu[io0 : io0 + ib0])
    for off, val in ((416, 0), (420, vb0), (424, new_io0), (428, ib0)):
        struct.pack_into("<I", lay0_tmpl, off, val)

    gpu.extend(bytes(-len(gpu) % 64))
    new_vo1 = len(gpu)
    gpu.extend(vbytes1)
    gpu.extend(bytes(-len(gpu) % 64))
    new_io1 = len(gpu)
    gpu.extend(ibytes1)
    for off, val in (
        (352, vc1),
        (356, 32),
        (392, len(indices)),
        (396, 0),
        (416, new_vo1),
        (420, len(vbytes1)),
        (424, new_io1),
        (428, len(ibytes1)),
    ):
        struct.pack_into("<I", lay1_tmpl, off, val)

    # Build @100 MeshObject records (mesh[0] = helper m_collision, mesh[1] = authored model)
    at100_v7 = struct.unpack_from("<I", v7_prov_main, 100)[0]
    mnames_v7 = list(struct.unpack_from("<2I", v7_prov_main, at100_v7 + 4 + 4 * 2))

    mh0_len = 128 + 4 + 24
    mesh0_rec = bytearray(v7_prov_main[v7_mps[0] : v7_mps[0] + mh0_len])
    struct.pack_into("<7f", mesh0_rec, 8, *SKYBOX_BOUNDS_BOX, SKYBOX_BOUNDS_RAD)

    mesh1_hdr = bytearray(v7_prov_main[v7_mps[1] : v7_mps[1] + 128])
    struct.pack_into("<7f", mesh1_hdr, 8, *SKYBOX_BOUNDS_BOX, SKYBOX_BOUNDS_RAD)
    # mtype = 137 (0x89 = skybox/large-object LOD-driven visible mesh, matching native 0623003b33f7f5ce & prov4)
    struct.pack_into("<I", mesh1_hdr, 36, 137)
    struct.pack_into("<2I", mesh1_hdr, 104, len(thin_keys), 128)
    struct.pack_into("<2I", mesh1_hdr, 120, len(groups), 128 + 4 * len(thin_keys))
    mesh1_rec = (
        bytes(mesh1_hdr)
        + struct.pack(f"<{len(thin_keys)}I", *thin_keys)
        + b"".join(struct.pack("<6I", *g) for g in groups)
    )

    # Build @48 LODData record selecting mesh[1] across [100.0 .. 0.0] screen coverage with r=2600m footer
    lod_rec = (
        struct.pack("<5I", 0x181, mnames_v7[1], 0, 1, 1)
        + struct.pack("<2I", 28, 44)
        + struct.pack("<ffII", 100.0, 0.0, 1, 1)
        + struct.pack("<7fIfI", *SKYBOX_BOUNDS_BOX, SKYBOX_BOUNDS_RAD, 13, 1.0, 0)
    )

    # Assemble onto exact stk_prov_main prefix so P.unit_safe is 100% preserved
    out = bytearray(stk_prov_main)
    if struct.unpack_from("<Q", out, 8)[0] != 0 or struct.unpack_from("<Q", out, 16)[0] != 0 or struct.unpack_from("<Q", out, 32)[0] != 0:
        raise ValueError("Expected zero external bones/gg/sm on stk_prov_main")

    def _append_section(field_off: int, blob: bytes) -> None:
        out.extend(bytes(-len(out) % 16))
        struct.pack_into("<I", out, field_off, len(out))
        out.extend(blob)

    _append_section(48, _pack_pointer_table([lod_rec]))
    _append_section(92, _pack_pointer_table([bytes(lay0_tmpl), bytes(lay1_tmpl)]))
    _append_section(100, _pack_mesh_info_table([bytes(mesh0_rec), mesh1_rec], mnames_v7))

    merged_mm = dict(VC.material_map(stk_prov_main))
    merged_mm[0xE9871763] = M_COLLISION
    for tk, st in zip(thin_keys, used_styles, strict=True):
        merged_mm[tk] = mat_ids_by_style[st]
    mm_keys = list(merged_mm.keys())
    mm_blob = (
        struct.pack("<I", len(mm_keys))
        + struct.pack(f"<{len(mm_keys)}I", *mm_keys)
        + struct.pack(f"<{len(mm_keys)}Q", *(merged_mm[k] for k in mm_keys))
    )
    _append_section(112, mm_blob)

    unit_bytes = bytes(out)
    gpu_bytes = bytes(gpu)

    # Hard verification invariants
    if not P.unit_safe((unit_bytes, b"", gpu_bytes), stk_prov_main):
        raise RuntimeError(f"{unit_label}: failed empire_port.unit_safe")
    lods = VC.lod_descriptors(unit_bytes)
    if lods != [[1]]:
        raise RuntimeError(f"{unit_label}: unexpected lod_descriptors {lods}")

    geom_info.update({
        "unitBytes": len(unit_bytes),
        "gpuBytes": len(gpu_bytes),
        "unitSha256": hashlib.sha256(unit_bytes).hexdigest(),
        "gpuSha256": hashlib.sha256(gpu_bytes).hexdigest(),
        "unitSafe": True,
        "lodDescriptors": lods,
        "cullRadiusM": SKYBOX_BOUNDS_RAD,
        "uniqueSurfaceUVs": len(uv_set),
        "texturedHull": textured_hull,
    })
    return unit_bytes, gpu_bytes, geom_info


def build_all_skybox_assets(
    stk_prov_main: bytes,
    v7_prov_main: bytes,
    v7_prov_gpu: bytes,
    template_emis_mat: bytes,
    template_1x1_tex_main: bytes,
    native_index: dict[str, Any],
    existing_keys: set[tuple[int, int]],
    *,
    template_hull_material: bytes | None = None,
    textured_hull: bool = False,
    hull_texture_categories: dict[int, int] | None = None,
) -> tuple[dict[tuple[int, int], P.Generated], set[tuple[int, int]], dict[str, Any]]:
    """Build all 5 procedural Star Wars skybox UNITs + private MATERIALs + private TEXTUREs."""
    mat_ids, surf_resources, retained_native_deps = build_private_materials_and_textures(
        template_emis_mat, template_1x1_tex_main, native_index, existing_keys, template_hull_material, hull_texture_categories
    )
    resources = dict(surf_resources)
    unit_reports: dict[str, Any] = {}

    specs = [
        ("acclamator", ACCLAMATOR_UID, make_acclamator_mesh()),
        ("lucrehulk", LUCREHULK_UID, make_lucrehulk_mesh()),
        ("bolt_blue", BOLT_BLUE_UID, make_bolt_mesh("vfx_bolt_blue")),
        ("bolt_red", BOLT_RED_UID, make_bolt_mesh("vfx_bolt_red")),
        ("hull_flash", HULL_FLASH_UID, make_hull_flash_mesh()),
    ]
    for label, uid, mesh in specs:
        if f"{uid:016x}.{UNIT_T:016x}" in native_index or (uid, UNIT_T) in existing_keys:
            raise ValueError(f"Private skybox UNIT collision for {label}: 0x{uid:016x}")
        um, ug, rep = compile_skybox_unit(
            stk_prov_main, v7_prov_main, v7_prov_gpu, mesh, mat_ids, label, textured_hull
        )
        resources[(uid, UNIT_T)] = P.Generated((um, b"", ug))
        rep["idHex"] = f"0x{uid:016x}"
        rep["murmurPath"] = SKYBOX_UNIT_NAMES[label][0]
        unit_reports[label] = rep

    return resources, retained_native_deps, {
        "units": unit_reports,
        "materialCount": len(mat_ids),
        "resourceCount": len(resources),
    }


def build_gcw_materials_and_textures(
    vista_template_mat: bytes,
    emis_template_mat: bytes,
    native_index: dict[str, Any],
    existing_keys: set[tuple[int, int]],
    *,
    tex_categories: dict[int, int] | None = None,
    panel_size: int = 64,
) -> tuple[dict[str, int], dict[tuple[int, int], P.Generated], set[tuple[int, int]]]:
    """Build pure-native DX12 0x0120 VISTA_SHADER + 208B emissive materials for Empire GCW skyboxes."""
    if (
        len(vista_template_mat) != 512
        or struct.unpack_from("<I", vista_template_mat, 0)[0] != 0x120
        or struct.unpack_from("<Q", vista_template_mat, 24)[0] != NATIVE_VISTA_SHADER_MAT
        or struct.unpack_from("<I", vista_template_mat, 64)[0] != 4
    ):
        raise ValueError("Expected 512B 0x0120 native VISTA_TEMPLATE material")
    if (
        len(emis_template_mat) != 208
        or struct.unpack_from("<I", emis_template_mat, 0)[0] != 0x120
        or struct.unpack_from("<Q", emis_template_mat, 24)[0] != NATIVE_EMIS_ROOT_MAT
        or struct.unpack_from("<I", emis_template_mat, 64)[0] != 0
    ):
        raise ValueError("Expected 208B 0x0120 zero-sampler DX12 emissive child material")

    slot_offsets = {
        struct.unpack_from("<I", vista_template_mat, 136 + 4 * i)[0]: 136 + 16 + 8 * i
        for i in range(4)
    }
    required_slots = {0x848BA63B, 0x1D57DCF3, 0xCA6F2CF1, 0xCBDE381B}
    if set(slot_offsets) != required_slots:
        raise ValueError("Unexpected VISTA_TEMPLATE sampler slots")

    cats = tex_categories or {
        0x848BA63B: 0xF65CB0E8,
        0x1D57DCF3: 0x0172E796,
        0xCA6F2CF1: 0xFCE7DA44,
    }
    # Resolve temporary_emissive_remap_range offset in 512B 0x0120 VISTA_TEMPLATE (offset 496)
    params = dict(struct.unpack_from("<II", vista_template_mat, 192 + i * 20) for i in range(13))
    start = struct.unpack_from("<I", vista_template_mat, 8)[0] + struct.unpack_from("<I", vista_template_mat, 12)[0] - struct.unpack_from("<I", vista_template_mat, 120)[0]
    remap_hash = (murmur64a("temporary_emissive_remap_range") >> 32) & 0xFFFFFFFF
    if start != 444 or remap_hash not in params:
        raise ValueError("Unexpected VISTA_TEMPLATE parameter table")
    gain_offset = start + params[remap_hash]

    resources: dict[tuple[int, int], P.Generated] = {}
    mat_ids: dict[str, int] = {}
    retained_native_deps: set[tuple[int, int]] = {
        (NATIVE_VISTA_SHADER_MAT, MAT_T),
        (NATIVE_VISTA_MASK_TEX, TEX_T),
        (NATIVE_EMIS_ROOT_MAT, MAT_T),
        (M_COLLISION, MAT_T),
    }

    def _check_private(rid: int, rkind: int, label: str) -> None:
        if (
            (rid, rkind) in native_index
            or f"{rid:016x}.{rkind:016x}" in native_index
            or (rid, rkind) in existing_keys
            or (rid, rkind) in resources
        ):
            raise ValueError(f"Private GCW skybox collision for {label}: 0x{rid:016x}")

    for style_name, spec in sorted(GCW_MATERIAL_STYLES.items()):
        mid = murmur64a(f"clonedivers/skybox/gcw/v1/mat/{style_name}")
        _check_private(mid, MAT_T, style_name)
        if spec["kind"] == "emissive":
            gain = float(spec["gain"])
            r, g, b = spec["tint"]
            payload = emis_template_mat[:-16] + struct.pack("<4f", gain, float(r), float(g), float(b))
            resources[(mid, MAT_T)] = P.Generated((payload, b"", b""))
            mat_ids[style_name] = mid
            continue

        albedo_tid = murmur64a(f"clonedivers/skybox/gcw/v1/tex/{style_name}/base_metal")
        normal_tid = murmur64a(f"clonedivers/skybox/gcw/v1/tex/{style_name}/xy_ao_rough")
        emis_tid = murmur64a(f"clonedivers/skybox/gcw/v1/tex/{style_name}/emissive")
        for tid, tlabel in ((albedo_tid, f"{style_name}_base"), (normal_tid, f"{style_name}_norm"), (emis_tid, f"{style_name}_emis")):
            _check_private(tid, TEX_T, tlabel)

        base_px, base_mips = mip_chain(panel_rgba(spec["rgba8"], float(spec["metallic"]), panel_size), panel_size, panel_size)
        resources[(albedo_tid, TEX_T)] = P.Generated((rgba_main(cats[0x848BA63B], panel_size, panel_size, base_mips), b"", base_px))

        rough_byte = max(0, min(255, round(float(spec["roughness"]) * 255.0)))
        ao_byte = max(0, min(255, int(spec["ao"])))
        resources[(normal_tid, TEX_T)] = P.Generated((
            rgba_main(cats[0x1D57DCF3], 1, 1, 1),
            b"",
            struct.pack("<4B", 128, 128, ao_byte, rough_byte),
        ))
        fr, fg, fb = spec["fill_rgb"]
        resources[(emis_tid, TEX_T)] = P.Generated((
            rgba_main(cats[0xCA6F2CF1], 1, 1, 1),
            b"",
            struct.pack("<4B", int(fr), int(fg), int(fb), 255),
        ))

        child = bytearray(vista_template_mat)
        for slot, tid in (
            (0x848BA63B, albedo_tid),
            (0x1D57DCF3, normal_tid),
            (0xCA6F2CF1, emis_tid),
            (0xCBDE381B, NATIVE_VISTA_MASK_TEX),
        ):
            struct.pack_into("<Q", child, slot_offsets[slot], tid)
        struct.pack_into("<f", child, gain_offset, float(spec["gain"]))
        resources[(mid, MAT_T)] = P.Generated((bytes(child), b"", b""))
        mat_ids[style_name] = mid

    return mat_ids, resources, retained_native_deps


def compile_native_skybox_unit(
    stk_prov_main: bytes,
    stk_prov_gpu: bytes,
    mesh: SkyboxMesh,
    mat_ids_by_style: dict[str, int],
    unit_label: str,
) -> tuple[bytes, bytes, dict[str, Any]]:
    """Compile a procedural SkyboxMesh directly onto pure native 25480438 `0x0f3f333c23700d53`."""
    geom_info = validate_skybox_mesh(mesh, unit_label)

    stk_lps = VC.pointers(stk_prov_main, 92)
    stk_mps = VC.pointers(stk_prov_main, 100)
    if len(stk_lps) != 2 or len(stk_mps) != 2:
        raise ValueError("Unexpected native 0f3f333c23700d53 layout/mesh count")

    lay0_tmpl = bytearray(stk_prov_main[stk_lps[0] : stk_lps[0] + 448])
    lay1_tmpl = bytearray(stk_prov_main[stk_lps[1] : stk_lps[1] + 448])
    vc0, st0 = struct.unpack_from("<II", lay0_tmpl, 352)
    ic0, _ = struct.unpack_from("<II", lay0_tmpl, 392)
    vo0, vb0, io0, ib0 = struct.unpack_from("<4I", lay0_tmpl, 416)
    if (vc0, st0, ic0, vb0, ib0) != (24, 20, 36, 24 * 20, 36 * 2):
        raise ValueError("Unexpected native 0f3f333c23700d53 layout[0] helper geometry")
    if vo0 + vb0 > len(stk_prov_gpu) or io0 + ib0 > len(stk_prov_gpu):
        raise ValueError("Native layout[0] VB/IB slice exceeds stk_prov_gpu length")

    ac1 = struct.unpack_from("<I", lay1_tmpl, 328)[0]
    attrs1 = tuple(struct.unpack_from("<3I", lay1_tmpl, 8 + 20 * j) for j in range(ac1))
    if attrs1 != ((0, 2, 0), (1, 30, 0), (4, 33, 0), (4, 33, 1), (4, 33, 2)):
        raise ValueError(f"Unexpected native layout[1] attributes: {attrs1}")

    used_styles = sorted({f["material"] for f in mesh.faces})
    for st in used_styles:
        if st not in mat_ids_by_style:
            raise ValueError(f"{unit_label}: unknown material style {st}")

    indices: list[int] = []
    groups: list[tuple[int, int, int, int, int, int]] = []
    thin_keys: list[int] = []
    vc1 = len(mesh.positions)
    for gi, st in enumerate(used_styles):
        tk = (murmur64a(f"m_gcw_sky_{unit_label}_{st}") >> 32) & 0xFFFFFFFF
        if tk in thin_keys or tk == 0xE9871763:
            raise ValueError(f"{unit_label}: duplicate 32-bit material thin key 0x{tk:08x}")
        thin_keys.append(tk)
        start_idx = len(indices)
        for face in mesh.faces:
            if face["material"] == st:
                indices.extend(face["indices"])
        cnt_idx = len(indices) - start_idx
        if cnt_idx <= 0 or cnt_idx % 3 != 0:
            raise ValueError(f"{unit_label}: invalid group index count {cnt_idx} for {st}")
        groups.append((gi, 0, vc1, start_idx, cnt_idx, 0))

    components = {idx: face["component"] for face in mesh.faces for idx in face["indices"]}
    vertices = []
    uv_set = set()
    for i, (p, n) in enumerate(zip(mesh.positions, mesh.normals, strict=True)):
        uv = surface_uv(p, n, components[i])
        uv_set.add(uv)
        # 28-byte native unskinned vertex: float3 pos (12) + oct10_10 normal (4) + 3x f16x2 UV (12)
        vertices.append(struct.pack("<3fI6e", *p, packed_oct_normal(n), *uv, *uv, *uv))
    vbytes1 = b"".join(vertices)
    ibytes1 = struct.pack(f"<{len(indices)}H", *indices)

    gpu = bytearray()
    gpu.extend(stk_prov_gpu[vo0 : vo0 + vb0])
    gpu.extend(bytes(-len(gpu) % 64))
    new_io0 = len(gpu)
    gpu.extend(stk_prov_gpu[io0 : io0 + ib0])
    for off, val in ((416, 0), (420, vb0), (424, new_io0), (428, ib0)):
        struct.pack_into("<I", lay0_tmpl, off, val)

    gpu.extend(bytes(-len(gpu) % 64))
    new_vo1 = len(gpu)
    gpu.extend(vbytes1)
    gpu.extend(bytes(-len(gpu) % 64))
    new_io1 = len(gpu)
    gpu.extend(ibytes1)
    for off, val in (
        (352, vc1),
        (356, 28),
        (392, len(indices)),
        (396, 0),
        (416, new_vo1),
        (420, len(vbytes1)),
        (424, new_io1),
        (428, len(ibytes1)),
    ):
        struct.pack_into("<I", lay1_tmpl, off, val)

    at100_stk = struct.unpack_from("<I", stk_prov_main, 100)[0]
    mnames_stk = list(struct.unpack_from("<2I", stk_prov_main, at100_stk + 4 + 4 * 2))

    mh0_len = 128 + 4 + 24
    mesh0_rec = bytearray(stk_prov_main[stk_mps[0] : stk_mps[0] + mh0_len])
    struct.pack_into("<7f", mesh0_rec, 8, *SKYBOX_BOUNDS_BOX, SKYBOX_BOUNDS_RAD)

    mesh1_hdr = bytearray(stk_prov_main[stk_mps[1] : stk_mps[1] + 128])
    struct.pack_into("<7f", mesh1_hdr, 8, *SKYBOX_BOUNDS_BOX, SKYBOX_BOUNDS_RAD)
    struct.pack_into("<I", mesh1_hdr, 36, 137)
    struct.pack_into("<2I", mesh1_hdr, 104, len(thin_keys), 128)
    struct.pack_into("<2I", mesh1_hdr, 120, len(groups), 128 + 4 * len(thin_keys))
    mesh1_rec = (
        bytes(mesh1_hdr)
        + struct.pack(f"<{len(thin_keys)}I", *thin_keys)
        + b"".join(struct.pack("<6I", *g) for g in groups)
    )

    lod_rec = (
        struct.pack("<5I", 0x181, mnames_stk[1], 0, 1, 1)
        + struct.pack("<2I", 28, 44)
        + struct.pack("<ffII", 100.0, 0.0, 1, 1)
        + struct.pack("<7fIfI", *SKYBOX_BOUNDS_BOX, SKYBOX_BOUNDS_RAD, 13, 1.0, 0)
    )

    out = bytearray(stk_prov_main)
    if struct.unpack_from("<Q", out, 8)[0] != 0 or struct.unpack_from("<Q", out, 16)[0] != 0 or struct.unpack_from("<Q", out, 32)[0] != 0:
        raise ValueError("Expected zero external bones/gg/sm on stk_prov_main")

    def _append_section(field_off: int, blob: bytes) -> None:
        out.extend(bytes(-len(out) % 16))
        struct.pack_into("<I", out, field_off, len(out))
        out.extend(blob)

    _append_section(48, _pack_pointer_table([lod_rec]))
    _append_section(92, _pack_pointer_table([bytes(lay0_tmpl), bytes(lay1_tmpl)]))
    _append_section(100, _pack_mesh_info_table([bytes(mesh0_rec), mesh1_rec], mnames_stk))

    merged_mm = dict(VC.material_map(stk_prov_main))
    merged_mm[0xE9871763] = M_COLLISION
    for tk, st in zip(thin_keys, used_styles, strict=True):
        merged_mm[tk] = mat_ids_by_style[st]
    mm_keys = list(merged_mm.keys())
    mm_blob = (
        struct.pack("<I", len(mm_keys))
        + struct.pack(f"<{len(mm_keys)}I", *mm_keys)
        + struct.pack(f"<{len(mm_keys)}Q", *(merged_mm[k] for k in mm_keys))
    )
    _append_section(112, mm_blob)

    unit_bytes = bytes(out)
    gpu_bytes = bytes(gpu)
    if not P.unit_safe((unit_bytes, b"", gpu_bytes), stk_prov_main):
        raise RuntimeError(f"{unit_label}: failed empire_port.unit_safe")
    lods = VC.lod_descriptors(unit_bytes)
    if lods != [[1]]:
        raise RuntimeError(f"{unit_label}: unexpected lod_descriptors {lods}")

    geom_info.update({
        "unitBytes": len(unit_bytes),
        "gpuBytes": len(gpu_bytes),
        "unitSha256": hashlib.sha256(unit_bytes).hexdigest(),
        "gpuSha256": hashlib.sha256(gpu_bytes).hexdigest(),
        "unitSafe": True,
        "lodDescriptors": lods,
        "cullRadiusM": SKYBOX_BOUNDS_RAD,
        "uniqueSurfaceUVs": len(uv_set),
    })
    return unit_bytes, gpu_bytes, geom_info


def build_gcw_skybox_assets(
    stk_prov_main: bytes,
    stk_prov_gpu: bytes,
    vista_template_mat: bytes,
    emis_template_mat: bytes,
    native_index: dict[str, Any],
    existing_keys: set[tuple[int, int]],
    *,
    panel_size: int = 64,
) -> tuple[dict[tuple[int, int], P.Generated], set[tuple[int, int]], dict[str, Any]]:
    """Build all 9 Galactic Civil War skybox UNITs + DX12 0x0120 MATERIALs + RGBA8 TEXTUREs."""
    mat_ids, surf_resources, retained_native_deps = build_gcw_materials_and_textures(
        vista_template_mat, emis_template_mat, native_index, existing_keys, panel_size=panel_size
    )
    resources = dict(surf_resources)
    unit_reports: dict[str, Any] = {}

    specs = [
        ("arquitens", ARQUITENS_UID, make_arquitens_mesh()),
        ("mc80", MC80_UID, make_mc80_mesh()),
        ("nebulon", NEBULON_UID, make_nebulon_mesh()),
        ("cr90", CR90_UID, make_cr90_mesh()),
        ("tie_ln", TIE_LN_UID, make_tie_ln_mesh()),
        ("xwing", XWING_UID, make_xwing_mesh()),
        ("bolt_green", BOLT_GREEN_UID, make_bolt_mesh("vfx_bolt_green")),
        ("bolt_red", BOLT_RED_UID, make_bolt_mesh("vfx_bolt_red")),
        ("hull_flash", HULL_FLASH_UID, make_hull_flash_mesh()),
    ]
    for label, uid, mesh in specs:
        if (uid, UNIT_T) in native_index or f"{uid:016x}.{UNIT_T:016x}" in native_index or (uid, UNIT_T) in existing_keys:
            raise ValueError(f"Private GCW skybox UNIT collision for {label}: 0x{uid:016x}")
        um, ug, rep = compile_native_skybox_unit(
            stk_prov_main, stk_prov_gpu, mesh, mat_ids, label
        )
        resources[(uid, UNIT_T)] = P.Generated((um, b"", ug))
        rep["idHex"] = f"0x{uid:016x}"
        rep["murmurPath"] = SKYBOX_UNIT_NAMES[label][0]
        unit_reports[label] = rep

    return resources, retained_native_deps, {
        "units": unit_reports,
        "materialCount": len(mat_ids),
        "resourceCount": len(resources),
    }
