#!/usr/bin/env python3
"""Audit an FRV audio candidate without rebuilding or launching the game.

Compare every native bank chunk and media item, allowing only the declared
propulsion replacements and their codec/size fields. Report nearby source-data
branches for follow-up classification; these are not claims about audible sound.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
import xml.etree.ElementTree as ET

NATIVE_SHA = "08c06c943f52aa1c956027ebaab22ed0c5fc3602a201426a2622ed5c4b495954"
PROPULSION = {40899660, 69661906, 173207359, 263624954, 377817490, 447860390,
              547043200, 594529375, 692967122, 863724401, 962564955, 1040024704}


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def chunks(data: bytes, offset: int) -> dict[bytes, bytes]:
    result = {}
    while offset < len(data):
        if len(data) - offset < 8:
            raise ValueError("Truncated chunk header")
        tag, size = struct.unpack_from("<4sI", data, offset)
        end = offset + 8 + size
        if tag in result or end > len(data):
            raise ValueError("Duplicate or truncated bank chunk")
        result[tag] = data[offset + 8:end]
        offset = end
    return result


def media(parts: dict[bytes, bytes]) -> dict[int, bytes]:
    result = {}
    for identity, start, size in struct.iter_unpack("<III", parts[b"DIDX"]):
        if identity in result or start + size > len(parts[b"DATA"]):
            raise ValueError("Invalid media index")
        result[identity] = parts[b"DATA"][start:start + size]
    return result


def validate(native: bytes, candidate: bytes, *, v25: bool = False) -> dict:
    if len(candidate) < 24 or candidate[16:20] != b"BKHD":
        raise ValueError("Missing game bank wrapper")
    if struct.unpack_from("<I", candidate, 4)[0] != len(candidate) - 16:
        raise ValueError("Invalid game bank length")
    pins = {"ae848130b9238e6013a5b37e7e2c6013b3666bfc468cdec28113f39725b1061b",
            "f842efa0b32af8c17c00cbd1bf6e932583d233a87e6f756ce8116992a77e9cfa"} if v25 else {NATIVE_SHA}
    expected = PROPULSION | {944246381, 502508924, 614745747, 489003809} if v25 else PROPULSION
    if sha(native) not in pins:
        raise ValueError("Native bank pin mismatch")
    if native[:4] != candidate[:4] or native[8:16] != candidate[8:16]:
        raise ValueError("Changed game bank wrapper identity")
    old, new = chunks(native, 16), chunks(candidate, 16)
    if list(old) != list(new):
        raise ValueError("Changed bank chunk inventory/order")
    for tag in old:
        if tag not in (b"DIDX", b"DATA", b"HIRC") and old[tag] != new[tag]:
            raise ValueError(f"Changed unrelated bank chunk {tag!r}")
    before, after = media(old), media(new)
    if before.keys() != after.keys():
        raise ValueError("Changed media inventory")
    changed = {key for key in before if before[key] != after[key]}
    if changed != expected:
        raise ValueError("Changed media differs from exact propulsion set")
    hierarchy = bytearray(old[b"HIRC"])
    at, edited = 4, set()
    for _ in range(struct.unpack_from("<I", hierarchy)[0]):
        kind, size = struct.unpack_from("<BI", hierarchy, at)
        if size < 4 or at + 5 + size > len(hierarchy):
            raise ValueError("Invalid hierarchy object")
        if kind == 2:
            codec, stream, source = struct.unpack_from("<IBI", hierarchy, at + 9)
            if source in expected:
                if (codec, stream) != (0x40001, 0):
                    raise ValueError("Expected embedded Vorbis source")
                struct.pack_into("<I", hierarchy, at + 9, 0x10001)
                struct.pack_into("<I", hierarchy, at + 22, len(after[source]))
                edited.add(source)
        at += 5 + size
    if at != len(hierarchy) or edited != expected or hierarchy != new[b"HIRC"]:
        raise ValueError("Unexpected hierarchy/routing/property change")
    return {"nativeSha256": sha(native), "candidateSha256": sha(candidate),
            "changedMedia": sorted(changed), "preservedMediaCount": len(before) - len(changed),
            "nativeRoutingPreserved": True, "runtimeAccepted": False}


def related_sources(xml_path: Path) -> list[dict]:
    tree = ET.parse(xml_path)
    objects = {}
    for node in tree.iter("object"):
        identity = node.find("./field[@name='ulID']")
        if identity is not None:
            objects[int(identity.attrib["value"])] = node

    def values(node: ET.Element, name: str) -> list[int]:
        return [int(f.attrib["value"]) for f in node.findall(f".//field[@name='{name}']")]

    parents = set()
    for node in objects.values():
        if set(values(node, "sourceID")) & PROPULSION:
            parents.update(values(node, "DirectParentID"))
    result = []
    for parent in sorted(parents):
        rows = []
        for identity, node in objects.items():
            if values(node, "DirectParentID") != [parent]:
                continue
            rows.append({"object": identity, "kind": node.attrib["name"],
                         "media": values(node, "sourceID")})
        result.append({"parent": parent, "children": rows})
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native-bank", type=Path, required=True)
    parser.add_argument("--candidate-bank", type=Path, required=True)
    parser.add_argument("--native-xml", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    report = validate(args.native_bank.read_bytes(), args.candidate_bank.read_bytes())
    report["directSiblingSources"] = related_sources(args.native_xml)
    report["nativeXmlSha256"] = sha(args.native_xml.read_bytes())
    report["limitations"] = ["Source graph siblings have no verified audible classification.",
                              "Preserved media is not proof of live horn, impact or transition playback.",
                              "No runtime playback or subjective sound-quality acceptance."]
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({key: report[key] for key in ("candidateSha256", "preservedMediaCount", "runtimeAccepted")}))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
