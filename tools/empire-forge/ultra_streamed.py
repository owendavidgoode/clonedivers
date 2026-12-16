#!/usr/bin/env python3
"""Stream sealed Empire textures above a target resident floor and independently verify both lanes."""
import argparse
from pathlib import Path
import struct
from collections import Counter

import empire_port as P
import visuals_v25 as V
from prepare_lighter import texture_streamed as _texture_streamed_512

SEAL = "91857106c7ef06db00bff400bf6723056bc96b9799ad4079ab837db47002ec0c"
OUT = V.STAGE / "ultra_streamed"
SUPPORTED_FLOORS = (512, 128, 64)


def stream(parts: tuple, floor_px: int = 512) -> tuple:
    V.require(floor_px in SUPPORTED_FLOORS, ("unsupported floor", floor_px))
    raw, old, gpu = parts
    w, h, n, fmt, layers = V.dimensions(raw)
    V.require(not old, "source texture must be resident")
    if max(w, h) <= floor_px:
        return parts
    V.require(layers == 1 and fmt in (28, 71, 77, 80, 83, 98), "unsupported surface")
    levels = V.levels(raw)
    floor = next(i for i, (x, y, _) in enumerate(levels) if max(x, y) <= floor_px)
    head = bytearray(raw)
    head[4:192] = bytes(188)
    struct.pack_into("<II", head, 4, 1 if V.u(raw, 0) else 2, floor)
    offset = 0
    for i, (x, y, size) in enumerate(levels):
        struct.pack_into("<IHHI", head, 16+12*i, len(gpu)-offset, x, y,
                         offset+size if i+1 < n else 0)
        offset += size
    V.require(offset == len(gpu), "invalid mip chain")
    if fmt != 28:
        struct.pack_into("<I", head, 200, V.u(raw, 200) & ~0x80000)
        struct.pack_into("<I", head, 212, 0)
    return bytes(head), gpu, gpu[-sum(row[2] for row in levels[floor:]):]


def texture_streamed(before: tuple, after: tuple, floor_px: int = 512) -> None:
    V.require(floor_px in SUPPORTED_FLOORS, ("unsupported floor", floor_px))
    if floor_px == 512:
        _texture_streamed_512(before, after)
        return
    cpu, old_stream, gpu = before
    new_cpu, new_stream, tail = after
    if old_stream or new_stream != gpu or not tail or not gpu.endswith(tail):
        raise ValueError("Texture chain or resident tail changed")
    if cpu[192:196] != b"DDS " or len(cpu) != len(new_cpu):
        raise ValueError("Unexpected texture CPU schema")
    levels = V.levels(cpu)
    floor = next(i for i, (x, y, _) in enumerate(levels) if max(x, y) <= floor_px)
    sizes = [row[2] for row in levels]
    if floor == 0 or sum(sizes) != len(gpu) or sum(sizes[floor:]) != len(tail):
        raise ValueError("Unexpected streaming floor or mip lengths")
    hint = struct.unpack_from("<I", new_cpu, 4)[0]
    if hint not in (1, 2):
        raise ValueError("Unexpected texture residency hint")
    expected = bytearray(cpu)
    struct.pack_into("<III", expected, 4, hint, floor, 0)
    expected[16:192] = bytes(176)
    offset = 0
    for i, (x, y, size) in enumerate(levels):
        offset += size
        struct.pack_into("<IHHI", expected, 16 + 12 * i, sum(sizes[i:]), x, y,
                         offset if i + 1 < len(levels) else 0)
    fmt = V.dimensions(cpu)[3]
    if fmt != 28:
        struct.pack_into("<I", expected, 200, V.u(cpu, 200) & ~0x80000)
        struct.pack_into("<I", expected, 212, 0)
    if bytes(expected) != new_cpu:
        raise ValueError("Unexpected texture header change")


def main(verify_only: bool, floor_px: int = 512, source_tier: str = "ultra", out_dir: Path | None = None) -> None:
    V.require(floor_px in SUPPORTED_FLOORS, ("unsupported floor", floor_px))
    target_out = out_dir or (OUT if source_tier == "ultra" and floor_px == 512 else V.STAGE / f"{source_tier}_floor{floor_px}")
    seal = V.STAGE / "SHA256SUMS"
    V.require(V.digest(seal) == SEAL, "Ultra manifest changed")
    hashes = {name: sha for sha, name in (line.split() for line in seal.read_text().splitlines())}
    if not verify_only:
        target_out.mkdir()
    results, files, counts = {}, {}, Counter()
    for slot in range(1000, 1052):
        name = V.BUNDLE + str(slot)
        source = V.STAGE / source_tier / name
        for suffix in P.SUFFIXES:
            V.require(V.digest(source.with_name(name+suffix)) == hashes[f"{source_tier}/{name}{suffix}"], name)
        original = V.archive(source)
        if not verify_only:
            generated = {k: P.Generated(stream(r.parts(), floor_px)) if k[1] == V.TEX else r
                         for k, r in original.items()}
            with source.open("rb") as handle:
                P.write_archive(target_out/name, handle.read(72), generated, stream_alignment=64)
            del generated
        after = V.archive(target_out/name)
        V.require(original.keys() == after.keys(), name)
        for key, resource in after.items():
            a, b = original[key].parts(), resource.parts()
            V.require(resource.row[3] % 64 == resource.row[4] % 64 == 0, (name, key))
            if key[1] != V.TEX:
                V.require(a == b, ("changed nontexture", key))
                counts["unchangedOtherRecords"] += 1
                continue
            before, meta = V.check(a), V.check(b)
            if max(before["resident"]) > floor_px:
                texture_streamed(a, b, floor_px)
                counts["streamed"] += 1
            else:
                V.require(a == b, "small texture changed")
            V.require(max(meta["resident"]) <= floor_px and before["chainSHA256"] == meta["chainSHA256"], key)
            label = f"{key[0]:016x}"
            V.require(label not in results, label)
            results[label] = dict(meta, archive=name, streamOffset=resource.row[3], gpuOffset=resource.row[4])
            counts["oldResident"] += len(a[2])
            counts["newResident"] += len(b[2])
            counts["streamBytes"] += len(b[1])
        for suffix in P.SUFFIXES:
            files[name+suffix] = V.digest(target_out/(name+suffix))
        print(slot, flush=True)
    V.require(len(results) == 2509 and set(files) == {p.name for p in target_out.iterdir()}, "inventory")
    stem = target_out.name
    V.save(V.STAGE/f"{stem}.json", dict(sourceSeal=SEAL, floor=floor_px, sourceTier=source_tier, counts=counts, textures=results))
    (V.STAGE/f"{stem}.sha256").write_bytes(
        "".join(f"{sha}  {stem}/{name}\n" for name, sha in sorted(files.items())).encode())
    print(counts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify-only", action="store_true")
    parser.add_argument("--floor", type=int, choices=SUPPORTED_FLOORS, default=512)
    parser.add_argument("--source-tier", default="ultra")
    parser.add_argument("--out", type=Path, default=None)
    ns = parser.parse_args()
    main(ns.verify_only, ns.floor, ns.source_tier, ns.out)
