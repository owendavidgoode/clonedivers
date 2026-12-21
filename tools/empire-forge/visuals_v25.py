"""Pinned Empire 25480438 inputs, DDS chains and Stingray resource tables."""
import hashlib
import json
import struct
from pathlib import Path

import empire_port as P

TEX = 0xcd4238c6a0c69e32
MAT = 0xeac0b497876adedf
UNIT = P.UNIT
BUNDLE = "9ba626afa44a3aa3.patch_"
FORGE = Path("D:/ClaudeWork/empire-forge")
QA = Path.home() / "Clonedivers-QA/qa/r22-24/HellForge"
BASE = QA / "mods/empire-133609b29a6b495ea29d4b7401cd691d"
STAGE = Path.home() / "Clonedivers-QA/v25-work/staging/track9-13-empire-visuals"
CATALOG = Path(__file__).resolve().parents[2] / "Clonedivers/Resources/hellforge-empire-r65.json"
TIERS = {"ultra": None, "high": None, "balanced": 1024, "low": 512, "potato": 256}
DIFFUSE, NORMAL, MASK = 0xac652e43, 0xcaed6cd6, 0x756f6fa6
SURFACE = {DIFFUSE, NORMAL, MASK, 0x4c567810, 0x90b84a53, 0xe67ac0c7}
BPP = {2: 16, 10: 8, 28: 4, 61: 1}
BLOCK = {71: 8, 77: 16, 80: 8, 83: 16, 98: 16}


def require(condition: bool, detail: object) -> None:
    if not condition:
        raise ValueError(detail)


def digest(path: Path) -> str:
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def save(path: Path, data: object) -> None:
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def sources(profile: str = "full") -> dict[str, Path]:
    require(profile in ("full","lighter"), profile)
    selection = P.read(BASE / "clonedivers-export.json")["Selection"]
    active = {k for k, on in selection["Options"].items() if on}
    paths = {}
    for row in P.read(CATALOG)["pack"]["files"]:
        if (profile not in row.get("textureProfiles", [profile])
                or row.get("option", "empire") not in active or row.get("unlessOption") in active):
            continue
        name = row["name"]
        path = BASE / name
        if profile == "lighter" or name.startswith(BUNDLE + "1051"):
            slot = name[len(BUNDLE):len(BUNDLE)+4]
            path = QA / "game/data" / name.replace("_"+slot, "_"+str(int(slot)-1000))
        require(name not in paths and path.stat().st_size == row["size"] and digest(path) == row["sha256"], path)
        paths[name] = path
    require(len(paths) == 156, "r65 mixed selection changed")
    return {n: p for n, p in sorted(paths.items()) if P.MAIN.fullmatch(n)}


def archive(path: Path) -> dict:
    parts = tuple(Path(str(path) + suffix) for suffix in P.SUFFIXES)
    sizes = [part.stat().st_size for part in parts]
    result = {}
    for row in P.directory(path):
        for k, length in enumerate(sizes):
            require(row[2+k] + row[7+k] <= length, (path, row, "extent"))
        result[row[:2]] = P.Resource(path, row, parts)
    return result


def cpu(resource: P.Resource) -> bytes:
    with resource.companions[0].open("rb") as handle:
        handle.seek(resource.row[2])
        return handle.read(resource.row[7])


def u(raw: bytes, offset: int) -> int:
    return struct.unpack_from("<I", raw, offset)[0]


def table(raw: bytes, offset: int, start: int) -> list:
    n = u(raw, offset)
    require(start + n * 12 <= len(raw), "binding table outside CPU data")
    return list(zip(struct.unpack_from(f"<{n}I", raw, start),
                    struct.unpack_from(f"<{n}Q", raw, start+4*n), strict=True))


def textures(raw: bytes) -> list:
    return table(raw, 64, 136) if len(raw) >= 136 else []


def slots(resources: dict) -> dict:
    result = {}
    for (_, kind), resource in resources.items():
        if kind == MAT:
            for key, tid in textures(cpu(resource)):
                result.setdefault(tid, set()).add(key)
    return result


def dimensions(raw: bytes) -> tuple:
    require(len(raw) == 340 and raw[192:196] == b"DDS " and u(raw,196) == 124
            and raw[276:280] == b"DX10" and u(raw,324) == 3 and not u(raw,328), "DDS schema")
    w, h, n, fmt, layers = (u(raw, i) for i in (208, 204, 220, 320, 332))
    require(min(w,h) and 1 <= n <= max(w,h).bit_length() <= 14 and layers in (1,2), "DDS dimensions")
    return w, h, n, fmt, layers


def size(w: int, h: int, fmt: int) -> int:
    if fmt in BPP:
        return w*h*BPP[fmt]
    return ((w+3)//4)*((h+3)//4)*BLOCK[fmt]


def levels(raw: bytes) -> list:
    w,h,n,fmt,_ = dimensions(raw)
    result = []
    for _ in range(n):
        result.append((w,h,size(w,h,fmt)))
        w,h = max(1,w//2),max(1,h//2)
    return result


def check(parts: tuple) -> dict:
    raw, stream, gpu = parts
    w,h,n,fmt,layers = dimensions(raw)
    chain = levels(raw)
    total = sum(r[2] for r in chain)
    require(len(stream or gpu) == layers*total, "chain size")
    hint, floor = u(raw,4), u(raw,8)
    if stream:
        require(layers == 1 and hint in (1,2) and floor < n, "stream hint")
        require(stream[total-sum(r[2] for r in chain[floor:]):] == gpu, "resident tail")
    else:
        require(not hint and floor == 0xffffffff, "resident hint")
        floor = 0
    if stream or any(raw[16:192]):
        offset = 0
        for j,(x,y,length) in enumerate(chain):
            expected = total-offset,x,y,offset+length if j+1<n else 0
            require(struct.unpack_from("<IHHI",raw,16+j*12) == expected, ("mip table",j,expected))
            offset += length
        require(not any(raw[16+12*n:192]), "stale mip records")
    return dict(width=w,height=h,mips=n,dxgi=fmt,layers=layers,streamBytes=len(stream),
                gpuBytes=len(gpu),resident=chain[floor][:2],firstResidentMip=floor,
                topBytes=chain[0][2],chainSHA256=P.sha(stream or gpu))


def resident(source: bytes, w: int, h: int, n: int, fmt: int, data: bytes) -> tuple:
    raw = bytearray(source)
    raw[4:192] = bytes(188)
    struct.pack_into("<I",raw,8,0xffffffff)
    pitch = w*BPP[fmt] if fmt in BPP else size(w,h,fmt)
    flags = 0x1007 | (8 if fmt in BPP else 0x80000) | (0x20000 if n>1 else 0)
    struct.pack_into("<6I",raw,200,flags,h,w,pitch,u(source,216),n)
    struct.pack_into("<I",raw,300,0x401008 if n>1 else 0x1000)
    struct.pack_into("<I",raw,320,fmt)
    return bytes(raw), b"", data


def cap(parts: tuple, limit: int | None) -> tuple:
    raw,stream,gpu = parts
    w,h,n,fmt,layers = dimensions(raw)
    chain = levels(raw)
    first = next(j for j,(x,y,_) in enumerate(chain) if not limit or max(x,y)<=limit)
    if not first and not stream:
        return parts
    data = stream or gpu
    stride = len(data)//layers
    skip = sum(row[2] for row in chain[:first])
    tail = b"".join(data[i*stride+skip:(i+1)*stride] for i in range(layers))
    return resident(raw,*chain[first][:2],n-first,fmt,tail)
