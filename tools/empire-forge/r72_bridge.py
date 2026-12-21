"""Author bridge displays and stencils on the UV islands of the 25480438 hub."""
from __future__ import annotations

import math

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

import r70_assets as A
import r70_finish as F
from r70_assets import MAT, TEX, UNIT, P, V, require

TERMINAL = 0x6D8760F25FAF666E
SCREEN, TABLE = 0x4C30B489B5B546D6, 0xE924C977513BF3D8
TABLE_UNIT, TABLE_MAT = 0x3B9BCF29E38DA0A6, 0x0CF617D563AE7635
# Below the LOD 2 housing and left of the centre strip on both mirrored far panels.
# Coordinates are in the 1024 px atlas. The native vehicle schematic ends above this band.
TABLE_CENTER, TABLE_SIZE = (208, 884), (320, 120)
TABLE_TOP, TABLE_DARK = 576, (1, 8, 14)
DECK, ALPHA, PACKED = 0x5DF043BB85A25B7F, 0x1330AF4FAC1A36E6, 0x9A80728A86C24772
FLAG, GLOBE, WINGS = 0x7BD806092FDE5208, 0x6EA9F955C85861FA, 0x67FADA589D4942A1
DECAL, NORMAL, ORM = 0x7D809052318DA695, 0x61ED5F5A6415F8F5, 0x99D1F3A1CB777821
DECK_UNITS = (0x9512A3DB760DDA95, 0x46C2BF49CF350EEB, 0x1518F00708C610FB,
              0x59ED2C25CFA33028, 0x9F4880E03FDE2359)
FLAG_UNITS = (0x8ED1BE2E8148FAEE, 0xBB4252B898685BF2, 0xEC6D357F0F63BFA3)
# The inverse globe mask is addressed by the hub package, without a static UNIT slot.
BINDINGS = {
    0x4431736E5E027221: ((TERMINAL,), {0x4DC19F08: SCREEN}),
    0xCAA11A77535112A1: ((), {0x4DC19F08: SCREEN}),
    TABLE_MAT: ((TABLE_UNIT,), {0x4DC19F08: TABLE}),
    0x31AA68AA6E132C53: (DECK_UNITS, {F.BASE_METAL: DECK, F.OPACITY: ALPHA, F.XY_AO_ROUGH: PACKED}),
    0x4ED3DB2A4F2FC4E4: (FLAG_UNITS, {V.DIFFUSE: FLAG}),
    0xB403F86266336889: ((), {F.OPACITY: GLOBE}),
    0x35B4869B1F7A4B06: ((0x659E71F4DE0793C4, 0xC522E7543EEF9B7D),
                         {V.DIFFUSE: DECAL, F.NORMAL: NORMAL, F.ORM: ORM}),
}
TEXTURES = {WINGS} | {t for _, slots in BINDINGS.values() for t in slots.values()}
CYAN, ICE, BLUE = (98, 211, 252), (225, 245, 255), (47, 122, 192)
LANCZOS = Image.Resampling.LANCZOS


def check_bindings(native: A.Native, pack: A.Archive) -> None:
    def cpu(key):
        return pack[key].parts()[0] if key in pack else native.parts(key)[0]

    for material, (units, slots) in BINDINGS.items():
        actual = dict(V.textures(cpu((material, MAT))))
        require(slots.items() <= actual.items(), f"Unexpected bridge material {material:016x}")
        for unit in units:
            require(material in A.bindings(cpu((unit, UNIT))).values(), f"Bridge draw changed {unit:016x}")
    require([r["archive"] for r in native.providers((WINGS, TEX))] == ["fc5b6bff0db90aab"],
            "Unexpected inverse mask provider")


def cog(size: int) -> Image.Image:
    """Six radial cutouts, keyways and outer bezel matching the Empire elevator insignia."""
    y, x = np.indices((size * 2, size * 2), dtype=np.float32) + .5 - size
    radius = np.hypot(x, y) / size
    angle = np.abs((np.arctan2(x, y) + np.pi / 6) % (np.pi / 3) - np.pi / 6)
    emblem = ((radius >= .918) | (radius <= .777)
              | ((radius < .853) & (angle < .25)) | (angle < .046))
    emblem &= (radius >= .306) & (radius <= 1) & ((radius > .615) | (angle > .135))
    return Image.fromarray(emblem.astype(np.uint8) * 255).resize((size, size), LANCZOS)


def lettering(text: str, width: int, height: int) -> Image.Image:
    font = ImageFont.truetype("C:/Windows/Fonts/arialbd.ttf", height * 2)
    box = font.getbbox(text)
    result = Image.new("L", (box[2] - box[0], box[3] - box[1]))
    ImageDraw.Draw(result).text((-box[0], -box[1]), text, 255, font=font)
    return result.resize((width, height), LANCZOS)


def center(img, design, x, y, color):
    img.paste(color, (x - design.width // 2, y - design.height // 2,
                      x - design.width // 2 + design.width, y - design.height // 2 + design.height), design)


def isd(draw, x, y, length, angle):
    """Top-down hull, longitudinal trenches, layered citadel and transverse command tower."""
    a = math.radians(angle)

    def point(pair):
        u, v = pair
        return (x + length * (u * math.cos(a) - v * math.sin(a)),
                y + length * (u * math.sin(a) + v * math.cos(a)))

    def plate(points, color, edge=CYAN):
        draw.polygon([point(t) for t in points], color, edge, width=2 if length > 150 else 1)

    plate([(0, -.56), (.28, .44), (.09, .41), (.08, .45), (-.08, .45), (-.09, .41), (-.28, .44)],
          (82, 173, 220), ICE)
    for sign in (-1, 1):
        plate([(0, -.5), (.235 * sign, .386), (.056 * sign, .352)], (27, 89, 151))
        if length < 150:
            continue
        for i in range(1, 9):
            v = i * .09 - .4
            draw.line([point((.02 * sign, v)), point((sign * .254 * (v + .5), v + .014))], BLUE, 2)
        for u in (.025, .05, .115, .15, .185):
            draw.line([point((u * sign, u * 3.86 - .5)), point((sign * u, .365))], BLUE, 1)
    for w, top, bottom in ((.102, -.14, .35), (.071, .01, .326), (.044, .145, .306)):
        plate([(0, top), (w, bottom), (-w, bottom)], (35, 113, 175))
    plate([(-.1, .23), (.1, .23), (.094, .274), (-.094, .274)], ICE)


def grid(height: int) -> Image.Image:
    y, x = np.indices((height, 2048), dtype=np.float32)
    light = .75 * np.exp(-((x - 1520) / 550) ** 2 - ((y - 144) / 400) ** 2)
    light += .38 * np.exp(-((x - 400) / 560) ** 2 - ((y - 390) / 380) ** 2)
    rgb = np.array([5, 15, 43]) + light[:, :, None] * np.array([17, 62, 106])
    rgb[(x % 52 == 0) | (y % 46 == 0)] += (5, 19, 29)
    rgb[::4] *= .93
    img = Image.fromarray(rgb.astype("uint8"))
    draw = ImageDraw.Draw(img)
    rng = np.random.default_rng(SCREEN)
    for x, y, r in rng.integers((0, 0, 1), (2048, height, 3), size=(900, 3)).tolist():
        draw.ellipse((x-r, y-r, x+r, y+r), (43, 99, 154))
    return img


def display() -> Image.Image:
    """UV0 uses a normal and a focus band plus one shared image on all four lower terminals."""
    wall = grid(683)
    d = ImageDraw.Draw(wall)
    mono = ImageFont.truetype("C:/Windows/Fonts/consolab.ttf", 24)
    for x, label, detail in ((116, "SECTOR 07   /   PATROL", "09.114    +    04.681"),
                             (1412, "ISD   /   DEVASTATOR", "IMPERIAL I    //    1 600 M")):
        d.text((x, 63), label, CYAN, font=mono)
        d.text((x, 586), detail, CYAN, font=mono)
        d.line([(x, 109), (x+468, 109), (x+519, 153), (x+519, 571), (x, 571)], BLUE, 3)
        d.line([(x, 109), (x+123, 109)], ICE, 4)
        for i in range(10):
            d.line((x, 146+i*43, x+17, 146+i*43), BLUE, 3)
        for i in range(4):
            d.rectangle((x+425+i*23, 71, x+441+i*23, 83), CYAN if i < 3 else BLUE)
    for radius in (69, 143, 208):
        box = (380-radius, 339-radius, 380+radius, 339+radius)
        d.ellipse(box, outline=BLUE, width=2)
        d.arc(box, 255, 302, CYAN, 4)
    d.line([(186, 519), (263, 380), (368, 297), (539, 225), (570, 145)], CYAN, 2)
    for x, y, size in ((368, 297, 144), (263, 380, 97), (409, 453, 92), (539, 225, 68)):
        isd(d, x, y, size, 36)
    for x, y in ((226, 215), (546, 398), (446, 177), (187, 519)):
        d.polygon([(x-7, y), (x, y-7), (x+7, y), (x, y+7)], ICE)
    isd(d, 1670, 345, 409, 55)
    for y in (159, 532):
        d.line((1460, y, 1870, y), BLUE, 2)
        for x in range(1460, 1871, 41):
            d.line((x, y-4, x, y+4), CYAN, 2)
    for x in (95, 1953):
        d.line((x, 50, x, 628), BLUE, 3)
    for y in (45, 630):
        d.line((95, y, 1953, y), BLUE, 2)
        d.line((805, y, 1243, y), CYAN, 4)
    # The 3.57 x 1.49 m wall stretches a .937 x .347 rectangle of the square atlas.
    center(wall, cog(370).resize((370, 329), LANCZOS), 1024, 230, ICE)
    center(wall, lettering("IMPERIAL", 620, 95), 1024, 470, ICE)
    center(wall, lettering("FLEET COMMAND", 724, 63), 1024, 572, CYAN)
    focus = wall.copy()
    ImageDraw.Draw(focus).rectangle((79, 20, 1969, 656), outline=CYAN, width=11)
    lower = grid(683)
    center(lower, cog(354), 1024, 342, CYAN)
    d = ImageDraw.Draw(lower)
    for direction in (-1, 1):
        for y in (192, 492):
            d.line((1024+direction*226, y, 1024+direction*884, y), CYAN, 4)
        isd(d, 1024+direction*555, 342, 340, -90*direction)
    atlas = Image.new("RGB", (2048, 2048))
    for band, top in ((wall, 0), (focus, 683), (lower, 1365)):
        atlas.paste(band, (0, top))
    return atlas


def holotable(native: A.Native) -> Image.Image:
    """One symmetric instrument for the near panels and the mirrored pairs at distance."""
    image = F.top(native.parts((TABLE, TEX))).convert("RGB")
    image.paste(TABLE_DARK, (0, TABLE_TOP, 1024, 1024))
    w, h = TABLE_SIZE
    y, x = np.indices((h * 3, w * 3), dtype=np.float32) + .5
    x, y = abs(x / 3 - w / 2), abs(y / 3 - h / 2)
    r = np.hypot(x, y)
    a = np.arctan2(y, x)
    field = np.exp(-((x / 108)**2 + (y / 45)**2))
    rgb = TABLE_DARK + field[..., None] * np.array([3, 32, 54])
    rgb[(x % 14 < 1) | (y % 14 < 1)] += (1, 12, 18)
    rgb[(abs(r - 43) < 1) | (abs(r - 57) < 1)] = (36, 126, 169)
    rgb[(abs(r - 47) < 1.6) & (np.cos(12*a) > -.6)] = (97, 209, 241)
    rgb[(r > 51) & (r < 54) & (np.cos(48*a) > .75)] = (62, 157, 201)
    rgb[(r > 50) & (r < 58) & (np.cos(12*a) > .96)] = (176, 230, 244)
    # Side range scales, brackets and targets are paired about both axes.
    rgb[(x > 65) & (x < 145) & ((y < 1) | (abs(y-32) < 1))] = (48, 124, 163)
    rgb[(x > 68) & (x < 142) & (x % 10 < 2) & (abs(y-30) < 4)] = CYAN
    rgb[(x > 148) & (x < 152) & (y < 36)] = (75, 183, 214)
    rgb[(abs(abs(x-106)+y-13) < 1.6) | ((abs(x-106) < 2) & (y < 4))] = CYAN
    rgb[(x > 72) & (x < 140) & (x % 14 < 8) & (abs(y-44) < 2)] = (62, 157, 201)
    canvas = Image.fromarray(np.rint(rgb).astype("uint8"))
    center(canvas, cog(228), canvas.width//2, canvas.height//2, (191, 237, 251))
    canvas = canvas.resize(TABLE_SIZE, LANCZOS)
    canvas.paste(canvas.crop((0, 0, w//2, h)).transpose(Image.Transpose.FLIP_LEFT_RIGHT), (w//2, 0))
    image.paste(canvas, (TABLE_CENTER[0] - w//2, TABLE_CENTER[1] - h//2))
    return image


def deck_mask() -> Image.Image:
    """Separate islands for the entry, control center, armory and two side rails."""
    mask = Image.new("L", (1024, 1024))
    d = ImageDraw.Draw(mask)
    for x, direction in ((79, 1), (945, -1)):
        for i in range(5):
            u = x + i * 71 * direction
            d.polygon([(u, 345), (u+36*direction, 345), (u+69*direction, 384),
                       (u+36*direction, 423), (u, 423), (u+33*direction, 384)], 255)
    center(mask, cog(106), 512, 384, 255)
    center(mask, lettering("FLEET CONTROL", 851, 76), 512, 512, 255)
    center(mask, lettering("ARMORY", 420, 76), 256, 640, 255)
    for x, sign in ((0, 1), (512, -1)):
        for y in (854, 932):
            d.rectangle((x+27, y, x+485, y+6), 255)
        for i in range(8):
            u = x + 47 + i * 55
            d.polygon([(u-14*sign, 925), (u+14*sign, 868), (u+46*sign, 868), (u+18*sign, 925)], 255)
    return mask


def brushed(mask: Image.Image, seed: int) -> tuple[Image.Image, Image.Image, Image.Image]:
    """Use one paint boundary for color, coverage, edge normals, occlusion and roughness."""
    coverage = np.asarray(mask, np.float32) / 255
    height = np.asarray(mask.filter(ImageFilter.GaussianBlur(1.35)), np.float32) / 255
    rng = np.random.default_rng(seed)
    wear = rng.standard_normal(coverage.shape, dtype=np.float32)
    pits = np.clip(-wear - 1.8, 0, 1)
    dy, dx = np.gradient(height - pits * .15)
    paint = np.array([227, 181, 69]) + (wear * 7 - pits * 46)[:, :, None]
    rough = 176 + wear * 7 + pits * 40 - height * 17
    packed = np.stack([128 - dx * 135, 128 - dy * 135, 254 - 44 * pits, rough], axis=2)
    alpha = 255 * coverage * (1 - pits * .7)
    return tuple(Image.fromarray(np.rint(v).clip(0, 255).astype("uint8")) for v in (paint, alpha, packed))


def deck() -> dict:
    base, alpha, packed = brushed(deck_mask(), DECK)
    base.putalpha(8)
    return {DECK: base, ALPHA: alpha, PACKED: packed}


def decals() -> dict:
    """Replace the skull and propaganda islands, retaining bay numerals and their original UVs."""
    mask = Image.new("L", (1024, 1024))
    center(mask, cog(428), 225, 462, 255)
    center(mask, lettering("1", 88, 272), 62, 856, 255)
    center(mask, lettering("2", 211, 272), 386, 856, 255)
    for x in (115, 349):
        center(mask, cog(196), x, 115, 255)
    center(mask, lettering("IMPERIAL", 477, 72), 743, 64, 255)
    center(mask, lettering("NAVY", 272, 72), 743, 158, 255)
    d = ImageDraw.Draw(mask)
    for y in (240, 657):
        d.rectangle((490, y, 988, y+16), 255)
    center(mask, cog(326), 739, 455, 255)
    base, alpha, packed = brushed(mask, DECAL)
    base.putalpha(alpha)
    x, y, ao, rough = packed.split()
    blank = Image.new("L", x.size)
    return {DECAL: base, NORMAL: Image.merge("RGB", (x, y, blank)),
            ORM: Image.merge("RGBA", (Image.new("L", x.size, 10), rough, ao, blank))}


def banners() -> dict:
    emblem = Image.new("L", (1024, 1024))
    center(emblem, cog(818), 512, 512, 255)
    flag = Image.new("RGB", emblem.size, (22, 25, 30))
    d = ImageDraw.Draw(flag)
    for x in (0, 992):
        d.rectangle((x, 0, x + 31, 1023), (196, 149, 61))
        d.rectangle((x+9, 0, x+16, 1023), (22, 25, 30))
    center(flag, cog(548), 512, 512, (225, 228, 226))
    return {FLAG: flag, GLOBE: emblem, WINGS: emblem.point(lambda v: 255-v)}


def artwork(native: A.Native) -> dict:
    images = {SCREEN: display(), TABLE: holotable(native)} | deck() | decals() | banners()
    require(images.keys() == TEXTURES, "Incomplete bridge texture set")
    return images


def resources(native: A.Native, pack: A.Archive, proc) -> dict:
    check_bindings(native, pack)
    changes = {}
    for identity, image in artwork(native).items():
        key = identity, TEX
        raw = native.parts(key)[0]
        # Match the three deck maps at 1024, including the formerly half-sized BC4 opacity.
        size = (512, 512) if identity == ALPHA else image.size
        require(key not in pack and V.dimensions(raw)[:2] == size, f"Bridge template drift {identity:016x}")
        if identity == ALPHA:
            require(V.u(raw, 320) == 80, "Native deck opacity format")
            parts = F.opacity_chain(raw, image, proc)
        else:
            parts = F.dds.encode_chain(raw, image.convert("RGBA"), 83 if identity == NORMAL else 98, proc)
        V.check(parts)
        changes[key] = P.Generated(parts)
    return changes
