"""Read-only video and playtest evidence for the r70 handoff."""
from __future__ import annotations

import hashlib
from pathlib import Path
import struct

import r70_assets as A
from r70_assets import P, V, require

BINK = 0x5ee65304478f8db5


def read_log(path: Path) -> str:
    blob = path.read_bytes()
    encoding = ("utf-16" if blob.startswith((b"\xff\xfe", b"\xfe\xff")) else
                "utf-16le" if blob[:8192].count(0) > 1024 else "utf-8-sig")
    text = blob.decode(encoding, errors="replace")
    return "".join(c for c in text if c in "\n\t" or c.isprintable())


def inspect_video(handle, at: int, size: int) -> dict | None:
    handle.seek(at)
    head = handle.read(44)
    if len(head) != 44:
        return None
    magic, stored, frames, largest, repeated, width, height, num, den, flags, tracks = struct.unpack("<4s10I", head)
    if not (32 <= magic[-1] < 127 and 0 < width <= 32768 and 0 < height <= 32768
            and 0 < frames < 10000000 and num and den and tracks <= 256):
        return None
    length = stored + 8
    require(44 <= length <= size - at and 0 < largest <= length, "Truncated Bink stream")
    # Bink 2 revisions with the additional flags word start four bytes later.
    for pad in (0, 4):
        offset = 44 + pad + 12 * tracks
        if offset + 4 * (frames + 1) > length:
            continue
        handle.seek(at + offset)
        raw = handle.read((frames + 1) * 4)
        table = [item[0] & ~1 for item in struct.iter_unpack("<I", raw)]
        if table[0] >= offset + len(raw) and table[-1] <= length and all(
                0 < b - a <= largest + 1 for a, b in zip(table, table[1:])):
            require(magic == b"KB2n" and pad == 4 and tracks == 1 and frames == repeated,
                    "Unreviewed Bink encoding")
            require(table[-1] == length and table[0] == offset + len(raw), "Frame range mismatch")
            require(max(b - a for a, b in zip(table, table[1:])) == largest, "Largest packet")
            keyframes = [i for i, (n,) in enumerate(struct.iter_unpack("<I", raw)) if n & 1]
            require(keyframes and keyframes[0] == 0, "Invalid first frame")
            handle.seek(at + 48)
            max_audio, sample_rate, _, track = struct.unpack("<IHHI", handle.read(12))
            require(sample_rate == 48000 and track == 0, "Unexpected Bink track")
            total_audio = 0
            for a, b in zip(table, table[1:]):
                handle.seek(at + a)
                compressed, decoded = struct.unpack("<II", handle.read(8))
                require(a % 4 == 0 and b % 4 == 0 and b - a > 4 + compressed, "Invalid video span")
                if compressed:
                    require(compressed >= 4 and 0 < decoded <= max_audio, "Invalid audio packet")
                    total_audio += decoded
            require(total_audio * num == 4 * sample_rate * frames * den, "A/V duration mismatch")
            handle.seek(at)
            return dict(offset=at, magic=magic.decode("ascii"), bytes=length, frames=frames,
                        width=width, height=height, fps=[num, den], flags=flags, indexVerified=True,
                        pcmBytes=total_audio, audioRate=sample_rate, keyframes=keyframes,
                        durationSec=frames * den / num, streamSha256=P.sha(handle.read(length)))
    raise ValueError(f"Broken Bink frame index at {at}")


def bink(out: Path = A.STAGE):
    pack = A.r69()
    typed = {name: r for (name, t), r in pack.items() if t == BINK}
    inventory, candidates = [], []
    total = prefixes = 0
    for row in P.read(A.EMPIRE / "clonedivers-export.json")["Selection"]["Files"]:
        path = A.EMPIRE / row["Name"]
        h = hashlib.sha256()
        scanned, hits = 0, []
        with path.open("rb") as handle:
            overlap = b""
            while chunk := handle.read(8 << 20):
                h.update(chunk)
                window = overlap + chunk
                for token in (b"BIK", b"KB2"):
                    at = window.find(token)
                    while at >= 0:
                        hits.append(scanned - len(overlap) + at)
                        at = window.find(token, at + 1)
                overlap = chunk[-2:]
                scanned += len(chunk)
            for at in sorted(hits):
                result = inspect_video(handle, at, scanned)
                if result:
                    candidates.append({"file": path.name, **result})
        require((scanned, h.hexdigest()) == (row["Size"], row["Sha256"].lower()), path)
        inventory.append(dict(file=path.name, sha256=h.hexdigest(), bytes=scanned, prefixes=len(hits)))
        total += scanned
        prefixes += len(hits)
    path = A.SESSION.parent / "30cf5e75bc4c4cd7abca6cea951c22f7/game/modloader.log"
    text = read_log(path).lower()
    require("crash: c0000005" in text and "at bink2w64.dll+0x1263f" in text, "Unexpected fault signature")
    for video in candidates:
        name, = [k for k, r in typed.items() if r.path.name + ".stream" == video["file"]
                 and (r.row[3], r.row[8]) == (video["offset"], video["bytes"])]
        require(P.sha(typed[name].parts()[1]) == video["streamSha256"], "Bink archive slice")
        video["resource"] = f"{name:016x}.{BINK:016x}"
    require(len(candidates) == len(typed) == 3, "Check Bink coverage")
    report = dict(revision="2026.12.20-r69", texture="full", session=path.parent.parent.name,
                  logSha256=V.digest(path), fault="c0000005 at bink2w64.dll+0x1263f", typedVideos=len(typed),
                  looseBik=[f.name for f in A.EMPIRE.rglob("*.bik")], totalBytes=total,
                  prefixes=prefixes, streams=candidates, files=inventory,
                  scope="Materialized Empire r69 selection. A module offset alone cannot identify a video or cause.")
    A.save(out / "bink-audit.json", report)
    print(len(inventory), total, prefixes, len(typed), sum(v["frames"] for v in candidates), flush=True)


if __name__ == "__main__":
    bink()
