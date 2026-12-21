"""Verify the seven r72 visual shards against every Empire tier and enemy selector."""
from __future__ import annotations

from collections import Counter
from functools import lru_cache
import importlib
from itertools import product
from pathlib import Path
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
import r72_bridge as bridge
import r72_officer as officer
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
    for optional, numbers in ((False, set(build.SHARDS) - {1075}), (True, {1075})):
        root = folder(profile, optional)
        filenames = {PACK + str(i) + ext for i in numbers for ext in P.SUFFIXES}
        require({f.name for f in root.glob("*.patch_*")} == filenames, "Unexpected patch inventory")
        for number in sorted(numbers):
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
                raw = V.cpu(ref)
                pelican.check_parents(raw)
                if label == "delta" or (n, kind) not in delta:
                    require(skin_size(raw) <= 60, "Oversized active skin")
            except ValueError as exc:
                raise ValueError(f"{label} UNIT {n:016x}: {exc}") from exc
            counts[label] += 1
    return counts


def skin_size(raw: bytes) -> int:
    return max((u(raw, at) for at in table(raw, 88)), default=0)


def mapped_binds(raw: bytes, *, compact: bool) -> list:
    """Resolve each draw's palette back to its original node and inverse bind bytes."""
    records = []
    for at in table(raw, 88):
        count, matrices, nodes = struct.unpack_from("<3I", raw, at)
        palettes = []
        for row in C.native.remaps(raw, at):
            require(max(row, default=-1) < count and len(row) <= 64 and (not compact or count <= 64),
                    "Invalid enemy palette")
            palettes.append([(u(raw, at + nodes + 4 * i), raw[at + matrices + 64 * i:at + matrices + 64 * (i + 1)])
                             for i in row])
        records.append(palettes)
    return records


def option_checks(profile: str, delta: dict) -> dict:
    """Compare both selections to their own tier, including mixed-only material bindings."""
    base = P.read(A.R71)["pack"]
    files = P.read(build.CANDIDATE)["pack"]["files"]
    receipts = P.read(A.STAGE / "option-skin-audit.json")[profile]
    checks = {}
    for option, sources in pelican.option_units(profile, base, A.BLOBS).items():
        mode = option.removeprefix("mixed-")
        number = 1082 if mode == "covenant" else 1083
        gate = {"option": option}
        if mode == option:
            gate["unlessOption"] = "mixed-" + option
        overrides = pelican.tier_units(files, A.STAGE / "blobs", profile, number, gate)
        oversized = {k for k, ref in sources.items() if skin_size(V.cpu(ref)) > 64}
        require(oversized == overrides.keys() and {f"{n:016x}" for n, _ in oversized} == receipts[option].keys(),
                f"Enemy override coverage {profile} {option}")
        checks[option] = {}
        for key, ref in overrides.items():
            name = f"{key[0]:016x}"
            original, stream, gpu = sources[key].parts()
            parts = ref.parts()
            raw = parts[0]
            if mode == option:
                require(parts == delta[key].parts(), "Wrong primary enemy shard")
            require(parts[1:] == (stream, gpu) and gpu and P.unit_safe(parts, original)
                    and raw[:88] == original[:88] and raw[92:len(original)] == original[92:]
                    and u(raw, 88) >= len(original), f"Non-palette edit {option} {name}")
            require(mapped_binds(raw, compact=True) == mapped_binds(original, compact=False),
                    f"Changed enemy inverse bind {option} {name}")
            pelican.check_parents(raw)
            audit.check_lod_steps(raw, table(raw, 100))
            materials = audit.check_draws(raw, gpu)
            require(materials and not audit.unit(raw)["errors"], f"Enemy rig {option} {name}")
            # Validate all positive-weight GPU indices against the new remaps.
            # The tier's existing packed weights and vertex splits are immutable.
            draws = A.draws(raw)
            weighted = 0
            for mesh, group, material in draws:
                if u(raw, mesh + 56) != 0xffffffff:
                    weighted += len(M.load_group(parts, mesh, group, material).xyz)
            receipt = receipts[option][name]
            require(receipt["gpuSha256"] == P.sha(gpu) and receipt["mainSha256"] == P.sha(raw)
                    and receipt["before"] == [u(original, at) for at in table(original, 88)]
                    and receipt["after"] == [u(raw, at) for at in table(raw, 88)]
                    and receipt["unitSafe"] and skin_size(raw) <= 64, "Enemy skin audit drift")
            checks[option][name] = dict(palette=skin_size(raw), unitSafe=True, draws=len(draws), weighted=weighted,
                                        materials=sorted(f"{m:016x}" for m in materials),
                                        gpuSha256=receipt["gpuSha256"], identicalMappedBinds=True)
    return checks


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
        require(all(0 <= low <= high for high, low, _ in steps)
                and all(a[1] == b[0] for a, b in zip(steps, steps[1:])), "LOD gap")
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
    require((sizes or n in pelican.AIRCRAFT) and max(sizes, default=0) <= 64, "Aircraft skin capacity")
    for at, size in zip(skins, sizes):
        for mapping in C.native.remaps(raw, at):
            require(len(mapping) <= 64 and max(mapping, default=-1) < size, "Aircraft palette remap")
    result = dict(bones=sizes)
    if n in pelican.AIRCRAFT:
        result["lodRanges"] = lod_ranges(raw)
    if n == pelican.LAMBDA:
        names, _ = M.graph(raw)
        require(len(names) == 139 and tuple(names[137:]) == (0x703BF4F7, 0xAEAEBB0C), "Lambda wing nodes")
        result.update(nodes=len(names), wingNodes=[137, 138])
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


def check_particles(bank: dict, native: A.Native) -> dict:
    """Reject stale IDs even outside known link offsets and check every relevant provider."""
    stock = native.mains(fleet.fx.PARTICLES)
    require(len(stock) == 3010 and stock.keys() <= bank.keys(), "Incomplete particle coverage")
    emitters = {}
    scoped = 0
    eweb = {}
    for key, data in bank.items():
        name = f"{key[0]:016x}"
        linked = any(signature in data for signature in fleet.SHIP_IDS)
        if linked:
            require(not any(old in data for old in fleet.LEGACY), f"Legacy ship material {name}")
            offsets = []
            for ship, mesh in ((fleet.FTL, 0x1911FDD8), (fleet.VISTA, 0xBDBD1176)):
                token = struct.pack("<QII", ship, mesh, 0)
                at = data.find(token)
                while at >= 0:
                    target = fleet.ISD_VISTA_HULL if ship == fleet.VISTA else fleet.ISD_HULL
                    require(struct.unpack_from("<Q", data, at + 16)[0] == target, f"Mesh emitter {name}")
                    offsets.append(at)
                    at = data.find(token, at + len(token))
            if offsets:
                emitters[name] = offsets
        if not (linked or any(p["archive"] in fleet.SHIP_ARCHIVES for p in native.providers(key))):
            continue
        count = fleet.green_keys(data, stock.get(key, data))
        if key[0] == fleet.EWEB_GREEN:
            # The native effect in the ship archive is clean. Only the private,
            # independently pinned E-Web bolt in 1014 uses green under this ID.
            require(not linked and P.sha(data) == pins.eweb_pins()[key] and data != stock[key]
                    and fleet.green_keys(stock[key], stock[key]) == 0, "Changed E-Web bolt")
            eweb[name] = count
        else:
            require(count == 0, f"Green ship particle {name}: {count}")
            scoped += 1
    require(emitters == {"b3bb8df17a584b21": [880], "e8daf8e422cf5f8b": [864],
                         "ae7c17987ba50d4e": [2168, 4464], "345c4ec28b5f6087": [1612, 3908],
                         "aae14e63e3cc4c41": [880]}, "Missing or displaced ship emitter")
    require(eweb == {"0534ff3653cc0cee": 20}, "Unaccounted E-Web color keys")
    return dict(nativeParticles=len(stock), effectiveParticles=len(bank), shipParticles=scoped,
                meshEmitters=emitters, legacyBindings=0, greenKeysRemaining=0, pinnedNonShipGreenKeys=eweb)


def formation_checks(archive: A.Archive, native: A.Native) -> dict:
    vista = fleet.vista_clearance(archive[fleet.VISTA, UNIT].parts(), native)
    require(vista["lengthMetres"] <= np.ptp(fleet.surface(native.parts((fleet.VISTA, UNIT)), 6).xyz[:, 1])
            and vista["scale"] < vista["contactScale"], "Vista exceeds native orbital slot")
    payload = archive[fleet.FLEET, UNIT].parts()
    names, frames = M.graph(payload[0])
    bones = native.parts((fleet.FLEET, motion.BONES))[0]
    joints = struct.unpack_from("<2I", bones, 8 + 4 * u(bones, 4) + 12)
    parent = u(payload[0], u(payload[0], 52) + 16 + len(names) * 128 + 11 * 4) >> 16
    require(joints == tuple(names[10:12]) and parent == 10, "Bridge channel hierarchy")
    hulls = [fleet.surface(payload, i) for i in range(5, 10)]
    require(all(h.material == fleet.ISD_HULL and (h.joints[h.weights > 0] == names[11]).all()
                for h in hulls), "Bridge hull attachment")
    # Move all five decoded LODs back into the animated cog001_jnt coordinate frame.
    world = np.concatenate([h.xyz for h in hulls]).astype(float)
    vertices = (world - frames[11, 3, :3]) @ frames[11, :3, :3].T
    bridge = motion.fleet_clearance(native, archive, vertices)
    require(bridge["intervals"] == 7759 and bridge["closest"]["minClearanceMetres"] > 0
            and not (bridge["hullCrossings"] or vista["obbOverlaps"] or vista["triangleCrossings"]),
            "Incomplete bridge interval coverage")
    bridge.update(scale=fleet.FLEET_SCALE, lods=len(hulls), lengthMetres=float(np.ptp(world[:, 1])))
    return dict(vista=vista, fleet=bridge)


def fleet_checks(delta: A.Archive, stock: A.Archive, native: A.Native) -> dict:
    hull = fleet.ISD_HULL
    for n in SHIPS:
        bound = set(A.bindings(V.cpu(delta[n, UNIT])).values())
        expected = fleet.ISD_VISTA_HULL if n == fleet.VISTA else hull
        require(bound & {hull, fleet.ISD_VISTA_HULL} == {expected}, f"Wrong hull on {n:016x}")
    maps = dict(V.textures(V.cpu(delta[hull, MAT])))
    rgb = np.asarray(F.top(delta[maps[V.DIFFUSE], TEX].parts()))[:, :, :3].mean((0, 1))
    metal = np.asarray(F.top(delta[maps[F.ORM], TEX].parts()))[:, :, 0]
    require(((158 <= rgb) & (rgb <= 180)).all() and metal.max() < 20, "Durasteel albedo or metallic")
    before = fleet.particle_bank(native, stock)
    checked = check_particles(fleet.particle_bank(native, {**stock, **delta}), native)
    effects = {}
    for key in delta:
        if key[1] == fleet.fx.PARTICLES:
            count = fleet.green_keys(before[key], native.mains(key[1]).get(key, before[key]))
            if count:
                effects[f"{key[0]:016x}"] = count
    require(sum(effects.values()) == 669 and effects["ae7c17987ba50d4e"] == 68, "Ship particle census")
    return dict(material=f"{hull:016x}", meanSRGB=rgb.tolist(), meanMetallic=float(metal.mean()),
                greenKeysRemoved=effects, **checked)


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
    if n == officer.ADMIRAL:
        attachment = officer.check(parts, stock)
        stock = stock[:16] + bytes(8) + stock[24:]
    require(P.unit_safe(parts, stock), f"Nonvisual change {n:016x}")
    require(not A.garments.unit(raw)["errors"], f"Skeleton error {n:016x}")
    levels = C.VC.lod_descriptors(raw)
    require(bool(levels) == (n not in (fleet.FTL, officer.ADMIRAL, *aat.DEBRIS)), f"Unexpected LOD layout {n:016x}")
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
    elif n == officer.ADMIRAL:
        result["officer"] = attachment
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
        if n in pelican.AIRCRAFT:
            require(levels == C.VC.lod_descriptors(stock) and u(raw, 52) == u(stock, 52),
                    "Aircraft LOD membership or graph changed")
            if n == pelican.LAMBDA:
                require(P.unit_safe(parts, native.parts((n, UNIT))[0]), "Unsafe Lambda rig")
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
        formats = (71, 98) if wreck else (28, 80, 83, 98)
        require(layers == 1 and fmt in formats and (not cap or max(w, h) <= cap), "Texture cap")
        require(bool(stream) == bool(floor and max(w, h) > floor), "Stream/resident selection")
        if stream:
            first = next(i for i, (x, y, _) in enumerate(V.levels(raw)) if max(x, y) <= floor)
            require(meta["firstResidentMip"] == first, "Extra resident mips")
        meta["sample"] = verify_dds.stats(parts)
    if generated or albedo or wreck:
        offset = 0
        texels = 0
        chain = stream or gpu
        for level, (x, y, size) in enumerate(V.levels(raw)):
            image = F.decode(chain[offset:offset + size], x, y, fmt)
            rgba = np.asarray(image).view("<u4")
            texels += x * y
            if generated:
                require(not np.any((rgba & 0xffffff) == 0xff00ff), f"#FF00FF texel at mip {level}")
            else:
                require(not np.any(rgba == 0xffff00ff), f"Opaque #FF00FF albedo at mip {level}")
            if wreck:
                require(not np.any((rgba & 0x00ffffff) == 0), f"Pure black AAT albedo at mip {level}")
            offset += size
        require(offset == len(chain), "Unchecked texture surface")
        if generated:
            meta.update(checkedTexels=texels, magentaTexels=0, invalidBC7Modes=0)
        if albedo or wreck:
            meta.update(opaqueMagenta=0, albedoMips=levels)
        if wreck:
            meta["blackTexelsAllMips"] = 0
    return meta


def graphics(archive, delta, native, materials, profile):
    bridge.check_bindings(native, archive)
    materials = materials | set(bridge.BINDINGS)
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
    for n in (title.LOGO, title.BACKDROP, bridge.WINGS):
        refs[n] = {V.DIFFUSE}
    require({n for n, t in delta if t == TEX} <= refs.keys(), "Orphan generated texture")
    textures = {}
    for n, slots in sorted(refs.items()):
        key = n, TEX
        parts = archive[key].parts() if key in archive else native.parts(key)
        if key in delta:
            require((u(parts[0], 320) == 80) == (n == bridge.ALPHA), "Expected BC4 only on deck opacity")
        albedo = n in bridge.TEXTURES or n in fleet.VISTA_MAPS.values() or bool(slots & {V.DIFFUSE, F.CLONE_DIFFUSE})
        try:
            info = texture(parts, generated=key in delta, albedo=albedo, profile=profile, wreck=n in AAT_ALBEDOS)
        except ValueError as exc:
            raise ValueError(f"{profile} texture {n:016x} {exc}") from exc
        info.update(generated=key in delta, slots=sorted(f"{s:08x}" for s in slots))
        textures[f"{n:016x}"] = info
    return dict(materials=shaders, textures=textures, roots=sorted(f"{h:016x}" for h in set(roots.values())))


def prove_clones():
    """Read the pinned Full donor from the offline QA data, independent of the active mod export."""
    source = A.PREVIOUS / "verification/clones-source.json"
    require(V.digest(source) == "9b6eafd5a2e6c571d67ae2e95b09028bfc0cd3f31a6c66d03cd61301e12ab2c6",
            "Unrecognized r71 donor receipt")
    proof = P.read(source)
    data = A.PROJECT / "HellForge/game/data"
    present = proof["matchingFileHashes"]
    require(proof["version"] == proof["catalog"] == "2026.12.20-r52" and not proof["absentFromMaterializedPack"]
            and len(present) == 168, "Unverified Clones r52 donor build")
    rows = {r["name"]: r for r in P.read(A.CLONES_R52)["pack"]["files"]
            if present.get(r["name"]) == r["sha256"] and "commandos" in r["modes"]
            and "full" in r.get("textureProfiles", ("full",))}
    require(rows.keys() == present.keys(), "Clones source differs from r52")
    clones = {}
    for name in sorted((n for n in present if P.MAIN.fullmatch(n)), key=A.patch_number):
        clones.update(A.pooled_archive(name, rows, fallback=data))
    A.save(PROOF / "clones-source.json", proof)
    return clones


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
        if key == labels.BANK:
            require(ref.path.name == PACK + "1075" and ref.parts() == old.parts()
                    and tier.providers[key] == PACK + "1063", "US TEXT ownership or tier drift")
            continue
        if A.patch_number(ref.path.name) in pelican.OPTIONS:
            continue  # Each selector's UNIT, stream and GPU are compared to its own source below.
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


def physical(delta: dict, edits: dict, aircraft: dict, particles: dict, packages: dict) -> None:
    expected = {number: set() for number in build.SHARDS}
    for name, edit in edits["units"].items():
        shard = 1073 if EMPIRE_ONLY.intersection(edit["kitIds"]) else 1072
        expected[shard].add((int(name, 16), UNIT))
    expected[1072].update((int(k[:16], 16), int(k[17:], 16)) for k in edits["private"])
    ships = expected[1074]
    ships.update(aircraft)
    ships.update(particles)
    ships.update(packages)
    ships.update((n, TEX) for n in bridge.TEXTURES | set(fleet.VISTA_MAPS.values()))
    ships.update({(officer.ADMIRAL, UNIT), (fleet.ISD_VISTA_HULL, MAT)})
    require(all(delta[k].parts() == ref.parts() for k, ref in packages.items()), "VISTA dependencies")
    ships.update((n, UNIT) for n in (*SHIPS, *fleet.PODS))
    ships.update((n, MAT) for n in (fleet.ENGINES, fleet.WINDOWS, fleet.ISD_HULL))
    ships.update((F.uid(f"{fleet.ISD_TAG}/{slot:08x}"), TEX) for slot in (V.DIFFUSE, F.ORM, F.NORMAL))
    ships.add((motion.IDLE, motion.ANIM))
    expected[1075] = {(title.LOGO, TEX), (title.BACKDROP, TEX), labels.BANK}
    expected[1081] = {(n, UNIT) for n in AAT_UNITS} | {(n, TEX) for n in AAT_ALBEDOS} | {(aat.BURNT_MAT, MAT)}
    expected[1082] = {(n, UNIT) for n in (0x0ADC9F9173AD8E1D, 0x44458A2C52B002FB,
                                        0x78E1497571012C47, 0xDA40BB347C7447F2)}
    expected[1083] = {(n, UNIT) for n in (0x746A7F3BEDA32699, 0x9F44121C554DAE89, 0xDB90077E76FAA025,
                                        0x846BC06C6B213A06, 0xB16493B009EEC762,
                                        0x3D9C95BD03C0C7CF, 0xD37E8D120D2836E3)}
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
    require({(n, UNIT) for n in (pelican.PELICAN, pelican.TIE, *pelican.AIRCRAFT)} <= aircraft.keys(),
            "Missing aircraft")
    built_skins = P.read(A.STAGE / "pelican-skin-audit.json")[profile]
    for key in aircraft:
        control = native.parts(key)[0]
        parts = delta[key].parts()
        safe = P.unit_safe(parts, control)
        if key[0] in pelican.EMBEDDED:
            require(not safe and P.unit_safe(parts, control[:16] + bytes(8) + control[24:]),
                    "Unexpected embedded aircraft geometry")
        else:
            require(safe, f"Aircraft native hierarchy {key[0]:016x}")
        skin_audit[f"{key[0]:016x}"]["nativeSafe"] = safe
    require(skin_audit == built_skins, "Aircraft skin audit differs from tier sources")
    particles, _ = fleet.ship_particles(native, tier.pack)
    physical(delta, edits, aircraft, particles, fleet.vista_packages(native, tier.pack))
    consistency(master, delta, tier, edits["units"], aircraft)
    merged = {**tier.pack, **delta}
    officer.check_materials(native, merged)
    fleet_report = fleet_checks(delta, tier.pack, native)
    fleet_report["formations"] = formation_checks(merged, native)
    # Measure the stored spans against the two unscaled donor meshes. Include
    # the emissive geometry in the clearance guarantee, even at the far switch.
    for ship, donor, index, scale, lights in (
            (fleet.VISTA, fleet.EXTERIOR, 6, fleet.VISTA_SCALE, ((1, 0), (1, 1))),
            (fleet.FLEET, fleet.FLEET, 9, fleet.FLEET_SCALE, ((9, 1), (10, 0)))):
        parts = delta[ship, UNIT].parts()
        original = fleet.surface(stock[donor, UNIT].parts(), index).xyz
        hull = fleet.surface(parts, index).xyz
        require(np.allclose(np.ptp(hull, 0), scale * np.ptp(original, 0), rtol=1e-6), "Stored ship scale")
        for mesh, group in lights:
            points = fleet.surface(parts, mesh, group).xyz
            require((points.min(0) >= hull.min(0)).all() and (points.max(0) <= hull.max(0)).all(),
                    "Ship lights outside hull envelope")
    bank, stream, gpu = delta[labels.BANK].parts()
    require(not stream and not gpu, "External TEXT data")
    text = labels.verify_bank(V.cpu(tier.pack[labels.BANK]), bank, P.read(A.STAGE / "localization-updates.json"))
    options = option_checks(profile, delta)
    primary = options["covenant"] | options["droids"]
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
        if kind != UNIT or A.patch_number(ref.path.name) in pelican.OPTIONS:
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
        for n in (fleet.VISTA, fleet.FLEET, fleet.FTL)}
    fleet_report["podTriangles"] = {f"{n:016x}": units[f"{n:016x}"]["visibleTriangles"] for n in fleet.PODS}
    for mat, albedo in ((aat.BURNT_MAT, aat.BURNT_TEX), (aat.HULL_MAT, aat.HULL_TEX), (aat.LIVE_MAT, aat.LIVE_TEX)):
        require(dict(V.textures(V.cpu(merged[mat, MAT])))[V.DIFFUSE] == albedo, "Missing AAT albedo")
    graphics_report = graphics(merged, delta, native, materials, profile)
    assemblies = fit.test_fit(merged, kits, edits["units"], poses)
    maps = graphics_report["textures"]
    counts = Counter(item["dxgi"] for item in maps.values() if item["generated"])
    generated = [item for item in maps.values() if item["generated"]]
    binds = [units[name]["binds"] for name in edits["units"]]
    tk = units[f"{TK_ARM:016x}"]["binds"]
    require(tk["matrices"] and graphs["delta"] == len(units) + len(primary), "Incomplete UNIT coverage")
    wreck_maps = [maps[f"{n:016x}"] for n in AAT_ALBEDOS]
    results = dict(profile=profile, patchFiles=len(build.SHARDS) * len(P.SUFFIXES), resources=len(delta),
                   sceneGraphs=graphs, sceneGraphUnits=sum(graphs.values()), sceneGraphViolations=0,
                   pelican=units[f"{pelican.PELICAN:016x}"], tieBones=units[f"{pelican.TIE:016x}"]["bones"],
                   aircraftLods={f"{n:016x}": units[f"{n:016x}"]["lodRanges"] for n in sorted(pelican.AIRCRAFT)},
                   lambdaNodes=units[f"{pelican.LAMBDA:016x}"]["nodes"], text=text,
                   compactedAircraft=sum(max(s["before"], default=0) > 64 for s in skin_audit.values()),
                   optionUnits={option: len(rows) for option, rows in options.items()},
                   tkLeftArm=tk, canonicalMatrices=sum(b["matrices"] for b in binds),
                   maxBindError=max(b["maxIdentityError"] for b in binds), garmentLodChecks=len(binds),
                   skinnedGarments=sum(bool(b["matrices"]) for b in binds), fleet=fleet_report,
                   aatUnits=len(AAT_UNITS), aatAlbedoMips=sum(t["mips"] for t in wreck_maps),
                   aatBlackTexels=sum(t["blackTexelsAllMips"] for t in wreck_maps),
                   armorBuilds=assemblies["armorBuilds"], helmets=assemblies["helmets"],
                   poseChecks=assemblies["postureTests"], rigidPieces=assemblies["rigidIslands"],
                   units=len(units) + len(primary), materials=len(graphics_report["materials"]),
                   shaderRoots0120=len(graphics_report["roots"]), textures=len(maps),
                   generatedTextures=len(generated), generatedFormats=dict(sorted(counts.items())),
                   mipLevels=sum(t["mips"] for t in generated),
                   checkedTexels=sum(t["checkedTexels"] for t in generated),
                   magentaTexels=sum(t["magentaTexels"] for t in generated),
                   invalidBC7Modes=sum(t["invalidBC7Modes"] for t in generated),
                   maxBonesPerPalette=max(r["palette"] for r in (units | primary).values()),
                   weightedVertices=sum(r["weighted"] for r in (units | primary).values()),
                   maxGarmentEdgeMetres=max(r.get("maxGarmentEdgeMetres", 0) for r in units.values()),
                   draws=sum(r["draws"] for r in (units | primary).values()),
                   helpers=sum(r["helpers"] for r in units.values()),
                   checkedAlbedoMips=sum(t.get("albedoMips", 0) for t in maps.values()),
                   opaqueMagentaAlbedos=sum(t.get("opaqueMagenta", 0) for t in maps.values()),
                   missingShaderRoots=0, invalidWeightOrBoneIndex=0,
                   incompleteMipPyramids=0, registry139=preserve["registry139"]["matched"],
                   currentTieParts=len(preserve["activeTieParts"]), ewebPins=len(preserve["ewebPins"]),
                   torsoPairs=len(preserve["torsoPairs"]),
                   compactRigs=len(preserve["compactRigs"]), protectedKits=len(preserve["protectedKits"]),
                   protectedDependencies=len(preserve["excludedDependencies"]),
                   missingBase=preserve["unavailableBaseFiles"], passed=True)
    require(results["registry139"] == 139 and results["compactRigs"] == 79 and results["ewebPins"] == 6 and
            results["maxBonesPerPalette"] <= 60 and not results["missingBase"], "Runtime gates or source coverage")
    files = [A.info(p) for opt in (False, True) for p in sorted(folder(profile, opt).glob("*.patch_*"))]
    A.save(PROOF / (profile + ".json"), dict(summary=results, delta=files, units=units | primary, options=options,
           graphics=graphics_report, fit=assemblies,
           providers=geom, preservation=preserve, idleSHA256=P.sha(anim)))
    return results


def catalog_index(pack: dict) -> dict:
    """Hash the bytes used by the catalog, including every alternate GPU companion."""
    base = pins.source_index(pack)
    index = {}
    for row in pack["files"]:
        slot, sha = A.patch_number(row["name"]), row["sha256"]
        if slot in build.SHARDS or not row["size"]:
            path = A.STAGE / "blobs" / sha
        elif slot in build.AUDIO_SLOTS:
            path = build.AUDIO / sha
            if sha not in build.inherited_urls():
                P.verify_source(path, row)
                path = A.STAGE / "blobs" / sha
        else:
            path = base[sha]
        P.verify_source(path, row)
        index[sha] = path
    A.save(PROOF / "blob-index.json", {sha: str(path) for sha, path in index.items()})
    return index


def archive_checks(path: Path, synchronized: set[int]) -> dict:
    """Read raw records before applying any provider precedence, including dormant UNITs."""
    units, particles, materials, nodes, bank = {}, {}, {}, 0, None
    with path.open("rb") as handle:
        for row in P.directory(path):
            key = row[:2]
            n, kind = key
            require(kind != fleet.LEVEL and not (kind == motion.ANIM and n in synchronized)
                    and not (n == fleet.FLEET and kind in (motion.STATE, motion.BONES)),
                    "Non-native orbital placements or bridge motion")
            if kind == MAT:
                materials[n] = row
            if kind not in (UNIT, fleet.fx.PARTICLES) and key != labels.BANK:
                continue
            handle.seek(row[2])
            raw = handle.read(row[7])
            require(len(raw) == row[7], "Truncated catalog resource")
            if kind == UNIT:
                pelican.check_parents(raw)
                nodes += u(raw, u(raw, 52)) if u(raw, 52) else 0
                require(n not in units, f"Duplicate UNIT {n:016x}")
                units[n] = skin_size(raw)
            elif key == labels.BANK:
                bank = P.sha(raw)
            else:
                particles[key] = raw
    return dict(units=units, nodes=nodes, particles=particles, bank=bank, materials=materials)


def catalog_checks(native: A.Native, profiles: list[dict]) -> dict:
    pack = P.read(build.CANDIDATE)["pack"]
    require("0.2.26" in pack["notes"] and "2.5.5" in pack["statusNotes"], "Stale catalog release notes")
    files = pack["files"]
    base = P.read(A.R71)["pack"]["files"]
    audio_in_cat = [r for r in files if A.patch_number(r["name"]) in build.AUDIO_SLOTS]
    visual = P.read(build.VISUAL)["files"]["empire"]
    rows = [{k: v for k, v in r.items() if v is not None} for r in visual]
    def retarget(row):
        return dict(row, url=build.delivery_url(row["sha256"]))

    require(pack["version"] == build.VERSION and pack["gameBuild"] == "25480438"
            and pack["totalSize"] == sum(r["size"] for r in files)
            and all(row == retarget(row) for row in files)
            and len(audio_in_cat) == 24 and {A.patch_number(r["name"]) for r in audio_in_cat} == build.AUDIO_SLOTS
            and [r for r in files if A.patch_number(r["name"]) in build.SHARDS] == rows
            and [r for r in files if A.patch_number(r["name"]) not in (1074, 1075)]
            == [retarget(r) for r in base if A.patch_number(r["name"]) not in (1074, 1075)]
            and {A.patch_number(r["name"]) for r in files} == set(range(1000, 1087)),
            "Base, visual or W5 audio row drift")
    require([r for r in visual if A.patch_number(r["name"]) == 1081]
            == [retarget(r) for r in P.read(aat.OUT / "files-empire.json")], "Shared wreck selector drift")
    require({r[k] for r in files for k in ("option", "unlessOption") if k in r}
            == {"covenant", "mixed-covenant", "droids", "mixed-droids"}, "Unexamined option")
    index = catalog_index(pack)
    groups = profiles[0]["fleet"]["formations"]["fleet"]["stateGroups"]
    synchronized = {int(clip, 16) for group in groups for clip in group}
    archives = {sha: archive_checks(index[sha], synchronized) for sha in dict.fromkeys(
        r["sha256"] for r in files if P.MAIN.fullmatch(r["name"]))}
    particles, selections = {}, []
    raw_units = raw_nodes = 0
    for report in profiles:
        profile = report["profile"]
        options = P.read(PROOF / (profile + ".json"))["options"]
        tier = [r for r in files if "empire" in r["modes"] and profile in r.get("textureProfiles", F.PROFILES)]
        mains = [r for r in tier if P.MAIN.fullmatch(r["name"])]
        raw_units += sum(len(archives[r["sha256"]]["units"]) for r in mains)
        raw_nodes += sum(archives[r["sha256"]]["nodes"] for r in mains)

        def gates(name):
            return Counter((r.get("option"), r.get("unlessOption")) for r in tier if r["name"] == name)

        for target, parent in ((1081, 1046), (1082, 1043), (1083, 1046)):
            for suffix in P.SUFFIXES:
                require(gates(PACK + str(target) + suffix) == gates(PACK + str(parent)), "Option gate drift")
        # HellForgePack.Enabled makes each mixed option imply its parent. Other
        # settings do not gate a file in this catalog. Resolve all nine file sets.
        for cov, droid in product(("", "covenant", "mixed-covenant"), ("", "droids", "mixed-droids")):
            enabled = {cov, droid, cov.removeprefix("mixed-"), droid.removeprefix("mixed-")}
            chosen = [r for r in tier if ("option" not in r or r["option"] in enabled)
                      and r.get("unlessOption") not in enabled]
            active = {r["name"]: r for r in chosen}
            require(len(active) == len(chosen), "Ambiguous selected file")
            sizes, effects, mats, providers, text = {}, {}, {}, {}, None
            for name in sorted((n for n in active if P.MAIN.fullmatch(n)), key=A.patch_number):
                main = active[name]["sha256"]
                info = archives[main]
                sizes.update(info["units"])
                providers.update(dict.fromkeys(info["units"], A.patch_number(name)))
                effects.update(info["particles"])
                if info["bank"]:
                    text = name, info["bank"]
                if info["materials"]:
                    paths = tuple(index[active[name + ext]["sha256"]] for ext in P.SUFFIXES)
                    mats.update({n: P.Resource(paths[0], row, paths) for n, row in info["materials"].items()})
            require(text == (PACK + "1075", report["text"]["sha256"]), "Wrong winning Armory bank")
            require(all(providers[n] == 1074 for n in (*SHIPS, officer.ADMIRAL, *pelican.AIRCRAFT)), "Ship or aircraft shadowed")
            excess = [f"{n:016x}" for n, size in sizes.items() if size > 60]
            require(not excess, f"Oversized active skins {profile} {cov} {droid} {excess}")

            @lru_cache(None)
            def resolve(n):
                raw, stream, gpu = mats[n].parts() if n in mats else native.parts((n, MAT))
                require(not stream, "Streamed enemy material")
                return raw, gpu

            roots = set()
            for option, number in ((cov, 1082), (droid, 1083)):
                enemy = options.get(option, {})
                require({f"{n:016x}" for n, slot in providers.items() if slot == number} == enemy.keys(),
                        "Enemy override outside selector")
                for item in enemy.values():
                    roots.update(audit.shader_root(int(m, 16), resolve) for m in item["materials"])
            signature = tuple(sorted(effects.items()))
            if signature not in particles:
                particles[signature] = check_particles(native.mains(fleet.fx.PARTICLES) | effects, native)
            selections.append(dict(profile=profile, covenant=cov or "off", droids=droid or "off",
                                   units=len(sizes), maxSkinBones=max(sizes.values()), oversizeUnits=len(excess),
                                   enemyShaderRoots=len(roots), textSlot=1075, matchedLabels=report["text"]["matched"],
                                   effectiveParticles=particles[signature]["effectiveParticles"]))
    require(len(selections) == 45 and raw_units == 14935, "Incomplete catalog scan")
    return dict(verifiedBlobs=len(index), mainArchives=len(archives), sceneGraphUnits=raw_units,
                sceneGraphNodes=raw_nodes, sceneGraphViolations=0, oversizeUnits=0,
                maxSkinBones=max(s["maxSkinBones"] for s in selections), selections=selections,
                particleSelections=list(particles.values()))


def main():
    master = read("full")
    stock = A.r69()
    kits = A.selectors(stock)
    native = A.Native()
    clones = prove_clones()
    edits = P.read(A.STAGE / "armory-edits.json")
    require(set(edits["protected"]) == O.protected(kits), "Protected selectors changed")
    require(labels.updates(stock, kits) == P.read(A.STAGE / "localization-updates.json"),
            "Localization output mismatch")
    results, poses = [], {}
    for profile in F.PROFILES:
        with pins.at_tier(profile) as tier:
            report = verify_profile(tier, master, stock, kits, clones, edits, native, poses)
            results.append(report)
            print(profile, report["units"], "units", report["materials"], "materials",
                  report["textures"], "textures", report["registry139"], "pins", flush=True)
    catalog = catalog_checks(native, results)
    repeat = P.read(PROOF / "repeat.json")
    require(repeat["identical"] == 105 and repeat["identicalSelectorFiles"] == 33
            and repeat["archiveFiles"] == build.shards()
            and repeat["visualManifestSha256"] == V.digest(build.VISUAL)
            and repeat["catalogSha256"] == V.digest(build.CANDIDATE), "Stale repeat receipt")
    print(catalog["sceneGraphUnits"], "UNIT records,", len(catalog["selections"]),
          "selections, max skin", catalog["maxSkinBones"], "bones", flush=True)
    A.save(PROOF / "validators.json", {
        "tier": "static checks only",
        "passed": all(r["passed"] for r in results),
        "scope": "Seven visual shards, all five tiers, every enemy selection, active draws and runtime pins.",
        "sceneGraphUnits": catalog["sceneGraphUnits"], "sceneGraphViolations": catalog["sceneGraphViolations"],
        "catalog": catalog,
        "catalogSha256": repeat["catalogSha256"], "visualManifestSha256": repeat["visualManifestSha256"],
        "limits": "Compiled DX12 roots and all generated texels are checked offline. No D3D12 draw was made.",
        "profiles": results})


if __name__ == "__main__":
    main()
