#!/usr/bin/env python3
"""Compare pinned supported-build TEXT assets and curated source with the SDK catalogue.

Report the name index and a separate key-by-key join for the 149 observed
stratagem rows. Static coverage cannot establish rendered UI behavior.
"""

import argparse
import ast
from collections import Counter, defaultdict
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import struct
import sys

TEXT = 0x0D972BAB10B40FD3
ROW = struct.Struct("<7Q6I")
SUPPORTED_BUNDLES = "6e3a4e8c89be8d376f34b8118fafe3048756b96b7bdf3f3110306193b7b0945f"


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def parse_text(blob: bytes) -> dict[int, str]:
    if len(blob) < 16:
        raise ValueError("Truncated TEXT header")
    count, language = struct.unpack_from("<II", blob, 8)
    if language != 0x03F97B57 or 16 + count * 8 > len(blob):
        raise ValueError("Expected bounded US English TEXT table")
    keys = struct.unpack_from(f"<{count}I", blob, 16)
    offsets = struct.unpack_from(f"<{count}I", blob, 16 + count * 4)
    if len(set(keys)) != count:
        raise ValueError("Duplicate TEXT key")
    result = {}
    for key, offset in zip(keys, offsets):
        if offset < 16 + count * 8 or offset >= len(blob):
            raise ValueError("Invalid TEXT offset")
        result[key] = blob[offset:blob.index(0, offset)].decode("utf-8")
    return result


def archive_text(path: Path) -> dict[int, bytes]:
    data = path.read_bytes()
    magic, types, count = struct.unpack_from("<III", data)
    start, end = 72 + 32 * types, 72 + 32 * types + 80 * count
    if magic != 0xF0000011 or end > len(data):
        raise ValueError("Invalid bounded archive")
    result = {}
    for row in ROW.iter_unpack(data[start:end]):
        if row[1] != TEXT:
            continue
        if row[0] in result or row[2] + row[7] > len(data):
            raise ValueError("Duplicate or out-of-bounds TEXT resource")
        result[row[0]] = data[row[2]:row[2] + row[7]]
    return result


def curated(source: str, mode: str) -> dict[int, str]:
    section = source.split("kSw" + mode.title() + "CuratedOverrides", 1)[1].split("};", 1)[0]
    result = {}
    for identity, raw in re.findall(r'\{\s*0x([0-9A-Fa-f]+)u,\s*((?:"(?:\\.|[^"\\])*"\s*)+)\}', section):
        key = int(identity, 16)
        if key in result:
            raise ValueError("Duplicate curated key")
        result[key] = b"".join(ast.literal_eval("b" + part) for part in re.findall(r'"(?:\\.|[^"\\])*"', raw)).decode("utf-8")
    return result


def flatten(tables: dict[int, dict[int, str]]) -> dict[int, str]:
    result = {}
    for table in tables.values():
        for key, value in table.items():
            if key in result and result[key] != value:
                raise ValueError("Conflicting string IDs across TEXT tables")
            result[key] = value
    return result


def normalize(text: str) -> str:
    return re.sub(r"[^a-z0-9]", "", text.casefold())


# Separate split display keys and direct stable IDs from fuzzy label guesses.
# A row here is covered only if its exact native title still exists.
TITLE_ALIASES = {
    "StA-11 SMG": {0x2C16E5AD: "StA-11"},
    "StA-52 Assault Rifle": {0x786F94E3: "StA-52"},
    "StA-X3 W.A.S.P. Launcher": {0x7BFC1300: "StA-X3", 0x40B9C879: "W.A.S.P. LAUNCHER",
                                0xA7DB8476: "W.A.S.P. Launcher"},
    "Dropoff Hellbomb": {0xEDC80AFC: "HELLBOMB", 0xEF0D2866: "HELLBOMB", 0x0772BEDB: "Hellbomb"},
    "Dropoff SEAFSquad": {0x566465C9: "SEAF Squad"},
    "Hellbomb Backpack": {0x3356D1C1: "PORTABLE HELLBOMB", 0x8979F1FC: "Portable Hellbomb"},
    "Bug Thumper": {0x0466EBAE: "THUMPER", 0x72A0172C: "Thumper"},
}
CITATION_ALIASES = {"Dropoff Hellbomb": "NUX-223 Hellbomb", "Dropoff SEAFSquad": "SEAF Squad",
                    "Hellbomb Backpack": "B-100 Portable Hellbomb"}
# Remaining build-25480438 SDK identifiers. Grouping explains the lack of literal
# title matches, without asserting a particular in-game string or hiding them.
UNRESOLVED = {
    "reward variant": {20, 37, 69, 82, 90, 109, 143},
    "tutorial or beacon variant": {40, 93, 98, 111, 124},
    "mission action or cargo": {11, 29, 36, 71, 72, 76, 78, 79, 84, 85, 94, 102, 123, 128, 138},
    "reload variant": {47, 60, 95},
    "internal support or equipment label": {15, 28, 35, 77, 86, 146},
}


# One supported-build Commandos observation. The numeric key projection omits
# session IDs, paths, credentials and game text. Its digest covers the SDK name
# as well as the type and all three fields so that alias drift is detectable.
OBSERVATION = "2ba6faa0e11620bb6ffb2fe72d2e2821d6ba8c6ca71c5508945788cfa8912c20"
KEYS_PIN = "dd6c91e21240bd5da0ab0f64c4f75bb7150da78d093379e7149d4236b97abf52"
KEY_ROLES = ("upper", "cased", "description")


def title_keys(catalog, path=None):
    if path is None:
        path = Path(__file__).with_name("title-fields-25480438.json")
    doc = json.loads(path.read_bytes())
    rows = doc["rows"]
    canonical = json.dumps(rows, ensure_ascii=True, separators=(",", ":")).encode()
    if (doc.get("build") != "25480438" or catalog["build"] != doc["build"] or
            doc.get("source") != "Commandos full" or doc.get("receipt") != OBSERVATION or
            doc.get("columns") != ["type", "sdkName", "stable", *KEY_ROLES] or
            hashlib.sha256(canonical).hexdigest() != KEYS_PIN):
        raise ValueError("Unexpected title key observation")
    names = catalog["stratagems"]
    if (len(names) != len(rows) or [x[0] for x in rows] != list(range(1, 150)) or
            len({x[2] for x in rows}) != len(rows)):
        raise ValueError("Incomplete SDK identities")
    for kind, name, stable, *fields in rows:
        ident = names.get(name, {}).get("id")
        if (type(ident) not in (int, str) or str(kind) != str(ident) or len(fields) != 3 or
                not all(type(n) is int and 0 < n <= 0xffffffff for n in (stable, *fields))):
            raise ValueError(f"SDK identity differs for {name}")
    return rows


def counterpart(text, variants):
    """Check only the assigned description. A matching citation elsewhere is insufficient."""
    entries = re.findall(r"\(Replaces ([^)]+)\)|\[Vanilla: ([^\]]+)\]", text)
    wanted = {normalize(name) for name in variants if name}
    return len(entries) == 1 and normalize(entries[0][0] or entries[0][1]) in wanted


def observed_fields(native, effective, keys, mode):
    """Keep exact fields separate from the legacy name index and rendered UI coverage."""
    fields = {}
    names = defaultdict(set)
    uses = defaultdict(list)
    for kind, name, _, *values in keys:
        fields[kind] = dict(zip(KEY_ROLES, values, strict=True))
        names[tuple(values)].add(name)
        for role, value in fields[kind].items():
            uses[value].append([kind, role])
    result = []
    unresolved = set()
    for kind, name, stable, *values in keys:
        binding = fields[kind]
        # Native titles and other SDK IDs with the identical full triple are
        # evidence for a shared description. Sharing just one key is insufficient.
        candidates = names[tuple(values)] | {CITATION_ALIASES.get(name, name)}
        title = [binding[r] for r in ("upper", "cased")]
        for k in title:
            if native.get(k):
                candidates.add(native[k])
        missing = [r for r, k in binding.items() if not native.get(k) or not effective.get(k)]
        unresolved.update(binding[r] for r in missing)
        changed = [role for role in ("upper", "cased") if role not in missing and
                   normalize(native[binding[role]]) != normalize(effective[binding[role]])]
        desc = binding["description"]
        if len(missing) == 3:
            status = "fields-unresolved"
        elif all(role in missing for role in ("upper", "cased")):
            status = "titles-unresolved"
        elif not changed:
            status = "partial-unchanged" if missing else "unchanged-title"
        elif "description" in missing or desc in title:
            status = "renamed-description-unverified"
        elif counterpart(effective[desc], candidates):
            status = "renamed-cited"
        else:
            status = "renamed-uncited"
        effective_missing = [r for r, k in binding.items() if not effective.get(k)]
        result.append(dict(type=kind, stable=stable, name=name, status=status,
                           effectiveMissing=effective_missing,
                           suppliedDescription="description" in missing and bool(effective.get(desc)),
                           counterpartVerified=counterpart(effective.get(desc, ""), candidates),
                           missing=missing, renamed=changed, descriptionIsTitle=desc in title,
                           fields={role: dict(key=f"{k:08x}", native=native.get(k), effective=effective.get(k))
                                   for role, k in binding.items()}))
    return dict(source="Commandos full", projection=mode, observationSha256=OBSERVATION,
                directObservation=mode == "commandos", rendered=False, releaseQualified=False,
                distinctKeys=len(uses), resolvedDistinct=len(uses)-len(unresolved),
                missingKeys=[f"{k:08x}" for k in sorted(unresolved)],
                aliases={f"{k:08x}": v for k, v in sorted(uses.items()) if len(v) > 1},
                counts=dict(Counter(row["status"] for row in result)), rows=result)


def coverage(native: dict[int, str], effective: dict[int, str], catalog: dict) -> dict:
    names, citations = defaultdict(list), defaultdict(list)
    for key, value in native.items():
        if len(value) < 100:
            names[normalize(value)].append(key)
    for key, value in effective.items():
        for a, b in re.findall(r"\(Replaces ([^)]+)\)|\[Vanilla: ([^\]]+)\]", value):
            citations[normalize(a or b)].append(key)
    rows = []
    for category in ("items", "stratagems", "boosters"):
        for name, identity in catalog[category].items():
            variants = {normalize(name)}
            # Keep both the original name-only result and the reviewed title pins.
            if re.match(r"^[A-Z0-9/-]+ ", name):
                variants.add(normalize(name.split(" ", 1)[1]))
            keys = sorted({key for variant in variants for key in names.get(variant, [])})
            basis = "normalized title" if keys else "unresolved"
            if not keys and name in TITLE_ALIASES:
                aliases = TITLE_ALIASES[name]
                if all(native.get(k) == v for k, v in aliases.items()):
                    keys = sorted(aliases)
                    basis = "reviewed native keys"
                    variants.add(normalize(CITATION_ALIASES.get(name, name)))
            if not keys and category == "stratagems":
                basis = next((label for label, ids in UNRESOLVED.items() if int(identity["id"]) in ids), basis)
            renamed = [key for key in keys if normalize(effective.get(key, "")) != normalize(native[key])]
            refs = sorted({key for variant in variants for key in citations.get(variant, [])})
            status = "unmapped-title" if not keys else "unchanged-title" if not renamed else "renamed-cited" if refs else "renamed-uncited"
            rows.append({"category": category, "name": name, "sdkIdentity": identity, "status": status,
                         "basis": basis, "titles": [{"id": f"{k:08x}", "native": native[k],
                             "effective": effective.get(k)} for k in keys],
                         "nameKeys": [f"{key:08x}" for key in keys],
                         "citationKeys": [f"{key:08x}" for key in refs]})
    return {"statusCounts": dict(Counter(row["status"] for row in rows)), "rows": rows}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clones-archive", type=Path, required=True)
    parser.add_argument("--empire-archive", type=Path, required=True)
    parser.add_argument("--commandos-archive", type=Path)
    parser.add_argument("--native-data", type=Path, required=True)
    parser.add_argument("--catalog", type=Path, required=True)
    parser.add_argument("--curated", type=Path, required=True)
    parser.add_argument("--strict", action="store_true", help="Fail on missing native keys, new placeholders, unknown labels or uncited changes")
    parser.add_argument("--require-complete-fields", action="store_true",
                        help="Also fail for incomplete or ambiguous observed title or description fields")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    bundles_sha = digest(args.native_data / "bundles.nxa")
    if bundles_sha != SUPPORTED_BUNDLES:
        raise ValueError("Native data differs from the supported-build bundles pin")
    catalog = json.loads(args.catalog.read_text(encoding="utf-8"))
    if catalog["build"] != "25480438":
        raise ValueError("SDK catalogue build differs")
    observed = title_keys(catalog)
    module_path = Path(__file__).with_name("hd2-native-archives.py")
    spec = importlib.util.spec_from_file_location("localization_native_assets", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    native_reader = module.NativeSlim(args.native_data)
    source = args.curated.read_text(encoding="utf-8")
    packages = {"clones": args.clones_archive, "empire": args.empire_archive}
    if args.commandos_archive:
        packages["commandos"] = args.commandos_archive
    report = {"build": "25480438", "nativeData": str(args.native_data), "nativeBundlesSha256": bundles_sha,
              "catalogSha256": digest(args.catalog), "curatedSourceSha256": digest(args.curated), "modes": {}}
    failures = []
    for mode, path in packages.items():
        blobs = archive_text(path)
        pack = {key: parse_text(blob) for key, blob in blobs.items()}
        native, pins = {}, []
        for key in blobs:
            _, parts = native_reader.resource("9ba626afa44a3aa3", key, TEXT)
            native[key] = parse_text(parts[0])
            pins.append({"table": f"{key:016x}", "nativeSha256": hashlib.sha256(parts[0]).hexdigest(),
                         "packSha256": hashlib.sha256(blobs[key]).hexdigest(),
                         "nativeCount": len(native[key]), "packCount": len(pack[key])})
        baseline, packed = flatten(native), flatten(pack)
        overrides = curated(source, "clones" if mode == "commandos" else mode)
        effective = packed | overrides
        missing = [{"id": f"{key:08x}", "text": value} for key, value in baseline.items() if key not in packed]
        formats = []
        for key, value in baseline.items():
            before = Counter(re.findall(r"#[A-Z][A-Z0-9_]*", value))
            after = Counter(re.findall(r"#[A-Z][A-Z0-9_]*", effective.get(key, "")))
            if before != after:
                formats.append({"id": f"{key:08x}", "native": value, "effective": effective.get(key),
                                "removed": list((before - after).elements()), "added": list((after - before).elements())})
        report["modes"][mode] = {"archive": str(path), "archiveSha256": digest(path), "tables": pins,
                                  "nativeStringCount": len(baseline), "packStringCount": len(packed),
                                  "curatedCount": len(overrides), "missingNativeKeys": missing,
                                  "placeholderDifferencesForReview": formats,
                                  "citationStringCount": sum(bool(re.search(r"\(Replaces |\[Vanilla:", value)) for value in effective.values()),
                                  "observedFields": observed_fields(baseline, effective, observed, mode),
                                  **coverage(baseline, effective, catalog)}
        if mode in ("clones", "commandos"):
            mg_keys = {0xc43ffcdf: "DC-15LE", 0x64a0a14d: "HEAVY REPEATER", 0x7a3258e4: "Heavy Repeater"}
            for key in (*mg_keys, 0x7b142870, 0x5e7b2f83, 0xbd3ec2f6):
                text = effective.get(key, "")
                report["modes"][mode].setdefault("mg206", {})[f"{key:08x}"] = text
                correct = text == mg_keys[key] if key in mg_keys else "DC-15LE Heavy Repeater" in text
                if not correct:
                    failures.append(f"{mode}: inconsistent MG-206 key {key:08x}")
                if "DC-15A" in text:
                    failures.append(f"{mode}: MG-206 conflicts with DC-15A")
    for mode, data in report["modes"].items():
        if data["missingNativeKeys"] or data["placeholderDifferencesForReview"]:
            failures.append(f"{mode}: missing keys or changed placeholders")
        for row in data["rows"]:
            if row["basis"] == "unresolved" or row["status"] == "renamed-uncited":
                failures.append(f"{mode}: {row['name']}")
        observed_rows = data["observedFields"]["rows"]
        by_type = {r["type"]: r for r in observed_rows}
        for row in data["rows"]:
            if row["category"] == "stratagems":
                bound = by_type[int(row["sdkIdentity"]["id"])]
                row["observedKeys"] = {role: field["key"] for role, field in bound["fields"].items()}
                row["effectiveTitle"] = bound["fields"]["cased"]["effective"]
        data["sdkJoin"] = {
            "entries": len(data["rows"]),
            "observedStratagems": len(observed_rows),
            "namedItemsAndBoosters": sum(r["category"] != "stratagems" and bool(r["nameKeys"])
                                         for r in data["rows"]),
        }
        data["effectiveCoverage"] = {
            "completeDistinctRoles": sum(not r["effectiveMissing"] and not r["descriptionIsTitle"]
                                         for r in observed_rows),
            "suppliedDescriptions": [r["type"] for r in observed_rows if r["suppliedDescription"]],
            "sharedTitleAndDescription": [r["type"] for r in observed_rows if r["descriptionIsTitle"]],
        }
        for row in observed_rows:
            if row["effectiveMissing"]:
                failures.append(f"{mode} type {row['type']}: missing effective fields")
            if row["missing"] and not row["counterpartVerified"]:
                failures.append(f"{mode} type {row['type']}: incorrect supplied counterpart")
            if row["status"] == "renamed-uncited":
                failures.append(f"{mode} type {row['type']}: uncited selected description")
            if args.require_complete_fields and (row["missing"] or row["descriptionIsTitle"]):
                failures.append(f"{mode} type {row['type']}: unresolved or shared-role fields")
        data["basisCounts"] = dict(Counter(r["basis"] for r in data["rows"]))
    report["failures"] = failures
    report["limitations"] = ["The name index is independent of the three observed fields per stratagem.",
                              "Keys observed in Commandos are projected onto Clones and Empire without runtime claims.",
                              "Name-only misses retain their original classification alongside observed stratagem keys.",
                              "Armor, cosmetics, mission prompts and spoken audio are outside the three SDK categories.",
                              "Curated source is audited separately from the previously built runtime DLL; no live acceptance."]
    args.out.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({mode: {key: data[key] for key in ("nativeStringCount", "packStringCount", "curatedCount", "citationStringCount", "statusCounts")}
                      for mode, data in report["modes"].items()}))
    return int((args.strict or args.require_complete_fields) and bool(failures))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
