#!/usr/bin/env python3
"""Authenticate and compare the two available r65 source selectors before staging."""
from pathlib import Path
import empire_port as P
import visuals_v25 as V


def compare() -> dict:
    full, lighter = V.sources(), V.sources("lighter")
    V.require(full.keys()==lighter.keys(),"selector mismatch")
    records, stale, unaligned = {}, [], []
    for name,path in full.items():
        src,other = V.archive(path),{}
        parts = tuple(Path(str(lighter[name])+suffix) for suffix in P.SUFFIXES)
        lengths = [p.stat().st_size for p in parts]
        for row in P.directory(lighter[name]):
            for lane,length in enumerate(lengths):
                if row[2+lane]+row[7+lane] > length:
                    V.require(lane==2 and row[1]==V.MAT and row[9]==0,("extent",name,row))
                    stale.append(dict(archive=name,material=f"{row[0]:016x}",gpuOffset=row[4],gpuLength=length))
            other[row[:2]] = P.Resource(lighter[name],row,parts)
        V.require(src.keys()==other.keys(),name)
        for key,r in src.items():
            if key[1]!=V.TEX:
                continue
            before,after = r.parts(),other[key].parts()
            meta = V.check(after)
            label = f"{key[0]:016x}"
            V.require(label not in records and V.dimensions(before[0])==V.dimensions(after[0]) and
                      V.check(before)["chainSHA256"]==meta["chainSHA256"],("lighter lost detail",label))
            if after[1] and other[key].row[3]%64:
                unaligned.append(dict(archive=name,texture=label,offset=other[key].row[3]))
            records[label] = meta
    return dict(textures=records,staleEmptyMaterialOffsets=stale,streamOffsetsNot64Aligned=unaligned)


if __name__=="__main__":
    results = compare()
    V.save(V.STAGE/"lighter.json",results)
    print(len(results["textures"]),"identical chains",len(results["staleEmptyMaterialOffsets"]),"stale offsets")
