"""Reopen the delivered triplets, verifying draws, mip chains, shader parents and runtime pins."""
from __future__ import annotations

from collections import Counter
from functools import lru_cache
import importlib
import struct

import numpy as np

import r70_assets as A
from r70_assets import MAT, TEX, UNIT, P, V, require, table, u
from r70_build import EMPIRE_ONLY, PACK, folder
import r70_compile as C
import r70_finish as F
import r70_fit as fit
import r70_fleet as fleet
import r70_labels as labels
import r70_mesh as M
import r70_motion as motion
import r70_preserve as pins
import r70_roster as O
import r70_title as title
import visual_asset_audit as audit

verify_dds = importlib.import_module("verify-empire-textures-v25")
PROOF = A.STAGE / "verification"


def read(profile: str) -> dict:
    """Ensure patch order never hides a duplicate. Check each physical file part."""
    delta = {}
    for optional, numbers in ((False, [1074, 1075, 1076]), (True, [1077])):
        root = folder(profile, optional)
        filenames = {PACK + str(i) + ext for i in numbers for ext in P.SUFFIXES}
        require({f.name for f in root.glob("*.patch_*")} == filenames, "Unexpected patch inventory")
        for number in numbers:
            main = root / (PACK + str(number))
            pack = V.archive(main)
            require(pack and not pack.keys() & delta.keys(), f"Archive collision {number}")
            for slot, suffix in enumerate(P.SUFFIXES):
                path = root / (main.name + suffix)
                end = 0
                for ordinal, ref in enumerate(pack.values()):
                    begin, size = ref.row[slot + 2], ref.row[slot + 7]
                    require(ref.row[-1] == ordinal and begin >= end and begin % (64 if slot else 16) == 0,
                            f"Unaligned, overlapping or reordered record {path}")
                    end = begin + size
                require(end == path.stat().st_size, f"Unexpected trailing payload {path}")
            delta.update(pack)
    return delta


def edge_limit(surface, name: int) -> float:
    """Catch stretched connectors and point triangles, including CE-67's corrupt r69 backplate."""
    tri = surface.xyz[surface.faces]
    a, b, c = tri.transpose(1, 0, 2)
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
    require((area > 1e-12).all(), f"Zero-area triangle {name:016x}")
    span = float(np.linalg.norm(tri - np.roll(tri, 1, axis=1), axis=2).max())
    require(span < .36, f"Unexpected garment span {name:016x} {span}")
    return span


def unit_checks(n: int, ref, stock, edit: dict, native: A.Native, profile: str):
    parts = ref.parts()
    raw, _, gpu = parts
    require(P.unit_safe(parts, V.cpu(stock)), f"Nonvisual change {n:016x}")
    require(not A.garments.unit(raw)["errors"], f"Skeleton error {n:016x}")
    levels = C.VC.lod_descriptors(raw)
    require(levels, "No LOD")
    result = dict(draws=0, helpers=0, vertices=0, weighted=0, palette=0, lods=len(levels))
    if n in fleet.FINGERPRINTS:
        control = native.parts((n, UNIT))
        result["ship"] = fleet.validate(parts, control, n)
        if n != fleet.FLEET:
            # The native g_hellpod helper is deliberately outside all LODs.
            # Check its entire triangle multiset before accepting its unbound slot.
            result["helper"] = C.VC.ship_helper_evidence(parts, control, 0x093FC934)
            require(result["helper"], "Unexpected unbound ship helper")
    else:
        compact = profile == "potato256" and "compactMain" in edit
        require(P.sha(raw) == edit["compactMain" if compact else "newMain"] and
                P.sha(V.cpu(stock)) == edit["oldMain"], "Non-matching garment source")
        unit_ids = set(edit["kitIds"])
        require((bool(unit_ids & EMPIRE_ONLY) == ref.path.name.endswith("_1075")) and
                not unit_ids.intersection(O.KEEP), "Isolated shard routing")
        surfaces = M.surfaces(parts, strict=True)
        result["maxGarmentEdgeMetres"] = max((edge_limit(s, n) for s in surfaces), default=0.)
        require(sum(len(s.faces) for s in surfaces) ==
                edit["compactTriangles" if compact else "triangles"], "Garment triangles")

    used = set()
    for i, m in enumerate(table(raw, 100)):
        kind = u(raw, m + 36)
        for j, row in enumerate(C.native.groups(raw, m)):
            if not row[4]:
                continue
            g = m + u(raw, m + 124) + j * 24
            item = M.load_group(parts, m, g, 0, strict=True)
            require(np.isfinite(item.normal).all() and np.linalg.norm(item.normal, axis=1).min() > .99,
                    "Invalid rest normal")
            result["vertices"] += len(item.xyz)
            if u(raw, m + 56) != 0xffffffff:
                skin = table(raw, 88)[u(raw, m + 56)]
                count = u(raw, skin + u(raw, skin + 12) + 8 + 8 * row[5])
                result["weighted"] += len(item.xyz)
                result["palette"] = max(count, result["palette"])
            if kind == 0 or (i == 0 and "helper" in result):
                result["helpers"] += 1
                continue
            result["draws"] += 1
            key = C.native.keys(raw, m)[row[0]]
            used.add(A.bindings(raw)[key])
    if "helper" not in result:
        require(used == audit.check_draws(raw, gpu), "Draw/material disagreement")
    require(0 not in used, "Null draw material")
    result["materials"] = sorted(f"{k:016x}" for k in used)
    return used, result


def texture(parts: A.Parts, *, generated: bool, albedo: bool, profile: str):
    raw, stream, gpu = parts
    # A native layered LUT uses five 256x256 RGBA images. The repository
    # validator covers one- and two-surface assets, so audit its slices separately.
    if u(raw, 332) == 5 and not generated:
        require((u(raw, 208), u(raw, 204), u(raw, 220), u(raw, 320)) == (256, 256, 9, 28)
                and not stream and len(gpu) == 1747620, "Unexpected native texture array")
        single = raw[:332] + struct.pack("<I", 1) + raw[336:]
        for start in range(0, len(gpu), 349524):
            meta = V.check((single, b"", gpu[start:start + 349524]))
        meta.update(layers=5, gpuBytes=len(gpu), chainSHA256=P.sha(gpu))
        return meta
    meta = V.check(parts)
    w, h, levels, fmt, layers = V.dimensions(raw)
    require(levels == max(w, h).bit_length() and V.levels(raw)[-1][:2] == (1, 1), "Incomplete pyramid")
    if fmt == 98:
        require(np.all(np.frombuffer(stream or gpu, "u1")[::16] != 0), "Invalid BC7 mode")
    if generated:
        cap, floor = F.PROFILES[profile]
        require(layers == 1 and fmt in (28, 83, 98) and (not cap or max(w, h) <= cap), "Texture cap")
        require(bool(stream) == bool(floor and max(w, h) > floor), "Stream/resident selection")
        if stream:
            first = next(i for i, (x, y, _) in enumerate(V.levels(raw)) if max(x, y) <= floor)
            require(meta["firstResidentMip"] == first, "Extra resident mips")
        meta["sample"] = verify_dds.stats(parts)
    if albedo:
        offset = 0
        chain = stream or gpu
        for level, (x, y, size) in enumerate(V.levels(raw)):
            image = F.dds.decode(chain[offset:offset + size], x, y, fmt)
            rgba = np.asarray(image).view("<u4")
            require(not np.any(rgba == 0xffff00ff), f"Opaque #FF00FF albedo at mip {level}")
            offset += size
        require(offset == len(chain), "Unchecked albedo surface")
        meta.update(opaqueMagenta=0, albedoMips=levels)
    return meta


def graphics(archive, delta, native, materials, profile):
    require({n for n, t in delta if t == MAT} <= materials, "Orphan generated material")

    @lru_cache(None)
    def resolve(name):
        key = name, MAT
        raw, stream, gpu = archive[key].parts() if key in archive else native.parts(key)
        require(not stream, "Streamed material")
        return raw, gpu

    roots = {name: audit.shader_root(name, resolve) for name in sorted(materials)}
    refs = {}
    shaders = {}
    for name in sorted(materials | set(roots.values())):
        raw, gpu = resolve(name)
        if gpu:
            require(u(raw, 0) == 0x120, "Expected a DX12 root")
        slots = V.textures(raw)
        require(len(dict(slots)) == len(slots), "Duplicate sampler")
        for slot, texture_id in slots:
            if texture_id:
                refs.setdefault(texture_id, set()).add(slot)
        shaders[f"{name:016x}"] = dict(root=f"{roots.get(name, name):016x}",
                                       format=f"0x{u(raw, 0):04x}", compiledBytes=len(gpu))
    for n in (title.LOGO, title.BACKDROP):
        refs[n] = {V.DIFFUSE}
    require({n for n, t in delta if t == TEX} <= refs.keys(), "Orphan generated texture")
    textures = {}
    for n, slots in sorted(refs.items()):
        key = n, TEX
        parts = archive[key].parts() if key in archive else native.parts(key)
        albedo = bool(slots.intersection({V.DIFFUSE, F.CLONE_DIFFUSE}))
        try:
            info = texture(parts, generated=key in delta, albedo=albedo, profile=profile)
        except ValueError as exc:
            raise ValueError(f"{profile} texture {n:016x} {exc}") from exc
        info.update(generated=key in delta, slots=sorted(f"{s:08x}" for s in slots))
        textures[f"{n:016x}"] = info
    return dict(materials=shaders, textures=textures, roots=sorted(f"{h:016x}" for h in set(roots.values())))


def prove_clones():
    export = P.read(A.CLONES / "clonedivers-export.json")["Selection"]
    options = export["Options"]
    catalog = P.read(A.CATALOG.parent / "hellforge-clones-r51.json")["pack"]
    target = {r["name"]: r["sha256"] for r in catalog["files"] if "commandos" in r["modes"] and
              "full" in r.get("textureProfiles", ["full"]) and options.get(r.get("option"), True)
              and not options.get(r.get("unlessOption"), False)}
    present = {r["Name"]: r["Sha256"] for r in export["Files"]}
    require(export["GameBuild"] == "25480438" and export["Texture"] == "full", "Clones donor build")
    for name, digest in present.items():
        require(V.digest(A.CLONES / name) == digest == target[name], "Clones donor differs " + name)
    missing = sorted(target.keys() - present.keys())
    require(not missing or set(missing) == {PACK + "57" + part for part in P.SUFFIXES}, "Clones selection")
    return dict(version=export["Version"], catalog=catalog["version"], matchingFileHashes=present,
                absentFromMaterializedPack=missing)


def consistency(master: dict, delta: dict, profile: str, edits: dict) -> None:
    require(master.keys() == delta.keys(), "Different resource sets by tier")
    for key, ref in delta.items():
        n, typ = key
        old = master[key]
        require(ref.path.name == old.path.name, "Different patch order by tier")
        if profile == "full":
            continue
        if typ == TEX:
            if n == title.BACKDROP and F.PROFILES[profile][0]:
                # 3840-wide backdrop is re-rendered to exact non-power-of-two
                # profile extents before compression. It cannot be mip-stripped.
                limit = F.PROFILES[profile][0]
                require(V.dimensions(V.cpu(ref))[:2] == (limit, limit * 3 // 8), "Backdrop tier")
            else:
                require(ref.parts() == F.tier(old.parts(), profile), "Tier mip content drift")
        elif typ == UNIT and profile == "potato256" and "compactMain" in edits.get(f"{n:016x}", {}):
            require(len(ref.parts()[2]) < len(old.parts()[2]), "No compact savings")
        else:
            require(ref.parts() == old.parts(), f"Cross-tier geometry or material drift {n:016x}")


def physical(delta: dict, edits: dict) -> None:
    keys = {(int(n, 16), UNIT) for n in edits["units"]}
    keys.update((int(k[:16], 16), int(k[17:], 16)) for k in edits["private"])
    keys.update((n, UNIT) for n in fleet.FINGERPRINTS)
    keys.update({(motion.IDLE, motion.ANIM), (fleet.ENGINES, MAT),
                 (title.LOGO, TEX), (title.BACKDROP, TEX)})
    require(delta.keys() == keys, "Unexpected resource not covered by visual checks")
    for key, ref in delta.items():
        n, typ = key
        if typ == UNIT and n not in fleet.FINGERPRINTS:
            continue
        number = (1076 if typ in (motion.ANIM, UNIT) or key == (fleet.ENGINES, MAT) else
                  1077 if n in (title.LOGO, title.BACKDROP) else 1074)
        require(ref.path.name == PACK + str(number), f"Misplaced key {key}")


def verify_profile(tier, master, stock, kits, clones, edits, native, poses):
    profile = tier.profile
    delta = read(profile)
    physical(delta, edits)
    consistency(master, delta, profile, edits["units"])
    geom = C.VC.geometry_provider_scan(delta, native.index)
    require(geom["passed"], geom["findings"])
    idle = motion.IDLE, motion.ANIM
    anim, stream, gpu = delta[idle].parts()
    require(not gpu and not stream, "Altered animation layout")
    motion.check(native.parts(idle)[0], anim)
    preserve = pins.audit(tier, delta, kits, clones, native)
    units, materials = {}, set()
    for key, ref in delta.items():
        n, kind = key
        if kind != UNIT:
            continue
        name = f"{n:016x}"
        used, record = unit_checks(n, ref, stock[key], edits["units"].get(name), native, profile)
        materials.update(used)
        units[name] = record
    merged = {**tier.pack, **delta}
    graphics_report = graphics(merged, delta, native, materials, profile)
    assemblies = fit.test_fit(merged, kits, edits["units"], poses)
    maps = graphics_report["textures"]
    counts = Counter(item["dxgi"] for item in maps.values() if item["generated"])
    generated = [item for item in maps.values() if item["generated"]]
    results = dict(profile=profile, patchFiles=4 * len(P.SUFFIXES), resources=len(delta),
                   armorBuilds=assemblies["armorBuilds"], helmets=assemblies["helmets"],
                   poseChecks=assemblies["postureTests"], rigidPieces=assemblies["rigidIslands"],
                   units=len(units), materials=len(graphics_report["materials"]),
                   shaderRoots0120=len(graphics_report["roots"]), textures=len(maps),
                   generatedTextures=len(generated), generatedFormats=dict(sorted(counts.items())),
                   mipLevels=sum(t["mips"] for t in generated),
                   maxBonesPerPalette=max(r["palette"] for r in units.values()),
                   weightedVertices=sum(r["weighted"] for r in units.values()),
                   maxGarmentEdgeMetres=max(r.get("maxGarmentEdgeMetres", 0) for r in units.values()),
                   draws=sum(r["draws"] for r in units.values()),
                   helpers=sum(r["helpers"] for r in units.values()),
                   checkedAlbedoMips=sum(t.get("albedoMips", 0) for t in maps.values()),
                   opaqueMagentaAlbedos=sum(t.get("opaqueMagenta", 0) for t in maps.values()),
                   missingShaderRoots=0, invalidWeightOrBoneIndex=0,
                   incompleteMipPyramids=0, registry139=preserve["registry139"]["matched"],
                   currentTieParts=len(preserve["activeTieParts"]), torsoPairs=len(preserve["torsoPairs"]),
                   compactRigs=len(preserve["compactRigs"]), protectedKits=len(preserve["protectedKits"]),
                   protectedDependencies=len(preserve["excludedDependencies"]),
                   missingBase=preserve["unavailableBaseFiles"], passed=True)
    require(results["registry139"] == 139 and results["compactRigs"] == 79, "Runtime gates changed")
    files = [A.info(p) for opt in (False, True) for p in sorted(folder(profile, opt).glob("*.patch_*"))]
    A.save(PROOF / (profile + ".json"), dict(summary=results, delta=files, units=units,
           graphics=graphics_report, fit=assemblies,
           providers=geom, preservation=preserve, idleSHA256=P.sha(anim)))
    return results


def main():
    master = read("full")
    stock = A.r69()
    kits = A.selectors(stock)
    native = A.Native()
    clones = A.read_pack(A.CLONES)
    edits = P.read(A.STAGE / "armory-edits.json")
    require(set(edits["protected"]) == O.protected(kits), "Protected selectors changed")
    require(labels.updates(stock, kits) == P.read(A.STAGE / "localization-updates.json"),
            "Localization output mismatch")
    A.save(PROOF / "clones-source.json", prove_clones())
    results, poses = [], {}
    for profile in F.PROFILES:
        with pins.at_tier(profile) as tier:
            report = verify_profile(tier, master, stock, kits, clones, edits, native, poses)
            results.append(report)
            print(profile, report["units"], "units", report["materials"], "materials",
                  report["textures"], "textures", report["registry139"], "pins", flush=True)
    A.save(PROOF / "validators.json", {
        "tier": "static checks only",
        "scope": "All delta bytes including the optional title, active draw references and runtime pins.",
        "limits": "Compiled DX12 roots and opaque magenta albedos are checked offline. No D3D12 draw was made.",
        "profiles": results})


if __name__ == "__main__":
    main()
