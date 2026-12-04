#!/usr/bin/env python3
"""Authored tiled hull paint and real surface UVs; no self-emitting armor."""
from __future__ import annotations

import math
import struct


def rgba_main(category: int, width: int, height: int, mips: int) -> bytes:
    """Exact unstreamed RGBA8 envelope from engine SDK TextureImage.Main()."""
    data = bytearray(340)
    struct.pack_into('<I', data, 0, category)
    struct.pack_into('<I', data, 8, 0xFFFFFFFF)
    data[192:196] = b'DDS '
    for offset, value in ((0, 124), (4, 0x21007 if mips > 1 else 0x1007),
                          (8, height), (12, width), (16, width * 4), (24, mips),
                          (72, 32), (76, 4), (80, 0x30315844),
                          (104, 0x401008 if mips > 1 else 0x1000),
                          (124, 28), (128, 3), (136, 1)):
        struct.pack_into('<I', data, 196 + offset, value)
    return bytes(data)


def panel_rgba(base: tuple[int, ...], metallic: float, size: int = 256) -> bytes:
    """Painted metal panels, recessed seams, fasteners, scratches and mottled wear."""
    pixels = bytearray()
    for y in range(size):
        for x in range(size):
            px, py = x % 64, y % 128
            panel = ((x // 64) * 19 + (y // 128) * 37) % 11
            factor = 0.78 + panel * 0.018
            if px < 2 or py < 2:
                factor *= 0.28
            elif px == 3 or py == 3:
                factor *= 1.10
            # Broad low-contrast uneven paint; never glowing or high-frequency checkerboard.
            factor *= 0.98 + 0.025 * math.sin(x * 0.09 + y * 0.03)
            if px in (7, 56) and py % 32 in (7, 8):
                factor *= 0.45
            if 17 <= px <= 44 and py in (44, 45):
                factor *= 0.75
            if (x * 31 + y * 43) % 401 == 0:
                factor *= 0.70
            pixels.extend((*[max(0, min(255, round(v * factor))) for v in base[:3]],
                           round(max(0.0, min(1.0, metallic)) * 255)))
    return bytes(pixels)


def mip_chain(pixels: bytes, width: int, height: int) -> tuple[bytes, int]:
    if len(pixels) != width * height * 4:
        raise ValueError('RGBA base dimensions differ')
    output = bytearray(pixels)
    levels = 1
    while width > 1 or height > 1:
        nw, nh = max(1, width // 2), max(1, height // 2)
        reduced = bytearray()
        for y in range(nh):
            for x in range(nw):
                offsets = [((min(height - 1, y * 2 + dy) * width + min(width - 1, x * 2 + dx)) * 4)
                           for dy in range(2) for dx in range(2)]
                reduced.extend(round(sum(pixels[o + channel] for o in offsets) / 4) for channel in range(4))
        pixels, width, height = bytes(reduced), nw, nh
        output.extend(pixels)
        levels += 1
    return bytes(output), levels


def surface_uv(position: tuple[float, ...], normal: tuple[float, ...], component: str) -> tuple[float, float]:
    x, y, z = position
    if component.startswith(('outer_ring_', 'ring_armor_', 'ring_deck_', 'inner_hangar_')):
        return math.atan2(x, y) * 335.0 / 48.0, (math.hypot(x, y) - 252.0 + z) / 48.0
    if component == 'central_core_sphere':
        return math.atan2(x, y + 15.0) * 130.0 / 32.0, math.asin(max(-1., min(1., z / 130.0))) * 130.0 / 32.0
    axis = max(range(3), key=lambda i: abs(normal[i]))
    a, b = ((y, z), (x, z), (x, y))[axis]
    return a / 48.0, b / 48.0
