"""Restore the shipped Coastlake video/audio into both current Clone intro bundles.

Reads immutable blobs and writes a candidate only. Other cutscene bank events,
all unrelated resources, and all option/mode gates must remain unchanged.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import sys

TOOLS = Path(__file__).resolve().parent


def module(name: str, file: str):
    spec = importlib.util.spec_from_file_location(name, TOOLS / file)
    loaded = importlib.util.module_from_spec(spec)
    sys.modules[name] = loaded
    spec.loader.exec_module(loaded)
    return loaded


V = module("venator_archive", "build-player-visuals.py")
A = module("venator_audio", "build-rc-intro-audio.py")
I = module("venator_movie", "build-rc-intro.py")
PINS = {
    "video": ("1cb8365095537fcb24ab1e5beed67798b5c0192ef3adf33ea8c4728dab0fcc57", 256),
    "movie": ("65cd124966de151c931229a173eff785420c62ee68f00cc96f36561f2b908148", 75998480),
    "audio": ("e42de2cbd3e5899ebf1f930f9912d37ded581204c897cf8139bbb679e1f069ba", 17312),
    "sound": ("00789904829540e7039af011c627f3a84ee4034f890f2a7b08386950acc867d8", 14592064),
}


def pinned(roots: list[Path], digest: str, size: int) -> bytes:
    if size == 0:
        data = b""
    else:
        path = next((root / digest for root in roots if (root / digest).is_file()), None)
        if path is None:
            raise FileNotFoundError(digest)
        data = path.read_bytes()
    if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Source hash or size changed: {digest}")
    return data


def restore(bundle: dict, recovered: dict) -> dict:
    result = copy.deepcopy(bundle)
    movie = I.INTRO, I.BINK
    sound = A.STREAM_ID, A.STREAM_TYPE
    bank = A.BANK_ID, A.BANK_TYPE
    for key in (movie, sound):
        if key not in result:
            raise ValueError(f"Missing current intro resource {key}")
        result[key].payloads = recovered[key].payloads
    original = result[bank].payloads[0]
    # Commando mode can already use PCM. Normalize only the same reviewed
    # intro source so the existing parser verifies both source layouts.
    bank_body = bytearray(original[16:])
    position = 0
    while position + 8 <= len(bank_body):
        tag, length = struct.unpack_from('<4sI', bank_body, position)
        end = position + 8 + length
        if end > len(bank_body):
            raise ValueError('Truncated current sound bank')
        if tag == b'HIRC':
            offset = position + 12
            for _ in range(struct.unpack_from('<I', bank_body, position + 8)[0]):
                kind, size, identity = struct.unpack_from('<BII', bank_body, offset)
                if kind == 2 and identity == A.SOUND_ID:
                    codec, stream_type, source = struct.unpack_from('<IBI', bank_body, offset + 9)
                    if (codec, stream_type, source) == (0x10001, 2, A.SOURCE_ID):
                        struct.pack_into('<I', bank_body, offset + 9, 0x40001)
                offset += 5 + size
        position = end
    patched = original[:16] + A.change_intro_codec(bytes(bank_body))
    result[bank].payloads = (patched, *result[bank].payloads[1:])
    for key, resource in result.items():
        resource.row[7:10] = list(map(len, resource.payloads))
        if key not in (movie, sound, bank) and resource.payloads != bundle[key].payloads:
            raise ValueError("Unrelated intro-bundle resource changed")
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--blobs", type=Path, action="append", required=True)
    parser.add_argument("--recovered", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.out.exists():
        raise ValueError("Use a fresh candidate directory")
    inputs = {key: pinned([args.recovered], *pin) for key, pin in PINS.items()}
    recovered = V.read_bundle((inputs["video"], inputs["movie"], b""), "shipped-r12-video")
    recovered.update(V.read_bundle((inputs["audio"], inputs["sound"], b""), "shipped-r12-audio"))
    movie_info = I.bink_info(recovered[I.INTRO, I.BINK].payloads[1])
    manifest = json.loads(args.manifest.read_text(encoding="utf-8-sig"))
    files = manifest["pack"]["files"]
    args.out.mkdir(parents=True)
    (args.out / "blobs").mkdir()
    receipts = []
    for mode in ("clonedivers", "commandos"):
        selected = [next(f for f in files if f["name"] == "9ba626afa44a3aa3.patch_32" + suffix and mode in f.get("modes", []))
                    for suffix in ("", ".stream", ".gpu_resources")]
        data = tuple(pinned(args.blobs, f["sha256"], f["size"]) for f in selected)
        original = V.read_bundle(data, mode)
        updated = restore(original, recovered)
        folder = args.out / mode
        folder.mkdir()
        written = V.write_bundle(folder / "9ba626afa44a3aa3.patch_32", data[0][:72], updated)
        by_name = {f["name"]: f for f in written}
        roundtrip = V.read_bundle(tuple((folder / f["name"]).read_bytes() for f in selected), "roundtrip")
        if roundtrip.keys() != updated.keys() or any(roundtrip[k].payloads != updated[k].payloads for k in updated):
            raise ValueError("Archive roundtrip changed resource payloads")
        for entry in selected:
            new = by_name[entry["name"]]
            blob = (folder / entry["name"]).read_bytes()
            (args.out / "blobs" / new["sha256"]).write_bytes(blob)
            entry.update(size=new["size"], sha256=new["sha256"],
                         url=f"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{manifest['pack']['version']}-files/{new['sha256']}" if blob else "")
        receipts.append({"mode": mode, "resources": len(updated), "changedResources": 3, "files": written})
    manifest["pack"]["totalSize"] = sum(f["size"] for f in files)
    (args.out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    report = {"source": "https://www.youtube.com/watch?v=hkVDSAyDkhE", "release": "pack-2026.09.24-r12-files",
              "movie": movie_info, "variants": receipts, "liveVerified": False}
    (args.out / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
