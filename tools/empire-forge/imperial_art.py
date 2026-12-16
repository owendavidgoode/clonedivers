"""Original fictional blaster skins in the target game's rest frame.

All coordinates below are visual mesh coordinates, scaled to Stingray on
export. Material names select private, palette-derived variants.
"""
import importlib
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
B = importlib.import_module("build-lego-stud-blaster-production").B

STYLES = {
    "carbon": ((.014, .017, .022), .55),
    "graphite": ((.048, .056, .068), .37),
    "alloy": ((.24, .265, .285), .22),
    "vermilion": ((.71, .034, .012), .16),
}
TARGETS = {
    0xc85f576d5e086147: ("LAS-12 Sai", "E-11 / Patrol", 0x6600b5e755a21f1f),
    0xa8a91eb54892b6b2: ("AR-11 Arbitrator", "DLT-19 / Sentinel", 0x20c03774d6e1d87f),
    0xe91f569c2ad8af01: ("P-34 Breacher", "SE-14r / Officer", 0xfc1f0a3b3fc97238),
    0x006e44327bb953fe: ("GL-15 Evictor", "SX-21 / Breach", None),
    0x7e3145a5baa4b948: ("LAS-22 Shear", "E-11D / Eclipse", 0xd44c25420aa3e2ff),
}
SAI, AR, PISTOL, GL, SHEAR = TARGETS


class Skin(B.S.Mesh):
    def __init__(self, detail: int):
        super().__init__()
        self.detail = detail
        self.bone = "boss"

    def panel(self, y0, y1, z, w, h, paint="graphite", x=0, slope=0):
        # Chamfered extrusion. Cross sections face +Y.
        b = min(w, h) * .18
        shape = [(-w/2+b,h/2), (w/2-b,h/2), (w/2,h/2-b), (w/2,-h/2+b),
                 (w/2-b,-h/2), (-w/2+b,-h/2), (-w/2,-h/2+b), (-w/2,h/2-b)]
        a = [(x+u,y0,z+v) for u,v in shape]
        c = [(x+u,y1,z+v+slope) for u,v in shape]
        self.face(a[::-1], paint, self.bone)
        self.face(c, paint, self.bone)
        for j in range(8):
            self.face([a[j-1],a[j],c[j],c[j-1]], paint, self.bone)

    def ring(self, lo, hi, z, r, paint="carbon", x=0):
        edge = min((hi-lo)*.23, r*.1)
        self.lathe([(lo,r-edge),(lo+edge,r),(hi-edge,r),(hi,r-edge)],
                   "y", (x,0,z), paint, self.bone, (8,12,24)[self.detail])

    def lattice(self, lo, hi, z, radius, bays):
        self.ring(lo,hi,z,radius*.63)
        self.ring(lo-2,lo+9,z,radius+2,"graphite")
        self.ring(hi-9,hi+2,z,radius+2,"graphite")
        # Open radial grille with visible black inner core.
        segments = (6,8,12)[self.detail]
        for j in range(segments):
            angle = math.tau*j/segments
            start = len(self.positions)
            self.panel(lo,hi,0,7,radius*3.7/segments,"graphite",radius-3)
            for k in range(start,len(self.positions)):
                x,y,v = self.positions[k]
                nx,ny,nz = self.normals[k]
                c,t = math.cos(angle), math.sin(angle)
                self.positions[k] = (c*x-t*v,y,z+t*x+c*v)
                self.normals[k] = (c*nx-t*nz,ny,t*nx+c*nz)
        for j in range(1,bays if self.detail else 2):
            p = lo+(hi-lo)*j/(bays if self.detail else 2)
            self.ring(p-3,p+3,z,radius+1,"graphite")
        if self.detail:
            self.ring(lo+9,lo+12,z,radius+1,"alloy")

    def insignia(self, x, y, z):
        for side in (-1,1):
            self.panel(y-2,y+61,z,6,20,"carbon",side*x)
            for j in range(3):
                self.panel(y+7+j*14,y+16+j*14,z,3,8,
                           "vermilion" if not j else "alloy",side*(x+3))
            if self.detail==2:
                for j in range(5):
                    self.panel(y-9-j*8,y-6-j*8,z,5,17,"carbon",side*x)

    def medallion(self, width, y, z, radius):
        # Reorient a closed stepped disc onto the side plates.
        if not self.detail:
            return
        for sign in (-1,1):
            start = len(self.positions)
            self.lathe([(width-3,radius),(width+2,radius),(width+3,radius*.8)],
                       "z",(0,0,0),"graphite","boss",16)
            self.lathe([(width+2,radius*.67),(width+4,radius*.67)],
                       "z",(0,0,0),"alloy","boss",12)
            for i in range(start,len(self.positions)):
                a,b,c = self.positions[i]
                self.positions[i] = (sign*c,y+a,z+sign*b)
                a,b,c = self.normals[i]
                self.normals[i] = (sign*c,a,sign*b)
            self.panel(y-1.7,y+1.7,z,3,radius,"carbon",sign*(width+4))


def author(target: int, tip: tuple, detail: int) -> Skin:
    m = Skin(detail)
    _,end,z = (v*1000 for v in tip)
    if target == PISTOL:
        m.panel(-88,114,65,53,34,"carbon")
        m.panel(-98,98,86,61,38)
        m.insignia(31,-27,86)
        m.medallion(31,69,84,11)
        # This upper moves with the original slide, independently of the grip.
        m.bone = "slide"
        m.ring(-82,156,z,33,"graphite")
        m.ring(-94,-72,z,35)
        m.panel(-47,136,146,24,14,"carbon")
        m.lattice(140,end-53,z,29,4)
        m.ring(end-57,end-36,z,34,"graphite")
        m.ring(end-37,end-20,z,27,"alloy")
        m.ring(end-24,end-1,z,31)
        m.ring(end-4,end,z,17,"graphite")
        m.panel(174,246,146,23,11)
        for side in (-1,1):
            m.panel(-54,106,z,9,22,"carbon",side*31)
            m.panel(-49,65,z,5,6,"alloy",side*36)
    elif target == GL:
        m.panel(-315,-72,99,51,103,"carbon",slope=23)
        m.panel(-321,-301,100,60,119)
        m.panel(-114,270,104,71,81)
        m.panel(-105,-87,124,69,76,"carbon")
        m.medallion(36,91,93,13)
        m.panel(-80,267,151,74,51,"carbon")
        m.panel(192,310,142,83,66)
        m.ring(256,end-55,z,34)
        m.ring(260,end-36,93,17,"graphite")
        m.panel(300,426,178,21,12)
        m.ring(end-60,end-38,z,39,"alloy")
        m.ring(end-47,end-1,z,42,"graphite")
        m.ring(end-9,end,z,32)
        m.insignia(37,-26,108)
        for side in (-1,1):
            m.panel(55,206,145,9,27,"graphite",side*37)
            for j in range(8 if detail else 3):
                m.panel(64+17*j,72+17*j,145,5,17,"carbon",side*42)
        for j in range(4):
            m.ring(276+15*j,283+15*j,z,39,"graphite")
    elif target == AR:
        m.panel(-316,-101,95,45,104,"carbon",slope=10)
        m.panel(-322,-302,99,50,125)
        m.panel(-116,188,106,65,49,"graphite")
        for side in (-1,1):
            m.panel(-82,207,159,16,60,"carbon",side*21)
            m.panel(196,397,147,12,43,"graphite",side*21)
        m.panel(-22,200,194,32,12)
        m.panel(-82,208,135,58,13)
        m.ring(186,403,z-17,22)
        m.lattice(215,391,z-19,26,7)
        m.ring(391,end-39,z,23)
        m.ring(end-84,end-70,z,34)
        m.ring(end-51,end-42,z,23,"alloy")
        m.ring(end-43,end-2,z,29,"graphite")
        m.ring(end-9,end,z,31)
        m.insignia(33,80,110)
        m.medallion(33,4,108,13)
        m.panel(32,116,28,12,7,"carbon")
        for side in (-1,1):
            m.panel(-55,171,159,7,28,"graphite",side*28)
            if detail:
                for j in range(9):
                    m.panel(-41+14*j,-34+14*j,158,5,23,"carbon",side*32)
    else:
        sai = target == SAI
        if sai:
            m.ring(-167,252,z,36,"graphite")
            m.panel(-70,8,92,45,35,"carbon")
            m.ring(-179,-148,z,43)
            m.panel(-39,244,99,73,50,"carbon")
            # Native left power cell attaches at the open outer plane.
            m.panel(43,143,145,24,54,"graphite",-24.7)
            m.panel(43,49,145,26,55,"alloy",-24)
            m.panel(-8,211,166,35,19)
            for side in (-1,1):
                m.panel(89,350,76,10,15,"graphite",side*33,slope=22)
                m.panel(195,274,82,13,17,"carbon",side*33,slope=8)
            m.panel(339,360,97,74,14)
            m.lattice(229,end-42,z,35,8)
            m.insignia(37,152,112)
            m.medallion(37,3,119,14)
        else:
            m.panel(-326,-27,105,45,94,"carbon",slope=11)
            m.panel(-331,-312,106,49,125)
            m.panel(-96,217,100,77,69)
            for side in (-1,1):
                m.panel(-78,233,155,11,60,"carbon",side*35)
            m.panel(147,261,154,68,60)
            m.panel(161,254,189,28,11,"carbon")
            m.lattice(246,end-49,z,42,5)
            m.insignia(39,57,121)
            m.medallion(39,166,107,15)
            for side in (-1,1):
                m.panel(-4,198,163,5,20,"graphite",side*41)
                m.panel(22,183,163,3,5,"alloy",side*44)
        for j in range(6 if detail else 2):
            m.ring(-138+j*13,-132+j*13,z,43 if sai else 37)
        m.ring(end-48,end-33,z,39,"graphite")
        m.ring(end-33,end-19,z,31,"alloy")
        m.ring(end-23,end-1,z,35)
        m.ring(end-6,end,z,23,"graphite")
        if sai:
            m.panel(6,173,181,22,19,"carbon")
            m.ring(-18,190,193,15,"graphite")
            m.ring(-26,2,193,19)
            m.ring(156,202,193,21)
            m.ring(199,203,193,16,"vermilion")
    if target in (AR,GL,SHEAR):
        width = 26 if target==GL else 22
        for side in (-1,1):
            m.panel(-289,-143,94,7,46,"graphite",side*width,slope=19)
            m.panel(-267,-166,96,5,19,"carbon",side*(width+3),slope=13)
            m.panel(-268,-256,96,4,20,"alloy",side*(width+5))
        m.medallion(width+3,-151,113,9)
    m.positions = [tuple(v*.001 for v in p) for p in m.positions]
    return m
