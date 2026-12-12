"""Offline search of the active streamed Mission_SEAF_VO lines in a game-only ambient recording."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import gzip
import json
from pathlib import Path
import subprocess
import tempfile

import audio_evidence as ev

V = ev.V
cap = ev.recorder


def compare(source, ref, kind):
    rate = 8000 if kind == "hmg" else 2000
    t = ev.reduce_pcm(ref, kind)
    s = ev.correlation(source, t)
    anti = ev.correlation(source, -t[::-1] if kind == "hmg" else t[::-1])
    return dict(seconds=int(s.argmax()) / rate, ncc=float(s.max()), reverse=float(anti.max()))


def inventory(folder, selection):
    manifest = json.loads((folder/"content.json").read_bytes())
    mode = selection["mode"]
    options = ",".join(sorted(k for k, v in selection["options"].items() if v))
    key = f"{selection['texture']}/{mode}/{options}"
    winners = [r["selectors"][key]["lineList"] for r in manifest["packs"].values() if key in r["selectors"]]
    if len(winners) != 1 or Path(winners[0]).name != winners[0]:
        raise ValueError("Missing or ambiguous selector")
    with gzip.open(folder/winners[0], "rt", encoding="utf8") as f:
        lines = [r for r in csv.DictReader(f) if r["bank"] == "content/audio/us/Mission_SEAF_VO"]
    if not lines or any(r["mode"] != mode or not r["stream"] for r in lines):
        raise ValueError("Missing or unqualified stream inventory")
    return lines


def media(export, lines):
    wanted = {int(r["stream"], 16) for r in lines}
    owners = {}
    mains = (p for p in export.glob("*.patch_*") if p.name.split("_")[-1].isdigit())
    for p in sorted(mains, key=lambda p: int(p.name.split("_")[-1])):
        for row in V.parse_directory(p):
            if row[0] in wanted and row[1] == V.STREAM:
                owners[row[0]] = (p, row[3], row[8])
    result = {}
    for line in lines:
        p, start, size = owners[int(line["stream"], 16)]
        if p.name != line["streamOwner"]:
            raise ValueError("Stream owner changed")
        with p.with_suffix(p.suffix+".stream").open("rb") as f:
            f.seek(start)
            block = f.read(size)
        sha = V.sha256_bytes(block)
        if len(block) != size or sha != line["sha256"]:
            raise ValueError("Stream bytes differ from audited inventory")
        result.setdefault(sha, (block, []))[1].append(dict(media=line["media"], events=line["eventIds"],
                                                           state=line["state"]))
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for flag in ("capture", "catalog", "launcher-dir", "decoder", "content", "out"):
        ap.add_argument("--"+flag, type=Path, required=True)
    ap.add_argument("--control", type=Path, action="append", required=True)
    ap.add_argument("--pid", type=int, required=True)
    ap.add_argument("--session", required=True)
    args = ap.parse_args()
    meta = json.loads(args.capture.with_suffix(".json").read_bytes())
    if (meta["pid"] != args.pid or meta["session"] != args.session or meta["kind"] != "continuous"
            or meta["status"] != "complete" or args.out.exists()):
        ap.error("Verify session, completed continuous capture and fresh report path")
    stats = cap.validate(args.capture, meta, meta)
    selection = V.R.verify_launcher_export(args.catalog, args.launcher_dir, V.selection_entries)
    lines = inventory(args.content, selection)
    samples = media(args.launcher_dir, lines)
    source = ev.read(args.capture).mean(1)
    coarse, fine = (ev.reduce_pcm(source, kind) for kind in ("relay", "hmg"))
    controls = {cap.identify(p): ev.reduce_pcm(ev.read(p).mean(1), "hmg") for p in args.control}
    if stats["sha256"] in controls or len(controls) < 2:
        ap.error("Use two or more independent controls")
    args.out.parent.mkdir(parents=True, exist_ok=True)

    def scan(item):
        sha, (block, aliases) = item
        with tempfile.TemporaryDirectory(dir=args.out.parent) as temp:
            p = Path(temp)/"line.wem"
            w = p.with_suffix(".wav")
            p.write_bytes(block)
            subprocess.run([str(args.decoder.resolve()), "-i", "-o", str(w), str(p)],
                           capture_output=True, check=True, timeout=15)
            ref = ev.read(w, reference=True)
        row = dict(sha256=sha, aliases=aliases, duration=len(ref)/48000, matched=False)
        if len(ref) < 12000 or len(ref) > len(source):
            return row
        row["coarse"] = compare(coarse, ref, "relay")
        if row["coarse"]["ncc"] < .25:
            return row
        evidence = compare(fine, ref, "hmg")
        negatives = {key: compare(stream, ref, "hmg") for key, stream in controls.items()}
        barrier = max([evidence["reverse"]]+[max(r["reverse"], r["ncc"]) for r in negatives.values()])
        row.update(fine=evidence, controls=negatives,
                   matched=evidence["ncc"] >= .6 and evidence["ncc"] > barrier + .08 and
                   abs(row["coarse"]["seconds"] - evidence["seconds"]) < .005)
        return row

    with ThreadPoolExecutor(max_workers=2) as workers:
        checks = list(workers.map(scan, samples.items()))
    hits = [row for row in checks if row["matched"]]
    cap.publish(args.out, dict(selection=selection, stats=stats, decoder=cap.identify(args.decoder),
                               entries=len(lines), distinct=len(samples), matched=len(hits),
                               checks=checks, exploratory=True, runtimeAccepted=False))
    print(len(hits), "waveforms matched out of", len(samples))
    return 0 if hits else 1


if __name__ == "__main__":
    raise SystemExit(main())
