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
    channels = [ch.resize(dims,Image.Resampling.LANCZOS) for ch in image.split()]
    if normal:
        xy = np.stack([np.asarray(ch,dtype=np.float32) for ch in channels[:2]],axis=2)-127.5
        xy /= np.maximum(1,np.linalg.norm(xy,axis=2,keepdims=True)/127.5)
        for k in (0,1):
            channels[k] = Image.fromarray(np.rint(xy[:,:,k]+127.5).astype("uint8"))
    return Image.merge("RGBA",channels)


def improve(parts: tuple, number: int, slots: set, proc: subprocess.Popen) -> tuple:
    raw,stream,gpu = parts
    w,h,n,fmt,layers = V.dimensions(raw)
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


def build(resume: bool) -> None:
    paths = V.sources()
    resources = {key:r for p in paths.values() for key,r in V.archive(p).items()}
    uses = V.slots(resources)
    stage = V.STAGE
    for tier in V.TIERS:
        (stage/tier).mkdir(exist_ok=True)
    actions = {}
    with subprocess.Popen([stage/"bc/bin/EmpireBC/release/EmpireBC.exe"],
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
                    after,action = improve(before,number,uses.get(tid,set()),codec)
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
                        rows = src | {k:P.Generated(V.cap(r.parts(),limit)) for k,r in upgraded.items()}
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
    build(parser.parse_args().resume)
