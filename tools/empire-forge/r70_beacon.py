"""Trace the native ball FX and stage a separate, testable Chaos marker diff for integration."""
from __future__ import annotations

import difflib
import gzip
import importlib.util
from pathlib import Path
import shutil
import struct
import subprocess
import sys
from uuid import uuid4

from r70_assets import Archive, FORGE, MAT, Native, P, STAGE, TEX, TOOLS, UNIT, V, require, save, u
from r70_mesh import murmur64
from visual_asset_audit import shader_root

CHAOS = Path("forge-mods/chaos-invasions")
SOURCE = CHAOS / "src/menu_bridge.lua"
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


def revised(source: str) -> str:
    start = source.index("        -- Thin white-hot pin")
    end = source.index("\n    end\n    return L.dispatch", start)
    # Keep the same 25 lines, including a terrain ring and a single centerline. Dispatch,
    # world ownership and release are outside the replacement region.
    require(source[start:end].count("L.add_line(") == 3, "Unexpected Chaos marker block")
    return source[:start] + """        -- Keep the light column stationary. Four tapered edges cover the full
        -- height, with no endpoint flicker or spokes crossing through the core.
        local top=s.Vector3(x,y,z+88)
        if L.add_line(lines,core,s.Vector3(x,y,z),top)==false then return false end
        local r=0.28+0.72*math.max(0,1-a.elapsed/a.dur)
        local prev=s.Vector3(x+r,y,z+0.06)
        for i=0,15 do
            local point=s.Vector3(x+ring_x[i+1]*r,y+ring_y[i+1]*r,z+0.06)
            if L.add_line(lines,color,prev,point)==false then return false end
            prev=point
            if i%4==0 then
                local dx,dy=ring_x[i],ring_y[i]
                local foot=s.Vector3(x+dx*0.12,y+dy*0.12,z)
                local mid=s.Vector3(x+dx*0.085,y+dy*0.085,z+44)
                local tip=s.Vector3(x+dx*0.05,y+dy*0.05,z+88)
                if L.add_line(lines,color,foot,mid)==false then return false end
                if L.add_line(lines,color,mid,tip)==false then return false end
            end
        end""" + source[end:]


def stage(output: Path) -> dict:
    """Use the existing Chaos delivery code with a scratch ROOT. Never edit its source tree."""
    repo = TOOLS.parent
    old = (repo / SOURCE).read_text(encoding="utf-8")
    new = revised(old)
    output.mkdir(parents=True, exist_ok=True)
    diff = difflib.unified_diff(old.splitlines(True), new.splitlines(True),
                                "a/" + SOURCE.as_posix(), "b/" + SOURCE.as_posix())
    patch = output / "chaos-marker.diff"
    patch.write_text("".join(diff), encoding="utf-8", newline="\n")
    subprocess.run(["git", "apply", "--check", str(patch)], cwd=repo, check=True)
    spec = importlib.util.spec_from_file_location("chaos_delivery", repo / CHAOS / "tools/delivery.py")
    delivery = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(delivery)
    root = output / ("stage-" + uuid4().hex)
    root.mkdir()
    try:
        delivery.ROOT = root
        (root / "src").mkdir()
        (root / "tests").mkdir()
        (root / "src/menu_bridge.lua").write_text(new, encoding="utf-8", newline="\n")
        test = Path("tests/menu_test.py")
        shutil.copyfile(repo / CHAOS / test, root / test)
        subprocess.run([sys.executable, "-B", str(root / test)], cwd=root, check=True)
        proof = P.read(root / "build/menu-tests.json")
        require(proof["passed"] and proof["source_sha256"] == P.sha(new.encode()), "Lua test output")
        delivery.prepare()
        data = root / "data"
        raw = (data / delivery.ARCHIVE).read_bytes()
        row = delivery.ROW.unpack_from(raw, 104)
        require(row[:2] == (murmur64("mods/clonedivers/chaos_invasions"), delivery.LUA_TYPE)
                and raw[row[2]:row[2] + row[7]] == struct.pack("<II", len(new.encode()), 2) + new.encode(),
                "Staged Lua payload mismatch")
        shutil.copytree(data, output / "data", dirs_exist_ok=True)
    finally:
        require(root.resolve().parent == output.resolve(), "Unexpected scratch directory")
        shutil.rmtree(root)
    result = dict(source=SOURCE.as_posix(), baseSha256=P.sha(old.encode()), diffSha256=V.digest(patch),
                  luaTest=proof, archiveSha256=P.sha(raw), resource=f"{row[0]:016x}", linesPerMarker=25,
                  instruction="Apply the source diff in Chaos Invasions and regenerate patch_910 "
                              "with that mod's tools/delivery.py. The staged archive is the isolated "
                              "0.5.100 test artifact. Do not layer it over a newer Chaos bridge.",
                  appliedToRepo=False, includedInEmpire=False)
    save(output / "verification.json", result)
    return result


if __name__ == "__main__":
    stage(STAGE / "chaos-marker")
