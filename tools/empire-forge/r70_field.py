"""Weather equipment, the jump pack, ceremonial dress and Phase II pairing."""
from __future__ import annotations

from dataclasses import replace

import numpy as np

import r70_shape as H
from r70_assets import MAT, TEX, V, require
from r70_finish import SEAL, CLONE_DIFFUSE, top
from r70_mesh import Surface, thin
from r70_roster import BASE, BOTH, Roster
from r70_storm import arm, belt, cuirass, lower, waist


def drape(profile: list, mat: int, bone: str, folds: int = 12, shoulder: float = 0) -> Surface:
    """Tapered garment with persistent vertical pleats and a tailored hem."""
    t = np.linspace(0, 2 * np.pi, 128, endpoint=False)
    rows = []
    low, high = profile[0][0], profile[-1][0]
    wave = .69 * np.sin(t * folds) + .21 * np.cos(t * (folds + 4)) + .1 * np.sin(t * 22)
    for z, x, y in profile:
        weight = (high - z) / (high - low)
        flare = 1 + wave * (.022 + .079 * weight)
        edge = (shoulder * np.abs(np.cos(t)) ** 3 + wave * .012) * weight ** 2
        rows.append(np.stack((x * np.cos(t) * flare, y * np.sin(t) * flare - .02, z + edge), axis=1))
    return H.loft(np.array(rows), mat, bone, caps=False, tiles=(5, 4))


def cape_skirt(mat: int) -> tuple[Surface, list[Surface]]:
    """Split one continuous robe along shared seams where both leg graphs have hips."""
    profile = [(.166, .333, .299), (.25, .331, .298), (.304, .329, .296),
               (.398, .329, .288), (.483, .328, .279), (.562, .318, .266),
               (.621, .31, .270), (.672, .301, .267), (.752, .286, .259),
               (.84, .274, .247), (.92, .265, .221), (1., .253, .204),
               (1.076, .24, .197), (1.21, .24, .198), (1.345, .247, .203),
               (1.47, .25, .206), (1.561, .173, .159)]
    robe = drape(profile, mat, "hips", 16)
    x, _, z = robe.xyz.T
    upper = z[robe.faces].mean(axis=1) > 1
    right = x[robe.faces].mean(axis=1) > 0
    chest = np.clip((z - 1.04) / .32, 0, 1)
    top = H.between(robe, "hips", "chest", chest).subset(upper)
    halves = []
    # Slot 21 has thighs but no knees. Each leg carries its own side panel,
    # feathered to zero at the vertical center seams and the hip ring.
    for side, keep in (("l_", ~right), ("r_", right)):
        panel = robe.subset(~upper & keep)
        x, _, z = panel.xyz.T
        leg = np.clip((.995 - z) / .315, 0, 1) * np.clip((abs(x) - .0001) / .213, 0, 1)
        bend = np.clip((.58 - z) / .29, 0, 1) * .76
        panel.joints[:, 1:3] = [thin(side + "thigh"), thin(side + "knee")]
        panel.weights[:, :3] = np.stack((1 - leg, leg * (1 - bend), leg * bend), axis=1)
        halves.append(panel)
    return top, halves


def red_guard(r: Roster) -> None:
    k = "30e54b57"
    velvet = r.finish.finish("crimson", (132, 8, 21), 188, True)
    mantle = r.finish.finish("scarlet", (160, 11, 22), 162, True)
    satin = r.finish.finish("wine", (75, 7, 17), 132)
    gloves = r.finish.finish("oxblood", (45, 8, 15), 172, True)
    boot = r.finish.paint("red-guard-boots", r.get(BASE, 41)[0].material, (80, 10, 18))
    yoke = drape([(1.283, .331, .24), (1.46, .318, .228), (1.51, .294, .195),
                  (1.55, .261, .173), (1.592, .169, .147), (1.62, .115, .112)],
                 mantle, "chest", folds=10, shoulder=.121)
    collar = H.rounds([(1.542, .17, .161), (1.578, .168, .156), (1.613, .143, .14),
                       (1.632, .109, .10)], satin, "neck", 56, (0, -.009))
    robe, panels = cape_skirt(velvet)
    for b in BOTH:
        r.set(k, 20, [yoke, collar], "Crimson shoulder mantle and gorget", b)
        r.set(k, 21, [robe], "Continuous pleated guard robe and moving hem", b)
        r.set(k, 31, [], "Clear hard outer belt under robe", b)
        for d, sleeve, shoulder, leg in ((-1, 61, 80, 40), (1, 71, 90, 50)):
            parts = arm(r, d, b, satin)
            parts["suit"] = replace(parts["suit"], material=velvet)
            parts["glove"] = replace(parts["glove"], material=gloves)
            parts["bicep"] = replace(parts["bicep"], material=velvet)
            parts["elbow"] = replace(parts["elbow"], material=gloves)
            parts.pop("bell")
            r.set(k, sleeve - 1, [], "Remove old armored sleeve", b)
            r.set(k, sleeve, list(parts.values()), "Burgundy sleeves and gauntlets", b)
            r.set(k, shoulder, [], "Clear old shoulder armor beneath mantle", b)
            boots = [replace(s, material=boot) for s in lower(r, d, b)]
            r.set(k, leg, boots + [panels[int(d > 0)]], "Guard boots and articulated robe", b)
    lid = max(r.get("6809ad22", 0), key=lambda s: len(s.faces))
    # A longer, flared lower skirt meets the raised collar even at a turn.
    x, y, z = lid.xyz.copy().T
    blend = np.clip((1.698 - z) / .11, 0, 1)
    xyz = np.stack((x * (1 + .1 * blend), y - .018 * blend, z - .027 * blend), axis=1)
    r.set("6809ad22", 0, [replace(lid, xyz=xyz), H.seal(satin, root="head")],
          "Flared guard helmet over matching collar")


def weather(r: Roster) -> None:
    base_mat = r.get(BASE, 61)[0].material
    mud = r.finish.paint("mimban", base_mat, (117, 105, 84))
    wrap = r.finish.finish("waxed-canvas", (87, 86, 73), 168, True)
    drab = r.finish.finish("mimban-roll", (76, 67, 55), 181, True)
    weathered = r.get("5f075dc5", 20)[0].material
    slate = r.finish.finish("marine-canvas", (70, 79, 84), 179, True)
    trim = r.finish.finish("strap-trim", (104, 99, 80), 133)
    dark = r.finish.finish("rain-fastener", (39, 36, 30), 155)
    for b in BOTH:
        for d, sleeve, leg, shoulder in ((-1, 61, 40, 80), (1, 71, 50, 90)):
            # The mud outfit and Endor share lower body and both sleeve layers.
            r.set("23d0e15c", leg, [replace(s, material=mud) for s in lower(r, d, b)],
                  "Weathered paired leg armor and boots", b)
            r.set("23d0e15c", sleeve - 1, [], "Remove angular sleeve", b)
            r.set("23d0e15c", sleeve, list(arm(r, d, b, mud).values()), "Weathered articulated arms", b)
            r.set("23d0e15c", shoulder, [], "Remove double mud pauldrons", b)
            wet_arm = arm(r, d, b, weathered)
            for key in ("bell", "bicep"):
                wet_arm[key] = replace(wet_arm[key], material=wrap)
            r.set("5f075dc5", sleeve, list(wet_arm.values()), "Sapper articulated arm", b)
            for k in ("242702a5", "9c0bbe91"):
                armored = arm(r, d, b, weathered)
                armored["bicep"] = replace(armored["bicep"], material=slate)
                r.set(k, sleeve, list(armored.values()), "Wet-weather insulated sleeves", b)
        for k in ("5f075dc5", "9c0bbe91", "242702a5"):
            r.set(k, 31, waist(r, b, k), "Rigid weather belt and thigh plates", b)
        poncho = drape([(1.216, .288, .244), (1.353, .315, .232), (1.505, .343, .214),
                        (1.566, .27, .176), (1.608, .163, .151), (1.611, .119, .115)],
                       wrap, "chest", 14, .138)
        cowl = H.rounds([(1.499, .193, .158), (1.546, .187, .171), (1.567, .144, .157),
                         (1.586, .123, .154), (1.593, .11, .126)], wrap, "chest", center=(0, -.013))
        # Stitch a folded hem along the actual draped edge. Keep the center
        # fasteners clear of the folds when the character raises the weapon.
        edge = poncho.xyz[:128] + .003 * poncho.normal[:128]
        hem = H.loft(np.stack([edge - [0, 0, .006], edge + [0, 0, .014]]),
                     trim, "chest", caps=False)
        jacket = [poncho, cowl, hem]
        for z, y in ((1.32, .222), (1.397, .216), (1.474, .208)):
            jacket.extend([H.box((0, y, z), (.096, .019, .022), .004, dark, "chest"),
                           H.box((.008, y + .012, z), (.038, .008, .027), .003, trim, "chest")])
        r.set("5f075dc5", 20, jacket, "Sapper rain cape and raised waterproof collar", b)
        gorget = replace(cowl, material=slate)
        storm_cape = replace(poncho, material=slate).move(np.diag([.998, .998, .75]),
                                                            np.array([0, -.02, 1.61]))
        r.set("9c0bbe91", 20, cuirass(r, b, weathered) + [gorget, storm_cape],
              "Bulwark capelet and high collar", b)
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
