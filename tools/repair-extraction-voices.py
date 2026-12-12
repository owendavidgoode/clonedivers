"""Build a private Clones r31 candidate by removing three 5 ms extraction voice overrides.

Only the MAIN resource directories change. The game supplies its own supported native lines.
Use a fresh private output root. No installation, upload or catalog activation is performed.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib
import json
from pathlib import Path
import struct

V = importlib.import_module("verify-wwise-audibility")
PRE = importlib.import_module("slim-archive-preflight")
SOURCE = "49b84377f8bc040b0fe4888bb787a62a1666331ae01bb943cfd3a349384db479"
CLICK = "da9dce31601a755f66ea8b73bb185cecbccdae288238f8d855ab55e4f9b70fff"
TARGETS = {
    7: (940432235, 0xD7F3656FAB013E27, "f3c19fec293058324710304d17b6adc89e5bd3b9de0a651b49a244769ba12340"),
    15: (704616667, 0xD994832667085E8F, "f957208b7d5de39b49ee349f5b80bce86d32e35cd8628f53dcbe0f014b7933ac"),
    28: (364682190, 0x3A56B668257659FC, "63cb23e4f459a502ea8208dc6bae2037dd4a6c5ff10eeaeee934b52013b22297"),
}
TIERS = {"full", "lighter", "reduced1024", "reduced512", "potato256"}
VERSION = "2026.12.12-r31"
BASE_URL = "https://github.com/owendavidgoode/clonedivers/releases/download/pack-" + VERSION + "-files/"


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def save(path, obj):
    path.write_text(json.dumps(obj, indent=2) + "\n", encoding="utf-8", newline="\n")


def sha(raw):
    return hashlib.sha256(raw).hexdigest()


def remove_override(main, stream, sid, stock):
    """Keep every original extent in place. Only remove one directory row and renumber dense ordinals."""
    require(PRE.inspect_directory(main, len(main))["passed"], "Bad source archive")
    _, types, count = struct.unpack_from("<III", main)
    begin = 72 + types * 32
    end = begin + count * 80
    rows = list(PRE.ROW.iter_unpack(main[begin:end]))
    matches = [r for r in rows if r[:2] == (sid, V.STREAM)]
    require(len(matches) == 1 and all(r[-1] == i for i, r in enumerate(rows)), "Unexpected resource layout")
    removed = matches[0]
    require(removed[7:10] == (12, 822, 0), "Unexpected placeholder dimensions")
    with stream.open("rb") as file:
        file.seek(removed[3])
        raw = file.read(removed[8])
    require(sha(raw) == CLICK and V.voice_placeholder(raw, 115, stock), "Unrecognized voice placeholder")
    updated = bytearray(main)
    struct.pack_into("<I", updated, 8, count - 1)
    descriptors = [pos for pos in range(72, begin, 32) if struct.unpack_from("<Q", main, pos+8)[0] == V.STREAM]
    require(len(descriptors) == 1, "Ambiguous Wwise stream table")
    address = descriptors[0] + 16
    num = struct.unpack_from("<I", main, address)[0]
    require(num > 1, "Missing stream siblings")
    struct.pack_into("<I", updated, address, num - 1)
    rows.remove(removed)
    for i, row in enumerate(rows):
        PRE.ROW.pack_into(updated, begin + i * 80, *row[:-1], i)
    updated[end-80:end] = bytes(80)
    require(updated[end:] == main[end:] and len(updated) == len(main), "Non-directory byte changed")
    require(PRE.inspect_directory(updated, len(updated))["passed"], "Bad updated directory")
    return updated


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("catalog", "native-data", "native-index", "out"):
        parser.add_argument("--"+flag, type=Path, required=True)
    parser.add_argument("--blob-root", type=Path, action="append", required=True)
    args = parser.parse_args()
    raw = args.catalog.read_bytes()
    require(sha(raw) == SOURCE, "Expected exact supported r30 Clones catalog")
    doc = json.loads(raw)
    pack = doc["pack"]
    files = pack["files"]
    names = {f"9ba626afa44a3aa3.patch_{slot}": slot for slot in TARGETS}
    needed = {f["sha256"]: f["size"] for f in files if f["name"].removesuffix(".stream") in names}
    blobs = V.resolve_blob_index(needed, args.blob_root)
    for digest, size in needed.items():
        with blobs[digest].open("rb") as fp:
            require(hashlib.file_digest(fp, "sha256").hexdigest() == digest and blobs[digest].stat().st_size == size,
                    "Changed r30 input")
    native = V.NativeAudioBaseline(args.native_data, args.native_index)
    stock = {}
    for media, sid, digest in TARGETS.values():
        line = native.resource(sid, V.STREAM, 1)
        require(V.murmur64(f"content/audio/us/{media}") == sid and sha(line) == digest, "Wrong native voice")
        stock[sid] = line

    args.out.mkdir(parents=True, exist_ok=False)
    dest = args.out/"blobs"
    dest.mkdir()
    changed = []
    for name, slot in names.items():
        media, sid, digest = TARGETS[slot]
        entries = [e for e in files if e["name"] == name]
        require(len(entries) == len(TIERS) and {e["textureProfiles"][0] for e in entries} == TIERS,
                "Missing profile")
        for entry in entries:
            streams = {e["sha256"] for e in files if e["name"] == name+".stream"
                       and e.get("textureProfiles") in (None, entry["textureProfiles"])}
            require(len(streams) == 1, "Expected one stream companion per tier")
            stream = blobs[streams.pop()]
            original = entry["sha256"]
            data = remove_override(blobs[original].read_bytes(), stream, sid, stock[sid])
            new = sha(data)
            with (dest/new).open("xb") as file:
                file.write(data)
            entry.update(sha256=new, url=BASE_URL+new)
            changed.append(dict(name=name, tier=entry["textureProfiles"][0], previous=original,
                                sha256=new, size=len(data), media=media, stream=f"{sid:016x}", nativeSha256=digest))
    pack["version"] = VERSION
    pack["notes"] += " " + VERSION + " restores three missing extraction-abort calls using the game's original pilot recordings in Clones and Commandos."
    pack["statusNotes"] = "Local offline candidate. Extraction pilot playback pending."
    catalog = args.out/"hellforge-clones-r31.json"
    save(catalog, doc)
    receipt = dict(source=SOURCE, catalog=sha(catalog.read_bytes()), changes=changed,
                   bytes=sum(c["size"] for c in changed), newAudioBytes=0, runtimeAccepted=False)
    save(args.out/"directory-repairs.json", receipt)
    print(catalog, receipt["catalog"], len(changed), receipt["bytes"])


if __name__ == "__main__":
    main()
