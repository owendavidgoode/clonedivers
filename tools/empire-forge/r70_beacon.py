"""Trace the native ball FX against the offline weapon snapshot and installed game index."""
from __future__ import annotations

import gzip
import struct

from r70_assets import Archive, FORGE, MAT, Native, P, TEX, UNIT, V, require, u
from r70_mesh import murmur64
from visual_asset_audit import shader_root

BALL = 0x16F397CA5F51F271
PARTICLES = murmur64("particles")
FX = {0xE2DF46FEFF058F69: "1f5c52daece09a313bf219652817b89f05340724112bbbe1d80df0c7d7892787",
      0xACC52BDCEFAB3053: "0c629bae04ccce87c85fb5497c3d4bcf435edd441ed613e8e8d2306645198043"}
FLARE = 0xE2163AA3132DDC3A
HALO = 0x375161358790306E
SPRITE = 0xD5ED357196AC96E7


def audit(native: Native, pack: Archive) -> dict:
    # Verify the actual entity route in the supplied offline weapon snapshot, then
    # re-resolve each referenced particle against the installed build's native index.
    source = FORGE / "weapons-round2-astra/inputs/snapshot/generated_entities.dl_bin.gz"
    data = gzip.decompress(source.read_bytes())
    components = {}
    for tid in (0xE11C96B0, 0x604434C9, 0x4437574D):
        header = struct.pack("<I", tid) + b"LDLD"
        at = data.index(header)
        stop = at + 28 + u(data, at + 16)
        require(u(data, at + 12) == tid and struct.pack("<Q", BALL) in data[at + 28:stop],
                "Different ball entity table")
        components[tid] = data[at:stop]
    fx = components[0x604434C9]
    red = fx.index(struct.pack("<Q", next(iter(FX))))
    require(struct.unpack_from("<Q", fx, red + 80)[0] == list(FX)[1], "Changed ball FX records")
    rows = []
    for name, sha in FX.items():
        raw = native.parts((name, PARTICLES))[0]
        require(P.sha(raw) == sha and (name, PARTICLES) not in pack, "Changed ball particle")
        for material, count in [(FLARE, 1), (HALO, 2)]:
            require(raw.count(struct.pack("<Q", material)) == count, "Ball particle bindings")
        rows.append(dict(hash=f"{name:016x}", sha256=sha, r69Override=False))
    require((BALL, UNIT) not in pack and (SPRITE, TEX) not in pack, "Unexpected ball override")

    def resolve(name: int):
        require((name, MAT) not in pack, "Unexpected override of ball FX shader chain")
        main, _, gpu = native.parts((name, MAT))
        return main, gpu

    roots = {f"{h:016x}": f"{shader_root(h, resolve):016x}" for h in (FLARE, HALO)}
    require(V.textures(resolve(FLARE)[0]) == [(0xCB577B8F, SPRITE)], "Flare texture binding")
    require(not V.textures(resolve(HALO)[0]), "Changed analytical halo shader")
    tex = native.parts((SPRITE, TEX))
    require(V.dimensions(tex[0]) == (128, 128, 8, 28, 1) and
            len(tex[1]) == sum(t[2] for t in V.levels(tex[0])), "Truncated native glow")
    return dict(ball=f"{BALL:016x}", entitySnapshotSha256=P.sha(data), particles=rows,
                shaderRoots=roots, nativeGlow=dict(hash=f"{SPRITE:016x}", mips=8,
                streamSha256=P.sha(tex[1])), modifiedNativeResources=[],
                capture=dict(requested=[3440, 3465], thinMarker=[3472, 3518, 3626, 3885, 3888],
                             playerCallIn=[3652, 3774, 4333], notice="TIE Cluster Bomb"),
                finding="The narrow cyan warnings coincide with Chaos sorties. The native ball "
                        "effects and glow are intact. Changing shared shaders would affect other FX.")
