"""Private Empire finishes, using the repository's DDS writer and offline BC codec."""
from __future__ import annotations

from contextlib import contextmanager
from pathlib import Path
import struct
import subprocess

import numpy as np
from PIL import Image, ImageFilter

from r70_assets import Archive, MAT, TEX, P, Parts, V, require
from r70_mesh import Surface, murmur64, thin
from r70_render import dds, raster

SEAL = 0x72414b8032c82277
ORM, NORMAL = 0x756f6fa6, 0xcaed6cd6
CLONE_DIFFUSE = 0xe67ac0c7
BASE_METAL, XY_AO_ROUGH, EMISSIVE, OPACITY = 0x848BA63B, 0x1D57DCF3, 0xCA6F2CF1, 0xCBDE381B
VISTA_SHADER = 0xC6042E3403385D40
VISTA_TEMPLATE = 0x488165054EC0B8AF  # Native opaque four-map child, build 25480438.
PROFILES = {"full": (None, None), "lighter": (None, 512), "reduced1024": (1024, 128),
            "reduced512": (512, 128), "potato256": (256, 64)}


def tier(parts: tuple, profile: str) -> tuple:
    limit, floor = PROFILES[profile]
    capped = V.cap(parts, limit)
    return dds.stream_chain(capped, floor) if floor else capped


@contextmanager
def codec(dotnet: Path, dll: Path):
    with subprocess.Popen([dotnet, dll], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        try:
            yield proc
        finally:
            if proc.poll() is None:
                proc.communicate(struct.pack("<I", 0))
        require(proc.returncode == 0, "BC encoder stopped")


def opacity_chain(raw: bytes, mask: Image.Image, proc: subprocess.Popen) -> Parts:
    """BC5 stores two independent BC4 blocks. Keep just red, filtering opacity as a scalar."""
    require(mask.mode == "L" and mask.width == mask.height, "Expected square opacity mask")
    chain = bytearray()
    size = mask.width
    count = size.bit_length()
    for level in range(count):
        if level:
            mask = mask.resize((mask.width // 2, mask.height // 2), Image.Resampling.LANCZOS)
        blocks = dds.encode(proc, mask.convert("RGBA"), 83)
        chain.extend(np.frombuffer(blocks, "u1").reshape(-1, 16)[:, :8].tobytes())
    parts = V.resident(raw, size, size, count, 80, bytes(chain))
    V.check(parts)
    return parts


def decode(data: bytes, w: int, h: int, fmt: int) -> Image.Image:
    if fmt == 80:
        return Image.frombytes("L", (w, h), data, "bcn", 4).convert("RGBA")
    return dds.decode(data, w, h, fmt)


def top(parts: tuple) -> Image.Image:
    raw, stream, gpu = parts
    w, h, size = V.levels(raw)[0]
    return decode((stream or gpu)[:size], w, h, V.u(raw, 320))


def vista_gain_offset(raw: bytes) -> int:
    """Resolve the remap through the 0x0120 parameter table, before the trailing padding."""
    require(len(raw) == 512 and V.u(raw, 0) == 0x120 and V.u(raw, 104) == 13
            and V.u(raw, 120) == 56 and struct.unpack_from("<Q", raw, 24)[0] == VISTA_SHADER,
            "Unexpected native VISTA shader layout")
    params = dict(struct.unpack_from("<II", raw, 192 + i * 20) for i in range(13))
    start = V.u(raw, 8) + V.u(raw, 12) - V.u(raw, 120)
    require(start == 444 and len(params) == 13 and params.get(thin("prevent_terrain_deformation")) == 36
            and params.get(thin("temporary_emissive_remap_range")) == 52, "VISTA parameter layout")
    return start + params[thin("temporary_emissive_remap_range")]


def vista_child(template: bytes, maps: dict[int, int], gain: float) -> Parts:
    """Preserve every native parameter and default except emission, replacing all four samplers."""
    require(P.sha(template) == "c14727c06beaff28f62db6e34036e6f199bfa19eb03365cc3aeed6e20bdf2b5f",
            "Unexpected native VISTA template")
    slots = V.textures(template)
    require(maps.keys() == dict(slots).keys() == {BASE_METAL, XY_AO_ROUGH, EMISSIVE, OPACITY},
            "Incomplete VISTA maps")
    child = bytearray(template)
    for i, (slot, _) in enumerate(slots):
        struct.pack_into("<Q", child, 136 + 4 * len(slots) + 8 * i, maps[slot])
    struct.pack_into("<f", child, vista_gain_offset(template), gain)
    return bytes(child), b"", b""


def uid(tag: str) -> int:
    return murmur64(f"empire/25480438/r70/{tag}")


class Finishes:
    def __init__(self, pack: Archive, proc: subprocess.Popen):
        self.pack = pack
        self.proc = proc
        self.created = {}
        self.names = {}
        self.flat = dict(V.textures(pack[SEAL, MAT].parts()[0]))

    def add(self, identity: int, kind: int, parts: tuple, label: str) -> int:
        key = identity, kind
        require(key not in self.pack and key not in self.created, f"Resource collision {label}")
        if kind == TEX:
            V.check(parts)
        self.created[key] = P.Generated(parts)
        self.names[key] = label
        return identity

    def texture(self, tag: str, pixels: np.ndarray, slot: int = V.DIFFUSE, fmt: int = 98) -> int:
        label = f"{tag}/{slot:08x}"
        raw = self.pack[self.flat[slot], TEX].parts()[0]
        image = Image.fromarray(pixels.astype(np.uint8)).convert("RGBA")
        parts = dds.encode_chain(raw, image, fmt, self.proc)
        return self.add(uid(label), TEX, parts, label)

    def material(self, tag: str, changes: dict, source: int = SEAL, other: Archive | None = None) -> int:
        raw, stream, gpu = (other or self.pack)[source, MAT].parts()
        output = bytearray(raw)
        slots = V.textures(raw)
        require(changes.keys() <= dict(slots).keys(), f"Missing template slot {tag}")
        for i, (slot, _) in enumerate(slots):
            if slot in changes:
                struct.pack_into("<Q", output, 136 + 4 * len(slots) + i * 8, changes[slot])
        return self.add(uid(tag), MAT, (bytes(output), stream, gpu), tag)

    def finish(self, tag: str, rgb: tuple, roughness: int, weave: bool = False) -> int:
        """Subtle woven twill for fabric, satin powder coat for hard parts."""
        if (uid(tag), MAT) in self.created:
            return uid(tag)
        y, x = np.indices((128, 128))
        wave = np.sin(np.pi * (x + y) / 4) * np.cos(np.pi * (x - y) / 2)
        grain = np.random.default_rng(uid(tag)).normal(0, 1, x.shape)
        height = wave * 2 + grain * .25 if weave else grain * .09
        diffuse = np.clip(np.array(rgb) + (height + grain * 1.1)[:, :, None], 0, 255)
        pbr = np.stack([x * 0, (roughness + height * 1.5).clip(0, 255), 242 + grain], axis=2)
        dy, dx = np.gradient(height)
        normal = np.stack([128 - 6 * dx, 128 - 6 * dy, x * 0], axis=2)
        return self.material(tag, {
            V.DIFFUSE: self.texture(tag, diffuse),
            NORMAL: self.texture(tag, normal, NORMAL, 83),
            ORM: self.texture(tag, pbr, ORM)})

    def paint(self, tag: str, source: int, color: tuple) -> int:
        """Tint only light armor, retaining black rubber, edge wear and source PBR maps."""
        if (uid(tag), MAT) in self.created:
            return uid(tag)
        tex = dict(V.textures(self.pack[source, MAT].parts()[0]))[V.DIFFUSE]
        data = np.array(top(self.pack[tex, TEX].parts()))
        rgb = data[:, :, :3].astype(np.float32)
        brightness = rgb.mean(axis=2, keepdims=True)
        amount = ((brightness - 46) / 78).clip(0, 1)
        adjusted = (rgb - brightness) * .48 + brightness * np.array(color, np.float32) / 192
        data[:, :, :3] = np.clip(rgb * (1 - amount) + adjusted * amount, 0, 255)
        return self.material(tag, {V.DIFFUSE: self.texture(tag, data)}, source)

    def flight_pack(self, steel: int, orbital: bool) -> int:
        tag = "orbital-tanks" if orbital else "jump-tanks"
        if (uid(tag), MAT) in self.created:
            return uid(tag)
        y, x = (np.indices((512, 512), np.float32) + .5) / 512
        h, d = 1.78 - .72 * y, abs(x - .5) * .56
        signal = (81, 132, 163) if orbital else (199, 118, 43)
        rgb = np.empty((512, 512, 3), dtype=np.float32)
        rgb[:] = (179, 182, 182)
        rgb[(h < 1.24) | (d < .057) | (d > .219)] = (74, 81, 85)
        rgb[(h < 1.197) | ((h > 1.631) & (h < 1.668)) | (abs(d - .059) < .002)] = (29, 33, 38)
        rgb[((d > .14) & (abs(h - 1.554) < .012)) | (h > 1.686)] = signal
        rgb[(d > .136) & (d < .211) & (abs(h - 1.274) < .006)] = signal
        rgb += np.random.default_rng(uid(tag)).normal(0, 2, (512, 512, 1))
        tex = self.texture(tag, rgb)
        return self.material(tag, {V.DIFFUSE: tex}, steel, other=self.created)

    def veteran(self, source: int, *, helmet: bool = False) -> int:
        """Follow existing edge wear on the OT UVs. Keep rubber, lenses and control buttons clean."""
        tag = "veteran-helmet" if helmet else "veteran-plate"
        maps = dict(V.textures(self.pack[source, MAT].parts()[0]))
        base = np.array(top(self.pack[maps[V.DIFFUSE], TEX].parts()))
        spec = top(self.pack[maps[ORM], TEX].parts())
        pbr = np.array(spec.resize((2048, 2048), Image.Resampling.BILINEAR))
        require(base.shape == pbr.shape == (2048, 2048, 4), "Veteran source atlas")
        rng = np.random.default_rng(uid(tag))
        # Build the abrasion mask at three scales. Close scratches break up wider patches of grime.
        dirt = np.zeros(base.shape[:2], np.float32)
        for resolution, strength in ((36, .42), (192, .32), (1024, .26)):
            noise = Image.fromarray(rng.standard_normal((resolution, resolution), dtype=np.float32))
            dirt += strength * np.asarray(noise.resize((2048, 2048), Image.Resampling.BICUBIC))
        for y in range(0, 2048, 128):
            plate = base[y:y + 128, :, :3]
            color = plate.astype(np.float32)
            mean = color.mean(axis=2)
            mask = ((mean - 80) / 75).clip(0, 1) * (np.ptp(color, axis=2) < 35)
            if helmet:
                color *= 1 - .23 * mask[:, :, None]
            grain = dirt[y:y + 128]
            wear = (grain * .45 + .21 + (.97 - mean / (255 if helmet else 192)) * .7).clip(0, 1)
            chips = ((grain - .83) * 4).clip(0, 1)
            stain = ((wear * .39 + chips * .52) * mask)[:, :, None]
            plate[:] = color * (1 - stain) + np.array([81, 63, 45]) * stain
            rough = pbr[y:y + 128, :, 1]
            rough[:] = np.maximum(rough, (wear * 145 + 72) * mask)
        finish = Image.fromarray(pbr).resize(spec.size, Image.Resampling.BOX)
        return self.material(tag, {V.DIFFUSE: self.texture(tag, base),
                                   ORM: self.texture(tag, np.asarray(finish), ORM)}, source)

    def banded(self, shell: Surface, tag: str, base: tuple | None, stripe: tuple,
               twin: bool | tuple[float, float]) -> int:
        """Paint in bind space across UV seams. Leave the untinted sleeve's original wear intact."""
        if (uid(tag), MAT) in self.created:
            return uid(tag)
        src = dict(V.textures(self.pack[shell.material, MAT].parts()[0]))[V.DIFFUSE]
        image = top(self.pack[src, TEX].parts()).resize((1024, 1024), Image.Resampling.LANCZOS)
        data = np.array(image)
        uv = np.column_stack([shell.uv[:, 0] * 1024 - .5, shell.xyz[:, 2]])
        mask, faces, weights = raster(uv, shell.faces, 1024, 1024)
        x, _, z = np.einsum("ij,ijk->ik", weights, shell.xyz[shell.faces[faces]]).T
        if base:
            rgb = data[:, :, :3].astype(np.float32)
            strength = np.clip((rgb.mean(axis=2, keepdims=True) - 45) / 145, 0, 1)
            data[:, :, :3] = rgb * (1 - strength) + strength * base
            if isinstance(twin, tuple):
                # Measure from the free edge of each bell along the upper arm.
                # Left and right use different UV islands in the source atlas.
                along = .87 * abs(x) - .49 * z
                fraction = (along.max() - along) / np.ptp(along)
                band = (fraction >= twin[0]) & (fraction <= twin[1])
            else:
                band = abs(abs(x) - .016) < .006 if twin else abs(x) < .014
                band &= z > 1.797
        else:
            require(len(shell.faces) == 426 and x.max() < 0, "Expected left shoulder")
            along = .87 * x + .49 * z
            band = abs(abs(along - .481) - .017) < .008 if twin else along < .515
        require(band.sum() > 300, "Missing armor stripe")
        # A one-pixel bleed protects the border of each island in the mip chain.
        matte = np.zeros((1024, 1024), "uint8")
        matte.flat[mask] = band
        ink = np.asarray(Image.fromarray(matte).filter(ImageFilter.MaxFilter(3))) > 0
        data[ink, :3] = stripe
        return self.material(tag, {V.DIFFUSE: self.texture(tag, data)}, shell.material)

    def scout_suit(self, source: int) -> int:
        """Separate dark flight fabric from the light plates without bleaching the weathering."""
        tex = dict(V.textures(self.pack[source, MAT].parts()[0]))[V.DIFFUSE]
        data = np.array(top(self.pack[tex, TEX].parts()))
        for row in range(0, len(data), 256):
            region = data[row:row + 256, :, :3]
            lum = region.mean(axis=-1, keepdims=True)
            scale = np.interp(lum, [0, 45, 80, 110, 157, 225, 255], [.83, .59, .47, .64, 1.04, 1, 1])
            region[:] = np.clip(region * scale, 0, 255)
        return self.material("scout-suit", {V.DIFFUSE: self.texture("scout-suit", data)}, source)

    def shadow(self, source: int, plate: int) -> int:
        """Restore the armor/suit contrast beneath the Paragon insignia."""
        def albedo(mat):
            tex = dict(V.textures(self.pack[mat, MAT].parts()[0]))[V.DIFFUSE]
            return np.array(top(self.pack[tex, TEX].parts()))

        badge, shell = albedo(source), albedo(plate)
        require(shell.shape == badge.shape == (2048, 2048, 4), "Black armor atlas")
        for y in range(0, len(shell), 128):
            src = badge[y:y + 128, :, :3]
            region = shell[y:y + 128, :, :3]
            intensity = region.mean(2, keepdims=True)
            pigment = np.array([.217, .246, .264]) * intensity + 8
            preserve = np.clip((src.mean(2, keepdims=True) - 34) / 35, 0, 1)
            region[:] = pigment * (1 - preserve) + src * preserve
        return self.material("paragon", {V.DIFFUSE: self.texture("paragon", shell)}, plate)

    def optic(self, source: int) -> int:
        """Tint the lens island on the Death Trooper albedo."""
        tag = "zealot-optics"
        tex = dict(V.textures(self.pack[source, MAT].parts()[0]))[V.DIFFUSE]
        data = np.array(top(self.pack[tex, TEX].parts()))
        require(data.shape[:2] == (2048, 2048), "Unexpected helmet atlas")
        section = data[214:318, 1098:1640, :3]
        rgb = section.astype(np.float32)
        mask = (rgb[:, :, 1] - rgb[:, :, 0] > 5) & (rgb.max(2) < 72)
        color = np.array([111, 14, 12])
        require(mask.sum() > 12000, "Missing optical mask")
        h, w = section.shape[:2]
        y, x = np.indices((h, w))
        highlight = np.exp(-((x / w - .34 + y / h * .12) / .14) ** 2)
        shade = (1.1 - y / h * .47 + highlight * .22) * (rgb.mean(2) / 35).clip(.3, 1.3)
        section[mask] = (shade[mask, None] * color).clip(0, 255)
        return self.material(tag, {V.DIFFUSE: self.texture(tag, data)}, source)

    def phase_two(self, clones: Archive, source: int, variant: str) -> int:
        """Bring the Phase II family over privately, sharing its unmodified packed maps."""
        require(variant in ("501st", "purge", "elite"), "Phase II livery")
        tag = "phase2-" + variant
        changes = {}
        for slot, key in V.textures(clones[source, MAT].parts()[0]):
            if (key, TEX) not in clones:
                continue
            parts = clones[key, TEX].parts()
            if (key, TEX) in self.pack and self.pack[key, TEX].parts() == parts:
                continue
            if slot == CLONE_DIFFUSE and variant != "501st":
                pixels = np.array(top(parts))
                rgb = pixels[:, :, :3].astype(np.float32)
                blue = ((rgb[:, :, 2] - rgb[:, :, 0] - 6) / 30).clip(0, 1)
                brightness = np.max(rgb, axis=2, keepdims=True)
                marking = brightness * ([.97, .12, .14] if variant == "purge" else [.42, .45, .43])
                shell = (rgb * .19 + [7, 8, 10]).clip(0, 255)
                pixels[:, :, :3] = shell * (1 - blue[:, :, None]) + marking * blue[:, :, None]
                changes[slot] = self.texture(tag, pixels)
            else:
                label = f"phase2/{key:016x}"
                ident = uid(label)
                if (ident, TEX) not in self.created:
                    self.add(ident, TEX, parts, label)
                changes[slot] = ident
        return self.material(tag, changes, source, clones)
