"""Refresh only the fleet Lua entry in an existing Clones all-droids patch."""

import argparse
import hashlib
import json
import shutil
import struct
from pathlib import Path

ROW = struct.Struct("<7Q6I")
FLEET = (0x9283799D76D06123, 0xA14E8DFA2CD117E2)
SHIP = (0x1D3164C519D7B0C1, 0xE0A48D0BE9A7453F)


def rows(blob: bytes) -> dict[tuple[int, int], tuple]:
    magic, types, count = struct.unpack_from("<III", blob)
    start = 72 + 32 * types
    if (
        magic != 0xF0000011
        or start + count * ROW.size > len(blob)
        or struct.unpack_from("<Q", blob, 32)[0] != len(blob)
    ):
        raise ValueError("Bad archive bounds")
    result = {}
    for i in range(count):
        offset = start + i * ROW.size
        row = ROW.unpack_from(blob, offset)
        if row[:2] in result or row[2] + row[7] > len(blob):
            raise ValueError("Duplicate or truncated resource")
        result[row[:2]] = (offset, row, blob[row[2] : row[2] + row[7]])
    return result


def rebuild(original: bytes, lua: bytes) -> bytes:
    entries = rows(original)
    offset, fleet, previous = entries[FLEET]
    if SHIP not in entries or not entries[SHIP][1][9]:
        raise ValueError("Missing Acclamator mesh")
    if previous[:8] != struct.pack("<II", len(previous) - 8, 2) or not previous[8:].startswith(
        b"-- HD2-Addon: mods/clonedivers/cis_fleet"
    ):
        raise ValueError("Unexpected fleet source")
    start = fleet[2]
    end = (start + len(previous) + 15) & ~15
    payload = struct.pack("<II", len(lua), 2) + lua
    payload += bytes(-len(payload) % 16)
    out = bytearray(original[:start] + payload + original[end:])
    delta = len(out) - len(original)
    struct.pack_into("<Q", out, 32, len(out))
    struct.pack_into("<I", out, offset + 56, len(lua) + 8)
    for pos, row, _ in entries.values():
        if row[2] >= end:
            struct.pack_into("<Q", out, pos + 16, row[2] + delta)
    after = rows(out)
    if entries.keys() != after.keys() or after[FLEET][2][8:] != lua:
        raise ValueError("Fleet readback failed")
    for key, (_, row, data) in entries.items():
        _, new, actual = after[key]
        if key != FLEET and (row[3:] != new[3:] or data != actual):
            raise ValueError(f"Unexpected edit to {key}")
    return bytes(out)


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    lua = Path(__file__).with_name("src").joinpath("cis_fleet.lua").read_bytes()
    original = args.archive.read_bytes()
    built = rebuild(original, lua)
    args.out.mkdir(parents=True, exist_ok=False)
    hashes = {}
    for suffix in ("", ".stream", ".gpu_resources"):
        source = args.archive.with_name(args.archive.name + suffix)
        target = args.out / ("9ba626afa44a3aa3.patch_35" + suffix)
        if suffix:
            shutil.copyfile(source, target)
            if digest(target) != digest(source):
                raise ValueError("Companion mismatch")
        else:
            target.write_bytes(built)
            if target.read_bytes() != built:
                raise ValueError("Archive mismatch")
        hashes[target.name] = digest(target)
    report = {
        "input": str(args.archive),
        "inputSha256": digest(args.archive),
        "luaSha256": hashlib.sha256(lua).hexdigest(),
        "unchangedResources": len(rows(original)) - 1,
        "files": hashes,
    }
    (args.out / "repackage.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report))


if __name__ == "__main__":
    main()
