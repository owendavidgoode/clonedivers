"""Build an Empire-only private E-Web particle without overwriting the shared ship palette."""
from __future__ import annotations

import argparse
import hashlib
import importlib
import json
from pathlib import Path
import struct
import sys

import empire_port as archive

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
V = importlib.import_module("verify-wwise-audibility")
N = importlib.import_module("hd2-native-archives")
BUNDLE = "9ba626afa44a3aa3"
PACK = 0x68E80476C1C602F5, 0xAD9C6D9ED1E5E77A
PARTICLES = 0xA8193123526FAD64
GREEN = 0x0534FF3653CC0CEE, PARTICLES
RED = V.murmur64("content/clonedivers/empire/eweb/red_bolt"), PARTICLES
UNIT = 0x0E977C49DB7604F9, 0xE0A48D0BE9A7453F
MATERIAL = 0xEAC0B497876ADEDF
MATS = (0xDB66F264F91DA01F, MATERIAL), (0x1E07DC31D7A517C5, MATERIAL)
PINS = {
    GREEN: "f0e602df9b25cf35f80c7dd3c07739d572f3bcc2f99d14aaf39a391f984be8f6",
    UNIT: "cb6b995dcbeed6fecc3e985d173dc56fb654f421537b74b30f5aa3df0a9e2e16",
    MATS[0]: "71e5a8a213efee63aca5d3c620a2b9d9062d84f3d825b63ae67f22b0d6a56678",
    MATS[1]: "5c1c94813299b441f2933bb73a9346f5dc2b7918ce2b35cce34b74270bf81c2b",
}
LOADOUT = "06a56b4093694d7d1e397e2da6d6cfb5576f63bd6becb848cfae8c38fcbe13f8"


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def recolor(blob):
    require(digest(blob) == PINS[GREEN], "Unqualified green particle")
    red = bytearray(blob)
    for start, material in zip((1688, 3552), MATS, strict=True):
        require(struct.unpack_from("<Q", blob, start-808)[0] == material[0], "Unexpected material")
        for offset in range(start, start+120, 12):
            r, g, b = struct.unpack_from("<3f", blob, offset)
            require(r < g == 255 and b < g, "Unexpected color graph")
            struct.pack_into("<3f", red, offset, 255, 3.825, 2.04)
    return bytes(red)


def append_loadout(blob):
    require(digest(blob) == LOADOUT, "Unexpected loadout or override")
    version, _, count, _ = struct.unpack_from("<4I", blob)
    entries = list(struct.iter_unpack("<QQ", blob[16:]))
    require(version == 1 and len(entries) == count and GREEN[::-1] in entries
            and UNIT[::-1] in entries and RED[::-1] not in entries, "Wrong E-Web package")
    result = bytearray(blob)
    struct.pack_into("<I", result, 8, count+1)
    return bytes(result)+struct.pack("<QQ", *RED[::-1])


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--catalog", type=Path, required=True)
    ap.add_argument("--blob-root", type=Path, action="append", required=True)
    ap.add_argument("--native-data", type=Path, required=True)
    ap.add_argument("--native-index", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    pack = json.loads(args.catalog.read_bytes())["pack"]
    mains = {f["sha256"]: f["size"] for f in pack["files"] if f["name"].split("_")[-1].isdigit()}
    paths = V.resolve_blob_index(mains, args.blob_root)
    tables = {}
    for sha in mains:
        with paths[sha].open("rb") as fp:
            require(hashlib.file_digest(fp, "sha256").hexdigest() == sha, "Changed catalog input")
        rows = V.parse_directory(paths[sha])
        require(not any(r[:2] == PACK or r[0] == RED[0] for r in rows), "Package or private resource already staged")
        tables[sha] = [r for r in rows if r[:2] in PINS]
    index = json.loads(args.native_index.read_bytes())
    require(not any(k.startswith(f"{RED[0]:016x}.") for k in index), "Existing native ID")
    require(index[f"{PACK[0]:016x}.{PACK[1]:016x}"][0]["archive"] == BUNDLE, "Native package source")
    package = N.NativeSlim(args.native_data).resource(BUNDLE, *PACK)[1][0]
    updated = append_loadout(package)
    matrix = {}
    resources = {}
    for tier, mode, opts in V.enumerate_180_selectors(True):
        selected = V.selection_entries(pack, tier, mode, opts)
        files = sorted((f for f in selected if f["name"].split("_")[-1].isdigit()),
                       key=lambda f: int(f["name"].split("_")[-1]))
        require(files and all(int(f["name"].split("_")[-1]) < 1050 for f in files), "Unexpected slot")
        winners = {r[:2]: (f, r) for f in files for r in tables[f["sha256"]]}
        require(set(winners) == set(PINS), "Missing E-Web assets")
        for key, (f, r) in winners.items():
            with paths[f["sha256"]].open("rb") as fp:
                fp.seek(r[2])
                block = fp.read(r[7])
            require(digest(block) == PINS[key], f"Changed winner {key!r}")
            resources[key] = block
        matrix[f"{tier}/{mode}/{','.join(sorted(opts))}"] = {f"{k[0]:016x}": f["name"] for k, (f, _) in winners.items()}
    require(len(matrix) == 180, "Missing tier or selector")
    payloads = {RED: recolor(resources[GREEN]), PACK: updated}
    with paths[winners[GREEN][0]["sha256"]].open("rb") as fp:
        header = fp.read(72)
    dest = args.out / "patch"
    dest.mkdir(parents=True, exist_ok=False)
    patch = dest / (BUNDLE+".patch_1050")
    archive.write_archive(patch, header, {k: archive.Generated((v, b"", b"")) for k, v in payloads.items()})
    raw = patch.read_bytes()
    rows = V.parse_directory(patch)
    require(len(rows) == 2 and {r[:2]: raw[r[2]:r[2]+r[7]] for r in rows} == payloads, "Archive verification")
    report = dict(catalogSha256=digest(args.catalog.read_bytes()), originalLoadout=LOADOUT,
                  resources={f"{k[0]:016x}.{k[1]:016x}": digest(b) for k, b in payloads.items()},
                  selectors=matrix, runtimeVerified=False,
                  files=[dict(name=p.name, sha256=digest(p.read_bytes()), size=p.stat().st_size, modes=["empire"])
                         for p in sorted(dest.iterdir())])
    (args.out/"receipt.json").write_text(json.dumps(report, indent=2), encoding="utf8")
    print(report["resources"], report["files"])


if __name__ == "__main__":
    main()
