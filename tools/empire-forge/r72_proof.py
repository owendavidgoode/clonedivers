"""Render the shipped r72 DDS chains and UNIT draws offline, with reproducible measurements."""
from __future__ import annotations

from dataclasses import dataclass
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy.ndimage import distance_transform_cdt

import r70_assets as A
import r70_build as build
import r70_finish as F
import r70_fleet as fleet
import r70_mesh as M
import r70_render as render
import r70_roster as roster
from r70_shape import islands
import r72_bridge as bridge
import r72_officer as officer
from r70_assets import MAT, TEX, UNIT, P, V, require

PROOFS = A.STAGE / "proofs"
LUMA = np.array([.2126, .7152, .0722])
INK, MUTED, ACCENT = (236, 242, 251), (150, 172, 192), (107, 218, 240)
BACKGROUND = (12, 19, 28)
OCCLUDED = (167, 100, 46)
TABLE_PROBE = (274, 780)  # Atlas texel whose centre was behind both sides of the LOD 2 housing.
DEPTH_EPSILON = 1e-7  # Metres, to ignore numerical noise from the panel's own triangles.


def linear(value):
    x = np.asarray(value, dtype=np.float32) / 255
    return np.where(x <= .04045, x / 12.92, ((x + .055) / 1.055) ** 2.4)


def srgb(x):
    x = np.clip(x, 0, 1)
    return np.rint(255 * np.where(x <= .0031308, 12.92 * x, 1.055 * x ** (1/2.4) - .055)).astype("uint8")


def projection(surface, size, yaw, pitch):
    """Orthographic underside view. Keep an exact barycentric map to the exported UV0."""
    y, p = np.deg2rad([yaw, pitch])
    eye = np.array([np.sin(y) * np.cos(p), np.cos(y) * np.cos(p), np.sin(p)])
    side = np.array([-np.cos(y), np.sin(y), 0])
    points = surface.xyz @ np.column_stack([side, -np.cross(eye, side), eye])
    xy = points[:, :2]
    xy -= (xy.min(0) + xy.max(0)) / 2
    xy *= .90 * min(size / np.ptp(xy, axis=0))
    xy += np.asarray(size) / 2
    keep, ids, bary = render.raster(points, surface.faces, *size)
    tri = surface.faces[ids]
    uv = np.einsum("ij,ijk->ik", bary, surface.uv[tri, 0])
    normals = M.normalize(np.einsum("ij,ijk->ik", bary, surface.normal[tri]))
    return keep, ids, uv, normals


def sample(image, uv):
    """Bilinear texel-center sampling without the engine's postprocessing or fog."""
    pixels = np.asarray(image)
    xy = (uv % 1) * image.size - .5
    ix = np.floor(xy).astype(int)
    x, y = ix.T
    a, b = (xy - ix).T[:, :, None]
    row0 = pixels[y, x] * (1-a) + pixels[y, (x+1) % image.width] * a
    row1 = pixels[(y+1) % image.height, x] * (1-a) + pixels[(y+1) % image.height, (x+1) % image.width] * a
    return (row0 * (1-b) + row1 * b).astype(np.float32)


def vista(archive: dict, size=(800, 500), lod=6):
    hull = fleet.surface(archive[fleet.VISTA, UNIT].parts(), lod, strict=True)
    require(hull.material == fleet.ISD_VISTA_HULL, "VISTA draw uses the wrong hull")
    mat = archive[hull.material, MAT].parts()[0]
    slots = dict(V.textures(mat))
    require(slots == fleet.VISTA_MAPS | {F.OPACITY: fleet.VISTA_MASK}
            and struct.unpack_from("<Q", mat, 24)[0] == fleet.VISTA_SHADER, "VISTA packed shader")
    gain, = struct.unpack_from("<f", mat, F.vista_gain_offset(mat))
    require(abs(gain - fleet.VISTA_GAIN) < 1e-7, "Unexpected emission remap")
    keep, ids, uv, normals = projection(hull, size, -113, -54)
    base, packed, light = [sample(F.top(archive[slots[slot], TEX].parts()), uv)
                           for slot in (F.BASE_METAL, F.XY_AO_ROUGH, F.EMISSIVE)]
    metal = base[:, 3] / 255
    ao, rough = packed[:, 2:].T / 255
    require(metal.max() <= .08 and rough.min() > .5 and ao.min() > .65, "Vista PBR range")
    # Reconstruct the tangent frame from the actual mesh, preserving XY relief in daylight.
    corners = hull.faces
    e1, e2 = (hull.xyz[corners[:, k]] - hull.xyz[corners[:, 0]] for k in (1, 2))
    d1, d2 = (hull.uv[corners[:, k], 0] - hull.uv[corners[:, 0], 0] for k in (1, 2))
    sign = np.sign(d1[:, :1] * d2[:, 1:] - d1[:, 1:] * d2[:, :1])
    tangent = M.normalize((e1*d2[:, 1:] - e2*d1[:, 1:]) * sign)[ids]
    bitangent = M.normalize((e2*d1[:, :1] - e1*d2[:, :1]) * sign)[ids]
    xy = packed[:, :2] / 127.5 - 1
    z = np.sqrt(np.maximum(0, 1 - (xy**2).sum(1)))
    normal = M.normalize(normals*z[:, None] + tangent*xy[:, :1] + bitangent*xy[:, 1:])
    sun = np.maximum(0, normal @ M.normalize(np.array([-.55, .43, -.92])))
    # Linear additive fill from the DXBC program embedded in the DX12 root. The
    # five-code-value black point is a stress case, not a measured frame average.
    floor = linear(light[:, :3]) * gain
    night = srgb(linear(5) + floor)
    diffuse = (.31 * ao + .76 * sun) * (1 - metal)
    day = srgb(linear(base[:, :3]) * diffuse[:, None] + floor)
    dark_luma = night @ LUMA
    stats = dict(pixels=len(uv), hull=f"{hull.material:016x}", remap=gain,
                 maxMetallic=float(metal.max()), minAO=float(ao.min()),
                 minRoughness=float(rough.min()), nightP10_50_90=np.percentile(dark_luma, [10, 50, 90]).tolist(),
                 dayP10_50_90=np.percentile(day @ LUMA, [10, 50, 90]).tolist(),
                 daylightMax=int(day.max()), clipped=int(np.any(day == 255, axis=1).sum()))
    return stats, keep, night, day


def sky(size, day=False):
    """Deterministic green cloud field for the matched lighting comparison."""
    w, h = size
    rng = np.random.default_rng(72)
    y, x = np.indices((h, w), dtype=np.float32)
    intensity = .44 + .35*y/h - .23*x/w
    for level, weight in ((5, .09), (10, .075), (22, .04), (64, .022), (110, .009)):
        noise = Image.fromarray(rng.standard_normal((level, 2*level), dtype=np.float32))
        intensity += weight * np.asarray(noise.resize(size, Image.Resampling.BICUBIC))
    lo, hi = ((83, 135, 171), (214, 232, 239)) if day else ((11, 23, 17), (106, 156, 86))
    return np.clip(lo + intensity[:, :, None] * (np.array(hi) - lo), 0, 255).astype("uint8")


def sky_view(size, keep, rgb, day=False):
    canvas = sky(size, day)
    canvas.reshape(-1, 3)[keep] = rgb
    return Image.fromarray(canvas)


def bc4_reference(mask: Image.Image) -> np.ndarray:
    """Predict every decoded scalar from the source, including partial 4x4 tail blocks."""
    w, h = mask.size
    px = np.pad(np.asarray(mask, np.int32), ((0, -h % 4), (0, -w % 4)), mode="edge")
    blocks = px.reshape(len(px)//4, 4, -1, 4)
    hi, lo = (op(blocks, axis=(1, 3), keepdims=True) for op in (np.max, np.min))
    span = hi - lo
    step = ((hi - blocks)*7 + span//2) // np.maximum(span, 1)
    return ((hi*7 - step*span)//7).reshape(px.shape)[:h, :w]


def bridge_mips(native: A.Native, profiles: dict) -> dict:
    """Compare every decoded bridge mip, including independent masks, against the authored layers."""
    result = {}
    for identity, art in bridge.artwork(native).items():
        key = identity, TEX
        full = profiles["full"][key].parts()
        raw, stream, gpu = full
        normal = identity == bridge.NORMAL
        fmt = {bridge.NORMAL: 83, bridge.ALPHA: 80}.get(identity, 98)
        require(not stream and V.dimensions(raw) == (*art.size, art.width.bit_length(), fmt, 1),
                "Bridge atlas dimensions")
        image, offset = art.convert("RGBA"), 0
        errors = []
        lines = V.levels(raw)
        for level, (w, h, size) in enumerate(lines):
            if level:
                image = F.dds.scale(image, (w, h), normal)
            actual = F.decode(gpu[offset:offset+size], w, h, fmt)
            channels = {80: 1, 83: 2, 98: 4}[fmt]
            error = abs(np.asarray(image, np.int16) - np.asarray(actual))[:, :, :channels]
            errors.append(float(error.mean()))
            require(errors[-1] < 4 and error.max() <= 100, f"Bridge mip changed {identity:016x} {level}")
            if identity == bridge.ALPHA:
                require(np.array_equal(bc4_reference(image.getchannel("R")), np.asarray(actual.getchannel("R"))),
                        f"Deck BC4 coverage drift at mip {level}")
            offset += size
        require(offset == len(gpu), "Unchecked bridge mip")
        tiers = {}
        for profile, archive in profiles.items():
            parts = archive[key].parts()
            meta = V.check(parts)
            require(parts == F.tier(full, profile), f"Unexpected {profile} mip chain {identity:016x}")
            tiers[profile] = dict(width=meta["width"], mips=meta["mips"], dxgi=meta["dxgi"],
                                  sha256=meta["chainSHA256"])
        result[f"{identity:016x}"] = dict(maxMeanError=max(errors), tiers=tiers)
    return result


def text(canvas, xy, message, size=24, color=INK, face="segoeuib", anchor="lt"):
    font = ImageFont.truetype(f"C:/Windows/Fonts/{face}.ttf", size)
    d = ImageDraw.Draw(canvas)
    x0, y0, x1, y1 = d.textbbox(xy, message, font=font, anchor=anchor)
    require(x0 >= 0 and y0 >= 0 and x1 <= canvas.width and y1 <= canvas.height, f"Label bounds {message}")
    d.text(xy, message, color, font=font, anchor=anchor)


def sheet(height, number, title, subtitle):
    page = Image.new("RGB", (1920, height), BACKGROUND)
    d = ImageDraw.Draw(page)
    d.rectangle((46, 35, 51, 145), fill=ACCENT)
    text(page, (74, 34), f"EMPIREDIVERS   /   2026.12.20-r72     •     {number:02d}", 21, ACCENT, "consolab")
    text(page, (74, 68), title, 42)
    text(page, (74, 124), subtitle, 22, MUTED, "segoeui")
    text(page, (1874, 35), "OFFLINE   /   BUILD 25480438", 21, MUTED, "consolab", "rt")
    return page


def register(page, label, img, x, y, w, h):
    text(page, (x, y), label, 23, ACCENT)
    thumb = img.convert("RGB").resize((w, h), Image.Resampling.LANCZOS)
    page.paste(thumb, (x, y+40))


def vista_sheet(profiles):
    baseline = V.archive(A.PREVIOUS / "full" / (build.PACK + "1074"))
    require(F.EMISSIVE not in dict(V.textures(baseline[fleet.ISD_HULL, MAT].parts()[0]))
            and baseline[fleet.VISTA, UNIT].parts()[1:] == profiles["full"][fleet.VISTA, UNIT].parts()[1:],
            "Comparison requires the same r71 surface without a fill map")
    page = sheet(1412, 1, "Star Destroyer under an acid sky",
                 "Same underside geometry and camera. The dark frames use zero ambient light and a #050505 black point. "
                 "All three views are simulations.")
    size = (1696, 1016)
    main, keep, night, day = vista(profiles["full"], size)
    register(page, "r71    /    Unlit hull", sky_view(size, keep, 5), 46, 191, 890, 533)
    register(page, "r72    /    Durasteel with emissive fill", sky_view(size, keep, night), 984, 191, 890, 533)
    register(page, "r72    /    Daylight", sky_view(size, keep, day, True), 46, 812, 816, 489)
    text(page, (924, 813), "Decoded hull samples", 28)
    text(page, (924, 874), "PROFILE           NIGHT P10 / P50 / P90      DAY MAX     CLIPPED", 23, ACCENT, "consolab")
    stats = {}
    for i, (name, archive) in enumerate(profiles.items()):
        record = vista(archive)[0]
        stats[name] = record
        low, median, high = record["nightP10_50_90"]
        require(60 <= median <= 74 and high-low > 15 and not record["clipped"], "Lighting outside bounds")
        text(page, (924, 927+i*49),
             f"{name:16s}   {low:4.1f}   {median:4.1f}   {high:4.1f}         {record['daylightMax']:3d}          0",
             23, INK, "consola")
    for i, line in enumerate([
            "Luma is measured on the hull in sRGB code values. The CIS reference",
            "samples range from 60 to 74 on the illuminated panels. The simulated",
            "daylight pass includes normal detail and occlusion. Exposure and fog",
            "need live qualification. Engine flares and weapon effects are omitted."]):
        text(page, (924, 1192+i*34), line, 23, MUTED, "segoeui")
    text(page, (46, 1363), f"VISTA  {fleet.VISTA:016x}      HULL  {main['hull']}      "
         f"METALLIC  {main['maxMetallic']:.3f}      EMISSIVE REMAP  {main['remap']:.3f}      SCALE  {fleet.VISTA_SCALE:.2f}",
         23, ACCENT, "consolab")
    page.save(PROOFS / "01-vista-lighting.png")
    return stats


def tex(archive, identity):
    return F.top(archive[identity, TEX].parts())


def stencils(archive):
    paint, opacity = tex(archive, bridge.DECK), tex(archive, bridge.ALPHA).getchannel("R")
    image = Image.new("RGB", paint.size, (50, 51, 53))
    image.paste(paint.convert("RGB"), (0, 0), opacity)
    return image


@dataclass
class TableLevel:
    route: list[int]
    meshes: list[int]
    panels: list[M.Surface]
    triangles: np.ndarray


def table_panels(native: A.Native) -> list[TableLevel]:
    """Resolve every draw of each active UNIT level, including housing on the display mesh itself."""
    raw = native.parts((bridge.TABLE_UNIT, UNIT))[0]
    require(struct.unpack_from("<Q", raw, 16)[0] == officer.GROUP[0], "Wrong holotable geometry group")
    group, _, gpu = native.parts(officer.GROUP)
    owners = [struct.unpack_from("<Q", group, 24 + 16*i)[0] for i in range(V.u(group, 8))]
    root = V.u(group, 16 + 16*len(owners) + 4*owners.index(bridge.TABLE_UNIT))
    count = V.u(group, root)
    meshes = A.table(raw, 100)
    names = [V.u(raw, m + 40) for m in meshes]
    bindings = A.bindings(raw)
    layouts = A.table(group, 12)
    draws = {}
    for i in range(count):
        name = V.u(group, root + 4 + 4*i)
        at = root + V.u(group, root + 4 + 4*(count+i))
        mesh = meshes[names.index(name)]
        # Adapt all external draws of this mesh to the inline reader in memory only.
        layout = layouts[V.u(group, at)]
        view = bytearray(raw)
        struct.pack_into("<I", view, 92, len(view))
        struct.pack_into("<I", view, mesh+60, 0)
        view += struct.pack("<II", 1, 8) + group[layout:layout+448]
        offset = len(view)
        start = at + V.u(group, at+44)
        view += group[start:start + 24*V.u(group, at+40)]
        parts = bytes(view), b"", gpu
        draws[name] = []
        for j in range(V.u(group, at+40)):
            draw = start + 24*j
            slot = V.u(group, at + V.u(group, at+28) + 4*V.u(group, draw))
            draws[name].append(M.load_group(parts, mesh, offset + 24*j, bindings[slot]))

    levels = []
    for route in M.VC.lod_descriptors(raw):
        active = [names[i] for i in route]
        surfaces = [s for name in active for s in draws[name]]
        displays = [s for s in surfaces if s.material == bridge.TABLE_MAT]
        if not displays:  # The UNIT also has two levels without panels.
            continue
        display, = displays
        panels = sorted(islands(display), key=lambda s: s.xyz[:, 0].mean())
        require(len(panels) == 5, "Holotable display count")
        if active[-1] == 0x898B9493:
            # The far displays fold two UV islands onto each other at the centre seam.
            halves = []
            for panel in panels:
                uv = panel.uv[panel.faces, 0]
                winding = np.linalg.det(uv[:, 1:] - uv[:, :1])
                require(len(winding) == 4 and (winding > 0).sum() == (winding < 0).sum() == 2,
                        "Expected one mirrored island per display")
                halves.extend([panel.subset(winding < 0), panel.subset(winding > 0)])
            panels = halves
        scene = np.concatenate([s.xyz[s.faces] for s in surfaces]).astype(float)
        levels.append(TableLevel(route, active, panels, scene))
    require([level.meshes for level in levels] == [
        [0xE44CE051, 0x1EFCB1E1], [0x70E79B67, 0x1EFCB1E1],
        [0xAF2DD203, 0x898B9493], [0xAFD02B7D, 0x898B9493]], "Holotable LOD routes")
    return levels


def front_depth(triangles: np.ndarray, width: int, height: int) -> np.ndarray:
    """Nearest surface along +Z at each pixel centre, in metres."""
    points = triangles.reshape(-1, 3)
    faces = np.arange(len(points)).reshape(-1, 3)
    hit, ids, bary = render.raster(points, faces, width, height)
    depth = np.full((height, width), -np.inf)
    depth.flat[hit] = np.einsum("ij,ij->i", bary, triangles[ids, :, 2])
    return depth


def panel_aperture(panel: M.Surface, xyz: np.ndarray, scene: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Project the scene onto each display triangle along the viewing normal (+Z in this frame)."""
    uv = panel.uv[:, 0].astype(float)*1024 - .5
    keep, ids, _ = render.raster(np.column_stack((uv, np.zeros(len(uv)))), panel.faces, 1024, 1024)
    owner = np.full((1024, 1024), -1)
    owner.flat[keep] = ids
    depth = np.zeros(owner.shape)
    for i, face in enumerate(panel.faces):
        # The first two coefficients locate a ray on the panel. The third is
        # signed distance in front of it, even when the panel slopes in depth.
        a, b, c = xyz[face]
        local = (scene - a) @ np.linalg.inv([b-a, c-a, [0., 0., 1.]])
        # Reject triangles wholly behind the panel or beyond any one edge.
        candidates = ((local[:, :, 2].max(1) > DEPTH_EPSILON) & (local[:, :, :2].max(1) >= 0).all(1)
                      & (local[:, :, :2].sum(2).min(1) <= 1))
        if not candidates.any():
            continue
        coords = uv[face]
        x, y = np.ceil(coords.min(0)).astype(int)
        right, bottom = np.floor(coords.max(0)).astype(int) + 1
        projected = local[candidates]
        projected[:, :, :2] = projected[:, :, :2] @ (coords[1:] - coords[0]) + coords[0] - [x, y]
        front = front_depth(projected, right-x, bottom-y)
        target = np.s_[y:bottom, x:right]
        np.copyto(depth[target], front, where=(owner[target] == i) & (front > DEPTH_EPSILON))
    return owner >= 0, depth


@dataclass
class TableView:
    size: tuple[int, int]
    visible: np.ndarray
    blocked: np.ndarray
    uv: np.ndarray
    stats: dict


def table_view(panel: M.Surface, triangles: np.ndarray,
               size: tuple[int, int]) -> tuple[TableView, np.ndarray, np.ndarray]:
    """Depth-test both the UV texel grid and the independently projected camera view."""
    eye = M.normalize(panel.normal.mean(0).astype(float))
    side = M.normalize(np.cross([0., 0., 1.], eye))
    axes = np.column_stack((side, np.cross(side, eye), eye))
    origin = panel.xyz.mean(0, dtype=float)
    xyz = (panel.xyz - origin) @ axes
    scene = (triangles - origin) @ axes
    scene = scene[(scene.max(1) >= xyz.min(0)).all(1) & (scene[:, :, :2].min(1) <= xyz[:, :2].max(0)).all(1)]
    footprint, depth = panel_aperture(panel, xyz, scene)

    xy = xyz[:, :2]
    midpoint = (xy.min(0) + xy.max(0)) / 2
    scale = .98 * min(size / np.ptp(xy, axis=0))
    for points in (xyz, scene):
        points[..., :2] = (points[..., :2] - midpoint) * scale + (np.array(size) - 1) / 2
    keep, ids, bary = render.raster(xyz, panel.faces, *size)
    tri = panel.faces[ids]
    panel_z = np.einsum("ij,ij->i", bary, xyz[tri, 2])
    hidden = front_depth(scene, *size).ravel()[keep] > panel_z + DEPTH_EPSILON
    pixels = np.flatnonzero(keep)
    uv = panel.uv[:, 0].astype(float)
    coords = np.einsum("ij,ijk->ik", bary[~hidden], uv[tri[~hidden]])
    stats = dict(mirrored=bool(np.corrcoef(xy[:, 0], uv[:, 0])[0, 1] < 0),
                 coveredTexels=int(footprint.sum()), occludedTexels=int(np.count_nonzero(depth)),
                 probeDepthMm=float(depth[TABLE_PROBE[::-1]] * 1000))
    return TableView(size, pixels[~hidden], pixels[hidden], coords, stats), footprint, depth > 0


def table_coverage(image: Image.Image, clearance: np.ndarray, label: str) -> dict:
    """Check the entire instrument band. Every atlas texel under a capped texel must be clear."""
    side = image.width
    require(image.height == side and side in (1024, 512, 256), f"Holotable dimensions {label}")
    scale = 1024 // side
    top = bridge.TABLE_TOP // scale
    rgb = np.asarray(image)[top:, :, :3]
    distance = clearance.reshape(side, scale, side, scale).min((1, 3))[top:]
    lit = (rgb @ LUMA > 16) | (rgb.max(2) > 24)
    clipped = int(np.count_nonzero(lit & (distance == 0)))
    require(lit.any(), f"Blank holotable {label}")
    require(not clipped, f"Holotable {label} lit texels outside the visible aperture = {clipped}")
    margin = int(distance[lit].min()) - 1
    error = int(np.abs(rgb[distance == 0].astype(int) - bridge.TABLE_DARK).max())
    require(margin >= 8 and error <= 2, f"Holotable {label} margin {margin}, background error {error}")
    probe = sample(image, (np.array([TABLE_PROBE]) + .5) / 1024)[0, :3]
    return dict(litTexels=int(lit.sum()), clippedTexels=clipped, margin1024=margin,
                maxDarkError=error, probeRGB=probe.tolist())


def table_tile(view: TableView, rgb: np.ndarray) -> Image.Image:
    width, height = view.size
    tile = np.zeros((height*width, 3), "uint8")
    tile[view.visible] = rgb
    tile[view.blocked] = OCCLUDED
    return Image.fromarray(tile.reshape(height, width, 3))


def table_sheet(full: Image.Image, covered: np.ndarray, visible: np.ndarray, pair: list[TableView]) -> Image.Image:
    page = sheet(3810, 5, "Holotable panel visibility",
                 "Amber marks geometry in front of the displays. LOD 0 + 1 use five screens. "
                 "LOD 2 + 3 split each screen into a mirrored pair.")
    atlas = np.array(full.convert("RGB"))
    atlas[~covered] = (36, 47, 61)
    atlas[covered & ~visible] = OCCLUDED
    mask = Image.fromarray(atlas)
    x, y = TABLE_PROBE
    ImageDraw.Draw(mask).ellipse((x-5, y-5, x+5, y+5), outline=INK, width=2)
    register(page, "Shared UV aperture    /    All panels", mask.crop((22, 736, 526, 976)), 46, 186, 580, 276)
    text(page, (664, 186), "LOD 2    /    First display, both halves", 23, ACCENT)
    for i, view in enumerate(pair):
        page.paste(table_tile(view, sample(full, view.uv)[:, :3]), (664 + i*338, 226))
    text(page, (1380, 186), f"Probe    /    ({x+.5}, {y+.5})", 23, ACCENT)
    text(page, (1380, 248), "Housing depth in front of each half", 22, MUTED, "segoeui")
    text(page, (1380, 288), "    /    ".join(f"{v.stats['probeDepthMm']:.3f} mm" for v in pair), 27)
    text(page, (1380, 363), "Decoded RGB at the circled texel", 22, MUTED, "segoeui")
    text(page, (1380, 403), str(full.getpixel(TABLE_PROBE)[:3]), 27)
    return page


def table_readback(native: A.Native, profiles: dict, *, save_sheet: bool = False) -> dict:
    """Intersect the visible apertures before sampling the shipped BC7 panels in camera space."""
    require(profiles.keys() == F.PROFILES.keys(), "Incomplete holotable tiers")
    levels = table_panels(native)
    cx, cy = bridge.TABLE_CENTER
    w, h = bridge.TABLE_SIZE
    covered = np.ones((1024, 1024), bool)
    blocked = np.zeros_like(covered)
    views = []
    for level in levels:
        row = []
        size = (676 if len(level.panels) == 5 else 338, 276)
        for panel in level.panels:
            view, footprint, hidden = table_view(panel, level.triangles, size)
            covered &= footprint
            blocked |= hidden
            row.append(view)
        require(sum(v.stats["mirrored"] for v in row) == len(row)-5, "Holotable mirror count")
        views.append(row)
    common = covered & ~blocked
    require(common.any() and all(v.stats["probeDepthMm"] > 0 for v in views[2][:2]),
            "Missing holotable aperture or LOD 2 housing")
    rows, cols = np.nonzero(common)
    box = [int(cols.min()), int(rows.min()), int(cols.max()+1), int(rows.max()+1)]
    clearance = distance_transform_cdt(common, metric="chessboard")
    reference = bridge.holotable(native)
    design = np.s_[cy-h//2:cy+h//2, cx-w//2:cx+w//2]
    art = np.asarray(reference)[design]
    require(np.array_equal(art, art[:, ::-1]) and np.array_equal(art, art[::-1]), "Asymmetric holotable artwork")
    require(clearance[design].min() > 8, f"Holotable housing intrudes on the design margin {box}")
    source_stats = table_coverage(reference, clearance, "source")
    require(source_stats["maxDarkError"] == 0, "Holotable source outside aperture")
    page = table_sheet(tex(profiles["full"], bridge.TABLE), covered, common, views[2][:2]) if save_sheet else None
    tiers, coverage = {}, {}
    for row, (profile, archive) in enumerate(profiles.items()):
        image = tex(archive, bridge.TABLE)
        stats = table_coverage(image, clearance, profile)
        coverage[profile] = stats
        source = reference.resize(image.size, bridge.LANCZOS)
        y = 544 + row * 642
        if page:
            text(page, (46, y), f"{profile}    /    {image.width} px", 23, ACCENT)
            text(page, (1874, y), f"{stats['litTexels']:,} lit texels    /    {stats['clippedTexels']} clipped"
                 f"    /    {stats['margin1024']} px clear at 1024", 20, MUTED, "consola", "rt")
        reads = []
        for lod, (level, panels) in enumerate(zip(levels, views)):
            top = y + 37 + lod*146
            if page:
                text(page, (46, top+59), f"LOD {lod}", 21, MUTED, "consolab")
            records = []
            for i, view in enumerate(panels):
                rgb = sample(image, view.uv)[:, :3]
                error = np.abs(rgb - sample(source, view.uv)).mean()
                x, v = (view.uv*1024 - [cx, cy]).T
                radius = np.hypot(x, v)
                green = rgb[:, 1]
                center = green[radius < 7].mean()
                cog = green[(radius > 14) & (radius < 28)].mean()
                lit = green > 90
                require(error < 4 and cog - center > 95 and lit.any() and x[lit].min() < -145 and x[lit].max() > 145
                        and v[lit].min() < -52 and v[lit].max() > 52, f"Holotable readback {profile}/{lod}/{i}")
                records.append(dict(island=i, pixels=len(rgb), contrast=float(cog-center),
                                    meanError=float(error), **view.stats))
                if page:
                    column, half = divmod(i, len(panels)//5)
                    left = 136 + 350*column + half*169
                    tile = table_tile(view, rgb)
                    page.paste(tile.resize((tile.width//2, tile.height//2), bridge.LANCZOS), (left, top))
            reads.append(dict(lod=lod, route=level.route, housing=f"{level.meshes[0]:08x}",
                              mesh=f"{level.meshes[1]:08x}", triangles=len(level.triangles), panels=records))
        tiers[profile] = reads
    if page:
        text(page, (46, 3750), f"UNIT  {bridge.TABLE_UNIT:016x}     ATLAS  {bridge.TABLE:016x}     "
             f"SHARED VISIBLE AREA  {int(common.sum()):,} TEXELS     CENTER  {cx}, {cy}", 20, ACCENT, "consolab")
        page.save(PROOFS / "05-holotable-panels.png")
    return dict(footprintTexels=int(covered.sum()), sharedTexels=int(common.sum()), sharedBounds=box, center=[cx, cy],
                source=source_stats, coverage=coverage, tiers=tiers)


def crop(image, box):
    return image.crop(tuple(round(t*image.width/1024) for t in box))


def bridge_sheet(profiles):
    page = sheet(1760, 2, "Imperial Fleet Command",
                 "Wall display, lower consoles and amber deck markings from the encoded texture chains. "
                 "The wall view uses the measured screen aspect ratio.")
    full = profiles["full"]
    screen = tex(full, bridge.SCREEN)
    register(page, "Main display", crop(screen, (32, 0, 992, 341)), 46, 189, 1130, 474)
    register(page, "Focus state", crop(screen, (32, 342, 992, 682)), 1210, 189, 664, 280)
    register(page, "Lower terminals", crop(screen, (12, 714, 1008, 990)), 1210, 523, 664, 187)
    text(page, (46, 762), "Five profile readbacks", 30)
    text(page, (1874, 762), "Screen and deck shown at a common scale", 22, MUTED, "segoeui", "rt")
    for i, (name, archive) in enumerate(profiles.items()):
        x = 46 + i * 369
        wall = tex(archive, bridge.SCREEN)
        deck = stencils(archive)
        text(page, (x, 818), name, 24, ACCENT)
        text(page, (x, 857), f"{wall.width} px wall   /   {deck.width} px deck", 19, MUTED, "consola")
        page.paste(crop(wall, (32, 0, 992, 341)).convert("RGB").resize((352, 148), bridge.LANCZOS), (x, 896))
        for y, top, bottom in ((1054, 320, 448), (1101, 448, 576), (1148, 576, 704), (1195, 832, 960)):
            page.paste(crop(deck, (0, top, 1024, bottom)).resize((352, 45), bridge.LANCZOS), (x, y))
    table = crop(tex(full, bridge.TABLE), (30, 751, 518, 957))
    register(page, "Holotable tactical display", table, 46, 1289, 658, 278)
    register(page, "Bulkhead", tex(full, bridge.FLAG), 744, 1289, 278, 278)
    register(page, "Decal coverage", tex(full, bridge.DECAL).getchannel("A"), 1062, 1289, 278, 278)
    register(page, "Deck opacity", crop(tex(full, bridge.ALPHA).getchannel("R"), (0, 320, 1024, 960)),
             1380, 1289, 494, 278)
    text(page, (46, 1660), "All five deck signs use fresh paint, opacity, normal, occlusion and roughness maps. "
         "No original lettering is used as a height or alpha source.", 23, MUTED, "segoeui")
    text(page, (46, 1711), f"SCREEN  {bridge.SCREEN:016x}     DECK  {bridge.DECK:016x}     "
         f"OPACITY  {bridge.ALPHA:016x}     PACKED  {bridge.PACKED:016x}", 22, ACCENT, "consolab")
    page.save(PROOFS / "02-bridge-displays-and-stencils.png")


def mip_sheet(full):
    """Show each stored image, including the small tail and the independent coverage mask."""
    page = sheet(1628, 4, "Bridge display and deck mip chains",
                 "Each column pairs the wall atlas with deck opacity at the same resolution. "
                 "Smaller levels are enlarged without filtering so each stored texel is visible.")
    for identity in (bridge.SCREEN, bridge.ALPHA):
        raw, stream, gpu = full[identity, TEX].parts()
        require(not stream, "Unexpected streamed Full bridge atlas")
        offset = 0
        for w, h, size in V.levels(raw):
            actual = F.decode(gpu[offset:offset+size], w, h, V.u(raw, 320))
            offset += size
            row, col = divmod(12 - w.bit_length(), 6)
            x, y = 46 + col*307, 192 + row*687
            if identity == bridge.SCREEN:
                text(page, (x, y), f"{w} x {h}", 21, ACCENT, "consolab")
                image = actual.convert("RGB")
            else:
                y += 305
                image = actual.getchannel("R")
            method = bridge.LANCZOS if w > 292 else Image.Resampling.NEAREST
            page.paste(image.resize((292, 292), method), (x, y + 42))
    for i, line in enumerate(("WALL   /   2048", "DECK   /   1024", "", "Full and Lighter share", "the full mip chains.",
                              "Capped tiers start at", "1024, 512 or 256 px.")):
        text(page, (46, 568+i*33), line, 21, MUTED if i > 1 else ACCENT, "segoeui" if i > 1 else "consolab")
    text(page, (46, 1560), "The mask covers both wall signs, the entry chevrons and the two separate rail strips. "
         "Each smaller profile uses the matching suffix of the same encoded chain.", 22, MUTED, "segoeui")
    page.save(PROOFS / "04-bridge-mips.png")


def officer_sheet(native, profiles):
    page = sheet(1820, 3, "Bridge officer helmet and neck seal",
                 "The helmet and ribbed seal are the actual admiral draws. The r71 Imperial Recon Stormtrooper "
                 "torso provides scale for the game’s separate armor attachment.")
    base = A.r69()
    pack = base | A.read_pack(A.STAGE / "full")
    key = officer.ADMIRAL, UNIT
    parts = profiles["full"][key].parts()
    require(all(p[key].parts() == parts for p in profiles.values()), "Officer tier drift")
    gear = officer.surfaces(parts)
    slot_ids = roster.slots(A.selectors(base)["5bb4bbb0"], 0)
    torso = [s for n in (20, 21, 22, 40, 41, 50, 51, 60, 61, 70, 71) if n in slot_ids
             for s in M.surfaces(pack[slot_ids[n], UNIT].parts())]
    for x, heading, yaw in ((46, "Front", 0), (666, "Three-quarter", 39), (1286, "Profile   /   attachment only", 90)):
        draws, height, span = (gear, 1.69, .53) if yaw == 90 else (torso + gear, 1.568, .730)
        sample_view = render.render(draws, pack, (1176, 1480), (0, 0, height), span,
                                    yaw=yaw, pitch=1, background=(32, 42, 54))[0]
        register(page, heading, sample_view, x, 191, 588, 740)
    stats = officer.check(parts, native.parts(key)[0])
    crew = officer.check_crew(native, pack, parts)
    for x, yaw, pitch in ((46, -35, -14), (666, 0, 14), (1286, 35, 14)):
        transforms = officer.turn(parts[0], yaw, pitch)
        posed = [officer.pose(s, transforms) for s in gear]
        view = render.render(torso + posed, pack, (1176, 884), (0, 0, 1.656), .565,
                             background=(32, 42, 54))[0]
        register(page, f"Simulated turn   /   yaw {yaw:+d}°   pitch {pitch:+d}°", view, x, 1004, 588, 442)
    for i, (title, value) in enumerate((
            ("Skin palette", "Head + neck + chest"), ("Invalid parents", str(stats["invalidParents"])),
            ("Max inverse-bind error", f"{stats['bindError']:.2e}"),
            ("Exposed face vertices", str(crew["exposedVertices"])))):
        x = 46 + i*470
        text(page, (x, 1532), title, 22, MUTED, "segoeui")
        text(page, (x, 1571), value, 32)
    margin = min(min(p["minDepthMetres"].values()) for p in crew["poses"])
    text(page, (46, 1644), f"Checked {crew['samples']:,} vertices from {crew['maleVariants']} native faces in "
         f"{len(crew['poses'])} poses from eight angles. Minimum sampled clearance was {margin*1000:.2f} mm.",
         23, MUTED, "segoeui")
    text(page, (46, 1693), f"Helmet and seal use {stats['maxSkin']} bones in the original {stats['nodes']}-node hierarchy. "
         "Dialogue and live animation still require in-game qualification.", 23, MUTED, "segoeui")
    text(page, (46, 1760), f"ADMIRAL  {officer.ADMIRAL:016x}     HELMET MATERIAL  {officer.SHELL:016x}     "
         f"SEAL MATERIAL  {officer.UNDERSUIT:016x}", 22, ACCENT, "consolab")
    page.save(PROOFS / "03-bridge-officer.png")
    return stats | crew


def main():
    PROOFS.mkdir(exist_ok=True)
    native = A.Native()
    profiles = {p: V.archive(A.STAGE / p / (build.PACK + "1074")) for p in F.PROFILES}
    stats = vista_sheet(profiles)
    print("VISTA lighting and daytime comparison", flush=True)
    mips = bridge_mips(native, profiles)
    panels = table_readback(native, profiles, save_sheet=True)
    bridge_sheet(profiles)
    mip_sheet(profiles["full"])
    print("Bridge display, stencils and mip comparison", flush=True)
    rig = officer_sheet(native, profiles)
    print("Officer readback and native head coverage", flush=True)
    files = [A.info(p) for p in sorted(PROOFS.glob("*.png"))]
    A.save(A.STAGE / "verification/proof-readback.json",
           dict(tier="static checks only", catalogSha256=V.digest(build.CANDIDATE), files=files,
                vista=stats, bridge=mips, holotable=panels, officer=rig))


if __name__ == "__main__":
    main()
