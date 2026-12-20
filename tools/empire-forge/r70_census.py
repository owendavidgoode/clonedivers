#!/usr/bin/env python3
"""Reproduce the 19 December Armory census using screen time and the WASAPI mic clock."""
from __future__ import annotations

import argparse
from bisect import bisect_right
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
from typing import Sequence
import wave

import numpy as np
from PIL import Image, ImageDraw

import r70_assets as A
from r70_assets import P, V, require

# First frames of reviewed title/subtitle runs, including the post-2705 mic tail.
# B-01 variants share both fields. Use the highlighted grid cell and the profile's
# reverse menu order. A white hover outline alone does not change the displayed title.
RUNS = """
1538 bridge 1558 menu 1568 LAS-12 1613 menu 1616 e3aaa79d 1631 1d60fc90
1641 menu 1643 e3aaa79d 1646 1d60fc90 1685 5bb4bbb0 1711 05e56ee5
1729 55fd699b 1760 f7e6f127 1785 aed67d10 1810 3f1bec1a 1823 fb4b1254
1865 1c6c05fa 1882 fb4b1254 1930 cb7e9736 1961 b513fd54 1968 e3aaa79d
1970 b513fd54 1972 e3aaa79d 1980 38aa207d 1997 9f73133e 1999 a9a71fe7
2031 fd456de0 2040 a9a71fe7 2044 fd456de0 2046 a9a71fe7 2052 fd456de0
2062 61b31723 2073 cb7e9736 2076 61b31723 2085 4f7fb2bd 2087 61b31723
2089 4f7fb2bd 2090 61b31723 2091 4f7fb2bd 2095 6351a9aa 2098 6d30f386
2101 6351a9aa 2102 6d30f386 2125 23d0e15c 2138 8c83c789 2155 b028b970
2169 16eeb860 2179 30e54b57 2197 01c2a674 2201 c7a5782f 2204 5d0d8002
2206 5f075dc5 2244 ecabadbf 2258 fde8f657 2270 ae5978b1 2283 b482b460
2284 4a545f06 2293 a45385cd 2309 26d572a4 2322 cb7e9736 2325 df8e4ada
2383 584ab37b 2386 menu 2388 df8e4ada 2391 584ab37b 2404 affb955b
2421 c25abb74 2428 ec49526f 2433 65c07df2 2437 ec49526f 2440 65c07df2
2447 8166c1cc 2468 2f51d8dc 2471 ef6d2ad3 2472 5c3087d2 2474 ef6d2ad3
2475 2f51d8dc 2479 6478678e 2498 d11da85b 2525 b19d6c0a 2532 9f3f8a17
2552 085838c1 2566 5aaf5d66 2574 41211c7f 2581 529efe65 2585 da8bbeaa
2586 261c4a52 2587 b4027b70 2588 df8e4ada 2589 930dc02f 2607 a8bf0ccb
2619 1805a245 2622 d2a83ca7 2624 47bcec20 2670 4e8f9f4f 2672 dc7304b9
2676 542c752e 2678 8af14536 2679 24fdb2c0 2682 677bee02 2700 6809ad22
2705 dcce533f 2706 ee2e3efa 2709 e4e2b61b 2710 ed2350ca 2719 37442029
2725 fdb93622 2726 1e9444f9 2730 a3a7e93d 2733 menu 2747 character
"""
# When commentary continues after selection changes, preserve both observations.
REFERENTS = [
    (18, 21, "e3aaa79d", "LEGO approval while the weapon preview is up. Equipped body confirmed at 1616."),
    (42, 47, "05e56ee5", "TIE pilot transition"),
    (58, 58, "f7e6f127", "Closing assessment of Early Empire"),
    (72, 81, "1c6c05fa", "Beach LEGO discussion continues after returning to Gunner"),
    (86, 88, "b513fd54 e3aaa79d", "Two LEGO previews. Preserve both rigs."),
    (102, 109, "fd456de0", "Vader's Fist discussion spans Veteran comparisons"),
    (110, 113, "61b31723 cb7e9736", "Tactical and Parade share the same 22 non-cape units"),
    (123, 125, "23d0e15c 8c83c789", "Leg comment crosses from Mud Commando to Pyre"),
    (129, 132, "16eeb860 30e54b57", "Marshal to Royal Guard transition"),
    (138, 141, "ae5978b1 4a545f06", "Jumptrooper then Scarif Captain"),
    (142, 143, "a45385cd", "Demolition Trooper is the title at the arm complaint"),
    (144, 144, "26d572a4", "Storm Commando is the title at the approval"),
    (146, 148, "df8e4ada", "Equipped Tactical stays displayed during grid scrolling"),
    (161, 165, "8166c1cc", "Hoth silhouette in the Probe Recon slot"),
    (169, 173, "6478678e", "Standalone pilot in Deep-Space slot"),
    (174, 179, "d11da85b d2c578e1", "B-27 helmet and matching body. Only helmet present in preview cache."),
    (180, 183, "9f3f8a17", "Amber visor"),
    (184, 185, "085838c1", "501st helmet"),
    (197, 201, "47bcec20 55fd699b 289884f4", "Sanctioner and request for matching Scout armor and helmet"),
]
CROP = (1216, 365, 1904, 456)
FIRST, LAST = 1538, 2705


def mic_frame(samples: list[int], seconds: float, rate: int) -> int:
    target = round(seconds * rate)
    i = bisect_right(samples, target)
    require(0 < i < len(samples), "Comment outside capture")
    return i if target - samples[i - 1] <= samples[i] - target else i + 1


def review(out: Path, capture: Path, session: Path) -> dict:
    timeline = capture / "timeline.jsonl"
    transcript = capture / "whisper_transcript.json"
    profile, = session.rglob("ArmoryPreviewCache.profile")
    catalog = session / "catalogue/item-catalog.json"
    for path, sha in [
        (timeline, "f8cd4914fd28ad7e9d85992ddd5fe01f3f9f2a26767e7ac3dc55e030dfa77e6a"),
        (transcript, "5537e139d4fac1839a6a4097aa171757dfcdca9b138ee9a892bb0c4144d31586"),
        (profile, "db418bdc6668a345241c841ef0e3faa1d68c2ed040c7df37de4522a19cfa5f9a"),
        (catalog, "77077107bc28bb6e7c82daeb9a76717ddd23c4b13a28b1a13804883fa15666f8"),
    ]:
        require(V.digest(path) == sha, f"Re-review changed evidence {path}")
    frames = [json.loads(line) for line in timeline.read_text(encoding="utf-8").splitlines()]
    segments = [x for x in P.read(transcript)["segments"] if 18 <= x["index"] <= 214]
    require([s["index"] for s in segments] == list(range(18, 215)), "Transcript gap")
    samples = [r["micAudio"]["frames"] for r in frames]
    require(samples == sorted(samples), "Non-monotone audio clock")
    with wave.open(str(capture / "mic-voice.wav")) as mic:
        rate = mic.getframerate()
    words = iter(RUNS.split())
    runs = {int(n): key for n, key in zip(words, words, strict=True)}
    starts = list(runs)
    require(starts == sorted(starts) and starts[0] == FIRST, "Frame order")
    end = mic_frame(samples, segments[-1]["endSec"], rate)
    pack = A.r69()
    kits = A.selectors(pack)
    chosen = set(runs.values()) & kits.keys()
    require(set(runs.values()) - chosen == {"bridge", "menu", "LAS-12", "character"}, "Unknown ID")
    extra = {k for _, _, ids, _ in REFERENTS for k in ids.split()}
    evidence = A.describe(kits, chosen | extra, pack, A.Native())
    mix = {f"{r['itemId']:08x}": r["mixId"] for r in P.read(catalog)["items"]}
    profile_data = profile.read_bytes()
    require(b"\0" not in profile_data and profile_data.startswith(b"ArmoryPreviewCache2 25480438"),
            "Unexpected preview profile encoding")
    lines = profile_data.decode("ascii").splitlines()
    for k, item in evidence["kits"].items():
        token = f"{3 - item['kind']}:{mix[k]:016x}|"
        item["mixId"] = mix[k]
        item["previewProfileLine"] = lines.index(token) + 1 if token in lines else None
        item["seen"] = k in chosen
    crop_dir = out / "crops"
    crop_dir.mkdir(parents=True, exist_ok=True)

    def extract(n: int) -> tuple[dict, np.ndarray]:
        r = frames[n - 1]
        require(r["frame"] == n and r["file"] == f"frames/frame_{n:06d}.jpg", n)
        with Image.open(capture / r["file"]) as image:
            require(image.size == (2560, 720), image.size)
            crop = image.crop(CROP)
        path = crop_dir / f"frame_{n:06d}.png"
        crop.save(path, compress_level=1)
        key = runs[starts[bisect_right(starts, n) - 1]]
        row = dict(frame=n, localTime=r["localTime"], elapsedSec=r["elapsedSec"],
                   micSamples=samples[n - 1], crop=f"crops/{path.name}",
                   selection=key, inRequestedRange=n <= LAST)
        # A bright-glyph mask rejects the rotating model visible behind the text.
        band = np.asarray(crop.convert("L"))[24:44, 16:490].astype(np.float32)
        return row, np.clip((band - 165) / 60, 0, 1)

    with ThreadPoolExecutor(6) as pool:
        rows, masks = zip(*pool.map(extract, range(FIRST, end + 1)))
    diffs = np.abs(np.diff(masks, axis=0)).sum(axis=(1, 2))
    for n in range(1616, 2733):
        if diffs[n - FIRST - 1] > 300:
            require(n in runs or runs.get(n - 1) == "menu", f"New title at {n}")
    by_frame = {r["frame"]: r["selection"] for r in rows}
    notes = []
    for seg in segments:
        i = seg["index"]
        claimed = int(Path(seg["frame"]).stem.split("_")[1])
        a, mid, b = (mic_frame(samples, t, rate) for t in
                     (seg["startSec"], (seg["startSec"] + seg["endSec"]) / 2, seg["endSec"]))
        observed = list(dict.fromkeys(by_frame[n] for n in range(a, b + 1)))
        target = [key for key in observed if key in chosen]
        reason = "On screen during utterance" if target else "No garment selection"
        for lo, hi, ids, why in REFERENTS:
            if lo <= i <= hi:
                target, reason = ids.split(), why
        notes.append(dict(seg, originalSelection=by_frame[claimed], micStartFrame=a,
                          micMidFrame=mid, micEndFrame=b, micLocalTime=frames[mid - 1]["localTime"],
                          visible=observed, kitIds=target, basis=reason))
    render = out / "renders"
    render.mkdir(exist_ok=True)
    for j in range(0, len(starts), 32):
        batch = starts[j:j + 32]
        sheet = Image.new("RGB", (1500, 96 * ((len(batch) + 1) // 2)), "#15171c")
        for index, n in enumerate(batch):
            x, y = (index % 2) * 750, (index // 2) * 96
            with Image.open(crop_dir / f"frame_{n:06d}.png") as crop:
                sheet.paste(crop, (x + 60, y))
            ImageDraw.Draw(sheet).text((x + 2, y + 20), f"{n}\n{runs[n]}", fill="#ffdf60")
        sheet.save(render / f"titles-{j // 32 + 1}.png")
    return dict(build=25480438, revision="2026.12.20-r69", firstFrame=FIRST, lastFrame=LAST,
                micTailThrough=end, micRate=rate, cropBox=CROP, frameCount=LAST - FIRST + 1,
                evidence=[P.pin(p) for p in (timeline, transcript, profile, catalog, A.CATALOG)],
                method="Original Whisper fields retained. Match mic seconds to the nearest timeline "
                       "sample counter. Runs transcribed from title and subtitle crops and checked "
                       "against r69 US TEXT. B-01 variant IDs inferred from grid position and the "
                       "reverse order of session mix IDs, not runtime telemetry. Native dependencies "
                       "have null patch. Empty draw slots have no active material. Cape slot 1 excluded.",
                types={n: f"{h:016x}" for n, h in (("unit", A.UNIT), ("material", A.MAT), ("texture", A.TEX))},
                segments=notes, frames=rows, **evidence)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=A.STAGE)
    parser.add_argument("--capture", type=Path, default=A.CAPTURE)
    parser.add_argument("--session", type=Path, default=A.SESSION)
    args = parser.parse_args(argv)
    result = review(args.out, args.capture, args.session)
    A.save(args.out / "armory-playtest-census.json", result)
    print({k: len(result[k]) for k in ("frames", "segments", "kits", "units", "materials", "textures")})
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
