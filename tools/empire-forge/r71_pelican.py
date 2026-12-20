"""Remove the delivery crane and compact the Empire r70 skin tables without reskinning.

Use pelican_resources for the common shard. Apply compact_archive to each selected
Covenant/Droids archive separately so its models stay behind their original options.
"""
from __future__ import annotations

from pathlib import Path
import struct

import numpy as np

import r70_compile as C
import r70_mesh as M
import r71_aat_wreck as aat
from r70_assets import Archive, Native, P, Parts, UNIT, V, bindings, cpu, require, table, u
from r70_finish import PROFILES

PELICAN = 0x3F70E3503A3293F9
TIE = 0x16474112801385B6
CRANE = 0x0DBD2551C844A108
LAMBDA = 0x18F11A4E18192CFE
AIRCRAFT = {LAMBDA, 0xEF3A4136B21592CB, 0x75BE82ED8592A6B3, 0x39A445AF2B21197C, 0xC392CBB8D1B6638F}
EMBEDDED = {0x5A646EEE21712C8E, 0x75BE82ED8592A6B3}
OPTIONS = {1082: ("covenant", (1043,)), 1083: ("droids", (1045, 1046, 1047))}


def check_parents(raw: bytes) -> None:
    count = len(M.graph(raw)[0])
    at = u(raw, 52) + 16 + 128 * count
    index = np.frombuffer(raw, "<u2", 2 * count, at).reshape(-1, 2)[:, 1]
    require((index < count).all(), "Invalid SceneGraph parent")


def compact_skin(raw: bytes, at: int) -> bytes:
    """Keep the original bind and node bytes for every remap, including dormant draws."""
    count, matrices, nodes, _ = struct.unpack_from("<4I", raw, at)
    maps = C.native.remaps(raw, at)
    if count <= 64:
        return C.native.skin_record(raw, at, maps)
    used = dict.fromkeys(i for row in maps for i in row)
    require(0 < len(used) <= 64 and max(used) < count, "Skin exceeds palette capacity")
    slots = {old: new for new, old in enumerate(used)}
    size = len(slots)
    header = struct.pack("<4I", size, 16, 16 + 64 * size, 16 + 68 * size)
    for offset, width in ((matrices, 64), (nodes, 4)):
        header += b"".join(raw[at + offset + i * width:at + offset + (i + 1) * width]
                           for i in slots)
    return C.native.skin_record(header, 0, [tuple(slots[i] for i in row) for row in maps])


def palette_table(raw: bytes) -> bytes:
    """Rebuild field 88 without reading or changing the vertex buffers."""
    return C.native.B.pointer_table([compact_skin(raw, at) for at in table(raw, 88)])


def aircraft_tables(name: int, parts: Parts) -> dict[int, bytes]:
    raw, _, gpu = parts
    names = bindings(raw)
    records, removed, vertices = [], [], []
    for i, mesh in enumerate(table(raw, 100)):
        slots = C.native.keys(raw, mesh)
        rows = C.native.groups(raw, mesh)
        points = []
        for j, row in enumerate(rows):
            material = names.get(slots[row[0]], 0)
            if name == PELICAN and material == CRANE:
                require(j == 12 and row[4:] == (6376 * 3, 1), "Unexpected Pelican crane")
                rows[j] = row[:4] + (0, row[5])
                removed.append(i)
            elif row[4]:
                at = mesh + u(raw, mesh + 124) + 24 * j
                points.append(M.load_group(parts, mesh, at, material).xyz)
        vertices.extend(points)
        box = C.native.box(struct.unpack_from("<7f", raw, mesh + 8), np.concatenate(points))
        records.append(C.native.mesh_record(raw, mesh, slots, rows, box))
    require(removed == (list(range(5, 10)) if name == PELICAN else []), "Missing delivery LOD")

    lods = bytearray(C.lod_table(raw, np.concatenate(vertices)))
    require(u(lods, 0) == 1, "Expected one aircraft LOD table")
    record = u(lods, 4)
    steps = [record + u(lods, record + 20 + 4 * i) for i in range(u(lods, record + 16))]
    require(len(steps) == 5, "Unexpected aircraft LOD count")
    first, last = steps[0], steps[-1]
    high, = struct.unpack_from("<f", lods, first)
    struct.pack_into("<f", lods, first, max(high, 100.))
    struct.pack_into("<f", lods, last + 4, 0.)
    if name == PELICAN:
        # r70 ends LOD 3 at zero, overlapping LOD 4. Keep the native far switch.
        require(u(lods, steps[-2] + 4) == 0, "Unexpected Pelican far LOD")
        lods[steps[-2] + 4:steps[-2] + 8] = lods[last:last + 4]
    ranges = [struct.unpack_from("<ff", lods, step) for step in steps]
    require(all(hi >= lo >= 0 for hi, lo in ranges) and
            all(a[1] == b[0] for a, b in zip(ranges, ranges[1:])), "Aircraft LOD gap or overlap")
    blocks = {48: bytes(lods), 100: C.mesh_table(raw, records)}
    if name == TIE:
        # The full TIE declaration includes up to 12 bytes of inter-buffer padding.
        layouts = []
        for at in table(raw, 92):
            layout = bytearray(raw[at:at + 448])
            start, size = struct.unpack_from("<II", layout, 416)
            actual = u(layout, 352) * u(layout, 356)
            require(0 <= size - actual < 16 and not any(gpu[start + actual:start + size]),
                    "Unexpected TIE vertex padding")
            struct.pack_into("<I", layout, 420, actual)
            layouts.append(bytes(layout))
        blocks[92] = C.native.B.pointer_table(layouts)
    return blocks


def compact_archive(pack: Archive) -> tuple[dict, dict]:
    """Return only affected UNITs. Apply separately to each selected option archive."""
    changes, report = {}, {}
    for (name, kind), ref in pack.items():
        if kind != UNIT:
            continue
        raw = ref.parts()[0] if isinstance(ref, P.Generated) else cpu(ref)
        skins = table(raw, 88)
        before = [u(raw, at) for at in skins]
        if name not in AIRCRAFT and not any(n > 64 for n in before):
            continue
        parts = ref.parts()
        blocks = {88: palette_table(raw)} if any(n > 64 for n in before) else {}
        if name in AIRCRAFT:
            # All chains have a visible first and last step. Retain every switch,
            # footer, mesh and vertex. Only the two camera endpoints need extending.
            blocks[48] = C.lod_table(raw, None, garment=True)
        if name in (PELICAN, TIE):
            blocks.update(aircraft_tables(name, parts))
        out = C.append_tables(raw, blocks)
        payload = out, parts[1], parts[2]
        require(P.unit_safe(payload, raw) and C.VC.lod_descriptors(out) == C.VC.lod_descriptors(raw),
                f"Unsafe palette rewrite {name:016x}")
        check_parents(out)
        after, highest = [], -1
        for at in table(out, 88):
            after.append(u(out, at))
            for row in C.native.remaps(out, at):
                peak = max(row, default=-1)
                require(len(row) <= 64 and peak < after[-1] <= 64, "Invalid compacted skin")
                highest = max(highest, peak)
        changes[name, kind] = P.Generated(payload)
        report[f"{name:016x}"] = dict(before=before, after=after, maxRemap=highest, unitSafe=True,
                                      gpuSha256=P.sha(parts[2]), mainSha256=P.sha(out))
    return changes, report


def tier_units(files: list[dict], blobs: Path, profile: str, number: int,
               gate: dict | None = None, index: dict | None = None) -> Archive:
    name = V.BUNDLE + str(number)
    paths = []
    for suffix in P.SUFFIXES:
        row, = (r for r in files if r["name"] == name + suffix and "empire" in r["modes"]
                and profile in r.get("textureProfiles", PROFILES)
                and all(r.get(field) == (gate or {}).get(field) for field in ("option", "unlessOption")))
        path = (index[row["sha256"]] if index is not None else blobs / row["sha256"]) if row["size"] else None
        if path:
            P.verify_source(path, row)
        paths.append(path)
    main = paths[0]
    return {row[:2]: P.Resource(main, row, tuple(paths)) for row in P.directory(main)
            if row[1] == UNIT}


def option_units(profile: str, catalog: dict, blobs: Path) -> dict[str, Archive]:
    """Resolve each option independently. The mixed variants omit or rebind some models."""
    index = aat.blob_index({"empire": catalog}, blobs)
    result = {}
    for option, numbers in OPTIONS.values():
        for gate in ({"option": option, "unlessOption": "mixed-" + option}, {"option": "mixed-" + option}):
            units = {}
            for number in numbers:
                units.update(tier_units(catalog["files"], blobs, profile, number, gate, index))
            result[gate["option"]] = units
    require(not tier_units(catalog["files"], blobs, profile, 1043, {"unlessOption": "covenant"}, index),
            "Native Squids acquired a UNIT override")
    return result


def pelican_resources(native: Native, catalog_path: Path, blobs_dir: Path
                      ) -> tuple[dict[str, dict[tuple[int, int], P.Resource]], dict]:
    """Build the unconditional unit overrides from the two affected base patches."""
    catalog = P.read(Path(catalog_path))["pack"]
    require((catalog["version"], catalog["gameBuild"]) == ("2026.12.20-r70", "25480438"),
            "Expected Empire r70 on 25480438")
    resources, audit, stock = {}, {}, {}
    for profile in PROFILES:
        units = tier_units(catalog["files"], Path(blobs_dir), profile, 1038)
        units.update(tier_units(catalog["files"], Path(blobs_dir), profile, 1040))
        changes, report = compact_archive(units)
        require(all((n, UNIT) in changes for n in AIRCRAFT), "Missing aircraft LOD override")
        require(report[f"{PELICAN:016x}"]["after"] == [12]
                and report[f"{TIE:016x}"]["after"] == [1] * 9, "Unexpected aircraft skin")
        for key, ref in changes.items():
            if key not in stock:
                stock[key] = native.parts(key)[0]
            safe = P.unit_safe(ref.parts(), stock[key])
            # These two r70 models embed native external geometry (bytes 16..23).
            if key[0] in EMBEDDED:
                old = cpu(units[key])
                embedded = stock[key][:16] + old[16:24] + stock[key][24:]
                require(not any(old[16:24]) and any(stock[key][16:24]) and not safe
                        and P.unit_safe(ref.parts(), embedded), "Changed embedded geometry")
            else:
                require(safe, f"Unsafe native override {key[0]:016x} ({profile})")
            report[f"{key[0]:016x}"]["nativeSafe"] = safe
        resources[profile], audit[profile] = changes, report
    return resources, audit
