"""Weather equipment, the jump pack, ceremonial dress and Phase II pairing."""
from __future__ import annotations

from dataclasses import replace

import numpy as np

import r70_shape as H
from r70_assets import MAT, TEX, V, require
from r70_finish import SEAL, CLONE_DIFFUSE, top
from r70_mesh import Surface, thin
from r70_roster import BASE, BOTH, Roster
from r70_storm import arm, belt, canisters, cuirass, lower, waist


def guard_mantle(plate: int, cloth: int, lining: int, trim: int) -> list[Surface]:
    """An open front yoke, raised gorget and pleated train down the back."""
    u, v = np.meshgrid(np.linspace(-1, 1, 57), np.linspace(0, 1, 13))
    a = np.pi + u * (np.pi - .83 + .56 * v)
    width = .245 - .126 * v ** 1.6
    depth = .196 - .085 * v ** 1.6
    z = 1.443 + .160 * v + (.045 * np.sin(a) ** 2 + .016 * np.cos(a)) * (1 - v)
    z += .033 * np.sin(np.pi * v) * np.sin(a) ** 4
    yoke = np.stack((-width * np.sin(a), depth * np.cos(a) - .030, z), axis=2)
    pieces = H.lined(yoke, cloth, lining, trim, "chest", .006)
    pieces.append(H.rounds([(1.535, .158, .142), (1.550, .158, .142),
                            (1.589, .126, .118), (1.611, .118, .110),
                            (1.615, .108, .104)], plate, "chest", 64, (0, -.023)))
    pieces.append(H.rounds([(1.552, .158, .143), (1.559, .152, .139)],
                           trim, "chest", 64, (0, -.023)))
    for side in (-1, 1):
        pieces.append(H.tube([(.121 * side, .079, 1.523), (.126 * side, .091, 1.526)],
                             [.018, .015], plate, "chest", 24))

    u, v = np.meshgrid(np.linspace(-1, 1, 81), np.linspace(0, 1, 26))
    wave = np.cos(7 * np.pi * u + .5 * v) + .25 * np.sin(11 * np.pi * u - v)
    # Sew the train just inside the back arc of the yoke. Let the folds
    # open out below that seam, keeping the entire breastplate uncovered.
    seam = np.linspace(-1, 1, 25)
    sx, sy, sz = [np.interp(u, seam, axis) for axis in yoke[0, 16:41].T]
    x = sx * v + .291 * u * (1 - v)
    y = (sy + .013) * v - (.411 - .095 * u ** 2) * (1 - v)
    y += .019 * (1 - v ** 4) * wave
    z = .415 + (sz + .013 - .415) * v + (.123 * u ** 2 + .014 * wave) * (1 - v) ** 3
    train = H.lined(np.stack((x, y, z), axis=2), cloth, lining, trim, "chest")
    pieces += [H.between(s, "hips", "chest", (s.xyz[:, 2] - 1.02) / .39) for s in train]
    return pieces


def guard_sash(r: Roster, b: int, plate: int, lining: int, trim: int) -> list[Surface]:
    pieces = [replace(s, material=lining if len(s.faces) == 277 else plate)
              for s in waist(r, b) if len(s.faces) in (277, 577, 630)]
    pieces.append(H.rounds([(1.012, .202, .179), (1.026, .210, .187),
                            (1.092, .197, .176), (1.106, .187, .171)],
                           lining, "spine1", 56, (0, -.019)))
    for z, x, y in [(1.023, .211, .188), (1.087, .200, .179)]:
        pieces.append(H.rounds([(z, x, y), (z + .007, x - .001, y - .001)],
                               trim, "spine1", 56, (0, -.019)))
    pieces += [H.box((0, .166, 1.059), (.111, .019, .078), .009, plate, "spine1"),
               H.box((0, .176, 1.059), (.089, .006, .057), .003, lining, "spine1"),
               H.tube([(0, .178, 1.059), (0, .183, 1.059)], [.024, .021], trim, "spine1", 32)]
    return pieces


def guard_panels(d: int, cloth: int, lining: int, trim: int) -> tuple[list[Surface], list[Surface]]:
    """Each side of each split follows one leg. Leave the front of the knee clear."""
    side = "l_" if d < 0 else "r_"
    tabard = []
    u, v = np.meshgrid(np.linspace(0, 1, 19), np.linspace(0, 1, 17))
    for face in (1, -1):
        x = d * (.002 + .023 * (1 - v) ** 2 + u * (.128 - .023 * v))
        pleat = .008 * np.cos(3 * np.pi * u) * (1.2 - v)
        y = face * (.173 + .031 * (1 - v) - .042 * u ** 2 + pleat) - .019
        z = 1.052 - (1 - v) * (.493 - .080 * u ** 2 + .010 * np.sin(np.pi * u))
        panel = np.stack((x, y, z), axis=2)
        if d == face:
            panel = panel[:, ::-1]
        for s in H.lined(panel, cloth, lining, trim, "hips"):
            weight = np.clip((1.015 - s.xyz[:, 2]) / .24, 0, 1)
            tabard.append(H.between(s, "hips", side + "thigh", weight if face == 1 else .60 * weight))

    u, v = np.meshgrid(np.linspace(-1, 1, 35), np.linspace(0, 1, 23))
    a = d * u * 1.24 - .34
    wave = .012 * np.cos(9 * a + .35 * v) * (1.2 - v)
    x = d * (.090 + (.114 + .079 * (1 - v) + wave) * np.cos(a)) * (1 - .14 * v ** 6)
    y = -.021 + (.155 + .047 * (1 - v) + wave) * np.sin(a) * (1 - .1 * v ** 6)
    z = 1.049 - (1 - v) * (.537 - .126 * np.sin(a) + wave)
    panels = H.lined(np.stack((x, y, z), axis=2), cloth, lining, trim, "hips")
    for s in panels:
        height = s.xyz[:, 2]
        follow = np.clip((1.022 - height) / .207, 0, 1)
        # Ease the trailing panel against the hip so the stepping leg can
        # flex without kicking the rear hem through the train.
        follow *= 1 - .36 * np.clip((-s.xyz[:, 1] - .055) / .11, 0, 1)
        bend = np.clip((.60 - height) / .23, 0, 1)
        s.joints[:, 1:3] = [thin(side + "thigh"), thin(side + "knee")]
        s.weights[:, :3] = np.stack((1 - follow, follow * (1 - bend), follow * bend), axis=1)
    return tabard, panels


def guard_pauldron(d: int, plate: int, lining: int, trim: int) -> list[Surface]:
    """Overlapping shoulder plates follow the arm, with a crown tucked under the mantle."""
    joint = "l_shoulder" if d < 0 else "r_shoulder"
    phi, t = np.meshgrid(np.linspace(1.73 * d, -1.73 * d, 33), np.linspace(0, 1, 17))
    layers = []
    for upper in (True, False):
        if upper:
            a = -1.50 + 2.05 * t
            radius = .132 * np.cos(a)
            along = .129 * np.sin(a) - .031 * t ** 3 * np.sin(phi) ** 2
            inset = .044 * (1 - t) ** 3
        else:
            radius = .090 + .022 * np.sin(t * np.pi) + .007 * t
            along = .015 + .121 * t - .038 * np.sin(phi) ** 2
            inset = 0
        outward = radius * np.cos(phi) - inset
        x = d * (.210 + .866 * along + .5 * outward)
        y = -.057 + .83 * radius * np.sin(phi)
        z = 1.474 - .5 * along + .866 * outward
        layers += H.lined(np.stack((x, y, z), axis=2), plate, lining, trim, joint, .006)
    return layers


def red_guard(r: Roster) -> None:
    for k in ("30e54b57", "fde8f657"):
        shadow = k == "fde8f657"
        if shadow:
            plate = r.finish.finish("shadow-plate", (24, 25, 29), 59)
            cloth = r.finish.finish("shadow-cloak", (18, 19, 23), 183, True)
            lining = r.finish.finish("shadow-leather", (12, 12, 16), 135)
            trim = r.finish.finish("shadow-piping", (128, 12, 20), 89)
        else:
            plate = r.finish.finish("royal-plate", (156, 12, 22), 56)
            cloth = r.finish.finish("royal-cloak", (108, 8, 18), 179, True)
            lining = r.finish.finish("oxblood", (48, 8, 15), 141)
            trim = r.finish.finish("royal-piping", (179, 25, 31), 82)
        mantle = guard_mantle(plate, cloth, lining, trim)
        for b in BOTH:
            # The mantle replaces both ribbed OT shoulder straps.
            torso = [s for s in cuirass(r, b, plate) if len(s.faces) != 410]
            torso += H.islands(r.get(BASE, 21, b)[0])
            torso = [replace(s, material=lining if len(s.faces) in (714, 466, 564) else plate)
                     for s in torso]
            r.set(k, 20, torso + mantle, "Lacquered cuirass, gorget and open shoulder mantle", b)
            sash = guard_sash(r, b, plate, lining, trim)
            tabard = []
            for d, sleeve, shoulder, leg in ((-1, 61, 80, 40), (1, 71, 90, 50)):
                parts = arm(r, d, b, plate)
                del parts["bell"]
                for key in ("glove", "suit", "elbow"):
                    parts[key] = replace(parts[key], material=lining)
                r.set(k, sleeve - 1, [], "Clear old Guard sleeve", b)
                r.set(k, sleeve, list(parts.values()), "Lacquered arm plates and leather gloves", b)
                r.set(k, shoulder, guard_pauldron(d, plate, lining, trim), "Layered Guard pauldron", b)
                front_back, side = guard_panels(d, cloth, lining, trim)
                tabard.extend(front_back)
                boots = [replace(s, material=lining if len(s.faces) in (280, 320, 1164) else plate)
                         for s in lower(r, d, b)]
                r.set(k, leg + 1, [], "Clear old Guard boot", b)
                r.set(k, leg, boots + side, "Guard greaves, boots and lined side robes", b)
            if shadow:
                r.set(k, 30, sash + tabard, "Shadow Guard sash and split tabard", b)
            else:
                r.set(k, 21, tabard, "Royal Guard split tabard", b)
                r.set(k, 31, sash, "Royal Guard armored sash", b)


def field_pack(canvas: int, straps: int, trim: int, *, tarp: bool) -> list[Surface]:
    parts = [H.box((0, -.215, 1.364), (.248, .116, .254), .027, canvas, "chest"),
             H.box((0, -.270, 1.410), (.240, .030, .105), .012, canvas, "chest")]
    for d in (-1, 1):
        x = .080 * d
        parts += [H.box((x, -.283, 1.375), (.027, .015, .227), .004, straps, "chest"),
                  H.box((x, -.294, 1.375), (.035, .010, .025), .004, trim, "chest")]
    if tarp:
        parts.append(H.tube([(-.166, -.219, 1.526), (-.149, -.219, 1.526),
                             (.149, -.219, 1.526), (.166, -.219, 1.526)],
                            [.042, .051, .051, .042], canvas, "chest", 36))
        for d in (-1, 1):
            x = .080 * d
            parts.append(H.tube([(x - .014, -.219, 1.526), (x + .014, -.219, 1.526)],
                                [.053, .053], straps, "chest", 32))
            for radius in (.033, .021, .010):
                parts.append(H.tube([(.165 * d, -.219, 1.526), ((.171 - radius * .1) * d, -.219, 1.526)],
                                    [radius, radius - .002], trim, "chest", 24))
    return parts


def sapper_harness(canvas: int, dark: int, trim: int) -> list[Surface]:
    """Follow the breastplate slope from the left hip toward the right shoulder."""
    u, v = np.meshgrid(np.linspace(-1, 1, 9), np.linspace(1.077, 1.556, 41))
    x = np.interp(v, [1.077, 1.157, 1.219, 1.503, 1.556],
                  [-.139, -.131, -.111, .101, .122]) - .026 * u
    z = v + .019 * u * np.clip((v - 1.11) / .12, 0, 1)
    front = np.interp(z, [1.10, 1.21, 1.262, 1.29, 1.35, 1.40, 1.45, 1.525, 1.56],
                      [.139, .139, .149, .144, .132, .134, .119, .079, .036])
    wrap = np.interp(z, [1.18, 1.224, 1.26, 1.38, 1.54], [.075, .067, .045, .015, .040])
    y = front - wrap * (x / .15) ** 2
    strap = H.lined(np.stack((x, y, z), axis=2), dark, dark, trim, "chest", .007)
    parts = [H.between(s, "spine1", "chest", (s.xyz[:, 2] - 1.15) / .13) for s in strap]
    for i in (-1, 0, 1):
        center = np.array([.054 * i, .150 - .012 * max(0, i), 1.373 + i * .044])
        for pos, size, mat in [
            ((0, 0, 0), (.052, .062, .093), canvas),
            ((0, .006, .032), (.054, .062, .032), dark),
            ((0, .035, .012), (.014, .009, .035), trim),
        ]:
            pouch = H.box(pos, size, .005, mat, "chest")
            parts.append(pouch.move(H.rz(-10 * i) @ H.rx(12), np.zeros(3), center))
    return parts


def weather(r: Roster) -> None:
    base_mat = r.get(BASE, 61)[0].material
    mud = r.finish.paint("mimban", base_mat, (117, 105, 84))
    wrap = r.finish.finish("waxed-canvas", (87, 86, 73), 168, True)
    drab = r.finish.finish("mimban-roll", (76, 67, 55), 181, True)
    weathered = r.get("5f075dc5", 20)[0].material
    sapper = r.finish.paint("sapper-plate", weathered, (151, 151, 134))
    slate = r.finish.finish("marine-canvas", (70, 79, 84), 179, True)
    trim = r.finish.finish("strap-trim", (104, 99, 80), 133)
    dark = r.finish.finish("rain-fastener", (39, 36, 30), 155)
    collar = H.rounds([(1.514, .156, .123), (1.523, .158, .129), (1.546, .142, .118),
                       (1.556, .145, .120), (1.574, .126, .113), (1.585, .116, .106),
                       (1.589, .109, .103)], wrap, "chest", 56, (0, -.022))
    harness = [collar] + sapper_harness(drab, dark, trim) + field_pack(wrap, dark, trim, tarp=True)
    gorget = replace(collar, material=slate)
    for b in BOTH:
        for t in (21, 30, 40, 50, 60, 70, 80, 90):
            r.set("5f075dc5", t, [], "Clear old Sapper suit and overlays", b)
        for d, sleeve, leg, shoulder in ((-1, 61, 40, 80), (1, 71, 50, 90)):
            # The mud outfit and Endor share lower body and both sleeve layers.
            r.set("23d0e15c", leg, [replace(s, material=mud) for s in lower(r, d, b)],
                  "Weathered paired leg armor and boots", b)
            r.set("23d0e15c", sleeve - 1, [], "Remove angular sleeve", b)
            r.set("23d0e15c", sleeve, list(arm(r, d, b, mud).values()), "Weathered articulated arms", b)
            r.set("23d0e15c", shoulder, [], "Remove double mud pauldrons", b)
            wet_arm = arm(r, d, b, sapper)
            wet_arm["bicep"] = replace(wet_arm["bicep"], material=wrap)
            r.set("5f075dc5", sleeve, list(wet_arm.values()), "Sapper bell, canvas wrap and gauntlet", b)
            r.set("5f075dc5", leg + 1, [replace(s, material=sapper) for s in lower(r, d, b)],
                  "Sapper thighs, sealed boots and greaves", b)
            for k in ("242702a5", "9c0bbe91"):
                armored = arm(r, d, b, weathered)
                armored["bicep"] = replace(armored["bicep"], material=slate)
                r.set(k, sleeve, list(armored.values()), "Wet-weather insulated sleeves", b)
        for k in ("9c0bbe91", "242702a5"):
            r.set(k, 31, waist(r, b, k), "Rigid weather belt and thigh plates", b)
        # The imported Sapper waist already includes both thighs and the knee
        # ammunition strip. Their articulated copies now travel with the legs.
        hips = [replace(s, material=sapper) for s in waist(r, b, "5f075dc5") if len(s.faces) not in (1038, 790)]
        hips += [replace(s, material=drab) for s in belt(r)]
        hips += canisters(r)
        r.set("5f075dc5", 31, hips, "Sapper utility belt and detonator canisters", b)
        torso = cuirass(r, b, sapper) + [replace(s, material=sapper) for s in r.get(BASE, 21, b)]
        r.set("5f075dc5", 20, torso + harness, "Sapper cuirass, waterproof collar, bandolier and tarp", b)
        r.set("9c0bbe91", 20, cuirass(r, b, weathered) + [gorget] + field_pack(slate, dark, trim, tarp=False),
              "Bulwark field pack and storm collar", b)
        for t in (21, 41, 51):
            r.set("9c0bbe91", t, r.get("9c0bbe91", t, b), "Bulwark abdomen and greave bridge LODs", b)
        r.set("242702a5", 20, cuirass(r, b, weathered) + [gorget, r.get("242702a5", 20, b)[1]],
              "Commandant storm collar and original orange pauldron", b)
        g = cuirass(r, b, mud) + [replace(s, material=mud) for s in r.get(BASE, 21, b)]
        g.extend(replace(s, material=drab) for s in belt(r))
        g.extend([H.box((0, -.217, 1.384), (.241, .113, .256), .026, drab, "chest"),
                  H.tube([(-.178, -.224, 1.525), (.178, -.224, 1.525)], [.060, .060], wrap, "chest")])
        for d in (-1, 1):
            g.append(H.box((.079 * d, -.275, 1.383), (.035, .018, .234), .005, SEAL, "chest"))
        r.set("23d0e15c", 20, g, "Mimban field pack and textured mud plates", b)


def drop_pack(r: Roster) -> list[Surface]:
    """Paired cylinders and a small emergency chute on the airborne backplate."""
    charcoal = r.finish.finish("purge-chute", (37, 39, 44), 162, True)
    trim = r.finish.finish("purge-trim", (76, 74, 77), 96)
    red = r.finish.finish("purge-optic", (162, 20, 12), 64)
    items = [H.box((0, -.201, 1.396), (.215, .118, .265), .019, charcoal, "chest")]
    for sign in (-1, 1):
        x = sign * .119
        items.append(H.rounds([(1.244, .02, .02), (1.258, .037, .037), (1.516, .037, .037),
                               (1.545, .022, .022)], trim, "chest", 22, (x, -.205)))
        for z in (1.277, 1.484):
            items.append(H.rounds([(z, .039, .039), (z + .019, .039, .039)], red, "chest", 22, (x, -.205)))
        items.append(H.box((sign * .066, -.26, 1.396), (.024, .012, .236), .005, red, "chest"))
        items.append(H.tube([(x, -.187, 1.49), (x, -.09, 1.58), (x, .006, 1.579),
                             (x, .104, 1.482), (x, .113, 1.35), (x, .083, 1.296)],
                            [.018] * 6, charcoal, "chest", 14))
        items.append(H.box((x, .119, 1.427), (.054, .046, .084), .006, trim, "chest", -sign * 20))
    return items


def clones(r: Roster):
    # DP-53 already has two correctly fitted clone body types. Keep them and
    # match the AD-26, AD-11 and TG-8 cuts to their new Phase II helmets.
    source = r.get("fd456de0", 20)[0].material
    tex = dict(V.textures(r.pack[source, MAT].parts()[0]))[CLONE_DIFFUSE]
    pixels = np.array(top(r.pack[tex, TEX].parts()))
    rgb = pixels[:, :, :3].astype(np.float32)
    blue = ((rgb[:, :, 2] - rgb[:, :, 0] - 10) / 27).clip(0, 1)[:, :, None]
    shade = np.max(rgb, axis=2, keepdims=True)
    shell = (rgb * .19 + [7, 8, 10]) * (1 - blue)
    for tag, color, kits in (("purge-body", [.96, .12, .12], ("01c2a674", "f8fadb6c")),
                             ("elite-body", [.42, .45, .43], ("5d0d8002",))):
        pixels[:, :, :3] = shell + shade * color * blue
        key = r.finish.texture(tag, pixels)
        mat = r.finish.material(tag, {CLONE_DIFFUSE: key}, source)
        for b in BOTH:
            for slot in (20, 21, 31, 41, 51, 61, 71):
                # TG-8 carries its abdomen on the chest. Its unused secondary
                # box has a stale UV split. Leave that helper unmodified.
                if tag == "elite-body" and slot == 21:
                    require(not r.get("5d0d8002", slot, b), "TG-8 abdomen became active")
                    continue
                body = r.get("fd456de0", slot, b)
                if tag == "elite-body" and slot == 20:
                    body += r.get("fd456de0", 21, b)
                parts = [replace(s, material=mat) if s.material == source else s for s in body]
                for kit in kits:
                    extra = drop_pack(r) if kit == "f8fadb6c" and slot == 20 else []
                    r.set(kit, slot, parts + extra, "Purge colors and airborne pack" if extra else
                          "Phase II armor in " + tag, b)
            for kit in kits:
                for slot in (30, 40, 50, 60, 70, 80, 90):
                    if kit == "01c2a674" and slot == 70:
                        continue
                    r.set(kit, slot, [], "Remove obsolete overlay under clone armor", b)


def jetpack(r: Roster, body: int, *, orbital: bool) -> list[Surface]:
    """Use the intact KDM-500 index buffer. CE-67's r69 triangles cross the entire pack."""
    pack, _ = r.get("ae5978b1", 20, 0)
    require((pack.material, len(pack.faces)) == (0x6e5d2bc5111c2b1b, 6567), "Jump pack changed")
    require(np.array_equal(pack.uv[:, 0], pack.uv[:, 2]) and abs(pack.uv).max() > 1000,
            "Unexpected jump pack UV source")
    steel = r.finish.finish("jets", (74, 81, 85), 108)
    dark = r.finish.finish("heat", (30, 33, 36), 181)
    lamp = r.finish.finish("warning", (195, 114, 42), 165)
    # A continuous projection avoids the sawtooth edge of whole-triangle color bands.
    xy = pack.xyz[:, :2]
    uv = np.column_stack([.5 + (xy[:, 0] + (xy[:, 1] + .21) * .015) / .56,
                          (1.78 - pack.xyz[:, 2] + (xy[:, 1] + .21) * .012) / .72])
    require(uv.min() > .02 and uv.max() < .98, "Jump pack atlas margins")
    paint = r.finish.flight_pack(steel, orbital)
    result = [H.rigid(replace(pack, uv=np.repeat(uv[:, None, :], 3, axis=1), material=paint), "chest")]
    for d in (-1, 1):
        center = (d * .174, -.209)
        for height, radius, mat in [(1.108, .039, steel), (1.145, .031, steel), (1.213, .043, dark)]:
            result.append(H.rounds([(height - .005, radius, radius), (height, radius + .002, radius + .002),
                                    (height + .007, radius, radius)], mat, "chest", 28, center))
        result.append(H.box((.089 * d, -.286, 1.414), (.063, .047, .195), .009, steel, "chest"))
        for i in range(7):
            result.append(H.box((.089 * d, -.312, 1.348 + i * .022),
                                (.05, .009, .011), .003, dark, "chest", tilt=-15))
        result.append(H.box((d * .088, -.313, 1.505), (.042, .012, .009), .003, lamp, "chest"))
    if body:
        # Apply the lean build dimensions once to both the tank and its fittings.
        scale = np.diag([.92, .93, 1.])
        result = [s.move(scale, np.zeros(3), [0, -.00205619, 0]) for s in result]
        expected = r.get("ae5978b1", 20, body)[0]
        require(np.allclose(result[0].xyz, expected.xyz, atol=1e-6), "Lean pack size changed")
    return result


def jump(r: Roster):
    k = "ae5978b1"
    for b in BOTH:
        chest = cuirass(r, b) + r.get(BASE, 21, b) + belt(r)
        r.set("f34064ac", 20, chest + jetpack(r, b, orbital=True), "Orbital jetpack with intact indices", b)
        r.set(k, 20, cuirass(r, b) + jetpack(r, b, orbital=False), "Projected jump pack, vents and thrusters", b)
        r.set(k, 21, r.get(BASE, 21, b), "Jumptrooper abdomen and collar", b)
        r.set(k, 30, waist(r, b), "Jumptrooper belt and pelvic plates", b)
        for d, t in ((-1, 40), (1, 50)):
            r.set(k, t, lower(r, d, b), "Jumptrooper matching thighs and greaves", b)
        for d, shoulder, sleeve in ((-1, 80, 60), (1, 90, 70)):
            parts = arm(r, d, b)
            bell = parts.pop("bell")
            gray = r.finish.paint("jump-bell", bell.material, (132, 143, 151))
            r.set(k, shoulder, [replace(bell, material=gray)], "Jumptrooper flight pauldron", b)
            r.set(k, sleeve, list(parts.values()), "Jumptrooper articulated glove and sleeve", b)
