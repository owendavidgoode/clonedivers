"""Verify the five r71 visual shards against the selected base and native game archives."""
from __future__ import annotations

from collections import Counter
from functools import lru_cache
import importlib
import struct

import numpy as np

import r70_assets as A
from r70_assets import MAT, TEX, UNIT, P, V, require, table, u
import r70_build as build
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
import r71_aat_wreck as aat
import r71_pelican as pelican
import visual_asset_audit as audit

verify_dds = importlib.import_module("verify-empire-textures-v25")
PROOF = A.STAGE / "verification"
SHIPS = (*fleet.FINGERPRINTS, fleet.FTL)
AAT_UNITS = (*aat.EXISTING, aat.WRECK, *aat.DEBRIS)
AAT_ALBEDOS = (aat.HULL_TEX, aat.LIVE_TEX, aat.BURNT_TEX)
TK_ARM = 0xC317592295BB9375


def read(profile: str) -> dict:
    """Ensure patch order never hides a duplicate. Check each physical file part."""
    delta = {}
    for optional, numbers in ((False, [1072, 1073, 1074, 1081]), (True, [1075])):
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


def scene_graphs(base: A.Archive, delta: A.Archive) -> dict:
    """Scan both layers independently so a later override cannot conceal a broken parent."""
    counts = {}
    for label, archive in (("base", base), ("delta", delta)):
        counts[label] = 0
        for (n, kind), ref in archive.items():
            if kind != UNIT:
                continue
            try:
                pelican.check_parents(V.cpu(ref))
            except ValueError as exc:
                raise ValueError(f"{label} UNIT {n:016x}: {exc}") from exc
            counts[label] += 1
    return counts


def lod_ranges(raw: bytes) -> list[list[float]]:
    """Check every chain, including auxiliary shadow chains and empty final descriptors."""
    audit.check_lod_steps(raw, table(raw, 100))
    ranges = []
    for at in table(raw, 48):
        steps = [struct.unpack_from("<ffI", raw, at + u(raw, at + 20 + 4 * i))
                 for i in range(u(raw, at + 16))]
        require(steps and steps[0][0] >= 100. and steps[-1][1] == 0., "Bridge LOD range")
        visible = [s for s in steps if s[2]]
        require(not visible or (visible[0][0] >= 100. and visible[-1][1] == 0.), "Visible LOD range")
        require(all(a[1] == b[0] for a, b in zip(steps, steps[1:])), "LOD gap")
        ranges.append([steps[0][0], steps[-1][1]])
    require(ranges, "No LOD ranges")
    return ranges


def canonical_binds(raw: bytes, canonical: dict[int, np.ndarray]) -> dict:
    """Resolve the active garment skins by joint name against the unmodified B-01 body."""
    names, _ = M.graph(raw)
    skins = table(raw, 88)
    active = {u(raw, m + 56) for m in table(raw, 100) if u(raw, m + 36) in C.DRAW
              and any(g[4] for g in C.native.groups(raw, m))}
    count, worst = 0, 0.
    for index in active:
        require(index < len(skins), "Missing garment skin")
        skin = skins[index]
        n, mo, bo = struct.unpack_from("<3I", raw, skin)
        nodes = np.frombuffer(raw, "<u4", n, skin + bo)
        require(0 < n <= 64 and nodes.max() < len(names) and
                all(j in canonical for j in names[nodes]), "Missing B-01 joint")
        world = np.stack([canonical[j] for j in names[nodes]])
        binds = np.frombuffer(raw, "<f4", 16 * n, skin + mo).reshape(n, 4, 4)
        frames = binds @ world
        require(np.allclose(frames, np.eye(4), atol=1e-5, rtol=0), "Canonical B-01 inverse bind")
        worst = max(worst, float(np.abs(frames - np.eye(4)).max()))
        count += n
    return dict(matrices=count, maxIdentityError=worst)


def aircraft_checks(n: int, raw: bytes) -> dict:
    skins = table(raw, 88)
    sizes = [u(raw, at) for at in skins]
    require(sizes and max(sizes) <= 64, "Aircraft skin capacity")
    for at, size in zip(skins, sizes):
        for mapping in C.native.remaps(raw, at):
            require(len(mapping) <= 64 and max(mapping, default=-1) < size, "Aircraft palette remap")
    result = dict(bones=sizes)
    if n == pelican.TIE:
        require(sizes == [1] * 9, "TIE skin count")
        result["lodRanges"] = lod_ranges(raw)
    if n == pelican.PELICAN:
        require(sizes == [12], "Pelican-2 skin count")
        result["lodRanges"] = lod_ranges(raw)
        meshes, materials = table(raw, 100), A.bindings(raw)
        crane = []
        for level in C.VC.lod_descriptors(raw):
            groups = [(materials.get(C.native.keys(raw, meshes[i])[row[0]]), row[4])
                      for i in level for row in C.native.groups(raw, meshes[i])]
            require(any(count for _, count in groups), "Empty Pelican-2 LOD")
            lengths = [count for mat, count in groups if mat == pelican.CRANE]
            require(lengths == [0], "Visible or missing Pelican-2 crane group")
            crane.append(sum(lengths) // 3)
        require(len(crane) == 5 and not any(m == pelican.CRANE for _, _, m in A.draws(raw)),
                "Pelican-2 crane outside LODs")
        result["craneTriangles"] = crane
    return result


def fleet_checks(delta: A.Archive, stock: A.Archive, native: A.Native) -> dict:
    """Check the actual decoded atlas, particle keys and complete mesh-emitter references."""
    hull = fleet.ISD_HULL
    for n in SHIPS:
        require(hull in A.bindings(V.cpu(delta[n, UNIT])).values(), f"Missing ISD_HULL on {n:016x}")
    maps = dict(V.textures(V.cpu(delta[hull, MAT])))
    rgb = np.asarray(F.top(delta[maps[V.DIFFUSE], TEX].parts()))[:, :, :3].mean((0, 1))
    metal = np.asarray(F.top(delta[maps[F.ORM], TEX].parts()))[:, :, 0]
    require(((158 <= rgb) & (rgb <= 180)).all() and metal.max() < 20, "Durasteel albedo or metallic")
    particles = fleet.fx.PARTICLES
    emitters = {0xB3BB8DF17A584B21: (fleet.FTL, 0x1911FDD8),
                0xE8DAF8E422CF5F8B: (fleet.VISTA, 0xBDBD1176)}
    for effect, (ship, mesh) in emitters.items():
        link = struct.pack("<QIIQ", ship, mesh, 0, hull)
        require(V.cpu(delta[effect, particles]).count(link) == 1, f"Mesh emitter {effect:016x}")
    effects = {}
    for key, ref in delta.items():
        n, kind = key
        if kind != particles or n in emitters:
            continue
        original = native.parts(key)[0]
        before = fleet.green_keys(V.cpu(stock[key]), original)
        after = fleet.green_keys(V.cpu(ref), original)
        require(before > 0 and after == 0, f"Green ship particle {n:016x}")
        effects[f"{n:016x}"] = before
    require(len(effects) == 7 and sum(effects.values()) == 245, "Unexpected ship particle set")
    return dict(material=f"{hull:016x}", meanSRGB=rgb.tolist(), meanMetallic=float(metal.mean()),
                greenKeysRemoved=effects, greenKeysRemaining=0, meshEmitters=[f"{e:016x}" for e in emitters])


def edge_limit(surface, name: int) -> float:
    """Catch stretched connectors and point triangles, including CE-67's corrupt r69 backplate."""
    tri = surface.xyz[surface.faces]
    a, b, c = tri.transpose(1, 0, 2)
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
    require((area > 1e-12).all(), f"Zero-area triangle {name:016x}")
    span = float(np.linalg.norm(tri - np.roll(tri, 1, axis=1), axis=2).max())
    require(span < .36, f"Unexpected garment span {name:016x} {span}")
    return span


def unit_checks(n: int, ref, stock: bytes, edit: dict | None, native: A.Native, profile: str, canonical: dict):
    parts = ref.parts()
    raw, _, gpu = parts
    require(P.unit_safe(parts, stock), f"Nonvisual change {n:016x}")
    require(not A.garments.unit(raw)["errors"], f"Skeleton error {n:016x}")
    levels = C.VC.lod_descriptors(raw)
    require(bool(levels) == (n not in (fleet.FTL, *aat.DEBRIS)), f"Unexpected LOD layout {n:016x}")
    result = dict(draws=0, helpers=0, vertices=0, weighted=0, palette=0, lods=len(levels), unitSafe=True)
    if n in SHIPS:
        control = native.parts((n, UNIT))
        require(P.unit_safe(parts, control[0]), "Changed native ship rig")
        result["ship"] = fleet.validate(parts, control, n)
        if n in (fleet.EXTERIOR, fleet.VISTA):
            # The native g_hellpod helper is deliberately outside all LODs.
            # Check its entire triangle multiset before accepting its unbound slot.
            result["helper"] = C.VC.ship_helper_evidence(parts, control, 0x093FC934)
            require(result["helper"], "Unexpected unbound ship helper")
    elif n in fleet.PODS:
        require(not A.draws(raw), f"Visible belly cannon pod {n:016x}")
        result["visibleTriangles"] = 0
    elif n in AAT_UNITS:
        require(levels == C.VC.lod_descriptors(stock) and not audit.unit(raw, weapon=True)["errors"],
                f"AAT hierarchy or LOD membership {n:016x}")
        # The two native debris fragments have a single, always-visible mesh set and no switches.
        if n in aat.DEBRIS:
            require(A.draws(raw), "Invisible AAT debris")
            result["alwaysVisible"] = True
        else:
            result["lodRanges"] = lod_ranges(raw)
    elif edit is None:
        result.update(aircraft_checks(n, raw))
    else:
        compact = profile == "potato256" and "compactMain" in edit
        require(P.sha(raw) == edit["compactMain" if compact else "newMain"] and
                P.sha(stock) == edit["oldMain"], "Non-matching garment source")
        unit_ids = set(edit["kitIds"])
        require((bool(unit_ids & EMPIRE_ONLY) == ref.path.name.endswith("_1073")) and
                not unit_ids.intersection(O.KEEP), "Isolated shard routing")
        surfaces = M.surfaces(parts, strict=True)
        result["lodRanges"] = lod_ranges(raw)
        result["binds"] = canonical_binds(raw, canonical[edit["body"]])
        require(bool(result["binds"]["matrices"]) == bool(surfaces), "Missing active garment skin")
        result["maxGarmentEdgeMetres"] = max((edge_limit(s, n) for s in surfaces), default=0.)
        require(sum(len(s.faces) for s in surfaces) ==
                edit["compactTriangles" if compact else "triangles"], "Garment triangles")

    # Existing vehicle buffers can have zero-filled alignment padding and multi-frame rigs.
    # Their bytes are checked against this tier's source independently of the decoded draws.
    inherited = n in aat.EXISTING or "bones" in result
    used = set()
    for i, m in enumerate(table(raw, 100)):
        kind = u(raw, m + 36)
        for j, row in enumerate(C.native.groups(raw, m)):
            if not row[4]:
                continue
            g = m + u(raw, m + 124) + j * 24
            item = M.load_group(parts, m, g, 0, strict=not inherited)
            require(np.max(abs(item.weights.sum(axis=1) - 1)) < .002, f"Unnormalized weights {n:016x}")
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
    if n in (aat.WRECK, *aat.DEBRIS):
        require(used == {aat.BURNT_MAT}, f"Missing scorched material {n:016x}")
    require(0 not in used, "Null draw material")
    result["materials"] = sorted(f"{k:016x}" for k in used)
    return used, result


def texture(parts: A.Parts, *, generated: bool, albedo: bool, profile: str, wreck: bool = False):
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
        formats = (71, 98) if wreck else (28, 83, 98)
        require(layers == 1 and fmt in formats and (not cap or max(w, h) <= cap), "Texture cap")
        require(bool(stream) == bool(floor and max(w, h) > floor), "Stream/resident selection")
        if stream:
            first = next(i for i, (x, y, _) in enumerate(V.levels(raw)) if max(x, y) <= floor)
            require(meta["firstResidentMip"] == first, "Extra resident mips")
        meta["sample"] = verify_dds.stats(parts)
    if albedo or wreck:
        offset = 0
        chain = stream or gpu
        for level, (x, y, size) in enumerate(V.levels(raw)):
            image = F.dds.decode(chain[offset:offset + size], x, y, fmt)
            rgba = np.asarray(image).view("<u4")
            require(not np.any(rgba == 0xffff00ff), f"Opaque #FF00FF albedo at mip {level}")
            if wreck:
                require(not np.any((rgba & 0x00ffffff) == 0), f"Pure black AAT albedo at mip {level}")
            offset += size
        require(offset == len(chain), "Unchecked albedo surface")
        meta.update(opaqueMagenta=0, albedoMips=levels)
        if wreck:
            meta["blackTexelsAllMips"] = 0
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
            info = texture(parts, generated=key in delta, albedo=albedo, profile=profile, wreck=n in AAT_ALBEDOS)
        except ValueError as exc:
            raise ValueError(f"{profile} texture {n:016x} {exc}") from exc
        info.update(generated=key in delta, slots=sorted(f"{s:08x}" for s in slots))
        textures[f"{n:016x}"] = info
    return dict(materials=shaders, textures=textures, roots=sorted(f"{h:016x}" for h in set(roots.values())))


def prove_clones():
    export = P.read(A.CLONES / "clonedivers-export.json")["Selection"]
    options = export["Options"]
    catalog = P.read(A.CLONES_R52)["pack"]
    target = {r["name"]: r["sha256"] for r in catalog["files"] if "commandos" in r["modes"] and
              "full" in r.get("textureProfiles", ["full"]) and options.get(r.get("option"), True)
              and not options.get(r.get("unlessOption"), False)}
    present = {r["Name"]: r["Sha256"] for r in export["Files"]}
    require((export["GameBuild"], export["Texture"], export["Mode"]) == ("25480438", "full", "commandos")
            and export["Version"] == catalog["version"] == "2026.12.20-r52" and
            export["ManifestSha256"] == V.digest(A.CLONES_R52), "Clones r52 donor build")
    require(len(present) == len(export["Files"]) and present == target and
            {p.name for p in A.CLONES.iterdir() if ".patch_" in p.name} == target.keys(), "Clones selection")
    for name, digest in present.items():
        require(V.digest(A.CLONES / name) == digest == target[name], "Clones donor differs " + name)
    return dict(version=export["Version"], catalog=catalog["version"], matchingFileHashes=present,
                absentFromMaterializedPack=[])


def consistency(master: dict, delta: dict, tier: pins.Tier, edits: dict, aircraft: dict) -> None:
    profile = tier.profile
    require(master.keys() == delta.keys(), "Different resource sets by tier")
    for key, ref in delta.items():
        n, typ = key
        old = master[key]
        require(ref.path.name == old.path.name, "Different patch order by tier")
        if key in aircraft:
            parts = ref.parts()
            require(parts == aircraft[key].parts() and parts[1:] == tier.pack[key].parts()[1:],
                    f"Aircraft tier source drift {n:016x}")
            continue
        if typ == UNIT and n in aat.EXISTING:
            require(ref.parts()[1:] == tier.pack[key].parts()[1:], f"AAT tier source drift {n:016x}")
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
        elif typ == UNIT and profile == "potato256" and (
                "compactMain" in edits.get(f"{n:016x}", {}) or n in (*aat.EXISTING, aat.WRECK)):
            require(len(ref.parts()[2]) < len(old.parts()[2]), "No compact savings")
        else:
            require(ref.parts() == old.parts(), f"Cross-tier geometry or material drift {n:016x}")


def physical(delta: dict, edits: dict, aircraft: dict, particles: dict) -> None:
    expected = {number: set() for number in build.SHARDS}
    for name, edit in edits["units"].items():
        shard = 1073 if EMPIRE_ONLY.intersection(edit["kitIds"]) else 1072
        expected[shard].add((int(name, 16), UNIT))
    expected[1072].update((int(k[:16], 16), int(k[17:], 16)) for k in edits["private"])
    ships = expected[1074]
    ships.update(aircraft)
    ships.update(particles)
    ships.update((n, UNIT) for n in (*SHIPS, *fleet.PODS))
    ships.update((n, MAT) for n in (fleet.ENGINES, fleet.WINDOWS, fleet.ISD_HULL))
    ships.update((F.uid(f"{fleet.ISD_TAG}/{slot:08x}"), TEX) for slot in (V.DIFFUSE, F.ORM, F.NORMAL))
    ships.add((motion.IDLE, motion.ANIM))
    expected[1075] = {(title.LOGO, TEX), (title.BACKDROP, TEX)}
    expected[1081] = {(n, UNIT) for n in AAT_UNITS} | {(n, TEX) for n in AAT_ALBEDOS} | {(aat.BURNT_MAT, MAT)}
    for number, keys in expected.items():
        found = {k for k, ref in delta.items() if ref.path.name == PACK + str(number)}
        require(found == keys, f"Unexpected resources in {number}: {found ^ keys}")
    require(all(delta[k].parts() == ref.parts() for k, ref in particles.items()), "Ship particle drift")


def verify_profile(tier, master, stock, kits, clones, edits, native, poses):
    profile = tier.profile
    delta = read(profile)
    graphs = scene_graphs(tier.pack, delta)
    sources = {key: tier.pack[key] for key, source in tier.providers.items()
               if key[1] == UNIT and A.patch_number(source) in (1038, 1040)}
    aircraft, skin_audit = pelican.compact_archive(sources)
    require({(n, UNIT) for n in (pelican.PELICAN, pelican.TIE)} <= aircraft.keys(), "Missing aircraft")
    built_skins = P.read(A.STAGE / "pelican-skin-audit.json")[profile]
    require(skin_audit.keys() == built_skins.keys() and all(
        built_skins[name] == dict(row, nativeSafe=name != "5a646eee21712c8e")
        for name, row in skin_audit.items()), "Aircraft skin audit differs from tier sources")
    particles, _ = fleet.ship_particles(native, stock)
    physical(delta, edits, aircraft, particles)
    consistency(master, delta, tier, edits["units"], aircraft)
    fleet_report = fleet_checks(delta, stock, native)
    canonical = {b: O.canonical_world(stock, kits[O.BASE], b) for b in O.BOTH}
    require(O.slots(kits["f7e6f127"], 0)[61] == TK_ARM and (TK_ARM, UNIT) in delta, "Missing TK left arm")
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
        edit = edits["units"].get(name)
        if edit or n in fleet.FINGERPRINTS:
            source = V.cpu(stock[key])
        elif key in aircraft:
            source = V.cpu(tier.pack[key])
        else:
            source = native.parts(key)[0]
        used, record = unit_checks(n, ref, source, edit, native, profile, canonical)
        materials.update(used)
        units[name] = record
    fleet_report["lengthMetres"] = {
        f"{n:016x}": max(level["lengthMetres"] for level in units[f"{n:016x}"]["ship"]["levels"])
        for n in (fleet.FLEET, fleet.FTL)}
    fleet_report["podTriangles"] = {f"{n:016x}": units[f"{n:016x}"]["visibleTriangles"] for n in fleet.PODS}
    merged = {**tier.pack, **delta}
    for mat, albedo in ((aat.BURNT_MAT, aat.BURNT_TEX), (aat.HULL_MAT, aat.HULL_TEX), (aat.LIVE_MAT, aat.LIVE_TEX)):
        require(dict(V.textures(V.cpu(merged[mat, MAT])))[V.DIFFUSE] == albedo, "Missing AAT albedo")
    graphics_report = graphics(merged, delta, native, materials, profile)
    assemblies = fit.test_fit(merged, kits, edits["units"], poses)
    maps = graphics_report["textures"]
    counts = Counter(item["dxgi"] for item in maps.values() if item["generated"])
    generated = [item for item in maps.values() if item["generated"]]
    binds = [units[name]["binds"] for name in edits["units"]]
    tk = units[f"{TK_ARM:016x}"]["binds"]
    require(tk["matrices"] and graphs["delta"] == len(units), "Incomplete UNIT coverage")
    wreck_maps = [maps[f"{n:016x}"] for n in AAT_ALBEDOS]
    results = dict(profile=profile, patchFiles=len(build.SHARDS) * len(P.SUFFIXES), resources=len(delta),
                   sceneGraphs=graphs, sceneGraphUnits=sum(graphs.values()), sceneGraphViolations=0,
                   pelican=units[f"{pelican.PELICAN:016x}"], tieBones=units[f"{pelican.TIE:016x}"]["bones"],
                   compactedAircraft=len(skin_audit), tkLeftArm=tk, canonicalMatrices=sum(b["matrices"] for b in binds),
                   maxBindError=max(b["maxIdentityError"] for b in binds), garmentLodChecks=len(binds),
                   skinnedGarments=sum(bool(b["matrices"]) for b in binds), fleet=fleet_report,
                   aatUnits=len(AAT_UNITS), aatAlbedoMips=sum(t["mips"] for t in wreck_maps),
                   aatBlackTexels=sum(t["blackTexelsAllMips"] for t in wreck_maps),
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
    require(results["registry139"] == 139 and results["compactRigs"] == 79 and
            results["maxBonesPerPalette"] <= 64 and not results["missingBase"], "Runtime gates or source coverage")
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
        "passed": all(r["passed"] for r in results),
        "scope": "All five visual shards, both SceneGraph layers, active draws and runtime pins.",
        "sceneGraphUnits": sum(r["sceneGraphUnits"] for r in results),
        "sceneGraphViolations": sum(r["sceneGraphViolations"] for r in results),
        "limits": "Compiled DX12 roots and opaque magenta albedos are checked offline. No D3D12 draw was made.",
        "profiles": results})


if __name__ == "__main__":
    main()
