"""Render the shipped r72 DDS chains and UNIT draws offline, with reproducible measurements."""
from __future__ import annotations

import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFont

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


def table_panels(native: A.Native) -> tuple[list[int], dict[int, list[M.Surface]]]:
    """Join the native UNIT to its external GeometryGroup by mesh name and material slot."""
    raw = native.parts((bridge.TABLE_UNIT, UNIT))[0]
    require(struct.unpack_from("<Q", raw, 16)[0] == officer.GROUP[0], "Wrong holotable geometry group")
    group, _, gpu = native.parts(officer.GROUP)
    owners = [struct.unpack_from("<Q", group, 24 + 16*i)[0] for i in range(V.u(group, 8))]
    root = V.u(group, 16 + 16*len(owners) + 4*owners.index(bridge.TABLE_UNIT))
    count = V.u(group, root)
    meshes = A.table(raw, 100)
    names = [V.u(raw, m + 40) for m in meshes]
    panels = {}
    for i in range(count):
        name = V.u(group, root + 4 + 4*i)
        at = root + V.u(group, root + 4 + 4*(count+i))
        mesh = meshes[names.index(name)]
        for j in range(V.u(group, at+40)):
            draw = at + V.u(group, at+44) + 24*j
            slot = V.u(group, at + V.u(group, at+28) + 4*V.u(group, draw))
            if A.bindings(raw)[slot] != bridge.TABLE_MAT:
                continue
            # Adapt the external draw to the standard inline reader in memory only.
            layout = A.table(group, 12)[V.u(group, at)]
            view = bytearray(raw)
            struct.pack_into("<I", view, 92, len(view))
            struct.pack_into("<I", view, mesh+60, 0)
            view += struct.pack("<II", 1, 8) + group[layout:layout+448]
            offset = len(view)
            view += group[draw:draw+24]
            surface = M.load_group((bytes(view), b"", gpu), mesh, offset, bridge.TABLE_MAT)
            faces = sorted(islands(surface), key=lambda s: s.xyz[:, 0].mean())
            require(len(faces) == 5 and name not in panels, "Holotable display count")
            if name == 0x898B9493:
                # Each far display folds two UV islands onto each other at the centre seam.
                halves = []
                for face in faces:
                    uv = face.uv[face.faces, 0]
                    winding = np.linalg.det(uv[:, 1:] - uv[:, :1])
                    require(len(winding) == 4 and (winding > 0).sum() == (winding < 0).sum() == 2,
                            "Expected one mirrored island per display")
                    halves.extend([face.subset(winding < 0), face.subset(winding > 0)])
                faces = halves
            panels[name] = faces
    routes = [names[i] for level in M.VC.lod_descriptors(raw) for i in level if names[i] in panels]
    require(routes == [0x1EFCB1E1]*2 + [0x898B9493]*2 and len(panels) == 2, "Holotable LOD routes")
    return routes, panels


def table_readback(native: A.Native, profiles: dict, *, save_sheet: bool = False) -> dict:
    """Intersect UV triangles, then render the decoded DDS onto each physical panel in facing order."""
    routes, panels = table_panels(native)
    cx, cy = bridge.TABLE_CENTER
    w, h = bridge.TABLE_SIZE
    common = np.ones((1024, 1024), bool)
    views = {}
    for name, surfaces in panels.items():
        views[name] = []
        for panel in surfaces:
            uv = panel.uv[:, 0].astype(float)
            points = np.column_stack((uv * 1024 - .5, np.zeros(len(uv))))
            footprint = render.raster(points, panel.faces, 1024, 1024)[0]
            common &= footprint.reshape(common.shape)
            eye = M.normalize(panel.normal.mean(0))
            side = M.normalize(np.cross([0., 0., 1.], eye))
            xy = panel.xyz @ np.column_stack((side, np.cross(side, eye), eye))
            size = (354 if len(surfaces) == 5 else 177, 144)
            xy[:, :2] -= (xy[:, :2].min(0) + xy[:, :2].max(0)) / 2
            xy[:, :2] *= .98 * min(size / np.ptp(xy[:, :2], axis=0))
            xy[:, :2] += (np.array(size) - 1) / 2
            keep, ids, bary = render.raster(xy, panel.faces, *size)
            coords = np.einsum("ij,ijk->ik", bary, uv[panel.faces[ids]])
            mirror = np.corrcoef(xy[:, 0], uv[:, 0])[0, 1] < 0
            views[name].append((size, keep, coords, bool(mirror)))
    rows, cols = np.nonzero(common)
    box = [int(cols.min()), int(rows.min()), int(cols.max()+1), int(rows.max()+1)]
    require(abs(box[0]+box[2]-2*cx) <= 6 and abs(box[1]+box[3]-2*cy) <= 6
            and common[cy-h//2-4:cy+h//2+4, cx-w//2-4:cx+w//2+4].all(), f"Holotable UV clipping {box}")
    require(sum(v[3] for v in views[0x898B9493]) == 5, "Holotable mirror count")
    reference = bridge.holotable(native)
    design = np.asarray(reference)[cy-h//2:cy+h//2, cx-w//2:cx+w//2]
    require(np.array_equal(design, design[:, ::-1]), "Asymmetric holotable artwork")
    page = sheet(2040, 5, "Holotable panel readback",
                 "Five near displays share one design. At distance each splits into two panels with opposing UVs. "
                 "All views use the native triangles and decoded texture.") if save_sheet else None
    tiers = {}
    for row, (profile, archive) in enumerate(profiles.items()):
        image = tex(archive, bridge.TABLE)
        source = reference.resize(image.size, bridge.LANCZOS)
        y = 184 + row * 365
        if page:
            text(page, (46, y), f"{profile}    /    {image.width} px", 23, ACCENT)
            text(page, (1874, y), "LOD 0 + 1 above     /     LOD 2 + 3 below", 20, MUTED, "consola", "rt")
        reads = {}
        for name, surfaces in views.items():
            reads[name] = []
            for i, (size, keep, uv, mirror) in enumerate(surfaces):
                rgb = sample(image, uv)[:, :3]
                error = np.abs(rgb - sample(source, uv)).mean()
                x, v = (uv*1024 - [cx, cy]).T
                radius = np.hypot(x, v)
                green = rgb[:, 1]
                center = green[radius < 12].mean()
                cog = green[(radius > 21) & (radius < 45)].mean()
                lit = green > 90
                require(error < 4 and cog - center > 95 and x[lit].min() < -195 and x[lit].max() > 195
                        and v[lit].min() < -84 and v[lit].max() > 84, f"Holotable readback {profile}/{name:08x}/{i}")
                reads[name].append(dict(island=i, mirrored=mirror, pixels=len(rgb),
                                        contrast=float(cog-center), meanError=float(error)))
                if page:
                    tile = np.zeros((size[1]*size[0], 3), "uint8")
                    tile[keep] = rgb
                    column, half = divmod(i, len(surfaces)//5)
                    left, top = 46 + 368*column + half*177, y + (37 if len(surfaces) == 5 else 187)
                    page.paste(Image.fromarray(tile.reshape(size[1], size[0], 3)), (left, top))
        tiers[profile] = [dict(lod=i, mesh=f"{name:08x}", panels=reads[name]) for i, name in enumerate(routes)]
    if page:
        text(page, (46, 2002), f"UNIT  {bridge.TABLE_UNIT:016x}     ATLAS  {bridge.TABLE:016x}     "
             f"SHARED UV AREA  {int(common.sum()):,} TEXELS     CENTER  {cx}, {cy}", 20, ACCENT, "consolab")
        page.save(PROOFS / "05-holotable-panels.png")
    return dict(sharedTexels=int(common.sum()), sharedBounds=box, center=[cx, cy], tiers=tiers)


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
