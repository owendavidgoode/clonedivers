"""Parametric Empire headgear. Profiles are in millimetres about the player head joint."""
from __future__ import annotations

import numpy as np
from scipy.interpolate import PchipInterpolator

import r70_shape as H
from r70_finish import Finishes
from r70_mesh import Surface

# The arctic kits share an insulated cowl. Environmental suits use the same
# shell cut with a filter grille, different fabrics and a branch marking.
WINTER = ("5aaf5d66", "056848e9", "63aa42c5", "7c59469b", "91d773c8")
FILTERS = {
    "8166c1cc": ((192, 190, 178), (151, 150, 142), (192, 96, 38)),   # Probe Recon
    "f3bcf18e": ((94, 90, 78), (70, 70, 65), (177, 102, 43)),       # EVO
    "fd428984": ((46, 45, 49), (36, 35, 39), (158, 26, 25)),        # Pyre
    "df5f7ccb": ((182, 186, 159), (134, 144, 117), (85, 96, 64)),   # Bio-hazard
    "de575ea9": ((85, 96, 67), (58, 69, 66), (131, 129, 80)),       # Swamp
    "b1d021ff": ((190, 189, 182), (161, 156, 148), (172, 31, 26)),  # Light incinerator
    "73893816": ((189, 185, 173), (113, 25, 25), (165, 29, 25)),    # Incinerator
}
DESIGNS = {**dict.fromkeys(WINTER, "Snowtrooper dome and insulated breather cowl"),
           **dict.fromkeys(FILTERS, "Environmental hood with armored respirator"),
           "8af14536": "Swept Navy shell, comms and blast shield",
           "e4e2b61b": "Viper hood, tactical visor and rangefinder",
           "ed2350ca": "Gunner dome and recessed visor",
           "6809ad22": "Royal Guard lacquered visor cowl",
           "a8bf0ccb": "Shadow Guard obsidian visor cowl"}


class Helmet:
    """Loft at two densities from the same profiles and retain the actual visor recesses."""

    def __init__(self, finish: Finishes, compact: bool):
        self.finish = finish
        self.compact = compact
        self.n = 40 if compact else 80
        self.angle = np.linspace(-np.pi, np.pi, self.n, endpoint=False)
        self.parts: list[Surface] = []
        self.seal = finish.finish("seal", (22, 24, 26), 193)
        self.steel = finish.finish("anodized", (112, 116, 118), 96)
        self.black = finish.finish("black-optic", (14, 16, 18), 38)

    def rings(self, profile: list[tuple], rows: int) -> np.ndarray:
        """Shape-preserving interpolation of height, half-width, depth and fore/aft offset."""
        spline = PchipInterpolator(np.linspace(0, 1, len(profile)), profile)
        z, x, y, center = spline(np.linspace(0, 1, rows // 2 + 1 if self.compact else rows)).T
        return np.stack((-x[:, None] * np.sin(self.angle),
                         center[:, None] + y[:, None] * np.cos(self.angle),
                         np.broadcast_to(z[:, None], (len(z), self.n))), axis=2)

    def panel(self, points: np.ndarray, mat: int, *, closed: bool = False) -> None:
        self.parts.append(H.loft(points * .001, mat, "head", closed=closed, caps=False))

    def disc(self, center: tuple, axis: tuple, radii: tuple, depth: float, mat: int) -> None:
        n = np.asarray(axis, float)
        n /= np.linalg.norm(n)
        path = np.asarray(center) + np.outer(np.linspace(-depth, 0, len(radii)), n)
        self.parts.append(H.tube(path * .001, np.asarray(radii) * .001, mat, "head",
                                 10 if self.compact else 24))

    def lip(self, edge: np.ndarray, material: int, width: float, height: float) -> None:
        """Rolled bead following the varying height of a brim or cowl."""
        radial = np.stack((-np.sin(self.angle), np.cos(self.angle), np.zeros(self.n)), axis=1)
        rim = [edge + radial * r + [0, 0, h] for r, h in
               ((-2, 0), (width, 1), (width, height - 1), (-8, height))]
        for a, b in zip(rim, rim[1:]):
            self.panel(np.stack((a, b)), material, closed=True)

    def lining(self, edge: np.ndarray) -> None:
        # Return the actual cut edge to a closed balaclava inside the ribbed seal.
        inner = np.stack((-58 * np.sin(self.angle), 53 * np.cos(self.angle) - 23,
                          np.full(self.n, 1593)), axis=1)
        rings = np.stack((inner, .75 * edge + .25 * inner - [0, 0, 4], edge))
        self.panel(rings, self.seal, closed=True)

    def window(self, rim: np.ndarray, glass: int, frame: int, depth: float) -> None:
        """Recess a curved pane, returning all four edges to the cut in the shell."""
        pane = rim.copy()
        pane[:, :, 2] += .13 * (rim[[0, -1], :, 2].mean(0) - pane[:, :, 2])
        radial = pane[:, :, :2] - [0, -22]
        pane[:, :, :2] -= depth * radial / np.linalg.norm(radial, axis=2, keepdims=True)
        pane[:, :, 0] *= .984
        self.panel(pane, glass)
        edges = np.stack((rim, pane))
        for strip in (edges[:, 0], edges[:, :, -1], edges[:, -1, ::-1], edges[:, ::-1, 0]):
            self.panel(strip, frame)

    def shell(self, lower: np.ndarray, upper: np.ndarray, plate: int, glass: int,
              span: int, depth: float, *, bridge: int = 0, frame: int | None = None,
              skirt: int | None = None) -> None:
        """A continuous crown and skirt with one panoramic opening or a pair of lenses."""
        mid = np.linspace(lower[-1], upper[0], 4 if self.compact else 7)
        rings = np.concatenate((lower[:-1], mid, upper[1:]))
        shell = H.loft(rings * .001, plate, "head")
        # H.loft emits the two triangle halves of the grid, then the lower
        # and upper lids. Replace the flat lower lid with the fitted lining.
        keep = np.ones((len(rings) - 1, self.n), bool)
        center = self.n // 2
        span = span // 2 if self.compact else span
        bridge = bridge // 2 if self.compact else bridge
        openings = [(-span, -bridge), (bridge, span)] if bridge else [(-span, span)]
        for left, right in openings:
            start, stop = center + left, center + right
            keep[len(lower) - 1:len(lower) + len(mid) - 2, start:stop] = False
            self.window(mid[:, start:stop + 1], glass, frame or plate, depth)
        keep = np.r_[keep.ravel(), keep.ravel(), np.zeros(self.n, bool), np.ones(self.n, bool)]
        if skirt is not None:
            mask = np.zeros_like(keep)
            for start in (0, (len(rings) - 1) * self.n):
                mask[start:start + (len(lower) - 1) * self.n] = True
            cloth = shell.subset(mask)
            cloth.material = skirt
            self.parts.append(cloth)
            keep &= ~mask
        self.parts.append(shell.subset(keep))
        self.lining(lower[0])

    def guard(self, shadow: bool) -> None:
        plate = (self.finish.finish("shadow-helm", (20, 21, 25), 50) if shadow else
                 self.finish.finish("royal-plate", (156, 12, 22), 56))
        glass = self.finish.finish("shadow-visor", (64, 6, 12), 33) if shadow else self.black
        a = self.angle
        front = np.maximum(0, np.cos(a))
        lower = self.rings([(1544, 151, 169, -20), (1578, 138, 158, -21),
                            (1628, 129, 146, -22), (1670, 125, 141, -22),
                            (1699, 125, 145, -22)], 22)
        t = np.linspace(0, 1, len(lower))[:, None]
        # The skirt skims the shoulders but drops to a point at the throat.
        # Two inset cheek planes converge under the ends of the narrow visor.
        lower[:, :, 2] += (1 - t) ** 2 * (26 * np.sin(a) ** 2 + 12 * (1 - front))
        lower[:, :, 2] += t ** 3 * 15 * np.sin(a) ** 2
        cheeks = np.exp(-((abs(a) - .30 - .82 * t ** 1.65) / .245) ** 2)
        lower[:, :, 1] += 12 * front ** 16 - 23 * cheeks * np.sin(np.pi * t)
        lower[:, :, 0] *= 1 - .085 * cheeks * np.sin(np.pi * t)
        upper = self.rings([(1736, 125, 151, -22), (1776, 125, 149, -24),
                            (1820, 114, 135, -28), (1858, 86, 101, -31),
                            (1881, 46, 54, -32), (1889, 5, 6, -32)], 24)
        falloff = np.linspace(1, 0, len(upper))[:, None]
        upper[:, :, 1] += (8 * front ** 16 + 3 * front ** 90) * falloff
        upper[:, :, 2] -= 8 * np.sin(a) ** 2 * falloff ** 3
        self.shell(lower, upper, plate, glass, 14, 10, frame=self.seal)

    def snow(self, kit: str) -> None:
        if kit in FILTERS:
            armor, fabric, accent = FILTERS[kit]
            plate = self.finish.finish("filter-shell-" + kit, armor, 119)
            cloth = self.finish.finish("filter-cowl-" + kit, fabric, 190, True)
            stripe = self.finish.finish("filter-trim-" + kit, accent, 117)
        else:
            plate = self.finish.finish("snow-ceramic", (212, 214, 210), 103)
            cloth = (self.finish.finish("arctic-cowl", (176, 185, 189), 192, True)
                     if kit in ("63aa42c5", "91d773c8") else
                     self.finish.finish("snow-cowl", (196, 194, 184), 191, True))
        a = self.angle
        front = np.maximum(0, np.cos(a))
        lower = self.rings([(1554, 149, 160, -21), (1581, 138, 155, -22),
                            (1634, 120, 142, -20), (1678, 113, 137, -18),
                            (1697, 118, 140, -19)], 20)
        t = np.clip((lower[:, :1, 2] - 1554) / 143, 0, 1)
        fold = np.cos(14 * a + .34 * np.sin(4 * a) * t) + .31 * np.cos(22 * a)
        ripple = (1 - t) ** .8 * (5.4 * fold + 2 * np.cos(7 * a))
        lower[:, :, 0] -= ripple * np.sin(a)
        lower[:, :, 1] += ripple * np.cos(a) + (10 + 13 * np.sin(np.pi * t)) * front ** 20
        lower[:, :, 1] += 5 * front ** 68 * (1 - t)
        lower[:, :, 2] += (1 - t) ** 2 * (15 * np.sin(a) ** 2 + 3 * fold)
        lower[:, :, 2] += t ** 4 * (13 * np.sin(a) ** 2 - 11 * np.exp(-((abs(a) - .42) / .29) ** 2))
        upper = self.rings([(1733, 132, 151, -19), (1744, 150, 170, -19),
                            (1757, 142, 161, -20), (1803, 130, 149, -24),
                            (1844, 103, 116, -26), (1870, 62, 72, -27),
                            (1881, 5, 6, -27)], 23)
        falloff = np.linspace(1, 0, len(upper))[:, None]
        upper[:, :, 2] += falloff ** 3 * (13 * np.sin(a) ** 2 - 32 * (1 - front) ** 2)
        self.shell(lower, upper, plate, self.black, 12, 7, bridge=2, frame=self.seal, skirt=cloth)
        self.lip(upper[2 if self.compact else 4], plate, 5, 7)
        u, v = np.meshgrid(np.linspace(-1, 1, 19 if self.compact else 43),
                           np.linspace(0, 1, 6 if self.compact else 11))
        phi = np.pi + u * (1.92 + .28 * v)
        # Turn the forward edges in against the cloth at the cheek.
        tuck = 22 * u ** 8 * (1 - v ** 4)
        x = -(150 - 10 * v - tuck) * np.sin(phi)
        y = -19 + (172 - 14 * v - tuck) * np.cos(phi)
        z = 1586 + 134 * v + (31 - 7 * v) * u ** 2 + 10 * u ** 8 * (1 - v)
        hood = H.lined(np.stack((x, y, z), axis=2) * .001, plate, self.seal, plate, "head", .004)
        if kit in FILTERS:
            side = hood[0]
            row = side.faces.min(axis=1) // u.shape[1]
            band = (row >= (3 if self.compact else 6)) & (row < (4 if self.compact else 8))
            mark = side.subset(band)
            mark.material = stripe
            hood[0] = side.subset(~band)
            hood.append(mark)
            self.grille((0, 147, 1638), 47, 46, 9, 5)
        self.parts += hood
        for d in (-1, 1):
            axis = (d * .54, .83, -.1)
            self.disc((d * 69, 112, 1624), axis, (17, 18, 16), 22, plate)
            self.disc((d * 71, 115, 1624), axis, (13, 13), 6, self.seal)
            self.disc((d * 72, 117, 1624), axis, (8, 7), 4, self.black)

    def grille(self, center: tuple, width: float, height: float, pitch: float, ribs: int) -> None:
        """Inset frame with inclined metal louvers on the sloping snout."""
        angle = H.rx(pitch)
        origin = np.array(center) * .001
        # Bury the back of the housing in the curved jaw, keeping the grille
        # face seven millimetres in front of its mounting plane.
        base = H.box((0, -.012, 0), (width * .001, .038, height * .001), .004, self.seal, "head")
        self.parts.append(base.move(angle, np.zeros(3), origin))
        for z in np.linspace(-height * .36, height * .36, ribs):
            strip = np.array([[[x, y, z + dz] for x in (width * .42, -width * .42)]
                              for y, dz in ((6, -2), (9, -1), (10, .6), (6, 1.6))])
            for j in range(3):
                self.panel(strip[j:j + 2] @ angle.T + center, self.steel)

    def gunner(self) -> None:
        plate = self.finish.finish("gunner-enamel", (18, 19, 22), 52)
        silver = self.finish.finish("sensor-silver", (165, 170, 171), 73)
        a = self.angle
        front = np.maximum(0, np.cos(a))
        lower = self.rings([(1576, 148, 168, -69), (1588, 142, 166, -61),
                            (1630, 140, 179, -48), (1679, 142, 188, -34),
                            (1705, 143, 190, -26)], 16)
        t = (lower[:, :1, 2] - 1576) / 129
        lower[:, :, 2] += (1 - t) ** 2 * (23 * np.sin(a) ** 2 - 7 * (1 - front)) + 10 * t * front
        jaw = np.exp(-((abs(a) - .46 - .58 * t) / .22) ** 2) * np.sin(np.pi * t)
        lower[:, :, 1] += (1 - t) * (27 * front ** 12 - 6 * np.cos(5 * a) * front ** 2) - 19 * jaw
        lower[:, :, 0] *= 1 - .085 * jaw
        upper = self.rings([(1728, 139, 178, -26), (1737, 141, 181, -27),
                            (1773, 141, 179, -31), (1820, 132, 158, -43),
                            (1861, 106, 125, -53), (1886, 65, 75, -57),
                            (1897, 5, 6, -57)], 20)
        upper[:, :, 2] += ((1897 - upper[:, :1, 2]) / 169) ** 3 * 10 * front
        visor = self.finish.finish("gunner-glass", (9, 13, 20), 29)
        self.shell(lower, upper, plate, visor, 16, 10, frame=self.seal)
        self.lip(lower[0], self.seal, 2, 6)
        self.grille((0, 147, 1628), 63, 39, -21, 5)
        self.crest((0, 140, 1803), 31)
        for d in (-1, 1):
            # Silver pickup studs sit in concentric, recessed dark collars.
            axis = (.48 * d, .86, .16)
            self.disc((58 * d, 139, 1764), axis, (19, 20, 18), 21, self.seal)
            self.disc((60 * d, 143, 1765), axis, (15, 15, 13), 8, silver)
            self.disc((61 * d, 145, 1765), axis, (9, 9), 4, self.black)
            self.disc((62 * d, 147, 1766), axis, (6, 5), 4, silver)

    def viper(self) -> None:
        olive = self.finish.finish("viper-duraplast", (54, 62, 50), 130)
        jaw = self.finish.finish("viper-jaw", (34, 37, 35), 156)
        glass = self.finish.finish("viper-glass", (8, 30, 25), 33)
        a = self.angle
        front = np.maximum(0, np.cos(a))
        lower = self.rings([(1589, 104, 136, -18), (1614, 118, 153, -21),
                            (1652, 125, 149, -22), (1673, 127, 150, -22)], 14)
        t = np.linspace(0, 1, len(lower))[:, None]
        lower[:, :, 2] += 18 * (1 - t) * np.sin(a) ** 2 + 16 * t ** 2 * (front ** 20 + np.sin(a) ** 2)
        lower[:, :, 1] += (9 + 13 * np.sin(np.pi * t)) * front ** 18
        upper = self.rings([(1751, 134, 160, -15), (1779, 130, 149, -22),
                            (1826, 106, 123, -29), (1854, 71, 76, -32),
                            (1868, 6, 6, -34)], 17)
        upper[:, :, 2] += np.linspace(1, 0, len(upper))[:, None] ** 2 * 13 * np.sin(a) ** 2
        self.shell(lower, upper, olive, glass, 16, 9, frame=self.seal, skirt=jaw)

        # A projecting Scout peak with a downturned lip and swept-back temples.
        phi, v = np.meshgrid(np.linspace(-1.52, 1.52, 17 if self.compact else 39),
                             np.linspace(0, 1, 4 if self.compact else 8))
        x = -(147 - 29 * v) * np.sin(phi)
        y = -17 + (201 - 70 * v) * np.cos(phi)
        z = 1749 + 36 * v - 13 * np.sin(phi) ** 4 + 5 * np.cos(2 * phi)
        self.parts += H.lined(np.stack((x, y, z), axis=2) * .001, olive, jaw, olive, "head", .006)
        for d in (-1, 1):
            # Recessed cheek blades run from the respirator to the ear assemblies.
            u, v = np.meshgrid(np.linspace(0, 1, 8 if self.compact else 17), np.linspace(0, 1, 4))
            theta = .24 + 1.05 * u + .12 * v
            x = d * (122 + 10 * v) * np.sin(theta)
            y = -16 + (162 - 3 * v) * np.cos(theta)
            z = 1605 + 30 * u + v * (45 + 6 * u)
            cheek = np.stack((x, y, z), axis=2)[:, ::-d] * .001
            self.parts += H.lined(cheek, jaw, jaw, olive, "head", .009)
            self.disc((139 * d, -15, 1713), (d, 0, 0), (38, 40, 35), 26, jaw)
            self.disc((144 * d, -15, 1713), (d, 0, 0), (27, 25), 8, olive)
        self.parts.append(H.box((0, .127, 1.637), (.073, .058, .078), .012, olive, "head", tilt=17))
        self.grille((0, 153, 1645), 51, 51, 17, 6)
        self.parts += [H.box((.145, -.003, 1.761), (.019, .028, .120), .004, jaw, "head", tilt=-9),
                       H.box((.142, .014, 1.815), (.038, .076, .036), .007, olive, "head")]
        self.disc((142, 55, 1815), (0, 1, 0), (14, 12), 9, self.seal)
        self.disc((142, 57, 1815), (0, 1, 0), (9, 9), 4, glass)

    def crest(self, center: tuple, tilt: float) -> None:
        """Six spokes and a bright rim on a recessed forehead medallion."""
        white = self.finish.finish("navy-crest", (208, 211, 215), 79)
        angle = H.rx(tilt)
        self.disc(center, tuple(angle[:, 1]), (23, 23, 21), 12, self.seal)
        t = np.linspace(0, np.pi * 2, 24 if self.compact else 48, endpoint=False)
        for lo, hi in [(15, 19), (4, 7)]:
            rings = np.array([np.stack((r * np.cos(t), np.ones_like(t), r * np.sin(t)), axis=1)
                              for r in (lo, hi)])
            self.panel(rings @ angle.T + center, white, closed=True)
        for phi in np.arange(6) * np.pi / 3:
            x, z = np.array([[-2, 2], [-2, 2], [-4, 4], [-4, 4]]), np.array([[6], [10], [11], [16]])
            spoke = np.stack((x * np.cos(phi) - z * np.sin(phi), np.full_like(x, 2),
                              x * np.sin(phi) + z * np.cos(phi)), axis=2)
            self.panel(spoke[:, ::-1] @ angle.T + center, white)

    def navy(self) -> None:
        plate = self.finish.finish("navy-enamel", (20, 22, 25), 58)
        rim = self.finish.finish("navy-rim", (76, 80, 86), 91)
        mask = self.finish.finish("navy-knit", (29, 30, 34), 207, True)
        crown = self.rings([(1748, 165, 193, -29), (1760, 161, 188, -30),
                            (1810, 142, 159, -36), (1857, 108, 116, -45),
                            (1884, 65, 70, -49), (1895, 5, 6, -49)], 21)
        sweep = 1 - np.cos(self.angle)
        t = np.linspace(1, 0, len(crown))[:, None]
        crown[:, :, 2] -= 65 * sweep * t ** 2
        crown[:, :, 1] -= 10 * sweep * t ** 3
        bowl = H.loft(crown * .001, plate, "head")
        base = 2 * (len(crown) - 1) * self.n
        self.parts.append(bowl.subset(np.r_[np.ones(base, bool), np.zeros(self.n, bool), np.ones(self.n, bool)]))
        self.lip(crown[0], rim, 3, 7)
        inner = self.rings([(1759, 91, 116, -23), (1760, 94, 118, -23)], 2)[0]
        self.panel(np.stack((inner, crown[0])), self.seal, closed=True)
        self.crest((0, 153, 1785), 30)

        # The rear guard wraps around the ears but leaves the face open.
        u, v = np.meshgrid(np.linspace(-1, 1, 23 if self.compact else 49),
                           np.linspace(0, 1, 6 if self.compact else 12))
        phi = np.pi + (1.58 + .46 * v) * u
        x = -(179 - 50 * v) * np.sin(phi)
        y = -58 + 33 * v + (190 - 47 * v) * np.cos(phi)
        z = 1559 + 193 * v + 28 * u ** 2 * (1 - v)
        skirt = np.stack((x, y, z), axis=2)
        self.parts += H.lined(skirt * .001, plate, self.seal, rim, "head", .006)
        self.parts.append(H.rounds([(1.584, .056, .071), (1.598, .077, .102),
                                    (1.627, .093, .128), (1.667, .106, .134),
                                    (1.719, .110, .131), (1.773, .104, .120),
                                    (1.800, .090, .106)], mask, "head", 24 if self.compact else 48,
                                   center=(0, -.014)))
        phi, v = np.meshgrid(np.linspace(-1.29, 1.29, 17 if self.compact else 37),
                             np.linspace(0, 1, 5 if self.compact else 9))
        x = -(121 + 9 * v) * np.sin(phi)
        y = -6 + (144 + 11 * v) * np.cos(phi)
        z = 1666 + 90 * v + 8 * np.cos(2 * phi) - 26 * v * np.sin(phi) ** 2
        self.parts += H.lined(np.stack((x, y, z), axis=2) * .001, self.black, self.seal, rim, "head", .005)
        for d in (-1, 1):
            axis = (d, 0, 0)
            self.disc((129 * d, 10, 1674), axis, (33, 37, 34), 34, plate)
            self.disc((134 * d, 10, 1674), axis, (26, 24), 10, self.steel)
            self.disc((137 * d, 10, 1674), axis, (17, 17), 6, rim)
            self.disc((139 * d, 10, 1674), axis, (8, 7), 4, self.steel)
        strap = np.array([[-109, 18, 1660], [-101, 41, 1637], [-81, 63, 1611],
                          [-57, 82, 1603], [-25, 97, 1601], [0, 99, 1600]])
        band = np.concatenate((strap, strap[-2::-1] * [-1, 1, 1]))
        points = np.stack((band[::-1] - [0, 3, 9], band[::-1] + [0, 3, 9]))
        self.parts += H.lined(points * .001, rim, self.seal, self.seal, "head", .005)


def sculpt(finish: Finishes, kit: str, compact: bool) -> list[Surface]:
    helm = Helmet(finish, compact)
    if kit in WINTER or kit in FILTERS:
        helm.snow(kit)
    elif kit == "8af14536":
        helm.navy()
    elif kit == "ed2350ca":
        helm.gunner()
    elif kit == "e4e2b61b":
        helm.viper()
    elif kit in ("6809ad22", "a8bf0ccb"):
        helm.guard(kit == "a8bf0ccb")
    else:
        raise ValueError(f"Unknown helmet {kit}")
    # The Royal Guard's 12-node graph exposes only head, without a neck node.
    root = "head" if kit == "6809ad22" else "neck"
    return helm.parts + [H.seal(helm.seal, root=root, sides=14 if compact else 32)]
