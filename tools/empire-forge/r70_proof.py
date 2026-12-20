"""Offline image plates from the serialized deltas and real frame references."""
from __future__ import annotations

from functools import lru_cache
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import r70_assets as A
from r70_assets import MAT, TEX, UNIT, P, V, require
import r70_finish as F
import r70_fleet as fleet
import r70_motion as motion
import r70_mesh as M
import r70_pose as B
import r70_preserve as pins
import r70_render as R
import r70_title as title
import r70_verify as check

RENDERS = A.STAGE / "renders"
INK, DIM, ACCENT = "#f0f4f6", "#a5b4c1", "#f0c36d"
BG, CARD = "#0a1018", (22, 30, 40)
RESIZE = Image.Resampling.LANCZOS
OT = ("61b31723", "261c4a52", "OT Stormtrooper")
SCOUT = ("55fd699b", "289884f4", "Biker Scout")
KX = ("fde8f657", "a8bf0ccb", "KX security droid")
JUMP = ("ae5978b1", "d2a83ca7", "Jumptrooper")
GUARD = ("30e54b57", "6809ad22", "Royal Guard")
CLONE = ("fd456de0", "085838c1", "501st Phase II")
PURGE = ("01c2a674", "dcce533f", "Purge clone")
WET = ("5f075dc5", "fdb93622", "Rain cape")
GUNNER = ("fb4b1254", "affb955b", "Pauldron gunner")
MUD = ("23d0e15c", "f06ad8d7", "Mud Commando")
PILOT = ("05e56ee5", "93ad3833", "TIE pilot")
ROSTER = (
    ("Stormtrooper equipment", [OT, ("5bb4bbb0", "da8bbeaa", "Recon"), GUNNER,
        ("c7a5782f", "9e987d5e", "Heavy gunner"), ("ecabadbf", "529efe65", "Marksman"),
        ("a9a71fe7", "b19d6c0a", "Veteran")]),
    ("Field equipment", [SCOUT, ("1d20d6ee", "48226e8f", "Scout"), MUD, WET,
        ("9c0bbe91", "a5574ac2", "Bulwark"), ("242702a5", "37442029", "Commandant")]),
    ("Heavy armor and flight gear", [JUMP, ("f34064ac", "97d7668f", "Orbital jump"),
        ("a45385cd", "c1611ac9", "Demolition"), ("8c83c789", "fd428984", "Pyre"),
        ("1d60fc90", "5aaf5d66", "Hoth recon"), PILOT]),
    ("Droids, guards and clones", [("d2c578e1", "d11da85b", "K-2SO"), KX, GUARD, CLONE, PURGE,
        ("f8fadb6c", "24e765ba", "Purge airborne")]),
    ("Shared Armory slots", [("cb7e9736", "ec49526f", "Parade"),
        ("b08e0939", "95ac1cfd", "Veteran"), ("f7e6f127", "8d06ea5a", "Early Empire"),
        ("aed67d10", "d05754cd", "Shadow Paragon"), ("09b08ec4", "7fa97f66", "Riot control"),
        ("b028b970", "542c752e", "Crimson Sentinel")]),
    ("Specialists and officers", [("16eeb860", "f646f083", "Frontier marshal"),
        ("b482b460", "24fdb2c0", "Sector marshal"), ("5d0d8002", "0b66fc55", "Elite squad"),
        ("38aa207d", "203f720c", "Med-Corps"), ("f4598295", "1805a245", "Coruscant"),
        ("4a545f06", "ee2e3efa", "Scarif, unchanged")]),
    ("Shoulders and shared equipment", [("38aa207d", "203f720c", "Med-Corps"),
        ("9f73133e", "2f51d8dc", "Shock commander"), ("c9d2ad39", "4e8f9f4f", "Commander"),
        ("2d1dd830", "b1d021ff", "Incinerator"), GUNNER, ("c7a5782f", "9e987d5e", "Heavy gunner")]),
)


@lru_cache(None)
def font(size, face):
    return ImageFont.truetype(str(Path("C:/Windows/Fonts") / (face + ".ttf")), size)


def text(img, xy, value, size=18, color=INK, face="seguisb", anchor="lt"):
    ImageDraw.Draw(img).text(xy, value, fill=color, font=font(size, face), anchor=anchor)


def page(title_text, sub, width, height, section="ARMORY", foot=None):
    img = Image.new("RGB", (width, height + 155), BG)
    d = ImageDraw.Draw(img)
    d.rectangle((28, 25, 32, 87), fill=ACCENT)
    text(img, (51, 21), title_text, 36)
    text(img, (52, 70), sub, 18, DIM, "segoeui")
    text(img, (width - 28, 27), "EMPIREDIVERS    /    " + section, 19, ACCENT, "consolab", "rt")
    text(img, (width - 28, 59), "25480438   /   2026.12.20-r70", 17, DIM, "consola", "rt")
    d.line((28, height + 112, width - 28, height + 112), fill="#364455")
    text(img, (28, height + 126), foot or
         "Offline mesh readback    /    UV0 albedo and vertex normals    /    Synthetic poses    /    No game capture",
         16, DIM, "segoeui")
    return img


def publish(img, name):
    path = RENDERS / (name + ".png")
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, compress_level=6)
    with Image.open(path) as check_image:
        require(check_image.size == img.size, "Output render size")
        check_image.verify()
    print(name, flush=True)
    return path


def frame(index):
    with Image.open(A.CAPTURE / "frames" / f"frame_{index:06d}.jpg") as f:
        require(f.size == (2560, 720), "Unknown recording dimensions")
        return f.convert("RGB")


def body(archive, kits, ids, build=0, pose=None):
    units = [name for k in ids for name in sorted(A.units(kits[k], build))]
    parts = [s for n in units for s in M.surfaces(archive[n, UNIT].parts())]
    require(len(units) == len(set(units)) and parts, ids)
    return B.pose(parts, pose) if pose else parts


def views(archive, parts, size, yaw, modes=("lit",), pitch=0, center=None, scale=None, aa=1):
    w, h = size
    if center is None:
        center = (0, 0, .946)
    if not scale:
        scale = 2.054
    out = R.render(parts, archive, (w * aa, h * aa), center, scale, yaw, pitch, modes, CARD)
    return [im.resize(size, RESIZE) for im in out] if aa > 1 else out


def tier_sheet(profile, archive, kits):
    cases = (OT, SCOUT, KX, GUARD, CLONE, WET)
    w, h, stride = 245, 374, 249
    img = page("Armor surfaces   /   " + profile, "Lit material, silhouette, albedo and view-space normals",
               56 + len(cases) * stride, 4 * (h + 31) + 45, "PROFILES")
    for col, (k, hat, name) in enumerate(cases):
        x = 28 + col * stride
        text(img, (x + 4, 106), name, 20, ACCENT)
        text(img, (x + 4, 133), f"{k}  /  {hat}", 16, DIM, "consola")
        model = body(archive, kits, (k, hat), pose="relaxed")
        modes = ("lit", "silhouette", "albedo", "normal")
        for i, im in enumerate(views(archive, model, (w, h), 24, modes, aa=2)):
            y = 158 + i * (h + 31)
            img.paste(im, (x, y))
            text(img, (x + 6, y + h + 6), modes[i].upper(), 15, DIM, "consola")
    publish(img, "profiles/" + profile)


def roster(archive, kits):
    w, h, stride = 298, 444, 303
    for idx, (label, cases) in enumerate(ROSTER, 1):
        img = page(label, "Front, bent arms and rear view   /   Body builds 0, 1 and 0   /   Full",
                   56 + len(cases) * stride, 3 * (h + 5) + 78)
        for col, (k, hat, name) in enumerate(cases):
            x = 28 + col * stride
            text(img, (x + 4, 109), name, 21, ACCENT)
            text(img, (x + 4, 139), f"{kits[k]['name'].split()[0]}   {k}  /  {hat}", 16, DIM, "consola")
            for i, (b, pose, angle) in enumerate([(0, "relaxed", 15), (1, "raised", 40), (0, "step", 158)]):
                model = body(archive, kits, (k, hat), b, pose)
                im, = views(archive, model, (w, h), angle, scale=2.14 if i == 1 else 2.07, aa=2)
                img.paste(im, (x, 171 + i * (h + 5)))
        publish(img, "roster-" + str(idx))


def helmets(stock, archive, kits):
    cases = (("261c4a52", "Tactical"), ("affb955b", "Pauldron"), ("93ad3833", "TIE pilot"),
             ("6478678e", "TIE standalone"), ("8166c1cc", "Probe recon"), ("5aaf5d66", "Hoth"),
             ("056848e9", "Snowtrooper"), ("d11da85b", "K-2SO"),
             ("289884f4", "Biker Scout"), ("9f3f8a17", "Amber Scout"), ("930dc02f", "Inquisitorius"),
             ("1805a245", "Coruscant"), ("085838c1", "501st"), ("dcce533f", "Purge clone"),
             ("24e765ba", "Airborne"), ("6809ad22", "Guard"),
             ("d2a83ca7", "Jumptrooper"), ("97d7668f", "Orbital jump"), ("529efe65", "Marksman"),
             ("da8bbeaa", "Recon"), ("b19d6c0a", "Veteran"), ("9e987d5e", "Gunner"),
             ("203f720c", "Med-Corps"), ("4e8f9f4f", "Commander"))
    size = 260
    require(len(cases) % 8 == 0, "Incomplete helmet sheet")
    for batch in range(len(cases) // 8):
        img = page("Helmet fit and pitch", "Same camera and scale for both revisions   /   Full",
                   56 + 4 * (size + 5) + 4 * (size + 5) + 22, 4 * (size + 47) + 44, "HELMETS")
        for col in range(2):
            for row in range(4):
                k, label = cases[8 * batch + 4 * col + row]
                x = 28 + col * (4 * (size + 5) + 22)
                y = 109 + row * (size + 47)
                text(img, (x + 3, y), label, 20, ACCENT)
                text(img, (x + size + 7, y + 2), f"{k}   /   {kits[k]['name']}", 17, DIM, "consola")
                for j, (resources, angle) in enumerate(((stock, 84), (archive, 84), (archive, 24), (archive, 145))):
                    model = body(resources, kits, [k])
                    im, = views(resources, model, (size, size), angle, pitch=-6, center=(0, 0, 1.724),
                                scale=.488, aa=2)
                    img.paste(im, (x + j * (size + 5), y + 32))
                    text(img, (x + j * (size + 5) + 8, y + 41), "r69" if j == 0 else "r70", 14,
                         DIM if j == 0 else ACCENT, "consolab")
        publish(img, f"helmets-{batch + 1}")


def compare(archive, stock, kits):
    scenes = (SCOUT, KX, GUNNER, JUMP, MUD, GUARD)
    w, h = 290, 443
    img = page("Armory comparison", "Same pose, body type, camera and scale in each pair   /   Full",
               56 + 3 * (2 * w + 28), 2 * (h + 84) + 5)
    for i, (k, hat, label) in enumerate(scenes):
        x, y = 28 + (i % 3) * (2 * w + 28), 105 + (i // 3) * (h + 84)
        text(img, (x, y), label, 22, ACCENT)
        text(img, (x + w, y + 4), k + "   /   " + hat, 16, DIM, "consola")
        for j, resources in enumerate((stock, archive)):
            model = body(resources, kits, (k, hat), pose="relaxed")
            im, = views(resources, model, (w, h), 153 if k == JUMP[0] else 21, aa=2)
            img.paste(im, (x + j * (w + 5), y + 34))
            text(img, (x + j * (w + 5), y + h + 43), "r69" if j == 0 else "r70", 17,
                 DIM if j == 0 else INK, "consolab")
    publish(img, "before-after")


def icons(stock, kits):
    reference = frame(2347)
    boxes = {"c25abb74": (779, 316, 894, 429), "5c3087d2": (911, 449, 1027, 562),
             "ef6d2ad3": (1045, 449, 1160, 562)}
    selections = {k for k, kit in kits.items() if kit["kind"] == 1 and "LEGO" in (kit["title"] or "")}
    require(len(selections) == 7 and boxes.keys() <= selections, "Compact helmet population")
    sheet = page("Armory icon framing", "Frame 2347 and fitted renders of the same helmets", 1360, 815, "UI HANDOFF",
                 "The right column is a proposed UI image. The camera, original geometry and preview cache are unchanged.")
    sheet.paste(reference.crop((757, 157, 1198, 581)).resize((573, 551), RESIZE), (28, 143))
    text(sheet, (28, 108), "CAPTURE   /   R69", 17, ACCENT, "consolab")
    text(sheet, (649, 108), "SELECTOR", 17, DIM, "consolab")
    text(sheet, (911, 108), "CAPTURE", 17, DIM, "consolab")
    text(sheet, (1129, 108), "PROPOSED", 17, ACCENT, "consolab")
    catalog = A.SESSION / "catalogue/item-catalog.json"
    mix = {f"{v['itemId']:08x}": v["mixId"] for v in P.read(catalog)["items"]}
    require(selections - mix.keys() == {"4db09ca4"}, "Recheck CM-09 duplicate in session catalog")
    records = {}
    for k in [*boxes, *sorted(selections - boxes.keys())]:
        model = body(stock, kits, [k])
        vertices = np.concatenate([s.xyz for s in model])
        anchor = (vertices.min(0) + vertices.max(0)) * .5
        preview, = views(stock, model, (848, 848), 29, ("icon",), -3, anchor, 1.3)
        bounds = preview.getchannel("A").getbbox()
        require(min(bounds[:2]) > 0 and max(bounds[2:]) < 848, "Source crop clipped")
        piece = preview.crop(bounds)
        piece.thumbnail((438, 438), RESIZE)
        tile = Image.new("RGBA", (512, 512))
        tile.paste(piece, ((512 - piece.width) // 2, (512 - piece.height) // 2))
        output = publish(tile, "icons/" + k)
        n, = A.units(kits[k])
        alpha = tile.getchannel("A").getbbox()
        require(min(*alpha[:2], 512 - alpha[2], 512 - alpha[3]) >= 37, "Icon safe area")
        records[k] = dict(unit=f"{n:016x}", base=kits[k]["name"], frame2347Box=boxes.get(k),
                          catalogMixId=f"{mix[k]:016x}" if k in mix else None, kind=2,
                          bindCenterMetres=anchor.tolist(), widthMetres=float(np.ptp(vertices[:, 0])),
                          alphaBounds=alpha,
                          icon=output.relative_to(A.STAGE).as_posix(), sha256=V.digest(output))
        if k in boxes:
            y = 144 + list(boxes).index(k) * 216
            text(sheet, (649, y + 50), kits[k]["name"].split()[0], 26)
            text(sheet, (649, y + 91), k, 19, ACCENT, "consola")
            text(sheet, (649, y + 123), f"{n:016x}", 17, DIM, "consola")
            sheet.paste(reference.crop(boxes[k]).resize((195, 195), RESIZE), (911, y))
            proposal = Image.new("RGB", (195, 195), (49, 51, 55))
            icon = tile.resize(proposal.size, RESIZE)
            proposal.paste(icon, (0, 0), icon)
            sheet.paste(proposal, (1129, y))
    storm = body(stock, kits, ["261c4a52"])
    normal = float(np.ptp(np.concatenate([s.xyz for s in storm])[:, 0]))
    for cell in records.values():
        cell["widthRatioToTactical"] = cell["widthMetres"] / normal
        cell["relativeImageScale"] = normal / cell["widthMetres"]
    text(sheet, (28, 735), "HELMET WIDTH", 18, ACCENT, "consolab")
    text(sheet, (28, 773), f"Compact LEGO   {records['5c3087d2']['widthMetres'] * 1000:.0f} mm", 22)
    text(sheet, (28, 811), f"B-01 Tactical   {normal * 1000:.0f} mm", 22)
    text(sheet, (649, 820), "All seven PNGs have a minimum 37 px safe area at 512 px.", 20, DIM, "segoeui")
    publish(sheet, "icon-framing")
    A.save(A.STAGE / "thumbnail-audit.json", {
        "frame": 2347, "source": "r69", "cells": records, "tacticalWidthMetres": normal,
        "catalog": P.pin(catalog),
        "framing": "For a helmet-only thumbnail preview, fit the projected head around its own center. "
                   "Relative scale estimates use the original Tactical width. Leave gameplay scale unchanged. "
                   "The second CM-09 selector has no separate mix ID in this session.",
        "mapping": "Cell order inferred from the Armory recording and the preview cache. Shared helmets can look identical.",
        "state": "PNG candidates only. No runtime binding.",
        "reason": "The Armory caches generated previews by mix ID. No per-item TEX override was found. "
                  "An equipment-specific framing change must leave the compact rigs and world camera untouched."})


def title_screen(native):
    shot = frame(1502).crop((640, 0, 1920, 720))
    original = F.top(native.parts((title.LOGO, TEX)))
    x0, y0, x1, y1 = original.getchannel("A").getbbox()
    # Use the observed visible wordmark width to estimate the uncropped texture quad.
    scale = 282 / (x1 - x0)
    rect = round(640 - (x0 + x1) * scale / 2), round(51 - (y0 + y1) * scale / 2)
    size = round(original.width * scale), round(original.height * scale)
    rows = page("Optional title textures", "Observed center viewport and decoded patch 1077   /   Same positions",
                1352, 3 * 402 + 44, "TITLE", "Offline composite from frame 1502. The prompt and legal text stay in the game UI.")
    for i, profile in enumerate(["capture", *F.PROFILES]):
        mock = shot.copy()
        if i:
            data = A.read_pack(check.folder(profile, True))
            art, logo = [F.top(data[n, TEX].parts()) for n in (title.BACKDROP, title.LOGO)]
            require(art.width / art.height == 8 / 3 and logo.getchannel("A").getextrema() == (0, 255),
                    "Logo alpha or backdrop aspect")
            if profile == "full":
                publish(logo, "wordmark")
            mock.paste((0, 0, 0), (0, 0, 1280, 100))
            mock.paste(art.convert("RGB").resize((1280, 480), RESIZE), (0, 100))
            resized = logo.resize(size, RESIZE)
            mock.paste(resized, rect, resized)
            if profile == "full":
                publish(mock, "title-viewport")
        x, y = 28 + (i % 2) * 656, 109 + (i // 2) * 402
        text(rows, (x, y), "r69   /   frame 1502" if i == 0 else "r70   /   " + profile, 17,
             DIM if i == 0 else ACCENT, "consolab")
        rows.paste(mock.resize((640, 360), RESIZE), (x, y + 26))
    publish(rows, "title-variants")

def review(archive, kits):
    """Include every affected selector ID in the index, even if two kits share visible surfaces."""
    fit = P.read(check.PROOF / "full.json")["fit"]
    for kind, cols, rows, w, h in (("body", 8, 5, 190, 273), ("helmet", 9, 7, 177, 172)):
        keys = sorted(a.split("/")[0] for a, record in fit["assemblies"].items()
                      if a.endswith("/0") and ("hands" in record) == (kind == "body"))
        group = rows * cols
        for i in range(0, len(keys), group):
            selections = keys[i:i + group]
            height = ((len(selections) + cols - 1) // cols) * (h + 51)
            sheet = page("Changed selectors   /   " + kind, "Shared geometry is shown once for each affected kit ID.",
                         56 + (w + 5) * cols, 6 + height, "INDEX")
            for j, k in enumerate(selections):
                x = 28 + (w + 5) * (j % cols)
                y = 108 + (h + 51) * (j // cols)
                if kind == "helmet":
                    im, = views(archive, body(archive, kits, [k]), (w, h), 25, center=(0, 0, 1.727),
                                scale=.497, aa=2)
                else:
                    im, = views(archive, body(archive, kits, [k], pose="relaxed"), (w, h), 11,
                                center=(0, 0, .875), scale=1.915, aa=2)
                sheet.paste(im, (x, y))
                text(sheet, (x + 4, y + h + 7), str(kits[k]["name"]).split()[0][:14], 16)
                text(sheet, (x + 4, y + h + 28), k, 14, ACCENT, "consola")
            publish(sheet, f"index/{kind}-{i // group + 1}")


def match_native(archive, native):
    # The deep-space helmet retains a native detail material.
    name = 0x205590a2662240bc
    key = name, MAT
    if key not in archive:
        archive[key] = P.Generated(native.parts(key))
    for slot, n in V.textures(archive[key].parts()[0]):
        if slot in (V.DIFFUSE, F.CLONE_DIFFUSE) and n and (n, TEX) not in archive:
            archive[n, TEX] = P.Generated(native.parts((n, TEX)))

def ship_plates(stock, archive, native):
    numbers = P.read(A.STAGE / "ship-geometry-audit.json")
    sheet = page("Star Destroyer hulls", "Upper orbit and bridge fleet   /   Camera scale fixed within each row",
                 1816, 3 * 347 + 82, "FLEET", "Offline geometry readback. Normals use view space. Engine brightness needs a D3D12 check.")
    for j, (n, name) in enumerate(((motion.VISTA, "Vista"), (motion.EXTERIOR, "Exterior"),
                                    (motion.FLEET, "Bridge fleet"))):
        stats = numbers[f"{n:016x}"]
        y = 145 + j * 347
        index = 9 if n == motion.FLEET else 6
        header = f"{name}    /    {n:016x}    /    {stats['levels'][0]['lengthMetres']:.2f} m    /    " \
                 f"{len(stats['levels'])} LODs    /    {round(100 * stats['scale'])}%"
        text(sheet, (28, y), header, 19, ACCENT, "consolab")
        size = (433, 292)
        span = 254 if n == motion.FLEET else 483
        center = (0, 0, 44 if n == motion.FLEET else 80)
        yaw = -66 if n == motion.FLEET else 114
        for i, source in enumerate((stock, archive)):
            data = source[n, UNIT].parts()
            hull = fleet.surface(data, index)
            modes = ("lit",) if i == 0 else ("lit", "normal", "silhouette")
            for m, im in enumerate(views(source, [hull], size, yaw, modes, pitch=33, center=center, scale=span, aa=2)):
                sheet.paste(im, (28 + 442 * (i + m), y + 32))
    for i, name in enumerate(("R69   /   HULL", "R70   /   HULL", "R70   /   NORMALS", "R70   /   SILHOUETTE")):
        text(sheet, (28 + i * 442, 108), name, 18, DIM, "consolab")
    publish(sheet, "fleet-surfaces")

    lods = page("Hull detail by distance", "Each tile reads the visible hull from its own LOD descriptor.",
                1710, 1120, "FLEET", "Panels show hull lighting without emissive volumes or shadow passes.")
    for col, (n, label) in enumerate(((motion.EXTERIOR, "Exterior"), (motion.VISTA, "Vista"),
                                      (motion.FLEET, "Bridge fleet"))):
        data = archive[n, UNIT].parts()
        for i, level in enumerate(numbers[f"{n:016x}"]["levels"]):
            mesh = A.table(data[0], 100)
            hull, = [s for index in level["descriptors"] if A.u(data[0], mesh[index] + 36) != 14
                     for j, record in enumerate(fleet.C.native.groups(data[0], mesh[index])) if record[4]
                     for s in [fleet.surface(data, index, j)] if s.material in (fleet.HULL, fleet.BRIDGE_HULL)]
            x, y = 28 + col * 552, 111 + i * 184
            text(lods, (x, y), f"{label}   /   LOD {i}   /   {len(hull.faces):,} faces", 16, ACCENT, "consolab")
            yaw = -96 if n == motion.FLEET else 84
            dist = np.ptp(hull.xyz[:, 1])
            pivot = tuple((hull.xyz.min(0) + hull.xyz.max(0)) / 2)
            im, = views(archive, [hull], (545, 153), yaw, pitch=7, scale=dist * .376, center=pivot, aa=2)
            lods.paste(im, (x, y + 22))
    for col, idx in enumerate((4825, 4842)):
        x = 28 + 552 * col
        lods.paste(frame(idx).crop((800, 126, 1940, 670)).resize((545, 281), RESIZE), (x, 891))
        text(lods, (x, 853), "R69   /   PLAYTEST FRAME " + str(idx), 18, DIM, "consolab")
    publish(lods, "fleet-lods")
    key = motion.IDLE, motion.ANIM
    original = native.parts(key)[0]
    corrected = archive[key].parts()[0]
    motion.check(original, corrected)
    duration, positions = motion.positions(original, motion.BOSS)
    first = [s.xyz(original)[1] for s in positions]
    last = [s.xyz(corrected)[1] for s in positions]
    plot = page("Orbital idle translation", "Local fore-aft track of the exterior ship   /   55a8d3252bb34dde",
                1600, 775, "ANIMATION",
                "Motion from clip data only. Scripted actor movement, camera movement and transitions are outside this measurement.")
    d = ImageDraw.Draw(plot)
    x0, x1, y0 = 145, 1520, 465
    for tick in range(-100, 101, 50):
        y = y0 - tick * 2.65
        d.line((x0, y, x1, y), fill="#2e3c4c")
        text(plot, (x0 - 20, y), f"{tick} m", 19, DIM, "consola", "rm")
    for second in (0, 5, 10, 15, 20):
        x = x0 + second * (x1 - x0) / duration
        d.line((x, 200, x, 730), fill="#263444")
        text(plot, (x, 754), f"{second} s", 19, DIM, "consola", "mt")
    for track, color in ((first, ACCENT), (last, "#75e1d8")):
        d.line([(x0 + p.time * (x1 - x0) / duration, y0 - value * 2.65)
                for p, value in zip(positions, track)], fill=color, width=5)
    text(plot, (x0, 125), f"R69    {np.ptp(first):.2f} m span", 23, ACCENT, "consolab")
    text(plot, (x0 + 500, 125), f"R70    {np.ptp(last):.2f} m span", 23, "#75e1d8", "consolab")
    text(plot, (x1, 125), f"{len(positions)} keys  /  {duration:.2f} s", 21, INK, "consola", "rt")
    text(plot, (x0, 815), "Both animation banks retain the timing, lateral track, vertical track, rotation and events.",
         22, INK, "segoeui")
    publish(plot, "idle-motion")


def flight_gear(stock, archive, kits):
    plate = page("Jumptrooper flight gear", "Full   /   Same rear camera for both revisions",
                 1680, 906, "ARMORY")
    for row, (k, hat, _) in enumerate((JUMP, ("f34064ac", "97d7668f", "Orbital jump"))):
        y = 114 + 450 * row
        for i, (resources, build, angle, view) in enumerate((
                (stock, 0, 178, "r69"), (archive, 0, 178, "r70"),
                (archive, 1, 143, "r70 lean"), (archive, 0, 34, "r70 breather"))):
            x = 28 + 407 * i
            text(plate, (x, y), f"{kits[k]['name'].split()[0]}    /    {view}", 20, ACCENT if i else DIM)
            helmet = i == 3
            mesh = body(resources, kits, [hat] if helmet else [k], build, "relaxed")
            image, = views(resources, mesh, (402, 395), angle, center=(0, 0, 1.722) if helmet else (0, -.17, 1.415),
                           scale=.465 if helmet else .82, aa=2)
            plate.paste(image, (x, y + 35))
    publish(plate, "flight-gear")


def drift_plate():
    """Use integer template matches from the short interval before the bridge camera pans."""
    anchors = [("Bow panel", 1162, 294), ("Upper deck", 1250, 294), ("Bridge", 1329, 235),
               ("Stern", 1332, 336), ("Port mount", 1122, 168), ("Starboard mount", 1565, 183),
               ("Distant ship", 1050, 229), ("Terrain", 1208, 449)]
    frames = range(4826, 4830)
    images = {n: frame(n) for n in frames}
    luminance = [np.asarray(i.convert("L"), dtype=float) for i in images.values()]
    rows = []
    for label, x, y in anchors:
        ref = luminance[0][y - 10:y + 10, x - 20:x + 20]
        ref = (ref - ref.mean()) / ref.std()
        offsets = []
        for img in luminance:
            area = img[y - 22:y + 22, x - 32:x + 32]
            tiles = np.lib.stride_tricks.sliding_window_view(area, ref.shape)
            score = (tiles * ref).mean((2, 3)) / tiles.std((2, 3))
            j, i = np.unravel_index(score.argmax(), score.shape)
            require(score[j, i] > .90 and j == 12, "Drift reference changed")
            offsets.append(dict(dx=int(i - 12), dy=int(j - 12), correlation=round(float(score[j, i]), 6)))
        dx = [o["dx"] for o in offsets]
        require((dx[0] == 0 and min(np.diff(dx)) >= 1) if len(rows) < 4 else not any(dx),
                "Drift direction or camera changed")
        rows.append(dict(label=label, x=x, y=y, offsets=offsets))
    A.save(check.PROOF / "r69-bridge-motion.json", dict(
        capture=A.CAPTURE.name, frames=list(frames), anchors=rows, box=[40, 20], radius=12,
        method="Zero-mean normalized correlation at integer pixel offsets relative to frame 4826.",
        result="Bow points left. Foreground hull panels shift right. Four controls are stationary.",
        limit="Screen motion cannot identify which entity, clip or script was active."))
    plate = page("Stern-first drift in the r69 recording", "Foreground Star Destroyer   /   Bow points left",
                 1490, 826, "FLEET", "The recording confirms the drift. The active animation and engine-driven motion need a live check.")
    draw = ImageDraw.Draw(plate)
    for n, top in ((4826, 126), (4829, 532)):
        text(plate, (28, top - 19), f"FRAME {n}", 16, ACCENT, "consolab")
        plate.paste(images[n].crop((938, 110, 1768, 486)), (28, top))
        for i, row in enumerate(rows):
            x, y = row["x"] - 910 + row["offsets"][n - 4826]["dx"], row["y"] + top - 110
            ink = ACCENT if i < 4 else "#75e1d8"
            draw.rectangle((x - 21, y - 11, x + 20, y + 10), outline=ink, width=2)
            draw.rectangle((x - 21, y - 30, x - 4, y - 12), fill=BG)
            text(plate, (x - 17, y - 28), str(i + 1), 14, ink, "consolab")
    text(plate, (901, 132), "Horizontal displacement in pixels", 26)
    for j, n in enumerate(frames):
        text(plate, (1194 + 75 * j, 202), str(n), 18, DIM, "consola", "mt")
    for i, row in enumerate(rows):
        y, ink = 247 + 56 * i, ACCENT if i < 4 else "#75e1d8"
        draw.line((901, y - 17, 1455, y - 17), fill="#283847")
        text(plate, (901, y), f"{i + 1}   {row['label']}", 20, ink)
        for j, offset in enumerate(row["offsets"]):
            value = offset["dx"]
            text(plate, (1194 + 75 * j, y), f"+{value}" if value else "0", 21, INK, "consolab", "mt")
    text(plate, (901, 730), "The hull shifts 5 to 8 px to the right.", 24, ACCENT)
    text(plate, (901, 779), "All four control points hold their positions.", 20, INK)
    text(plate, (901, 836), "40 × 20 px samples   /   ±12 px search radius", 19, DIM, "segoeui")
    text(plate, (901, 873), "Every normalized correlation exceeds 0.90.", 19, DIM, "segoeui")
    publish(plate, "r69-bridge-motion")


def beacon_plate():
    img = page("Stratagem line evidence", "Raw capture crops   /   Thin cyan warning markers and player call-in beams",
               1650, 955, "EFFECTS", "The line drawing below is a diagram of the staged Lua edit. No live change has been recorded.")
    examples = [(3518, (903, 0), "Enemy sortie"), (3885, (1155, 0), "TIE Cluster Bomb"),
                (3888, (1155, 0), "TIE Cluster Bomb"), (3652, (1110, 0), "Player beacon"),
                (3774, (1030, 0), "Player beacon"), (4333, (1030, 0), "Player beacon")]
    for i, (n, (u, v), kind) in enumerate(examples):
        x, y = 28 + i % 3 * 534, 106 + i // 3 * 365
        text(img, (x, y), f"FRAME {n}    /    {kind}", 18, ACCENT if i < 3 else DIM, "consolab")
        img.paste(frame(n).crop((u, v, u + 523, v + 326)), (x, y + 27))
    d = ImageDraw.Draw(img)
    text(img, (28, 860), "Chaos sortie marker", 24)
    text(img, (28, 906), "The r69 playtest shows a narrow warning line. The native beacon remains intact.", 19, DIM, "segoeui")
    text(img, (28, 945), "The staged edit uses a fixed 88 m core and four tapered edges. The ring keeps its 16 segments.",
         19, DIM, "segoeui")
    for x, label in ((1100, "R69"), (1410, "STAGED")):
        d.line((x, 1024, x, 858), fill=INK, width=3)
        d.ellipse((x - 88, 1007, x + 88, 1040), outline="#5cd1ea", width=2)
        for sign in (-1, 1):
            if x == 1100:
                for dx, y in ((33, 1013), (24, 944)):
                    d.line((x + dx * sign, 1024, x, y), fill="#60ccdb", width=2)
            else:
                d.line((x + sign * 34, 1024, x + sign * 24, 941, x + sign * 14, 858), fill="#60ccdb", width=2)
        text(img, (x + 60, 862), label, 17, ACCENT, "consolab")
    publish(img, "beacon-crops")


def main():
    stock = A.r69()
    native = A.Native()
    kits = A.selectors(stock)
    archive = {**stock, **check.read("full")}
    match_native(archive, native)
    for profile in F.PROFILES:
        with pins.at_tier(profile) as tier:
            tier_sheet(profile, {**tier.pack, **check.read(profile)}, kits)
    compare(archive, stock, kits)
    helmets(stock, archive, kits)
    roster(archive, kits)
    review(archive, kits)
    icons(stock, kits)
    title_screen(native)
    ship_plates(stock, archive, native)
    flight_gear(stock, archive, kits)
    drift_plate()
    beacon_plate()


if __name__ == "__main__":
    main()
