#!/usr/bin/env python3
"""Compare pinned supported-build TEXT assets and curated source with the SDK catalogue.

This is a name/citation index, not proof of item-to-description UI wiring. It
reports unrecognized catalogue names explicitly and never assumes Steam's latest
data is identical to the isolated supported build.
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
            # Keep the conservative original mapping rule explicit; mixed-case
            # StA designations and internal deployment labels remain unknowns.
            if re.match(r"^[A-Z0-9/-]+ ", name):
                variants.add(normalize(name.split(" ", 1)[1]))
            keys = sorted({key for variant in variants for key in names.get(variant, [])})
            renamed = [key for key in keys if normalize(effective.get(key, "")) != normalize(native[key])]
            refs = sorted({key for variant in variants for key in citations.get(variant, [])})
            status = "unmapped-title" if not keys else "unchanged-title" if not renamed else "renamed-cited" if refs else "renamed-uncited"
            rows.append({"category": category, "name": name, "sdkIdentity": identity, "status": status,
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
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    bundles_sha = digest(args.native_data / "bundles.nxa")
    if bundles_sha != SUPPORTED_BUNDLES:
        raise ValueError("Native data differs from the supported-build bundles pin")
    catalog = json.loads(args.catalog.read_text(encoding="utf-8"))
    if catalog["build"] != "25480438":
        raise ValueError("SDK catalogue build differs")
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
                                  **coverage(baseline, effective, catalog)}
    report["limitations"] = ["Name/citation matching is a catalogue index, not a description foreign-key or UI-wiring audit.",
                              "Unmapped internal and StA catalogue labels are explicit unknowns, not missing-text defects.",
                              "Armor, cosmetics, mission prompts and spoken audio are outside the three SDK categories.",
                              "Curated source is audited separately from the previously built runtime DLL; no live acceptance."]
    args.out.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({mode: {key: data[key] for key in ("nativeStringCount", "packStringCount", "curatedCount", "citationStringCount", "statusCounts")}
                      for mode, data in report["modes"].items()}))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
