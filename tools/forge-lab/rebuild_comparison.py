"""Rebuild private Clones comparison packs from local r31 MAINs.

The only edits retire two reviewed directory entries. Offsets and payloads
stay fixed. Every input and every result must match an independent fixture.
No game files, installation, network, default catalog or release path needed.
"""

from __future__ import annotations

import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import struct
from typing import Any

SOURCE = "b32f4ae0087d6121d6cb983c25681638148568271f9ac4146050e384842d8c80"
PREFIX = "9ba626afa44a3aa3.patch_"
KEYS = {
    13: (0x7CAE1BE9DBD3A56D, 0xE0A48D0BE9A7453F),  # Medic backpack UNIT
    21: (0x8C954FAFE2E27435, 0x504B55235D21440E),  # Departure warning stream
}
# Independent one-change comparisons, followed by their union.
SLOTS = {36: (21,), 38: (13,), 40: (13, 21)}
EXPECTED = {
    36: "0f1ee0543675f0051b0c154564d4412a129342083709b3d4bb60f61f402ce667",
    38: "3a4a8ab58043eaa4b58e254424cdc39732c5157f3c9ce3c901b86139f69a5f6f",
    40: "8762faee0bc85b50e819db4695a2f62183553604898226f6ef0f7c0621183b66",
}
TIERS = ("full", "lighter", "reduced1024", "reduced512", "potato256")
REVIEWED = {
    (21, "full"): (
        "c9315e04596d9a8d8ea47e6be0cb20b8b36c798f33fc2659756fbab9ed15b661",
        "60d9bc7fd7fea827ca80aa2241d2820338d36b83d7c996f71710393079dd3af3",
    ),
    (21, "lighter"): (
        "3486955eb4a875536fc343cf1acdd3534488dd738b45a3a5be94365cc6a1d51e",
        "7ed6c53386e2f8f4ba6b38aa7ffa9fce2502adeeba8823e113724482d725bf41",
    ),
    (21, "reduced1024"): (
        "5d825f339d59ecbff335e39e9b714c42759c2346fc07229f1b688bd236b71385",
        "3d07b1a396b0f3a5bf5724811c90916194c22cacd0f239a52293508edae7d471",
    ),
    (21, "reduced512"): (
        "e003aaaed7b31c27aed07465f95377bc6b890ad02d4b29958ce9dc75d15185db",
        "f1c61102f483fe68b05c384ddd1edd42775379a252a04734916d387fb02d4b0d",
    ),
    (21, "potato256"): (
        "40a307261516b402b09a81b2405376a1435001ed65acd9e525fc42b1666ae672",
        "37c8709f525ba1eab3b81570900373fd675f21eed60e3c4420c792f08ada27eb",
    ),
    (13, "full"): (
        "64109c831ca34eb9f10c3f0be1600d0a6a1353ee8346891fc92bcdf2d3401503",
        "cd0cf6a3752edc22f1dacf4bf77e03274dc0817cf0246b6000af75cfd0df2e49",
    ),
    (13, "lighter"): (
        "47ed654e4925b184cf68be96f1ed6d3a4c8f292e6b627930ac0df523ba67b3eb",
        "edfacfe952753a206a504500b15b0d9c063b67960d833d7bd953762777fb2f10",
    ),
    (13, "reduced1024"): (
        "ed484c2dd8ac13175cd16bbae97dd06c13326b89acf31f0153ac718a7b6c889a",
        "c5e076448ca5e5db46c6f090d6c75839c11ed6fefc11e60490edd9e6bc479712",
    ),
    (13, "reduced512"): (
        "91ee19b740eaea7f62933a3fd13db63e9fdc61eb7ff12e26ddaf9d1d915aa243",
        "cf15554cdeb81d783beaedd547e4353ea192c2fd2934acf918bde5bdba4a17c6",
    ),
    (13, "potato256"): (
        "fcb23010491583875b8472d776dc2f97aae62c83edbc7f12c4ddc631cb4135b5",
        "456955f1430e19306740bcf65ad487b077e2f5a00d3c96e3f7d15fc79b73ce69",
    ),
}
ROW = struct.Struct("<7Q6I")


def check(ok: object, reason: str) -> None:
    if not ok:
        raise ValueError(reason)


def sha(data: bytes | bytearray) -> str:
    return hashlib.sha256(data).hexdigest()


def encode(doc: dict[str, Any]) -> bytes:
    return (json.dumps(doc, indent=2) + "\n").encode("utf-8")


def retire(data: bytes, slot: int) -> bytes:
    """Remove one reviewed entry and retain the exact position of all payloads."""
    check(slot in KEYS and len(data) >= 72, "unknown or incomplete MAIN")
    magic, count, size = struct.unpack_from("<III", data)
    start = 72 + 32 * count
    end = start + ROW.size * size
    check(magic == 0xF0000011 and count and size > 1 and end <= len(data), "directory header")
    resource, kind = KEYS[slot]
    positions = [p for p in range(72, start, 32) if struct.unpack_from("<Q", data, p + 8)[0] == kind]
    check(len(positions) == 1, "ambiguous resource type")
    pos = positions[0] + 16
    (members,) = struct.unpack_from("<I", data, pos)
    rows = list(ROW.iter_unpack(data[start:end]))
    check(members > 1 and members == sum(row[1] == kind for row in rows), "wrong type count")
    check(len({row[:2] for row in rows}) == size, "duplicate resource")
    check(all(row[-1] == i for i, row in enumerate(rows)), "ordinal gap")
    check(all(not row[7] or (end <= row[2] and row[2] + row[7] <= len(data)) for row in rows), "MAIN span")
    kept = [row for row in rows if row[:2] != (resource, kind)]
    check(len(kept) == size - 1, "exactly one reviewed resource is required")
    out = bytearray(data)
    struct.pack_into("<I", out, 8, size - 1)
    struct.pack_into("<I", out, pos, members - 1)
    for i, row in enumerate(kept):
        ROW.pack_into(out, start + i * ROW.size, *row[:-1], i)
    out[end - ROW.size : end] = bytes(ROW.size)
    check(len(out) == len(data) and out[end:] == data[end:], "payload drift")
    return bytes(out)


def read_blob(roots: list[Path], key: str, size: int) -> bytes:
    for directory in roots:
        target = directory / key
        if not target.exists():
            continue
        check(
            target.is_file() and target.resolve(strict=True) == target and target.stat().st_size == size,
            "expected local MAIN " + key,
        )
        data = target.read_bytes()
        check(sha(data) == key, "wrong MAIN " + key)
        return data
    raise FileNotFoundError("supply r31 MAIN " + key)


def annotate(pack: dict[str, Any], revision: int) -> None:
    version = f"2026.12.12-r{revision}"
    pack["version"] = version
    if 21 in SLOTS[revision]:
        pack["notes"] += (
            f" {version} restores the native twenty-second departure warning in Clones and Commandos."
        )
    if 13 in SLOTS[revision]:
        pack["notes"] += " Uses the installed game model for the medic backpack to address long frame stalls."
    pack["statusNotes"] = {
        36: "Private offline candidate. Extraction warning playback pending.",
        38: "Private performance comparison. Field verification pending.",
        40: "Private comparison only. Verify departure audio, medic appearance and frame pacing in game.",
    }[revision]


def save(path: Path, data: bytes) -> str:
    with path.open("xb") as fp:
        fp.write(data)
    digest = sha(data)
    check(sha(path.read_bytes()) == digest, "written file changed")
    return digest


def build(catalog: Path, roots: list[Path], destination: Path, revision: int) -> dict[str, Any]:
    check(revision in SLOTS and revision in EXPECTED, "unknown comparison")
    check(not destination.exists() and not destination.is_symlink(), "new directory required")
    roots = [p.resolve(strict=True) for p in roots]
    raw = catalog.read_bytes()
    check(sha(raw) == SOURCE, "only the exact reviewed Clones r31 catalog is supported")
    before = json.loads(raw)
    document = deepcopy(before)
    pack = document["pack"]
    annotate(pack, revision)
    names = {PREFIX + str(i): i for i in SLOTS[revision]}
    required = {(i, t) for i in SLOTS[revision] for t in TIERS}
    blobs: dict[str, bytes] = {}
    changes: list[dict[str, Any]] = []
    for row in pack["files"]:
        if row["name"] not in names:
            continue
        slot = names[row["name"]]
        (tier,) = row["textureProfiles"]
        check((slot, tier) in required, "duplicate or unreviewed tier")
        required.remove((slot, tier))
        key, after = REVIEWED[slot, tier]
        check(row["sha256"] == key and after not in blobs, "input plan changed")
        data = read_blob(roots, key, row["size"])
        out = retire(data, slot)
        check(sha(out) == after and len(data) == len(out), "unexpected MAIN result")
        blobs[after] = out
        changes.append(dict(tier=tier, name=row["name"], previous=key, sha256=after, size=len(data)))
        url = f"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{pack['version']}-files/{after}"
        row.update(sha256=after, url=url)
    check(not required, "incomplete comparison")
    encoded = encode(document)
    check(sha(encoded) == EXPECTED[revision], "independent manifest disagrees")
    destination.mkdir()
    folder = destination / "blobs"
    folder.mkdir()
    for key, content in blobs.items():
        check(save(folder / key, content) == key, "unexpected filename")
    digest = save(destination / f"hellforge-clones-r{revision}.json", encoded)
    record = dict(
        source=SOURCE,
        catalog=digest,
        changes=changes,
        privateOnly=True,
        companionDeltas=0,
        introducedAssetBytes=0,
        introducedAudioBytes=0,
        runtimeAccepted=False,
        qualified=False,
    )
    save(destination / "recipe.json", encode(record))
    return record


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path, required=True)
    parser.add_argument(
        "--blob-root",
        type=Path,
        required=True,
        action="append",
        help="Local r31 SHA-256 named MAINs. May be repeated.",
    )
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--revision", type=int, choices=sorted(SLOTS), required=True)
    args = parser.parse_args()
    record = build(args.catalog, args.blob_root, args.out, args.revision)
    print(record["catalog"], len(record["changes"]), "private only")


if __name__ == "__main__":
    main()
