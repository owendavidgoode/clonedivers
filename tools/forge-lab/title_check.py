"""Compare guarded title evidence with a verified, mode-specific launcher export."""
import argparse
import json
from pathlib import Path
import re
import struct

import numpy as np

import audio_evidence as ev
import audit_pack_audio_content as content
import record_game_audio as recorder

V = content.V
HZ = 2000


def reference(catalog, folder):
    selection = V.R.verify_launcher_export(catalog, folder, V.selection_entries)
    resources, owners = {}, {}
    keys = {content.MOVIE, content.INTRO_AUDIO, content.INTRO_BANK, content.CAPTIONS}
    files = [p for p in folder.iterdir() if re.fullmatch(r"\.patch_\d+", p.suffix)]
    for file in sorted(files, key=lambda p: int(p.suffix[7:])):
        for row in V.parse_directory(file):
            key = row[:2]
            if key not in keys:
                continue
            stream = int(key in (content.MOVIE, content.INTRO_AUDIO))
            with Path(str(file) + (".stream" if stream else "")).open("rb") as src:
                src.seek(row[2+stream])
                resources[key] = src.read(row[7+stream])
            owners[f"{key[0]:016x}"] = file.name
    summary = content.intro_summary(resources, selection["mode"] == "empire")
    wem = resources[content.INTRO_AUDIO]
    if (wem[:4] != b"RIFF" or wem[8:16] != b"WAVEfmt " or wem[56:60] != b"data"
            or struct.unpack_from("<I", wem, 60)[0]+64 != len(wem)
            or struct.unpack_from("<HHIIHH", wem, 20) != (65534, 2, 48000, 192000, 4, 16)):
        raise ValueError("Unexpected pinned WEM format")
    pcm = np.frombuffer(wem, "<i2", offset=64).reshape(-1, 2)
    return dict(selection=selection, owners=owners, **summary), ev.reduce_pcm(pcm.mean(1), "relay")


def soundtrack(signal, template):
    # Find the entire film, then independently require each second in order with <=25 ms drift.
    scores = ev.correlation(signal, template)
    at = int(np.argmax(scores))
    reverse = float(ev.correlation(signal, template[::-1]).max())
    windows, lags = [], []
    for i in range(0, len(template)//HZ*HZ, HZ):
        begin = max(0, at+i-50)
        part = ev.correlation(signal[begin:at+i+HZ+50], template[i:i+HZ])
        windows.append(round(float(part.max()), 5))
        lags.append(round((begin+int(part.argmax())-at-i)*1000/HZ, 2))
    weak = [i for i, score in enumerate(windows) if score < .30]
    start, stop = at/HZ, (at+len(template))/HZ
    matched = (bool(windows) and not weak and scores[at] >= max(.45, reverse+.20)
               and start >= .5 and stop+.5 <= len(signal)/HZ)
    return dict(startSec=start, stopSec=stop, forward=float(scores[at]), reverse=reverse,
                weakSeconds=weak, perSecond=windows, lagMs=lags, audioMatched=bool(matched))


def pictures(root, meta, result):
    if not re.fullmatch("[0-9a-f]{32}", meta["captureId"]):
        raise ValueError("Unexpected frame directory")
    folder = root / meta["captureId"]
    if folder.resolve() != folder.absolute():
        raise ValueError("Unexpected frame path")
    frames = []
    for i, shot in enumerate(meta["shots"]):
        if shot["image"] != f"{i:03d}.png":
            raise ValueError("Invalid shot order")
        file = folder / shot["image"]
        with file.open("rb") as f:
            head = f.read(24)
        if (file.is_symlink() or recorder.identify(file) != shot["sha256"]
                or head[:8] != b"\x89PNG\r\n\x1a\n" or list(struct.unpack(">II", head[16:])) != shot["size"]):
            raise ValueError("Frame changed after capture")
        begin, end = [(shot[k]-meta["startNs"])/1e9 for k in ("startNs", "stopNs")]
        if end < begin or (frames and frames[-1][1] > begin):
            raise ValueError("Invalid frame timing")
        frames.append((begin, end, file.name, shot["sha256"]))
    start, stop = result["startSec"], result["stopSec"]
    before = [row for row in frames if row[1] <= start]
    after = [row for row in frames if row[0] >= stop]
    inside = [row for row in frames if row[0] >= start and row[1] <= stop]
    review = before[-1:]+inside+after[:1]
    ok = bool(before and after and len({row[3] for row in inside}) >= 5
              and all(b[1]-a[0] <= 3 for a, b in zip(review, review[1:])))
    return dict(frameCoverage=ok, folder=folder.name,
                review=[dict(firstSec=a, lastSec=b, name=name) for a, b, name, _ in review])


def continuity(meta, result):
    # Keep padded or interrupted intervals visible even if a strong template
    # remains audible on either side. Never promote partial diagnostics.
    first, last = result["startSec"]-.5, result["stopSec"]+.5
    gaps = [(a/ev.RATE, b/ev.RATE) for a, b in meta["gaps"]]
    breaks = [p/ev.RATE for p in meta["discontinuities"]]
    inside = [(a, b) for a, b in gaps if a < last and b > first]
    interrupted = [t for t in breaks if first <= t < last]
    return dict(status=meta["status"], gapsSec=gaps, discontinuitiesSec=breaks,
                gapsNearFilm=inside, interruptionsNearFilm=interrupted,
                intervalUnbroken=not inside and not interrupted)


def compare(path, mode, session, pid, template):
    meta = json.loads(path.with_suffix(".json").read_bytes())
    if (not session or type(pid) is not int or pid <= 0 or meta["session"] != session or meta["pid"] != pid
            or meta["mode"] != mode or meta["status"] not in ("complete", "partial") or meta["evidence"] != "title"
            or meta["kind"] != "continuous" or not meta.get("sha256")
            or Path(meta["run"])/"audio" != path.absolute().parent):
        raise ValueError("Wrong title recording")
    partial = meta["status"] == "partial"
    if partial != path.name.endswith(".partial.wav") or partial != bool(recorder.continuity_error(meta)):
        raise ValueError("Title diagnostic status mismatch")
    if partial:
        recorder.inspect_route(path, meta, meta)
    else:
        recorder.validate(path, meta, meta)
    result = soundtrack(ev.reduce_pcm(ev.read(path).mean(1), "relay"), template)
    frames = pictures(path.parent, meta, result)
    timing = continuity(meta, result)
    candidate = result["audioMatched"] and frames["frameCoverage"] and timing["intervalUnbroken"]
    return dict(**result, **frames, **timing, evidenceReady=candidate and not partial,
                intervalCandidate=candidate, captureSha256=meta["sha256"], clippedSamples=meta["clipped"])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("catalog", "launcher-dir", "out"):
        p.add_argument("--"+name, type=Path, required=True)
    p.add_argument("--capture", type=Path)
    p.add_argument("--session")
    p.add_argument("--pid", type=int)
    args = p.parse_args()
    if bool(args.capture) != bool(args.pid and args.session) or (not args.capture and (args.pid or args.session)):
        p.error("Supply --capture, --session and --pid together for runtime analysis")
    report, template = reference(args.catalog, args.launcher_dir)
    report.update(runtimeAccepted=False, visualReviewRequired=True)
    if args.capture:
        report["playback"] = compare(args.capture, report["selection"]["mode"], args.session, args.pid, template)
    recorder.publish(args.out, report)
    if args.capture and not report["playback"]["evidenceReady"]:
        raise SystemExit("Incomplete title evidence. Review the output before repeating QA.")


if __name__ == "__main__":
    main()
