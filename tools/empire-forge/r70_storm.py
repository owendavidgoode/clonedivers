"""Field variants from one Empire B-01 shell and two articulated glove builds."""
from __future__ import annotations

from dataclasses import replace

import numpy as np

from r70_assets import require
from r70_mesh import Surface, thin
from r70_roster import BASE, BOTH, Roster
from r70_finish import SEAL
import r70_shape as H


def arm(r: Roster, side: int, body: int, plate: int | None = None) -> dict[str, Surface]:
    """Hard armor follows one joint per plate. Only the glove and undersuit stretch."""
    original, = r.get(BASE, 61 if side < 0 else 71, body)
    hand = "l_" if side < 0 else "r_"
    result = {}
    for s in H.islands(original):
        size = len(s.faces)
        if size == 2557:
            result["glove"] = s
        elif size in (407, 627):
            # Keep the sleeve inside the bicep bell. The imported suit has
            # chest influences on the elbow and twist weights on the armpit.
            x = abs(s.xyz[:, 0])
            s = H.between(s, hand + "clavicle", hand + "shoulder", (x - .18) / .085)
            elbow = ((x - .427) / .085).clip(0, 1)
            s.weights *= 1 - elbow[:, None]
            s.weights[:, 2] = elbow
            s.joints[:, 2] = thin(hand + "elbow")
            result["suit"] = s
        else:
            kind, joint = {334: ("hand", "hand"), 426: ("bell", "shoulder"),
                           546: ("bicep", "shoulder"), 570: ("guard", "elbow"),
                           560: ("guard", "elbow")}[size]
            result[kind] = H.rigid(replace(s, material=plate or s.material), hand + joint)
    require(len(result) == 6, "B-01 donor islands")
    # Extend the flexible elbow behind the hard forearm. The lower ring tracks
    # the elbow, the upper one tracks the shoulder at full flexion.
    joint = H.tube([(side * .392, -.052, 1.370), (side * .447, -.054, 1.339),
                    (side * .474, -.053, 1.323), (side * .515, -.008, 1.3)],
                   [.047, .050, .047, .039], SEAL, hand + "elbow", 20)
    t = np.repeat([0, .2, .74, 1], 21)
    result["elbow"] = H.between(joint, hand + "shoulder", hand + "elbow",
                                np.r_[t, np.zeros(21), np.ones(21)])
    return result


def cuirass(r: Roster, body: int, tint: int | None = None) -> list[Surface]:
    original, = r.get(BASE, 20, body)
    pieces = []
    for s in H.islands(original):
        if len(s.faces) != 714:
            s = H.rigid(replace(s, material=tint or s.material), "chest")
        pieces.append(s)
    return pieces


def waist(r: Roster, body: int, kit: str = BASE) -> list[Surface]:
    shell, = r.get(kit, 31, body)
    items = H.islands(shell)
    require({277, 577, 630, 746} <= {len(s.faces) for s in items}, "Unknown OT pelvic plates")
    # Only the dark liner crosses the hip. The rear plate must not be pulled in
    # opposite directions by the two thighs when the wearer takes a step.
    return [s if len(s.faces) == 277 else H.anchor(s) for s in items]


def greaves(r: Roster, side: int, body: int) -> list[Surface]:
    leg, = r.get(BASE, 41 if side < 0 else 51, body)
    cut = H.islands(leg)
    require({len(s.faces) for s in cut} == ({1164, 946, 528, 280} if side < 0 else {320, 946, 1164}),
            "OT boot and greave cut")
    return [H.anchor(s) if len(s.faces) in (946, 528) else s for s in cut]


def lower(r: Roster, side: int, body: int) -> list[Surface]:
    """Pair the correct leg guard with its thigh. Preserve the split boot and undersuit weights."""
    thighs = H.islands(r.get(BASE, 30, body)[0])
    selected = [s for s in thighs if s.xyz[:, 0].mean() * side > 0]
    return selected + greaves(r, side, body)


def equipment(r: Roster, side: int, heavy: bool = False) -> list[Surface]:
    finish = r.finish
    case = finish.finish("field-case", (52, 56, 58), 154)
    edge = finish.finish("webbing", (35, 37, 38), 204, True)
    buckle = finish.finish("anodized", (112, 116, 118), 96)
    items = []
    origin = np.array([.112 * side, .128, 1.396 if heavy else 1.437])
    count = 3 if heavy else 2
    for i in range(count):
        x = (i - (count - 1) * .5) * .045
        for xyz, size, radius, mat in [
            ((x, 0, 0), (.043, .055, .117), .004, case),
            ((x, .007, .046), (.045, .053, .032), .003, edge),
            ((x, .030, .027), (.013, .005, .026), .002, buckle),
        ]:
            piece = H.box(xyz, size, radius, mat, "chest")
            items.append(piece.move(H.rz(-24 * side) @ H.rx(9), np.zeros(3), origin))
    return items


def canisters(r: Roster) -> list[Surface]:
    """SA-7 blaster cells mounted just ahead of the holsters."""
    black = r.finish.finish("field-case", (52, 56, 58), 154)
    steel = r.finish.finish("anodized", (112, 116, 118), 96)
    parts = []
    for side in (-1, 1):
        center = (side * .157, .129)
        parts.append(H.box((side * .143, .103, 1.035), (.061, .050, .109), .006,
                           black, "hips", -45 * side))
        parts.append(H.rounds([(.950, .028, .028), (.956, .032, .032),
                               (1.104, .032, .032), (1.11, .028, .028)], black, "hips", 24, center))
        for z in (.959, 1.072, 1.093):
            parts.append(H.rounds([(z, .033, .033), (z + .012, .033, .033)], steel, "hips", 24, center))
    return parts


def base_uniform(r: Roster):
    worn = r.finish.veteran(r.get(BASE, 61)[0].material)
    for b in BOTH:
        # B-22 and the first B-01 are the same set of 22 non-cape units.
        # The other B-01 variants omit one/both bell overlays, so put each
        # complete arm on its always-present sleeve, never on an optional layer.
        r.set(BASE, 31, waist(r, b), "Articulated OT belt and rigid pelvic plates", b)
        r.set(BASE, 20, cuirass(r, b), "Rigid OT breastplate and backplate", b)
        for d, sleeve, extra, bell in ((-1, 61, 60, 80), (1, 71, 70, 90)):
            r.set(BASE, sleeve - 20, greaves(r, d, b), "Rigid OT greave and knee guard", b)
            r.set(BASE, sleeve, list(arm(r, d, b).values()), "Single articulated OT arm", b)
            r.set(BASE, extra, [], "Remove redundant bicep draw", b)
            r.set(BASE, bell, [], "Remove redundant shoulder draw", b)
            r.set("5bb4bbb0", extra, [], "Remove Recon second arm", b)
        for k in ("6351a9aa", "6d30f386"):
            r.set(k, 20, cuirass(r, b), "Match both Tactical shoulder variants", b)
        # Six selectors share the same abdominal unit, including one FS-05
        # variant and a CE-67 which already have a complete torso. Move its
        # surface onto the two unique chest graphs that actually need it.
        abdominal = r.get("5bb4bbb0", 21, b)
        r.set("5bb4bbb0", 21, [], "Remove second abdomen on FS-05 and CE-67", b)
        r.set("8b9ed77d", 20, r.get("8b9ed77d", 20, b) + abdominal, "Seat Enforcer abdomen on chest", b)
        comms = [part.move(np.eye(3), np.zeros(3), [0, -.040, .042]) for part in r.scout_radio()]
        r.set("5bb4bbb0", 20, cuirass(r, b) + abdominal + equipment(r, -1) + belt(r) + comms,
              "Recon field case, radio and OT plate", b)
        for k in ("fb4b1254", "c7a5782f"):
            yoke = r.get(k, 20, b)[1:]
            breast = cuirass(r, b) + yoke
            if k == "c7a5782f":
                breast += r.get(BASE, 21, b) + equipment(r, -1, True)
            r.set(k, 20, breast, "OT pauldrons on a single breastplate", b)
            for d, t, slot in ((-1, 80, 61), (1, 90, 71)):
                r.set(k, t, r.get(k, t, b)[1:], "Retain only blue pauldron over OT arm", b)
                if k == "c7a5782f":
                    r.set(k, slot - 1, [], "Remove SA-7 duplicate arm", b)
                    r.set(k, slot, list(arm(r, d, b).values()), "SA-7 articulated glove and bell", b)
                    r.set(k, 40 if d < 0 else 50, lower(r, d, b), "SA-7 paired knees", b)
            if k == "c7a5782f":
                r.set(k, 30, waist(r, b) + canisters(r), "SA-7 belt and twin blaster cells", b)

        for k in ("a9a71fe7", "f7e6f127"):
            veteran = k == "a9a71fe7"

            def fitted(parts):
                return [replace(s, material=worn) if veteran and s.material != SEAL else s for s in parts]

            shell = fitted(cuirass(r, b))
            if veteran:
                shell += equipment(r, 1)
                r.set(k, 21, fitted(r.get(BASE, 21, b)), "Veteran abdominal plate", b)
            else:
                shell += r.get(BASE, 21, b)
            r.set(k, 20, shell, "Scuffed Veteran plate" if veteran else "Early Imperial plate", b)
            r.set(k, 31, fitted(waist(r, b)), "OT utility belt", b)
            for d, arm_slot, leg in ((-1, 61, 41), (1, 71, 51)):
                if not veteran:
                    r.set(k, arm_slot - 1, [], "Remove Early Empire duplicate arm", b)
                r.set(k, arm_slot, fitted(arm(r, d, b).values()), "OT arm with glove and bell", b)
                r.set(k, leg, fitted(lower(r, d, b)), "OT thigh, knee and boot", b)


def belt(r: Roster) -> list[Surface]:
    white = r.finish.finish("porcelain", (172, 176, 174), 142)
    gray = r.finish.finish("belt", (121, 125, 126), 176)
    items = [H.rounds([(1.019, .192, .155), (1.024, .196, .16), (1.10, .196, .16),
                       (1.105, .192, .155)], gray, "spine1", center=(0, -.015))]
    for deg in range(-70, 71, 14):
        direction = np.radians(deg)
        p = (.192 * np.sin(direction), .154 * np.cos(direction) - .015, 1.062)
        items.append(H.box(p, (.037, .033, .081), .005, white, "spine1", -deg))
    for d in (-1, 1):
        items.append(H.box((.205 * d, .034, 1.054), (.041, .074, .098), .007, white, "spine1"))
    return items


def overlays(r: Roster, b: int) -> None:
    """Keep one sleeve, one hand and only the actual extra insignia per selector."""
    for k in ("f34064ac", "5096bce9", "674671a0", "5cc09255", "40c6635c", "09b08ec4"):
        for t in (60, 70):
            r.set(k, t, [], "Remove duplicate forearm and hand over OT glove", b)
    for k in ("ecabadbf", "076d9aad", "95903adf", "537e8e45", "77947add", "5096bce9",
              "674671a0", "14209e3a", "40c6635c", "09b08ec4", "f34064ac", "c9d2ad39", "f2b7d3f5"):
        for t in (80, 90):
            if k == "f2b7d3f5" and t == 90:
                continue  # This kit still uses a split right sleeve.
            shell = r.get(k, t, b)
            keys = {1115, 1118, 1901, 1881}
            require(sum(len(s.faces) in keys for s in shell) == 1, f"Unexpected second bell {k} {b}")
            if k == "c9d2ad39" and t == 80:
                continue  # The shared left sleeve gets a separate shoulder below.
            r.set(k, t, [s for s in shell if len(s.faces) not in keys],
                  "Clear duplicate shoulder without removing unit markings or pauldron", b)


def specialists(r: Roster):
    med = r.finish.finish("medic-red", (164, 33, 21), 143)
    black = r.finish.finish("gunmetal", (56, 60, 62), 121)
    for b in BOTH:
        # Three cold-weather suits and four OT uniforms share one waist.
        # Move the original dark seat to the winter-only leg. Its common
        # build differs by under 2 mm. Keep both per-build holsters.
        holster, _ = r.get("5bb4bbb0", 30, b)
        winter = r.get("1d60fc90", 30, 0)[1]
        require(abs(winter.xyz - r.get("1d60fc90", 30, b)[1].xyz).max() < .002, "Winter fit")
        r.set("1d60fc90", 40, r.get("1d60fc90", 40, b) + [winter],
              "Retain dark winter suit on the three winter selectors", b)
        r.set("5bb4bbb0", 30, [holster], "Separate shared field holster from winter waist", b)
        pelvic = [s for s in waist(r, b) if len(s.faces) in (277, 577, 630)]
        r.set("ecabadbf", 20, cuirass(r, b) + r.get(BASE, 21, b) + equipment(r, -1, True) + belt(r),
              "Heavy marksman magazine carrier and belt", b)
        r.set("38aa207d", 20, cuirass(r, b), "Remove second overlapping medical cuirass", b)
        r.set("38aa207d", 31, waist(r, b), "Repaired shared belt and rigid hip plates", b)
        for d, leg, sleeve in ((-1, 40, 61), (1, 50, 71)):
            for k in ("5bb4bbb0", "ecabadbf"):
                hip = pelvic if d < 0 and k == "5bb4bbb0" else []
                r.set(k, leg, lower(r, d, b) + hip, "Correct white greaves with articulated boots", b)
            pieces = arm(r, d, b)
            pieces["hand"] = replace(pieces["hand"], material=black)
            r.set("ecabadbf", sleeve, list(pieces.values()), "Heavy arm with graphite hand plate", b)
            r.set("38aa207d", leg + 1, greaves(r, d, b),
                  "Replace mixed native boots on medical greaves", b)
            shared = arm(r, d, b)
            if d < 0:
                del shared["bell"]
            r.set("38aa207d", sleeve, list(shared.values()), "Single articulated medical sleeve", b)
        overlays(r, b)
        # The garrison and riot kits share the complete B-01 sleeves.
        # Match the value of their bleached native plates to the new arms.
        for kit in ("40c6635c", "09b08ec4"):
            gear = equipment(r, 1, kit == "09b08ec4")
            if kit == "09b08ec4":
                stripe = r.finish.finish("warning", (195, 114, 42), 165)
                gear.append(H.box((-.112, .119, 1.446), (.085, .013, .014), .004, stripe, "chest", 32))
            r.set(kit, 20, cuirass(r, b) + r.get(BASE, 21, b) + belt(r) + gear,
                  "Garrison and riot plates matched to shared sleeves", b)
            for d, t in ((-1, 40), (1, 50)):
                r.set(kit, t, lower(r, d, b) + (pelvic if d < 0 else []), "Match legs to OT garrison arms", b)
        # The Marksman holster and lower body are separate material groups.
        # Leave the holster in place and match the three pelvic pieces to the OT suit.
        holster, _ = r.get("ecabadbf", 30, b)
        for piece in pelvic:
            piece.joints[piece.joints == thin("spine1")] = thin("hips")
        r.set("ecabadbf", 30, [holster] + pelvic, "Heavy holster and OT pelvic plates", b)
        badge = [H.box((-.106, .125, 1.425), (.067, .023, .079), .004, SEAL, "chest", 24)]
        for offset in (-.014, .014):
            badge.append(H.box((-.112 + offset, .139 + .445 * offset, 1.425),
                               (.014, .009, .062), .002, med, "chest", 24))
        bell = arm(r, -1, b)["bell"]
        r.set("c9d2ad39", 80, [bell], "Officer shoulder on shared left sleeve", b)
        for k, twin in (("38aa207d", True), ("9f73133e", False)):
            trim = r.finish.banded(bell, "bell-" + k, None, (161, 32, 24), twin)
            parts = [replace(bell, material=trim)] + (badge if twin else [])
            r.set(k, 80, parts, "Medic twin stripes" if twin else "Shock Commander red shoulder", b)
        r.set("38aa207d", 90, [], "Remove second medical shoulder", b)

        # The shared left bracer has no hand joint. Move the actual glove
        # to a hand-bearing graph in each kit and leave the bracer in place.
        dark, = r.get("1d60fc90", 60, b)
        parts = H.islands(dark)
        glove = [H.rigid(s, "l_hand") for s in parts if len(s.faces) in (1329, 250)]
        brace = [s for s in parts if len(s.faces) not in (1329, 250)]
        require(len(glove) == 2 and len(brace) == 6, "Cold weather glove components")
        r.set("1d60fc90", 60, brace, "Separate left insulated glove from bracer", b)
        r.set("b028b970", 61, r.get("b028b970", 61, b) + glove, "IE-3 original glove on hand joint", b)
        partners = []
        for piece in brace + glove:
            mirrored = piece.move(np.diag([-1, 1, 1]), np.zeros(3))
            ids = mirrored.joints.copy()
            for joint in ("clavicle", "shoulder", "elbow", "hand"):
                ids[mirrored.joints == thin("l_" + joint)] = thin("r_" + joint)
            partners.append(replace(mirrored, joints=ids, faces=mirrored.faces[:, ::-1]))
        r.set("1d60fc90", 70, partners + glove, "Matched insulated Hoth gauntlets", b)
        snow = r.finish.finish("snow-cuff", (179, 173, 158), 190, True)
        for d, t, shoulder in [(-1, 80, "l_shoulder"), (1, 90, "r_shoulder")]:
            cuff = H.tube([(d * .298, -.057, 1.425), (d * .348, -.06, 1.396),
                           (d * .374, -.061, 1.379), (d * .399, -.061, 1.368)],
                          [.077, .075, .078, .069], snow, shoulder, 24)
            shell, = r.get("1d60fc90", t, b)
            pieces = [H.anchor(piece) for piece in H.islands(shell)]
            r.set("1d60fc90", t, pieces + [cuff], "Rigid Hoth shoulder shell and insulated cuff", b)


def demolition(r: Roster):
    """Replace just the two bent TG-122 arms. Its chassis and backpack stay stock."""
    steel = r.finish.finish("demolition-steel", (48, 51, 56), 123)
    ochre = r.finish.paint("demolition-ochre", r.get(BASE, 61)[0].material, (168, 118, 19))
    for b in BOTH:
        for d, slot in ((-1, 60), (1, 70)):
            parts = arm(r, d, b, steel)
            parts["guard"] = replace(parts["guard"], material=ochre)
            # Keep the original heavy shoulder shell. Put the finger skin on the
            # 38/41-node glove, separate from the 21-node armor plate.
            r.set("a45385cd", slot, [parts[n] for n in ("suit", "bicep", "elbow", "guard")],
                  "TG-122 aligned forearm and elbow", b)
            r.set("a45385cd", slot + 1, [parts[n] for n in ("hand", "glove")],
                  "TG-122 articulated fingers and hand guard", b)


def field_armor(r: Roster):
    """Keep the I-92 legs independent from the CE-27 and CW-9 shared leg units."""
    black = r.finish.shadow(r.get("aed67d10", 20)[0].material, r.get(BASE, 61)[0].material)
    pyre = r.finish.paint("pyre", r.get(BASE, 41)[0].material, (44, 43, 45))
    for b in BOTH:
        # Both waist slots have full left and right foot chains. Rehome the
        # unchanged CE-27/CW-9 leg draws so the Pyre can use its own cut.
        saved = r.get("7edf6505", 31, b)
        group = r.get("8c83c789", 31, b)
        for d, t in ((-1, 40), (1, 50)):
            shared = r.get("7edf6505", t, b)
            saved.extend(shared)
            r.set("8c83c789", t, [], "Legs now drawn with their matching waists", b)
            group.extend(replace(s, material=pyre) for s in lower(r, d, b))
        r.set("7edf6505", 31, saved, "Preserve original CE-27 and CW-9 legs", b)
        r.set("8c83c789", 31, group, "Dark Pyre thighs, knees, greaves and boots", b)

        for t in (20, 21, 31, 41, 51, 61, 71):
            if t in (61, 71):
                parts = list(arm(r, -1 if t == 61 else 1, b).values())
            elif t == 20:
                parts = cuirass(r, b)
            elif t in (41, 51):
                parts = greaves(r, -1 if t == 41 else 1, b)
            elif t == 31:
                parts = waist(r, b, "aed67d10")
            else:
                parts = r.get("aed67d10", t, b)
            r.set("aed67d10", t, [replace(s, material=black) if s.material != SEAL else s for s in parts],
                  "Paragon graphite plates, black undersuit and Imperial mark", b)


def rank_plaque(r: Roster) -> list[Surface]:
    """Two rows of enamel code tiles on a plate tangent to the left pectoral."""
    steel = r.finish.finish("rank-steel", (148, 150, 151), 91)
    red = r.finish.finish("rank-red", (180, 28, 24), 62)
    blue = r.finish.finish("rank-blue", (30, 90, 162), 65)
    gold = r.finish.finish("brass", (190, 145, 62), 110)
    pieces = [H.box((0, 0, 0), (.086, .010, .040), .003, steel, "chest")]
    for row, colors in enumerate(((blue, blue, blue, blue, gold), (red, red, red, gold, gold))):
        for col, mat in enumerate(colors):
            pieces.append(H.box(((col - 2) * .0155, .006, (row - .5) * .016),
                                (.0125, .005, .013), .0012, mat, "chest"))
    return [s.move(H.rz(9) @ H.rx(24), np.zeros(3), [-.080, .126, 1.424]) for s in pieces]


def marshals(r: Roster):
    """Use the articulated sleeve bells as the only command pauldrons."""
    color = (78, 80, 96)
    slate = r.finish.paint("slate", r.get(BASE, 61)[0].material, color)
    webbing = r.finish.finish("marshal-belt", (53, 55, 64), 154)
    for b in BOTH:
        for kit in ("16eeb860", "b482b460"):
            heavy = kit == "b482b460"
            # GS-66 shares the empty secondary sleeves with three unrelated
            # kits. Only use its own primary hands. GS-17 has finger bones.
            chest = cuirass(r, b) + r.get(BASE, 21, b)
            plates = [replace(s, material=slate) for s in chest]
            if heavy:
                plates += equipment(r, -1, True)
            else:
                plates += rank_plaque(r) + [replace(s, material=webbing) for s in belt(r)]
            r.set(kit, 20, plates, "Slate OT plates with rank tabs or heavy carrier", b)
            belt_parts = [replace(s, material=slate) for s in waist(r, b)]
            if heavy:
                belt_parts.append(r.get("ecabadbf", 30, b)[0])
            r.set(kit, 30, belt_parts, "Marshal utility belt with rigid plates", b)
            for d, sleeve, leg in ((-1, 60, 40), (1, 70 if heavy else 71, 50)):
                parts = arm(r, d, b)
                bell = slate
                if heavy or d == 1:
                    tag = "marshal-command-bell" if d == 1 else "marshal-command-bell-left"
                    bell = r.finish.banded(parts["bell"], tag, color, (190, 145, 62), (.30, .46))
                for name in ("hand", "guard", "bicep", "bell"):
                    parts[name] = replace(parts[name], material=bell if name == "bell" else slate)
                r.set(kit, sleeve, list(parts.values()), "Marshal gauntlet and command bell", b)
                r.set(kit, leg, [replace(s, material=slate) for s in lower(r, d, b)],
                      "Marshal boots and greaves", b)
            for t in ((80, 90) if heavy else (90,)):
                r.set(kit, t, [], "Clear obsolete command shoulder block", b)
