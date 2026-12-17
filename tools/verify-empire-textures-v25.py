#!/usr/bin/env python3
"""Read back all staged triplets, check graphics bindings and emit reproducible evidence."""
import argparse
import importlib
import subprocess
from collections import Counter
from pathlib import Path
import hashlib
import sys

import numpy as np
from PIL import Image

sys.path.insert(0,str(Path(__file__).resolve().parent/"empire-forge"))
import empire_port as P
import visual_checks_v25 as C
import visuals_v25 as V

builder = importlib.import_module('build-empire-visuals-v25')


def stats(parts: tuple) -> list:
    raw,stream,gpu = parts
    w,h,_,fmt,layers = V.dimensions(raw)
    data = stream or gpu
    stride = len(data)//layers
    result = []
    for layer in range(layers):
        payload = memoryview(data)[layer*stride:layer*stride+V.size(w,h,fmt)]
        if fmt in V.BLOCK:
            blocks = np.frombuffer(payload,dtype="u1").reshape(-1,V.BLOCK[fmt])
            sample = blocks[np.linspace(0,len(blocks)-1,min(1024,len(blocks)),dtype=int)]
            bc = {71:1,77:3,80:4,83:5,98:7}[fmt]
            mode = {4:"L",5:"RGB"}.get(bc,"RGBA")
            image = Image.frombytes(mode,(4,len(sample)*4),sample.tobytes(),"bcn",(bc,f"BC{bc}"))
            pixels = np.asarray(image).reshape(-1,len(mode))
            if bc==5:
                pixels = pixels[:,:2]
        else:
            dtype = {2:"<f4",10:"<f2",28:"u1",61:"u1"}[fmt]
            pixels = np.frombuffer(payload,dtype).reshape(-1,1 if fmt==61 else 4)
            pixels = pixels[np.linspace(0,len(pixels)-1,min(16384,len(pixels)),dtype=int)]
        p = pixels.astype(float)
        V.require(np.isfinite(p).all(),"nonfinite pixels")
        row = dict(min=p.min(0).tolist(),max=p.max(0).tolist(),mean=p.mean(0).round(3).tolist(),
                   std=p.std(0).round(3).tolist(),samples=len(p))
        if fmt==83:
            row["outsideNormalDisk"] = round(float(np.mean(np.sum(((p-127.5)/127.5)**2,axis=1)>1.05)),6)
        result.append(row)
    return result


def verify_streamed_cap(source, candidate, cap, floor, codec):
    """Check an overlay against the original uncapped surface and its sampler format."""
    before = V.check(source)
    actual = V.check(candidate)
    long_edge = max(before["width"], before["height"])
    dims = tuple(max(1, round(before[d]*cap/long_edge)) for d in ("width", "height"))
    V.require(long_edge > cap and (actual["width"], actual["height"]) == dims, "wrong cap")
    V.require(actual["mips"] == cap.bit_length() and max(actual["resident"]) == floor,
              "wrong resident floor or mip count")
    V.require(actual["streamBytes"] and candidate[0][:4] == source[0][:4], "stream identity")
    V.require(before["dxgi"] == actual["dxgi"] or
              (before["dxgi"] in (71, 77) and actual["dxgi"] == 98), "changed sampler")
    expected = builder.exact_cap(source, cap, codec)
    V.require(candidate[1] == expected[2], "resampled mip bytes")
    return actual


def inspect_triplet(path: Path, original: dict, tier: str, records: dict, actions: dict,
                    totals: Counter, codec) -> None:
    rows = V.archive(path)
    V.require(rows.keys()==original.keys(),("inventory",path))
    limit = V.TIERS[tier]
    for key,r in rows.items():
        if key[1]!=V.TEX:
            V.require(r.parts()==original[key].parts(),("non-texture changed",key,path))
            totals["nonTextureRecords"] += 1
            continue
        label = f"{key[0]:016x}"
        parts = r.parts()
        raw,stream,gpu = parts
        V.require(not stream and r.row[4]%64==0,("residency/alignment",path,label))
        info = V.check(parts)
        w,h,n,fmt,layers = V.dimensions(raw)
        V.require(not limit or max(w,h)<=limit,("cap",label))
        V.require(n==max(w,h).bit_length() or min(w,h)<256,("incomplete chain",label))
        if tier=="ultra":
            source = original[key].parts()
            sw,sh,_,sf,sl = V.dimensions(source[0])
            V.require(raw[:4]==source[0][:4] and sl==layers and w>=sw and h>=sh and
                      w*sh==h*sw and (sf==fmt or (sf in (28,71,77) and fmt==98)), ("format or shape",label))
            if actions[label]=="resident":
                V.require(gpu==(source[1] or source[2]),("lost source mip",label))
            info["channels"] = stats(parts)
            before = V.check(source)
            before["channels"] = stats(source)
            records[label] = dict(source=before,action=actions[label],archive=path.name)
        else:
            master = records[label]["ultra"]
            skip = 0
            x,y = master["width"],master["height"]
            while limit and max(x,y)>limit:
                x,y = max(1,x//2),max(1,y//2)
                skip += 1
            expected_format = master["dxgi"]
            levels = master["mips"]-skip
            if skip and max(x,y) < limit:
                long = max(master["width"],master["height"])
                x,y = (max(1,round(master[d]*limit/long)) for d in ("width","height"))
                levels = limit.bit_length()
                if expected_format in (71,77):
                    expected_format = 98
            V.require((w,h,n,fmt,layers)==(x,y,levels,expected_format,master["layers"]),
                      ("pyramid",tier,label))
            V.require(info["chainSHA256"]==records[label]["expected"][tier],("mip bytes",tier,label))
        if tier=="ultra":
            expected = {}
            for name,cap in V.TIERS.items():
                if cap and max(w,h)>cap and not any(max(x,y)==cap for x,y,_ in V.levels(raw)):
                    rebuilt = builder.exact_cap(parts, cap, codec)
                    expected[name] = V.check(rebuilt)["chainSHA256"]
                    continue
                level = next(i for i,(x,y,_) in enumerate(V.levels(raw)) if not cap or max(x,y)<=cap)
                length = sum(z for _,_,z in V.levels(raw)[level:])
                hasher = hashlib.sha256()
                for layer in range(layers):
                    end = (layer+1)*len(gpu)//layers
                    hasher.update(memoryview(gpu)[end-length:end])
                expected[name] = hasher.hexdigest()
            records[label]["expected"] = expected
        records[label][tier] = info
        totals["textures"] += 1
        totals["gpuBytes"] += len(gpu)
        totals["streamBytes"] += len(stream)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    args = parser.parse_args()
    with subprocess.Popen([V.STAGE/"bc/bin/EmpireBC/release/EmpireBC.exe"],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as codec:
        try:
            verify(args.stage, codec)
        finally:
            codec.stdin.write(bytes(4))
            codec.stdin.close()
            V.require(codec.wait()==0, "encoder failed")


def verify(stage: Path, codec) -> None:
    paths = V.sources()
    print("Verified r65 inputs",flush=True)
    resources = {k:r for p in paths.values() for k,r in V.archive(p).items()}
    graph = C.bindings(resources)
    donors = C.donor_scan(resources)
    eweb = C.eweb(resources)
    lighter = C.compare_lighter()
    actions = P.read(stage/"actions.json")
    files,records,summary = {},{},{}
    for tier in V.TIERS:
        totals = Counter()
        folder = stage/tier
        V.require({p.name for p in folder.iterdir()}=={name+x for name in paths for x in P.SUFFIXES},
                  ("extra or missing files",tier))
        for name,path in paths.items():
            inspect_triplet(folder/name,V.archive(path),tier,records,actions,totals,codec)
            for suffix in P.SUFFIXES:
                item = folder/(name+suffix)
                files[item.relative_to(stage).as_posix()] = V.digest(item)
                totals["archiveBytes"] += item.stat().st_size
        summary[tier] = totals
        print(tier,totals,flush=True)
    V.require(records.keys()==actions.keys(),"actions")
    for label,record in records.items():
        del record["expected"]
        record["lighter"] = lighter["textures"][label]
    del lighter["textures"]
    for tid,slots in V.slots(resources).items():
        if f"{tid:016x}" in records:
            records[f"{tid:016x}"]["textureSlots"] = sorted(f"{slot:08x}" for slot in slots)
    V.save(stage/"texture_audit.json",dict(sourceCatalogSHA256=V.digest(V.CATALOG),
           summary=summary,textures=records,graphics=graph,eweb=eweb,donors=donors,lighterFindings=lighter,
           selection=P.read(V.BASE/"clonedivers-export.json")["Selection"]["Options"],
           runtimeVerified=False))
    manifest = stage/"SHA256SUMS"
    manifest.write_bytes("".join(f"{sha}  {name}\n" for name,sha in sorted(files.items())).encode())
    print("SHA256SUMS",V.digest(manifest),len(files))


if __name__=="__main__":
    main()
