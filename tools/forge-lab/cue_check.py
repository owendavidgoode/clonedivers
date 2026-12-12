"""Local cue-level timing report for a single private capture and its independent control."""
import argparse
import json
from pathlib import Path

import numpy as np

import audio_evidence as ev
import record_game_audio as recorder

PERSONAL = "Personal shield pack"
ROLES = {18511614: "activation", 106073361: "repeating hum", 49360412: "shared layer"}


def independent(path, other, kind):
    positive, negative = [json.loads(p.with_suffix(".json").read_bytes()) for p in (path, other)]
    for p, meta in ((path, positive), (other, negative)):
        if (p.absolute().parent != Path(meta["run"])/"audio" or not meta.get("sha256")
                or meta.get("callbackErrors") or meta["status"] != "complete"
                or any(meta[k] != positive[k] for k in (*recorder.FIELDS, "game"))):
            raise ValueError("Unbound or incomplete recording")
    if positive["kind"] != "triggered" or max(positive["startNs"], negative["startNs"]) < min(
            positive["stopNs"], negative["stopNs"]):
        raise ValueError("Expected a marked action and non-overlapping control")
    if negative["kind"] == "continuous" and "evidence" not in negative:
        return "background"
    if kind == "relay" and negative["kind"] == "triggered":
        recorder.timeline(other, PERSONAL, 43)
        return "personal pack"
    raise ValueError("Wrong negative control")


def cluster(matches):
    # Similar templates can peak on the same shot. Never count them as independent shots.
    hits = sorted((h["seconds"], h["ncc"], int(mid)) for mid, rows in matches.items() for h in rows)
    groups = []
    for t, score, mid in hits:
        if not groups or t-groups[-1][0][0] > .015:
            groups.append([])
        groups[-1].append((t, score, mid))
    result = []
    for group in groups:
        ranked = sorted(group, key=lambda h: h[1], reverse=True)
        t, score, mid = ranked[0]
        distinct = len(group) == 1 or score-ranked[1][1] > .08
        result.append(dict(seconds=t, ncc=score, strongest=mid, ambiguous=not distinct,
                           coincident=[hit[2] for hit in ranked]))
    return result


def level(x):
    # These are mix levels, never isolated emitter gains.
    peak = float(abs(x).max())
    rms = float(np.sqrt(np.mean(x*x)))
    return dict(seconds=len(x)/ev.RATE, rmsDbfs=round(20*np.log10(rms/32768), 2) if rms else None,
                peak=peak, clippedSamples=int(((x == -32768) | (x == 32767)).sum()))


def summarize(kind, comparison, x, start, end):
    accepted = comparison["matched"]
    rows = []
    for mid, pos in comparison["positive"].items():
        pre, neg = [comparison[k][mid]["forward"][0]["ncc"] for k in ("preTrigger", "wrongEvent")]
        reverse = pos["reverse"][0]["ncc"]
        best = pos["forward"][0]["ncc"]
        rows.append(dict(media=int(mid), role=ROLES.get(int(mid), "variant"), best=best, pre=pre,
                         negative=neg, reverse=reverse, margin=round(best-max(pre, neg, reverse), 6),
                         offsets=sorted(round(h["seconds"]-start, 6) for h in accepted.get(mid, []))))
    result = dict(cues=rows, mixBefore=level(x[:round(start*ev.RATE)]),
                  mixDuring=level(x[round(start*ev.RATE):round(end*ev.RATE)]),
                  mixAfter=level(x[round(end*ev.RATE):round((end+1)*ev.RATE)]) if end+1 <= len(x)/ev.RATE else None,
                  visualReviewRequired=True, listeningAccepted=False, specificEventProved=False)
    if kind == "relay":
        hum = sorted(h["seconds"] for h in accepted.get(106073361, []))
        gaps = [round(b-a, 6) for a, b in zip(hum, hum[1:])]
        activation = [h["seconds"] for h in accepted.get(18511614, [])]
        ordered = any(t < a and abs(b-a-4.011) < .03
                      for t in activation for a, b in zip(hum, hum[1:]))
        result.update(humIntervals=gaps, activationThenLoop=ordered,
                      impactVerified=False, shutdownVerified=False, colorVerified=False)
    else:
        groups = cluster(accepted)
        result.update(onsetGroups=groups,
                      strongestUnambiguous=sorted({g["strongest"] for g in groups if not g["ambiguous"]}),
                      reloadVerified=False, tailVerified=False)
        if "exploratoryAttack" in comparison:
            result["exploratoryOnsets"] = cluster(comparison["exploratoryAttack"]["matched"])
    return result


def analyze(args):
    kind = args.kind
    tones = ev.isolation(*args.tones)
    source, refs = ev.references(args.launcher_dir, args.catalog, args.decoder, kind, args.out.parent)
    if args.replay:
        if source["selection"]["mode"] != "commandos":
            raise ValueError("Historical replay requires Commandos")
        data = ev.replay(args.replay, kind, refs)
        start, end = (32, 53) if kind == "relay" else (41, 47)
        x = ev.read(args.replay/f"clones-{kind}.wav")
        control, present = "historical", data["regressionPassed"]
    else:
        control = independent(args.capture, args.negative, kind)
        data = ev.observed(args, refs, source)
        start, end = data["times"]["trigger"], data["windowEnd"]
        if start < 5 or (kind == "relay" and end-start < 18):
            raise ValueError("Insufficient pre-trigger or relay observation time")
        x = ev.read(args.capture)
        present = data["evidencePresent"]
    summary = summarize(kind, data, x, start, end)
    if kind == "relay":
        present = present and summary["activationThenLoop"]
    return dict(kind=kind, historical=bool(args.replay), scene=args.scene, control=control,
                status="matched" if present else "inconclusive", toneIsolation=tones,
                references=source, summary=summary, comparison=data, runtimeAudioAccepted=False)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("launcher-dir", "catalog", "decoder", "out", "replay", "capture", "negative"):
        p.add_argument("--"+name, type=Path, required=name in ("launcher-dir", "catalog", "decoder", "out"))
    p.add_argument("--kind", choices=ev.EVENTS, required=True)
    p.add_argument("--tones", type=Path, nargs=2, required=True)
    p.add_argument("--pid", type=int)
    p.add_argument("--session")
    p.add_argument("--scene", choices=("quiet", "crowded", "unknown"), default="unknown")
    args = p.parse_args()
    live = args.capture, args.negative, args.pid, args.session
    if (args.replay and any(live)) or (not args.replay and not all(live)):
        p.error("Choose --replay or supply --capture --negative --pid --session")
    if args.out.exists():
        p.error("Use a fresh report path")
    report = analyze(args)
    recorder.publish(args.out, report)
    print(args.out, report["status"])
    return int(report["status"] != "matched")


if __name__ == "__main__":
    raise SystemExit(main())
