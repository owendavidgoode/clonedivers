"""Original Empire wordmark and an optional native-format 8:3 title plate."""
from __future__ import annotations

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import r70_assets as A
from r70_assets import CATALOG, CLONES, TEX, UNIT, V, P, require
import r70_finish as F
import r70_render as R
import r70_mesh as M
import r70_pose as B
import r70_fleet as D

LOGO = 0x310518090508CB05
BACKDROP = 0x995CD3491DB33291

# Outlines are expressed on a 100-unit cap height. Interior holes follow each silhouette.
LETTERS = {
    "E": (74, [(0, 0), (74, 0), (74, 20), (23, 20), (23, 39), (66, 39), (66, 59),
               (23, 59), (23, 80), (74, 80), (74, 100), (0, 100)]),
    "M": (103, [(0, 0), (30, 0), (51.5, 49), (73, 0), (103, 0), (103, 100), (80, 100),
                (80, 39), (60, 84), (43, 84), (23, 39), (23, 100), (0, 100)]),
    "P": (81, [(0, 0), (66, 0), (81, 15), (81, 51), (67, 65), (24, 65), (24, 100), (0, 100)],
          [(24, 20), (53, 20), (58, 25), (58, 41), (53, 46), (24, 46)]),
    "I": (24, [(0, 0), (24, 0), (24, 100), (0, 100)]),
    "R": (85, [(0, 0), (66, 0), (81, 15), (81, 50), (65, 64), (85, 100), (58, 100),
               (40, 66), (24, 66), (24, 100), (0, 100)],
          [(24, 20), (53, 20), (58, 25), (58, 41), (53, 46), (24, 46)]),
    "D": (85, [(0, 0), (65, 0), (85, 20), (85, 80), (65, 100), (0, 100)],
          [(24, 20), (52, 20), (61, 29), (61, 71), (52, 80), (24, 80)]),
    "V": (90, [(0, 0), (26, 0), (45, 68), (64, 0), (90, 0), (58, 100), (32, 100)]),
    "S": (79, [(14, 0), (79, 0), (79, 20), (27, 20), (23, 24), (23, 35),
               (27, 39), (65, 39), (79, 53), (79, 86), (65, 100), (0, 100),
               (0, 80), (52, 80), (56, 76), (56, 64), (52, 60), (14, 60),
               (0, 46), (0, 14)]),
}


def wordmark() -> Image.Image:
    size = 1022, 441
    factor = 4
    mask = Image.new("L", tuple(k * factor for k in size))
    pen = ImageDraw.Draw(mask)

    def poly(points, fill=255):
        pen.polygon([(round(factor * x), round(factor * y)) for x, y in points], fill=fill)

    def circle(radius, fill=255):
        pen.ellipse([(factor * (511 - radius), factor * (294 - radius)),
                     (factor * (511 + radius), factor * (294 + radius))], fill=fill)

    text = "EMPIREDIVERS"
    spacing = 10
    stretch = 998 / (sum(LETTERS[c][0] + spacing for c in text) - spacing)
    x = 12.
    for c in text:
        width, *shapes = LETTERS[c]
        for j, path in enumerate(shapes):
            poly([(x + a * stretch, 72 + b * 1.26) for a, b in path], 0 if j else 255)
        x += stretch * (width + spacing)
    for side in [-1, 1]:
        # Stepped flight wings framing a six-spoke roundel.
        for path in ([(98, 216), (490, 216), (449, 245), (112, 245)],
                     [(114, 254), (430, 254), (392, 279), (120, 279)],
                     [(120, 288), (368, 288), (333, 309), (118, 309)],
                     [(118, 318), (309, 318), (273, 333), (110, 333)]):
            poly([(511 + side * x, y) for x, y in path])
    circle(90)
    circle(79, 0)
    circle(72)
    circle(61, 0)
    for i in range(6):
        a = np.pi * i / 3
        c, s = np.cos(a), np.sin(a)
        poly([(511 + x * c - y * s, 294 + y * c + x * s)
              for x, y in [(-10, 21), (10, 21), (10, 38), (19, 38),
                           (19, 51), (9, 51), (9, 65), (-9, 65),
                           (-9, 51), (-19, 51), (-19, 38), (-10, 38)]])
    circle(30)
    circle(18, 0)
    mask = mask.resize(size, Image.Resampling.LANCZOS)
    # Keep gold RGB even at transparent edges, avoiding black filtering fringes in the HUD.
    y = np.arange(size[1])
    gradient = np.array([np.interp(y, [72, 134, 198, 230, 315, 385], values)
                         for values in ([255, 255, 255, 252, 235, 255],
                                        [249, 231, 198, 193, 153, 211],
                                        [219, 155, 65, 54, 33, 100])]).T
    rgba = np.empty((size[1], size[0], 4), np.uint8)
    rgba[:, :, :3] = gradient[:, None]
    rgba[:, :, 3] = mask
    return Image.fromarray(rgba)



def lineup(pack: dict, kits: dict, size: tuple[int, int] = (3840, 1440)) -> Image.Image:
    """Light actual r70 meshes for a full-bleed title backdrop. No baked-in HUD or typography."""
    width, height = size
    rng = np.random.default_rng(25480438)
    x = (np.arange(width, dtype=np.float32) / width)[None, :]
    y = (np.arange(height, dtype=np.float32) / height)[:, None]
    gas = np.zeros(size[::-1], "f4")
    for n, strength in [(9, .52), (21, .32), (57, .25), (136, .16), (256, .09), (612, .06)]:
        noise = Image.fromarray(rng.standard_normal((n, 2*n)).astype("f4"))
        gas += np.array(noise.resize(size, Image.Resampling.BICUBIC)) * strength
    # A bank of atmosphere and embers at the horizon, fading into black along the foot.
    distance = y - .98 + (x - .5)**2 * 2.67
    glow = np.exp(np.minimum(distance * 4.5, -distance * 7))
    air = np.exp(-abs(distance + .08) * 2.8)
    sky = np.empty((height, width, 3), "f4")
    sky[:] = [5., 9., 19.]
    light = np.where((x < .5)[:, :, None], [58, 147, 229], [250, 82, 32])
    sky += (glow + air * (.42 + gas * .3))[:, :, None] * light
    sky += (glow ** 8)[:, :, None] * [170, 155, 136]
    sky += np.maximum(0, (.27 + gas * .09 - y)[:, :, None]) * [75, 122, 184]
    scene = Image.fromarray(sky.clip(0, 255).astype("u1"))
    del sky, gas
    draw = ImageDraw.Draw(scene)
    for _ in range(2800):
        sx, sy = rng.uniform(0, width), rng.uniform(0, height * .69)
        radius = rng.exponential(.47) * height / 1440
        intensity = int(rng.uniform(54, 238))
        if sy / height > .89 - 2.67 * (sx / width - .5)**2:
            continue
        draw.ellipse((sx-radius, sy-radius, sx+radius, sy+radius),
                     fill=(int(.88*intensity), int(.93*intensity), intensity))
    hull = D.surface(pack[D.VISTA, UNIT].parts(), 6)
    for xpos, ypos, length, angle, pitch in [(.146, .158, .274, 106, -13),
                                              (.895, .165, .247, -96, -10)]:
        sw = round(width * length)
        sh = (sw + 1) // 2
        image = R.render([hull], pack, (sw, sh), (0, 30, 68), 348, angle, pitch, ("portrait",))[0]
        image = image.point([round(i * f) for f in (.58, .66, .74, .91) for i in range(256)])
        scene.paste(image, (int(width*xpos - sw/2), int(height*ypos - sh/2)), image)

    for body, helmet, cx, yaw, span, top in [
        ("fde8f657", "d11da85b", .092, -31, .86, .325),
        ("30e54b57", "6809ad22", .910, 31, .82, .33),
        ("55fd699b", "289884f4", .278, -26, .66, .21),
        ("3f1bec1a", "584ab37b", .724, 28, .64, .19),
        ("61b31723", "df8e4ada", .50, 3, .525, .079),
    ]:
        parts = [s for kit in (body, helmet) for name in sorted(A.units(kits[kit], 0))
                 for s in M.surfaces(pack[name, UNIT].parts())]
        parts = B.pose(parts, "relaxed")
        z = 1.90 - (.5 - top) * span
        w = round(.86 * height / span)
        portrait = R.render(parts, pack, (w, height), (0, 0, z), span, yaw, -5, ("portrait",))[0]
        anchor = round(cx * width - w/2), 0
        shadow = portrait.getchannel("A").filter(ImageFilter.GaussianBlur(height / 25))
        scene.paste((1, 6, 15), (*anchor, anchor[0]+w, height), shadow.point(lambda a: a * .78))
        scene.paste(portrait, anchor, portrait)
    pixels = np.array(scene, dtype="f4")
    edges = (2 * abs(x - .5))**4
    bottom = np.clip((y - .67) * 2.95, 0, 1)
    v = 1 - .39 * edges - .83 * bottom**1.6
    pixels *= v.clip(.05, 1)[:, :, None]
    pixels += bottom[:, :, None] * [4, 11, 18]
    pixels += rng.normal(0, 1.12, (height, width, 1)).astype("f4")
    return Image.fromarray(np.clip(pixels, 0, 255).astype("u1")).convert("RGBA")


def resources(native: A.Native, pack: dict, clones: dict, kits: dict, proc) -> tuple[dict, dict]:
    # The materialized Clones set identifies itself as r50. Prove the two selected
    # patch triplets are byte-identical to the supplied full r51 catalog first.
    catalog = P.read(CATALOG.parent / "hellforge-clones-r51.json")["pack"]
    keys = [(LOGO, TEX), (BACKDROP, TEX)]
    files = {clones[k].path.name + suffix for k in keys for suffix in P.SUFFIXES}
    pins = {row["name"]: row["sha256"] for row in catalog["files"] if row["name"] in files
            and "full" in row["textureProfiles"] and "commandos" in row["modes"]}
    require(set(pins) == files and all(V.digest(CLONES / f) == h for f, h in pins.items()),
            "Clones title sources differ from r51")
    require(not any(k in pack for k in keys), "Title already overridden")
    logo_template, screen = [native.parts(k)[0] for k in keys]
    require(V.dimensions(logo_template) == (1022, 441, 1, 28, 1)
            and V.dimensions(screen) == (3840, 1440, 12, 98, 1), "Changed title textures")
    mark = F.dds.encode_chain(logo_template, wordmark(), 28, proc)
    art = lineup(pack, kits)
    covers, result = {}, {}
    for profile, (cap, floor) in F.PROFILES.items():
        if cap not in covers:
            # BC7 top levels must be block-aligned even when the source wasn't a power of 2.
            image = art if not cap else F.dds.scale(art, (cap, cap * 3 // 8), False)
            covers[cap] = F.dds.encode_chain(screen, image, 98, proc)
        result[profile] = {keys[0]: P.Generated(F.tier(mark, profile)),
                           keys[1]: P.Generated(F.tier(covers[cap], profile))}
    return result, dict(clonesCatalog=catalog["version"], clonediversFullPins=pins,
                        logo=f"{LOGO:016x}", backdrop=f"{BACKDROP:016x}",
                        referenceFrame=1502, autoInstall=False,
                        formats="Native RGBA8 transparent mark, native BC7 backdrop. Both full mip pyramids.",
                        source=P.read(CLONES / "clonedivers-export.json")["Selection"]["Version"])
