"""r70 Armory edits, keyed by native kit IDs and actual per-build customization slots."""
from __future__ import annotations

from collections import defaultdict
from dataclasses import replace

import numpy as np

import r70_assets as A
import r70_compile as C
from r70_finish import Finishes, SEAL
import r70_mesh as M
import r70_shape as H
import r71_helmets as helmets
from r70_mesh import Surface, thin
from r70_assets import UNIT, P, require

BASE = "61b31723"
KEEP = {"05e56ee5", "26d572a4", "1e9444f9", "3f1bec1a", "24e3d6ba", "8abccc54"}
BOTH = (0, 1)
NECK_PIVOT = np.array([0, -.025, 1.691])


def slots(kit: dict, body: int) -> dict[int, int]:
    rows = [v for v in kit["pieces"] if v["slot"] != 1 and v["body_type"] in (3, body)]
    result = {10 * v["slot"] + v["piece_type"]: int(v["unit"], 16) for v in rows}
    require(len(result) == len(rows), "Multiple units occupy the same kit slot")
    return result


def protected(kits: dict) -> set[str]:
    return KEEP | {k for k, row in kits.items() if "LEGO" in (row["title"] or "")}


def canonical_world(pack: A.Archive, kit: dict, body: int) -> dict[int, np.ndarray]:
    """Use B-01's full sleeves before the optional bells for shared twist joints."""
    result = {}
    for _, name in sorted(slots(kit, body).items()):
        names, world = M.graph(A.cpu(pack[name, UNIT]))
        for joint, matrix in zip(names, world, strict=True):
            result.setdefault(int(joint), matrix)
    return result


def eye_pitch(lenses: Surface) -> float:
    """Measure each KX optical plane independently. Positive pitch is up."""
    angles = []
    for side in (-1, 1):
        # UV and hard-normal splits must not give a point extra influence.
        points = np.unique(lenses.xyz[lenses.xyz[:, 0] * side > 0], axis=0)
        require(len(points) > 10, "Expected two KX optics")
        axis = np.linalg.svd(points - points.mean(0), full_matrices=False)[2][-1]
        angles.append(np.degrees(np.arctan2(axis[2] * np.sign(axis[1]), abs(axis[1]))))
    require(abs(angles[0] - angles[1]) < 1, "KX eye disagreement")
    return float(np.mean(angles))


def level_kx(parts: list[Surface]) -> list[Surface]:
    shell, lenses = parts
    require(lenses.material == 0x96e81fc26d6d5e04, "Changed KX optics")
    pitch = eye_pitch(lenses)
    require(-26 < pitch < -23, "Review KX source pitch")
    pivot = np.array([0, .035, 1.691])
    offset = np.array([0, -.028, -.008])
    leveled = []
    for piece in H.islands(shell):
        if np.max(abs(piece.xyz[:, 0])) < .052 and piece.xyz[:, 1].max() < .062:
            # Keep the lower spindle inside the chest socket as its upper end
            # inclines toward the bearing under the leveled cranium.
            piece = piece.move(H.rx(5), np.array([0, .008, 1.53]), [0, -.017, -.003])
            piece = H.between(piece, "neck", "head", (piece.xyz[:, 2] - 1.548) / .10)
        else:
            piece = piece.move(H.rx(-pitch), pivot, offset)
        leveled.append(piece)
    result = H.merge(leveled + [lenses.move(H.rx(-pitch), pivot, offset)])
    require(abs(eye_pitch(result[1])) < .01, "KX optical axis")
    return result


class Roster:
    def __init__(self, pack: A.Archive, kits: dict, finish: Finishes):
        self.pack, self.kits, self.finish = pack, kits, finish
        self.layout = C.layout_template(pack)
        self.canonical_world = {b: canonical_world(pack, kits[BASE], b) for b in BOTH}
        self.changes = {}
        self.compact = {}
        self.edits = {}
        self.frozen = protected(kits)
        self.owners = defaultdict(set)
        for kit, item in kits.items():
            for name in A.units(item):
                self.owners[name].add(kit)
        nodes = P.read(A.FORGE / "lego-compact-basis-provenance-astra/inputs/parent-skeleton.json")["nodes"]
        self.parents = {int(row["hash32"], 16): int(nodes[row["parent"]]["hash32"], 16) for row in nodes}
        self.camera = A.garments.pins()

    def get(self, kit: str, slot: int, body: int = 0, source=None) -> list[Surface]:
        key = slots(self.kits[kit], body)[slot], UNIT
        return M.surfaces((source or self.pack)[key].parts())

    def set(self, kit: str, slot: int, parts: list[Surface], reason: str,
            body: int = 0, *, compact: bool = False) -> None:
        name = slots(self.kits[kit], body)[slot]
        key = name, UNIT
        if key in (self.compact if compact else self.changes):
            require(self.edits[name]["action"] == reason, f"Conflicting replacements {name:016x}")
            return
        old = self.pack[key].parts()
        if not parts and not A.draws(old[0]):
            return
        require(not self.owners[name] & self.frozen, f"Protected kit via {name:016x}")
        graph = set(M.graph(old[0])[0])
        pin = self.camera.get(f"{name:016x}")
        if pin:
            require(pin["faction"] == "clonedivers" and pin["node_count"] != len(M.graph(old[0])[0]),
                    f"LEGO route collision {name:016x}")
        # Named graph transfer. A missing toe or fingertip follows its nearest
        # existing parent, never a same-index node in a different graph.
        transfers = {}
        adapted = []
        removed = 0
        for surface in H.merge(parts):
            # Several source helmet islands carry zero-area triangles at a UV seam.
            a, b, c = surface.xyz.astype(np.float32)[surface.faces].transpose(1, 0, 2)
            area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
            require(np.isfinite(area).all(), "Invalid source triangle")
            keep = area > 1e-12
            if not keep.all():
                removed += int((~keep).sum())
                require(keep.any(), "Empty source group")
                surface = surface.subset(keep)
            if slot == 0:
                surface = H.split_creases(surface)
            ids = surface.joints.copy()
            for bone in np.unique(ids[surface.weights > 0]):
                if bone in graph:
                    continue
                fallback = int(bone)
                for _ in range(8):
                    fallback = self.parents[fallback]
                    if fallback in graph:
                        break
                require(fallback in graph and fallback not in (thin("boss"), thin("root")),
                        f"Unknown target skeleton {kit}/{slot}/{bone:08x}")
                transfers[f"{bone:08x}"] = f"{fallback:08x}"
                ids[ids == bone] = fallback
            adapted.append(replace(surface, joints=ids))
        source = old
        if kit == "9f73133e" and slot == 80:
            medic = self.pack[slots(self.kits["38aa207d"], body)[80], UNIT].parts()[0]
            source = C.shoulder_lods(old[0], medic), old[1], old[2]
        new = C.compile_garment(source, adapted, self.layout, canonical_world=self.canonical_world[body])
        if compact:
            require(transfers == self.edits[name]["remap"] and
                    len(new[2]) < len(self.changes[key].parts()[2]), "Unsafe compact profile")
            self.compact[key] = P.Generated(new)
            self.edits[name].update(compactMain=P.sha(new[0]), compactTriangles=sum(len(s.faces) for s in adapted))
            return
        self.changes[key] = P.Generated(new)
        self.edits[name] = {
            "action": reason, "slot": slot, "body": body, "kitIds": sorted(self.owners[name]),
            "sourcePatch": self.pack[key].path.name, "oldMain": P.sha(old[0]), "newMain": P.sha(new[0]),
            "triangles": sum(len(s.faces) for s in adapted), "removedDegenerateFaces": removed,
            "remap": transfers,
            "graphNodes": len(M.graph(old[0])[0]), "clonesOnlyNodeCount": pin["node_count"] if pin else None,
        }

    def kx_chassis(self, body: int):
        shell, antenna = self.get("d2c578e1", 20, body)
        pieces = H.islands(shell)
        # The 64 outboard piston fragments never meet the shoulder sockets, and the
        # oversized curved panel from the donor protrudes through the abdominal frame.
        shell = [H.anchor(s) for s in pieces if abs(s.xyz[:, 0]).min() < .29 and len(s.faces) != 1038]
        require(len(pieces) == 88 and len(shell) == 23, "KX torso component count")
        black = self.finish.finish("kx-shaft", (29, 31, 34), 115)
        gray = self.finish.finish("kx-bearing", (66, 70, 73), 98)
        steel = self.finish.finish("kx-piston", (121, 116, 110), 70)
        center = (0, -.017)
        column = H.rounds([(.920, .071, .066), (.948, .078, .071),
                           (1.094, .078, .071), (1.132, .097, .091)], black, "spine1", center=center)
        shell.append(H.between(column, "hips", "chest", (column.xyz[:, 2] - .944) / .16))
        for i, z in enumerate(np.linspace(.949, 1.092, 7)):
            radius = .095 if i in (0, 6) else .085
            ring = H.rounds([(z - .009, radius - .004, radius - .012),
                             (z - .004, radius, radius - .008),
                             (z + .005, radius, radius - .008),
                             (z + .008, radius - .004, radius - .012)], gray, "spine1", center=center)
            shell.append(H.between(ring, "hips", "chest", (ring.xyz[:, 2] - .944) / .16))
        for d in (-1, 1):
            for side in (-1, 1):
                rod = H.tube([(d * .081, side * .059 - .017, .928),
                              (d * .108, side * .072 - .017, 1.141)], [.012, .012], steel, "spine1")
                shell.append(H.between(rod, "hips", "chest", (rod.xyz[:, 2] - .944) / .16))
        return shell + [antenna]

    def kx_and_scout(self):
        source = self.get("1d20d6ee", 20)[0].material
        scout = self.finish.scout_suit(source)
        charcoal = self.finish.paint("scout-charcoal", source, (44, 47, 51))
        head = level_kx(self.get("d11da85b", 0))
        steel = self.finish.finish("kx-bearing", (66, 70, 73), 98)
        for compact in (False, True):
            bearing = H.rounds([(1.514, .052, .052), (1.526, .062, .062), (1.542, .062, .062),
                                (1.547, .057, .057), (1.550, .048, .048)], steel, "neck",
                               sides=24 if compact else 48, center=(0, -.012))
            self.set("d11da85b", 0, head + [bearing], "Level KX optics and centered neck bearing",
                     compact=compact)
        for body in BOTH:
            self.set("d2c578e1", 20, self.kx_chassis(body), "KX upper shell with articulated waist and pistons", body)
            for t in (30, 40, 50, 60, 70, 80, 90):
                joint, = self.get("d2c578e1", t, body)
                fittings = [H.anchor(s) for s in H.islands(joint)]
                self.set("d2c578e1", t, fittings, "Rigid KX mechanical parts", body)
            # Body 1 mixes four native undersuit groups into the B-08 donor,
            # with an unrelated atlas. Transfer cut, UVs and material together.
            for t in (20, 21, 31, 41, 51, 61, 71):
                bundle = self.get("1d20d6ee", t, 0)
                require(len(bundle) == 1 and bundle[0].material == source == 0x9906afce6a6af395,
                        "B-08 donor changed")
                parts = [replace(bundle[0], material=scout)]
                if t in (41, 51):
                    side = "l_" if t == 41 else "r_"
                    parts = [H.between(s, side + "knee", side + "thigh", (s.xyz[:, 2] - .425) / .17)
                             if len(s.faces) in (1342, 1104) else s for s in H.islands(parts[0])]
                if t == 21:
                    parts.extend(self.pouches())
                if t in (61, 71):
                    side = "l_" if t == 61 else "r_"
                    parts = H.islands(parts[0])
                    # The twist helper on the AC-2 right sleeve has a different
                    # rest offset. Seat the hard pieces on the main arm joints.
                    for i, piece in enumerate(parts):
                        size = len(piece.faces)
                        if size in (410, 488, 554, 260):
                            parts[i] = H.rigid(piece, side + ("shoulder" if size in (410, 488) else "elbow"))
                        else:
                            piece.joints[piece.joints == 0x82403d12] = thin("r_shoulder")
                self.set("1d20d6ee", t, parts, "Biker Scout matching flightsuit and pouches", body)
                if t == 20:
                    parts = parts + self.scout_radio()
                self.set("55fd699b", t, parts, "Biker Scout field radio, flightsuit and pouches", body)
                if t in (41, 51, 61, 71):
                    self.scout_limb(body, t, parts, charcoal, scout)
            # The A-9 waist has hips, thighs and spine1, but no upper spine or
            # neck. Split the B-08 abdominal draw at its actual island boundary.
            band, neck = H.islands(self.get("1d20d6ee", 21)[0])
            require((len(band.faces), len(neck.faces)) == (571, 272), "Scout waist cut")
            chest = [replace(s, material=scout) for s in self.get("1d20d6ee", 20) + [neck]]
            trousers, = self.get("1d20d6ee", 31)
            waist = [replace(trousers, material=scout), H.rigid(replace(band, material=scout), "spine1")]
            waist.extend(H.rigid(p, "spine1") for p in self.pouches())
            self.set("16e1b9d3", 20, chest + self.scout_radio(), "Scout chest, collar and field radio", body)
            self.set("16e1b9d3", 30, waist, "Scout cummerbund, codpiece and pouches", body)
            for t in (20, 80, 90):
                self.set("d879973a", t, self.get("d879973a", t, body), "Crimson Recon bridge LODs", body)
            # The old hip-bound Recon thigh plates separate from the shared
            # knees in a stride. Match the Scout trouser cut and weights.
            self.set("d879973a", 30, [replace(trousers, material=charcoal)],
                     "Crimson Recon belt and articulated trousers", body)
            for k in ("26bf31fe", "20a85cc1"):
                for t in (80, 90):
                    self.set(k, t, [], "Remove second shoulder over Scout flightsuit", body)

    def scout_limb(self, body: int, slot: int, parts: list[Surface], charcoal: int, scout: int) -> None:
        kit = "16e1b9d3"
        shared = {"16e1b9d3", "d879973a"}
        targets = slots(self.kits[kit], body)
        if slot in (41, 51):
            slot -= 1
        else:
            shoulder = slot + 19
            require(self.owners[targets[shoulder]] == {kit} and self.owners[targets[slot-1]] == shared,
                    "Unexpected A-9 shoulder or sleeve owners")
            pad, = [p for p in parts if len(p.faces) == 410]
            self.set(kit, shoulder, [pad], "White contoured Scout shoulder", body)
            self.set(kit, slot - 1, [], "Clear duplicate Scout and Recon arms", body)
            parts = [p for p in parts if p is not pad]
        require(self.owners[targets[slot]] == shared, "Unexpected Scout limb owners")
        # Keep black cloth and glove wear from the B-08 livery, with charcoal
        # armor on the shared legs and forearms. Each kit owns its own bells.
        dark = [replace(p, material=scout if len(p.faces) in (2558, 1366, 1238, 1342, 1104) else charcoal)
                for p in parts]
        self.set(kit, slot, dark, "Articulated black Scout and Recon flightsuit", body)

    def scout_radio(self):
        """Mount the radio on the right bevel of the existing Scout backpack."""
        dark = self.finish.finish("radio", (34, 35, 38), 158)
        steel = self.finish.finish("anodized", (112, 116, 118), 96)
        radio = [H.box((0, 0, 0), (.084, .068, .158), .010, dark, "chest"),
                 H.box((0, -.035, .009), (.064, .009, .088), .004, steel, "chest"),
                 H.tube([(.020, 0, .074), (.020, 0, .089), (.020, 0, .095)],
                        [.013, .013, .010], steel, "chest"),
                 H.tube([(.020, 0, .090), (.020, -.007, .124), (.025, -.044, .235)],
                        [.009, .007, .003], dark, "chest")]
        for z in np.linspace(-.017, .033, 5):
            radio.append(H.box((0, -.040, z), (.047, .004, .006), .001, dark, "chest"))
        return [s.move(H.rz(28), np.zeros(3), [.113, -.236, 1.413]) for s in radio]

    def pouches(self):
        canvas = self.finish.finish("pouch", (193, 191, 176), 198, True)
        flap = self.finish.finish("flap", (213, 212, 202), 189, True)
        trim = self.finish.finish("tape", (155, 157, 149), 161, True)
        result = []
        for d in (-1, 1):
            center = np.array([.145 * d, .104, 1.155])
            for y, z, size, r, mat in [
                (0, 0, (.104, .078, .136), .012, canvas),
                (.013, .049, (.108, .067, .045), .007, flap),
                (.045, .028, (.105, .006, .007), .002, trim),
                (.042, .009, (.022, .008, .056), .003, flap),
            ]:
                angle = H.rz(-30 * d)
                s = H.box((0, y, z), size, r, mat, "spine2")
                result.append(s.move(angle, np.zeros(3), center))
        return result

    def scout_filter(self):
        # The original breather is all one light surface. Seat a black recessed
        # grille and a short raised round valve on the sloping central snout.
        rubber = self.finish.finish("seal", (22, 24, 26), 193)
        steel = self.finish.finish("anodized", (112, 116, 118), 96)
        vent = [H.box((0, .152, 1.672), (.031, .011, .058), .004, rubber, "head", tilt=6),
                H.tube([(0, .153, 1.689), (0, .161, 1.689)], [.011, .010], steel, "head"),
                H.tube([(0, .160, 1.689), (0, .163, 1.689)], [.007, .0065], rubber, "head")]
        for z in (1.651, 1.657, 1.663, 1.669):
            vent.append(H.box((0, .158, z), (.023, .004, .002), .0006, steel, "head"))
        return vent

    def jump_breather(self, orbital: bool):
        """Seat both inlet collars on the existing vocoders. Keep the hoses on the head joint."""
        rubber = self.finish.finish("seal", (22, 24, 26), 193)
        steel = self.finish.finish("anodized", (112, 116, 118), 96)
        parts = []
        for d in (-1, 1):
            x = d * .051
            for y0, y1, radius, mat in ((.110, .140, .020, rubber), (.137, .146, .018, steel),
                                        (.145, .149, .014, rubber)):
                parts.append(H.tube([(x, y0, 1.626), (x, y1, 1.626)], [radius] * 2, mat, "head"))
            if orbital:
                continue
            path = np.array([(.051, .146, 1.626), (.052, .159, 1.625), (.060, .169, 1.622),
                             (.075, .171, 1.619), (.092, .166, 1.618), (.111, .153, 1.619),
                             (.129, .132, 1.621), (.140, .105, 1.624), (.146, .070, 1.628),
                             (.148, .033, 1.638), (.146, .012, 1.650), (.131, -.002, 1.658)])
            path[:, 0] *= d
            arc = np.r_[0, np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))]
            samples = np.linspace(0, arc[-1], 121)
            tube = np.column_stack([np.interp(samples, arc, axis) for axis in path.T])
            rib = .011 + .0012 * np.cos(np.linspace(0, 54 * np.pi, len(tube)))
            parts.append(H.tube(tube, rib, rubber, "head", 12))
            parts.append(H.tube(path[-2:], [.017, .018], steel, "head"))
        return parts

    def helmets(self, clones):
        rubber = self.finish.finish("seal", (22, 24, 26), 193)
        shell, = self.get("affb955b", 0)
        white = self.finish.paint("ceramic", shell.material, (153, 155, 154))
        clean = shell.move(np.diag([.973, .995, .984]), NECK_PIVOT, [0, .024, .021])
        clean = replace(clean, material=white)

        def seat(k, parts, action):
            # Keep all seven ribs and the varying lower rim at both densities.
            for compact in (False, True):
                extras = [H.seal(rubber, sides=24 if compact else 48),
                          H.lining(parts[0], rubber, sides=40 if compact else 64)]
                self.set(k, 0, parts + extras, action, compact=compact)

        for k in ("df8e4ada", "45d80a38", "261c4a52", "b4027b70", "ec49526f", "a3a7e93d",
                  "affb955b", "41211c7f"):
            seat(k, [clean], "OT shell, returned lower rim and ribbed neck")
        worn = self.finish.veteran(shell.material, helmet=True)
        seat("b19d6c0a", [replace(clean, material=worn)], "Scuffed Veteran shell and matching ribbed seal")
        for k in ("48226e8f", "289884f4", "9f3f8a17", "47bcec20", "ee2e8ce0", "da64ee0d"):
            origin = k if k == "47bcec20" else "48226e8f"
            scout = [s for s in self.get(origin, 0) if s.material != SEAL]
            seat(k, scout + self.scout_filter(), "Biker Scout visor, snout and ribbed neck")
        for k in ("6478678e", "93ad3833"):
            parts = [s.move(H.rx(-6), NECK_PIVOT, [0, .008, .026])
                     for s in self.get(k, 0) if s.material != SEAL]
            seat(k, parts, "TIE chin, lower liner and ribbed neck")
        for k, action in helmets.DESIGNS.items():
            for compact in (False, True):
                self.set(k, 0, helmets.sculpt(self.finish, k, compact), action, compact=compact)
        for k in ("c1611ac9", "ae8f7b4c", "b407147e"):
            faceplate = max(self.get(k, 0), key=lambda s: len(s.faces))
            seat(k, [faceplate], "Original specialist faceplate over a raised seal")
        seat("3b5af7c7", [clean], "OT garrison helmet and ribbed neck")
        slate, gold, red = (75, 78, 92), (212, 164, 65), (179, 37, 36)
        ceramic = (188, 189, 184)
        for k, base, stripe, twin in [
            ("f646f083", slate, gold, False), ("24fdb2c0", slate, gold, True),
            ("da8bbeaa", (188, 189, 184), slate, True),
            ("203f720c", (193, 192, 186), red, True),  # CM-14 and TR-117 share one helmet.
            ("9e987d5e", ceramic, (44, 74, 148), False),
            ("4e8f9f4f", ceramic, red, False), ("212df664", ceramic, (53, 128, 201), True),
            ("4e0785ae", ceramic, (221, 106, 36), False), ("37c61642", slate, (183, 83, 29), False),
            ("2e15716b", ceramic, (85, 93, 101), False), ("735a0c0b", ceramic, (65, 80, 90), True),
            ("89b1b9e3", (45, 51, 59), gold, False), ("dc7304b9", (56, 62, 52), red, False),
            ("f5cb7633", (46, 48, 53), red, True), ("fcde237a", (59, 62, 72), red, False),
            ("790c1b61", (174, 28, 31), ceramic, True), ("a67010e7", ceramic, red, False),
            ("b18b6c66", (184, 188, 195), red, True), ("bd1e5e84", (195, 193, 176), red, True),
            ("d2a83ca7", (176, 179, 179), (107, 121, 133), True),
            ("97d7668f", ceramic, (109, 124, 142), False),
            ("7fa97f66", (166, 167, 163), (208, 130, 39), False),
            ("1805a245", (50, 49, 54), red, True), ("542c752e", (45, 42, 55), red, False)
        ]:
            livery = self.finish.banded(shell, "crown-" + k, base, stripe, twin)
            helmet = [replace(clean, material=livery)]
            if k in ("d2a83ca7", "97d7668f"):
                helmet.extend(self.jump_breather(k == "97d7668f"))
                seat(k, helmet, "Flight breather, crown markings, fitted rim and seal")
            else:
                seat(k, helmet, "Straight crown markings, returned rim and neck")
        mud = self.finish.paint("mimban-shell", shell.material, (117, 105, 84))
        seat("f06ad8d7", [replace(clean, material=mud)], "Mimban shell in matching mud armor finish")
        for k in ("930dc02f", "677bee02", "584ab37b"):
            visor = max(self.get("584ab37b", 0), key=lambda s: len(s.faces))
            if k == "930dc02f":
                visor = replace(visor, material=self.finish.optic(visor.material))
            seat(k, [visor], "Imperial black respirator and ribbed neck")
        for k in ("fdb93622", "37442029", "a5574ac2"):
            parts = [s for s in self.get(k, 0) if s.material not in (SEAL, 0xfc41c78789957e70)]
            paint = self.finish.paint("weather-shell", shell.material, (122, 123, 112))
            hood = parts[-1].move(np.diag([1.04, 1.04, 1]), NECK_PIVOT, [0, 0, .006])
            seat(k, [replace(clean, material=paint), hood], "Wet-weather shell and ribbed neck")
        clone, = self.get("dcce533f", 0, source=clones)
        blue = self.finish.phase_two(clones, clone.material, "501st")
        crimson = self.finish.phase_two(clones, clone.material, "purge")
        for k, finish in (("085838c1", blue), ("dcce533f", crimson)):
            seat(k, [replace(clone, material=finish)], "Phase II geometry and ribbed neck")
        # DP-53 in the Clones reference has an optional monocular sight on
        # the same Phase II shell. Use that hardware for the airborne cut.
        _, sight, lens = self.get("085838c1", 0, source=clones)
        scope = self.finish.finish("rangefinder-lens", (58, 148, 174), 52)
        instrument = [replace(s.move(np.eye(3), NECK_PIVOT, [.016, -.004, .032]), material=mat)
                      for s, mat in ((sight, rubber), (lens, scope))]
        seat("529efe65", [clean, *instrument], "OT marksman with a temple-mounted rangefinder")
        optic = self.finish.finish("purge-optic", (162, 20, 12), 64)
        seat("24e765ba", [replace(clone, material=crimson), replace(sight, material=rubber),
                          replace(lens, material=optic)], "Airborne Phase II with monocular sight")
        elite = self.finish.phase_two(clones, clone.material, "elite")
        green = self.finish.finish("elite-optic", (69, 191, 105), 58)
        seat("0b66fc55", [replace(clone, material=elite), replace(sight, material=rubber),
                         replace(lens, material=green)], "Elite Squad clone with green monocular")
        # The same 7,722-triangle OT helmet also ships as a set of unit-specific
        # painted skins. Identify compatible UVs explicitly and retain the livery.
        for k, row in sorted(self.kits.items()):
            if row["kind"] != 1 or not row["title"] or k in self.frozen:
                continue
            key = slots(row, 0)[0], UNIT
            if key in self.changes or key not in self.pack:
                continue
            painted = [s for s in self.get(k, 0) if len(s.faces) == 7722]
            if painted:
                require(len(painted) == 1 and np.array_equal(painted[0].uv, shell.uv),
                        f"Unrecognized helmet cut {k}")
                seat(k, [replace(clean, material=painted[0].material)], "OT marked shell and neck seal")
