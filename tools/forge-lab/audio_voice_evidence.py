"""Offline search of the selected streamed dialogue in a game-only ambient recording."""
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


FAMILIES = {
    "seaf": ("Mission_SEAF_VO",),
    "extraction": ("Radio_Extraction_Pilot_VO", "Radio_Shuttle_Pilot_VO"),
    "control": ("Radio_Mission_Control_VO",),
    "admiral": ("Radio_Admiral_VO",),
    "eagle": ("Radio_Eagle_Pilot_VO",),
    "crew": ("Shiphub_Admiral_VO", "Shiphub_Service_Technician_VO", "Shiphub_Ship_Master_VO"),
    "player": ("helldiver_purist_VO", "helldiver_soldier_male1_VO",
               "helldiver_soldier_female1_VO", "helldiver_soldier_female2_VO"),
}


def inventory(folder, selection, family="seaf", version=None):
    manifest = json.loads((folder/"content.json").read_bytes())
    mode = selection["mode"]
    options = ",".join(sorted(k for k, v in selection["options"].items() if v))
    key = f"{selection['texture']}/{mode}/{options}"
    winners = [(rev, pack) for rev, pack in manifest["packs"].items() if key in pack["selectors"]]
    if len(winners) != 1:
        raise ValueError("Missing or ambiguous selector")
    rev, pack = winners[0]
    name = pack["selectors"][key]["lineList"]
    if Path(name).name != name or (version is not None and rev != version):
        raise ValueError("Wrong line inventory or release")
    if "catalogSha256" in pack or "lineListSha256" in pack:
        if (pack["catalogSha256"] != selection["catalogSha256"]
                or pack["lineListSha256"][name] != cap.identify(folder/name)):
            raise ValueError("Changed inventory or catalog")
    banks = {"content/audio/us/" + bank for bank in FAMILIES[family]}
    with gzip.open(folder/name, "rt", encoding="utf8") as f:
        lines = [r for r in csv.DictReader(f) if r["bank"] in banks]
    if {r["bank"] for r in lines} != banks:
        raise ValueError("Incomplete bank inventory")
    if not lines or any(r["mode"] != mode or not r["stream"] for r in lines):
        raise ValueError("Missing or unqualified stream inventory")
    return lines


def media(export, lines, skipped=None, native_data=None):
    wanted = {int(r["stream"], 16) for r in lines}
    owners = {}
    mains = (p for p in export.glob("*.patch_*") if p.name.split("_")[-1].isdigit())
    for p in sorted(mains, key=lambda p: int(p.name.split("_")[-1])):
        for row in V.parse_directory(p):
            if row[0] in wanted and row[1] == V.STREAM:
                owners[row[0]] = (p, row[3], row[8])
    result = {}
    native = None
    for line in lines:
        stream = int(line["stream"], 16)
        if line["streamOwner"] == "native" and stream not in owners:
            if native_data is None:
                if skipped is None:
                    raise ValueError("Missing native reference")
                skipped.append({k: line[k] for k in ("bank", "stream", "sha256", "eventIds", "media")})
                continue
            # Only the three reviewed original pilot routes in build 25480438.
            if line["stream"] not in {"3a56b668257659fc", "d994832667085e8f", "d7f3656fab013e27"}:
                raise ValueError("Unreviewed native stream")
            if native is None:
                native = V.N.NativeSlim(native_data)
            row, parts = native.resource("7c221cf5b12213ac", stream, V.STREAM)
            block, size = parts[1], row[8]
        else:
            if stream not in owners:
                raise ValueError("Selected stream missing")
            p, start, size = owners[stream]
            if p.name != line["streamOwner"]:
                raise ValueError("Stream owner changed")
            with p.with_suffix(p.suffix+".stream").open("rb") as f:
                f.seek(start)
                block = f.read(size)
        sha = V.sha256_bytes(block)
        if len(block) != size or sha != line["sha256"]:
            raise ValueError("Stream bytes differ from audited inventory")
        result.setdefault(sha, (block, []))[1].append(dict(media=line["media"], events=line["eventIds"],
                                                           state=line["state"], bank=line["bank"],
                                                           stream=line["stream"], owner=line["streamOwner"]))
    return result


def score(sha, aliases, ref, frames, coarse, fine, controls, gaps):
    if len(controls) < 2:
        raise ValueError("Insufficient control waveforms")
    row = dict(sha256=sha, aliases=aliases, duration=len(ref)/48000, matched=False)
    if len(ref) < 12000 or len(ref) > frames:
        return dict(row, skipped="outside capture duration or below 250 ms")
    if any(len(stream) < len(ref)//6 - 1 for stream in controls.values()):
        return dict(row, skipped="short control")
    row["coarse"] = compare(coarse, ref, "relay")
    if row["coarse"]["ncc"] < .25:
        return row
    evidence = compare(fine, ref, "hmg")
    negatives = {key: compare(stream, ref, "hmg") for key, stream in controls.items()}
    barrier = max([evidence["reverse"]]+[max(r["reverse"], r["ncc"]) for r in negatives.values()])
    start = round(evidence["seconds"] * 48000)
    if any(a < start + len(ref) and b > start for a, b in gaps):
        return dict(row, skipped="capture edge gap")
    row.update(fine=evidence, controls=negatives, margin=evidence["ncc"] - barrier,
               matched=evidence["ncc"] >= .6 and evidence["ncc"] > barrier + .08 and
               abs(row["coarse"]["seconds"] - evidence["seconds"]) < .005)
    return row


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for flag in ("capture", "catalog", "launcher-dir", "decoder", "content", "out"):
        ap.add_argument("--"+flag, type=Path, required=True)
    ap.add_argument("--control", type=Path, action="append", required=True)
    ap.add_argument("--pid", type=int, required=True)
    ap.add_argument("--session", required=True)
    ap.add_argument("--family", choices=sorted(FAMILIES), default="seaf")
    ap.add_argument("--native-data", type=Path, help="Offline native build 25480438 data for pilot fallback")
    ap.add_argument("--workers", type=int, choices=(1, 2), default=1)
    args = ap.parse_args()
    meta = json.loads(args.capture.with_suffix(".json").read_bytes())
    if (meta["pid"] != args.pid or meta["session"] != args.session or meta["kind"] != "continuous"
            or meta["status"] != "complete" or not meta.get("sha256")
            or meta.get("callbackErrors") or meta.get("callbackStatuses") or args.out.exists()):
        ap.error("Verify session, completed continuous capture and fresh report path")
    stats = cap.validate(args.capture, meta, meta)
    selection = V.R.verify_launcher_export(args.catalog, args.launcher_dir, V.selection_entries)
    version = json.loads(args.catalog.read_bytes())["pack"]["version"]
    lines = inventory(args.content, selection, args.family, version)
    skipped = []
    samples = media(args.launcher_dir, lines, skipped, args.native_data)
    if not samples:
        ap.error("No exported media for this family")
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
        return score(sha, aliases, ref, len(source), coarse, fine, controls, meta["gaps"])

    with ThreadPoolExecutor(max_workers=args.workers) as workers:
        checks = list(workers.map(scan, samples.items()))
    hits = [row for row in checks if row["matched"]]
    cap.publish(args.out, dict(selection=selection, stats=stats, decoder=cap.identify(args.decoder),
                               entries=len(lines), distinct=len(samples), matched=len(hits),
                               family=args.family, nativeNotScanned=skipped, session=args.session, pid=args.pid,
                               inventory=cap.identify(args.content/"content.json"),
                               checks=checks, exploratory=True, runtimeAccepted=False))
    print(len(hits), "waveforms matched out of", len(samples))
    return 0 if hits else 1


if __name__ == "__main__":
    raise SystemExit(main())
