#!/usr/bin/env python3
"""Stream sealed Ultra textures above 512 and independently compare both lanes."""
import argparse
import struct
from collections import Counter

import empire_port as P
import visuals_v25 as V
from prepare_lighter import texture_streamed

SEAL = "91857106c7ef06db00bff400bf6723056bc96b9799ad4079ab837db47002ec0c"
OUT = V.STAGE / "ultra_streamed"


def stream(parts: tuple) -> tuple:
    raw, old, gpu = parts
    w, h, n, fmt, layers = V.dimensions(raw)
    V.require(not old, "Ultra must be resident")
    if max(w, h) <= 512:
        return parts
    V.require(layers == 1 and fmt in (28, 71, 77, 80, 83, 98), "unsupported surface")
    levels = V.levels(raw)
    floor = next(i for i, (x, y, _) in enumerate(levels) if max(x, y) <= 512)
    head = bytearray(raw)
    head[4:192] = bytes(188)
    struct.pack_into("<II", head, 4, 1 if V.u(raw, 0) else 2, floor)
    offset = 0
    for i, (x, y, size) in enumerate(levels):
        struct.pack_into("<IHHI", head, 16+12*i, len(gpu)-offset, x, y,
                         offset+size if i+1 < n else 0)
        offset += size
    V.require(offset == len(gpu), "invalid Ultra chain")
    if fmt != 28:
        struct.pack_into("<I", head, 200, V.u(raw, 200) & ~0x80000)
        struct.pack_into("<I", head, 212, 0)
    return bytes(head), gpu, gpu[-sum(row[2] for row in levels[floor:]):]


def main(verify_only: bool) -> None:
    seal = V.STAGE / "SHA256SUMS"
    V.require(V.digest(seal) == SEAL, "Ultra manifest changed")
    hashes = {name: sha for sha, name in (line.split() for line in seal.read_text().splitlines())}
    if not verify_only:
        OUT.mkdir()
    results, files, counts = {}, {}, Counter()
    for slot in range(1000, 1052):
        name = V.BUNDLE + str(slot)
        source = V.STAGE / "ultra" / name
        for suffix in P.SUFFIXES:
            V.require(V.digest(source.with_name(name+suffix)) == hashes["ultra/"+name+suffix], name)
        original = V.archive(source)
        if not verify_only:
            generated = {k: P.Generated(stream(r.parts())) if k[1] == V.TEX else r
                         for k, r in original.items()}
            with source.open("rb") as handle:
                P.write_archive(OUT/name, handle.read(72), generated, stream_alignment=64)
            del generated
        after = V.archive(OUT/name)
        V.require(original.keys() == after.keys(), name)
        for key, resource in after.items():
            a, b = original[key].parts(), resource.parts()
            V.require(resource.row[3] % 64 == resource.row[4] % 64 == 0, (name, key))
            if key[1] != V.TEX:
                V.require(a == b, ("changed nontexture", key))
                counts["unchangedOtherRecords"] += 1
                continue
            before, meta = V.check(a), V.check(b)
            if max(before["resident"]) > 512:
                texture_streamed(a, b)
                counts["streamed"] += 1
            else:
                V.require(a == b, "small texture changed")
            V.require(max(meta["resident"]) <= 512 and before["chainSHA256"] == meta["chainSHA256"], key)
            label = f"{key[0]:016x}"
            V.require(label not in results, label)
            results[label] = dict(meta, archive=name, streamOffset=resource.row[3], gpuOffset=resource.row[4])
            counts["oldResident"] += len(a[2])
            counts["newResident"] += len(b[2])
            counts["streamBytes"] += len(b[1])
        for suffix in P.SUFFIXES:
            files[name+suffix] = V.digest(OUT/(name+suffix))
        print(slot, flush=True)
    V.require(len(results) == 2509 and set(files) == {p.name for p in OUT.iterdir()}, "inventory")
    V.save(V.STAGE/"ultra_streamed.json", dict(sourceSeal=SEAL, counts=counts, textures=results))
    (V.STAGE/"ultra_streamed.sha256").write_bytes(
        "".join(f"{sha}  ultra_streamed/{name}\n" for name, sha in sorted(files.items())).encode())
    print(counts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify-only", action="store_true")
    main(parser.parse_args().verify_only)
