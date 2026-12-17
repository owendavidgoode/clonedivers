#!/usr/bin/env python3
"""Build five offline Empire stacks from the SHA-pinned mixed r65 selector."""
import argparse
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent / "empire-forge"))
import empire_port as P
import visuals_v25 as V


def decode(data: bytes, w: int, h: int, fmt: int) -> Image.Image:
    if fmt == 28:
        return Image.frombytes("RGBA", (w,h), data)
    mode = "RGB" if fmt == 83 else "RGBA"
    bc = {71:1,77:3,83:5,98:7}[fmt]
    return Image.frombytes(mode,(w,h),data,"bcn",(bc,f"BC{bc}")).convert("RGBA")


def encode(proc: subprocess.Popen, image: Image.Image, fmt: int) -> bytes:
    proc.stdin.write(struct.pack("<3I", *image.size, fmt))
    proc.stdin.write(image.tobytes())
    proc.stdin.flush()
    length = V.size(*image.size,fmt)
    data = proc.stdout.read(length)
    V.require(len(data) == length, "codec stopped")
    return data


def scale(image: Image.Image, dims: tuple, normal: bool) -> Image.Image:
    # Alpha is an independent mask. Pillow's premultiplied RGBA resize
    # would erase RGB under transparent pixels.
    channels = []
    if normal:
        # Reconstruct positive Z before filtering. XY alone biases sloped surfaces.
        xy = np.asarray(image, dtype=np.float32)[:, :, :2] / 127.5 - 1
        z = np.sqrt(np.maximum(0, 1 - (xy * xy).sum(axis=2)))
        xyz = np.stack([np.asarray(Image.fromarray(c).resize(dims, Image.Resampling.LANCZOS))
                        for c in (xy[:, :, 0], xy[:, :, 1], z)], axis=2)
        xyz[:, :, 2] = np.maximum(0, xyz[:, :, 2])
        xyz /= np.maximum(np.linalg.norm(xyz, axis=2, keepdims=True), 1e-8)
        for k in (0, 1):
            channels.append(Image.fromarray(np.rint((xyz[:, :, k]+1)*127.5).astype("uint8")))
    channels.extend(ch.resize(dims, Image.Resampling.LANCZOS) for ch in image.split()[len(channels):])
    return Image.merge("RGBA",channels)


def encode_chain(raw, image, target, proc):
    w, h = image.size
    count = max(w, h).bit_length()
    output = bytearray()
    for level in range(count):
        if level:
            image = scale(image, (max(1, image.width//2), max(1, image.height//2)), target == 83)
        output.extend(image.tobytes() if target == 28 else encode(proc, image, target))
    return V.resident(raw, w, h, count, target, bytes(output))


def stream_chain(parts, floor):
    """Emit a full single-layer chain plus its duplicate resident GPU tail."""
    raw, stream, gpu = parts
    meta = V.check(parts)
    V.require(not stream and meta["layers"] == 1 and floor > 0, "expected resident single surface")
    levels = V.levels(raw)
    first = next((j for j, (w, h, _) in enumerate(levels) if max(w, h) <= floor), None)
    V.require(first is not None, "incomplete resident tail")
    if not first:
        return parts
    head = bytearray(raw)
    head[4:192] = bytes(188)
    struct.pack_into("<II", head, 4, 1 if V.u(raw, 0) else 2, first)
    offset = 0
    for j, (w, h, size) in enumerate(levels):
        struct.pack_into("<IHHI", head, 16+12*j, len(gpu)-offset, w, h,
                         offset+size if j+1 < len(levels) else 0)
        offset += size
    if meta["dxgi"] in V.BLOCK:
        struct.pack_into("<I", head, 200, V.u(raw, 200) & ~0x80000)
        struct.pack_into("<I", head, 212, 0)
    return bytes(head), gpu, gpu[sum(level[2] for level in levels[:first]):]


def exact_cap(parts, limit, proc):
    raw, stream, gpu = parts
    w, h, _, fmt, layers = V.dimensions(raw)
    if not limit or max(w, h) <= limit:
        return V.cap(parts, limit)
    chain = V.levels(raw)
    if any(max(x, y) == limit for x, y, _ in chain):
        return V.cap(parts, limit)
    V.require(layers == 1 and fmt in (28, 71, 77, 83, 98), ("unsupported resample", fmt, layers))
    # Filter the nearest larger source level, avoiding a full 8K decode.
    j = max(i for i, (x, y, _) in enumerate(chain) if max(x, y) > limit)
    x, y, size = chain[j]
    pos = sum(n for _, _, n in chain[:j])
    image = decode((stream or gpu)[pos:pos+size], x, y, fmt)
    dims = tuple(max(1, round(d * limit / max(w, h))) for d in (w, h))
    target = 98 if fmt in (71, 77) else fmt
    return encode_chain(raw, scale(image, dims, fmt == 83), target, proc)


def improve(parts: tuple, number: int, slots: set, proc: subprocess.Popen, *, armor_bc7=False) -> tuple:
    raw,stream,gpu = parts
    w,h,n,fmt,layers = V.dimensions(raw)
    if (armor_bc7 and number == 1039 and layers == 1 and
            (fmt, slots) in ((71, {V.DIFFUSE}), (77, {V.MASK}))):
        image = decode(stream or gpu, w, h, fmt)
        if any(lo != hi for lo, hi in image.getextrema()):
            return encode_chain(raw, image, 98, proc), "armor_bc7"
        return V.cap(parts, None), "resident"
    missing = n == 1 and min(w,h) >= 512
    surface = number < 1039 and len(slots)==1 and slots <= V.SURFACE and layers==1
    enlarge = surface and 256 <= min(w,h) and max(w,h) <= 1024
    sharpen = surface and V.DIFFUSE in slots and fmt==71 and max(w,h)==2048
    if not (missing or enlarge or sharpen):
        return V.cap(parts,None), "resident"
    V.require(layers == 1 and fmt in (71,77,83,98,28), "unexpected surface")
    data = stream or gpu
    image = decode(data,w,h,fmt)
    target = 83 if fmt == 83 else 98
    # Do not drop blue or alpha from RGBA normals, or change the sampler's transfer function.
    factor = 2048 // max(w,h) if enlarge else 1
    if factor > 1:
        image = scale(image,(factor*w,factor*h),fmt==83)
    if V.DIFFUSE in slots:
        rgb = image.convert("RGB").filter(ImageFilter.UnsharpMask(radius=1.4,percent=55,threshold=4))
        rgb.putalpha(image.getchannel("A"))
        image = rgb
    width,height = image.size
    count = max(width,height).bit_length()
    output = bytearray()
    for j in range(count):
        # Keep existing high-quality BC payloads when adding finer or missing levels.
        if image.size == (w,h) and target == fmt:
            output.extend(data)
            if n > 1:
                V.require(j+n == count, "unexpected source pyramid")
                break
        else:
            output.extend(encode(proc,image,target))
        if j+1 < count:
            image = scale(image,(max(1,image.width//2),max(1,image.height//2)),fmt==83)
    action = "complete" if missing else "upscale" if enlarge else "sharpen"
    return V.resident(raw,width,height,count,target,bytes(output)), action


def build(resume: bool, stage: Path, armor_bc7: bool) -> None:
    paths = V.sources()
    resources = {key:r for p in paths.values() for key,r in V.archive(p).items()}
    uses = V.slots(resources)
    stage.mkdir(parents=True, exist_ok=resume)
    settings = stage/'build-settings.json'
    config = dict(armorBC7=armor_bc7, exactCaps=True)
    if resume:
        V.require(P.read(settings) == config, 'incompatible resume settings')
    else:
        V.save(settings, config)
    for tier in V.TIERS:
        (stage/tier).mkdir(exist_ok=True)
    actions = {}
    with subprocess.Popen([V.STAGE/"bc/bin/EmpireBC/release/EmpireBC.exe"],
                          stdin=subprocess.PIPE,stdout=subprocess.PIPE) as codec:
        try:
            for name,path in paths.items():
                src = V.archive(path)
                with path.open("rb") as file:
                    head = file.read(72)
                number = int(name.split("_")[-1])
                receipt = stage/f"part-{number}.json"
                if resume and receipt.exists():
                    actions.update(P.read(receipt))
                    continue
                print(name,flush=True)
                upgraded = {}
                records = {}
                for (tid,kind),r in src.items():
                    if kind != V.TEX:
                        continue
                    before = r.parts()
                    V.check(before)
                    after,action = improve(before,number,uses.get(tid,set()),codec,armor_bc7=armor_bc7)
                    V.check(after)
                    records[f"{tid:016x}"] = action
                    upgraded[tid,kind] = P.Generated(after)
                for tier,limit in V.TIERS.items():
                    dest = stage/tier/name
                    if tier == "high" or not upgraded:
                        original = stage/"ultra"/name if tier == "high" else path
                        for suffix in P.SUFFIXES:
                            shutil.copyfile(str(original)+suffix,str(dest)+suffix)
                    else:
                        rows = src | {k:P.Generated(exact_cap(r.parts(),limit,codec)) for k,r in upgraded.items()}
                        P.write_archive(dest,head,rows,stream_alignment=64)
                V.save(receipt,records)
                actions.update(records)
        finally:
            codec.stdin.write(bytes(4))
            codec.stdin.close()
            V.require(codec.wait()==0,"encoder failed")
    V.save(stage/"actions.json",actions)
    for name in paths:
        (stage/f"part-{name.split('_')[-1]}.json").unlink()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--resume",action="store_true",help="Reuse complete triplets from this interrupted build")
    parser.add_argument("--out", type=Path, required=True, help="Fresh output directory")
    parser.add_argument("--armor-bc7", action="store_true", help="Trial nonconstant 1039 diffuse and mask conversion")
    args = parser.parse_args()
    build(args.resume, args.out, args.armor_bc7)
