"""Replay pinned controls or compare one isolated timed recording with its exported Wwise bank."""
from __future__ import annotations

import argparse
import importlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

import numpy as np

import record_game_audio as recorder

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
V = importlib.import_module("verify-wwise-audibility")
RATE = 48000
EVENTS = {
    "relay": ("FX-12 Shield Generator Relay", 22, 0xE8A04C9D4EC99F36, (18511614, 106073361, 49360412)),
    "hmg": ("DC-15LE Heavy Repeater", 32, 0x9FBB55F24F28CA7B,
            (343577731, 29742087, 16176572, 32541924, 430289425)),
}
EMPIRE_HMG = "FWMB-10K Heavy Repeating Blaster"
EMPIRE_HMG_BANK = "7c43b1e56c8217dedae327584231d1a8a701f35b0c7b89ae10babcd40a23f033"
EMPIRE_FRAMES = (33024, 32639, 35312, 39168, 43264)
# Regression thresholds fixed on known r30 positives and unrelated controls.
# 49360412 is reported only. It does not prove a termination.
LIMITS = {"relay": .32, "hmg": .60}


def read(path, *, reference=False):
    with wave.open(str(path), "rb") as w:
        channels, rate = w.getnchannels(), w.getframerate()
        if w.getsampwidth() != 2 or (not reference and (rate, channels) != (RATE, 2)):
            raise ValueError("Wrong audio format")
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, channels).astype(float)
        if len(x) != w.getnframes() or not len(x) or np.abs(x).max() <= 2:
            raise ValueError("Silent or unavailable route")
        if reference:
            return np.interp(np.arange(0, len(x), rate/RATE), np.arange(len(x)), x.mean(1))
        return x


def isolation(left, right):
    """Both independent simultaneous tones must dominate on their own two channels."""
    if recorder.identify(left) == recorder.identify(right):
        raise ValueError("Tone captures are identical")
    evidence = []
    for path, target, other in ((left, 440, 880), (right, 880, 440)):
        x = read(path)
        if len(x) < RATE:
            raise ValueError("Tone recording too short")
        fft = abs(np.fft.rfft(x[-RATE:], axis=0)) / (RATE / 2)
        if (np.any(fft.argmax(axis=0) != target) or fft[target].min() < 10
                or np.any(fft[other] >= .01 * fft[target])):
            raise ValueError("Wrong, silent or shared process route")
        evidence.append(dict(sha256=recorder.identify(path), frequency=target,
                             target=fft[target].tolist(), foreign=fft[other].tolist()))
    return evidence


def references(export, catalog, decoder, kind, work):
    selection = V.R.verify_launcher_export(catalog, export, V.selection_entries)
    if selection["mode"] not in ("clonedivers", "commandos", "empire"):
        raise ValueError("Unsupported selection")
    empire_hmg = kind == "hmg" and selection["mode"] == "empire"
    _, _, bid, ids = EVENTS[kind]
    winner = None
    for path in sorted((p for p in export.glob("*.patch_*") if p.name.split("_")[-1].isdigit()),
                       key=lambda p: int(p.name.split("_")[-1])):
        for row in V.parse_directory(path):
            if row[:2] == (bid, V.BANK):
                with path.open("rb") as f:
                    f.seek(row[2])
                    winner = path.name, f.read(row[7])
    if not winner:
        raise ValueError("No winning bank")
    patch, bank = winner
    pins = {"relay": "f2aec2edce8c9f35cc02a8dc053d58080d236820fecb1a742a01e183cd37c4de",
            "hmg": "0b1cfdcfd5cfe9d1b9da3f5bba5ecd56cb279476e99f8f25642df6026a18548b"}
    if empire_hmg:
        pins["hmg"] = EMPIRE_HMG_BANK
    if V.sha256_bytes(bank) != pins[kind]:
        raise ValueError("Bank changed. Recalibrate thresholds on independent controls")
    media = V.A.media(V.A.chunks(bank))
    values = {mid: V.sha256_bytes(raw) for mid, raw in media.items()}
    report = dict(selection=selection, patch=patch, bankId=f"{bid:016x}", bankSha256=V.sha256_bytes(bank),
                  decoderSha256=recorder.identify(decoder), variants={})
    report.update(item=EMPIRE_HMG if empire_hmg else EVENTS[kind][0], itemType=EVENTS[kind][1],
                  calibration="exploratory Empire" if empire_hmg else "pinned controls")
    refs = {}
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        for mid in ids:
            source = Path(tmp) / f"{mid}.wem"
            target = source.with_suffix(".wav")
            source.write_bytes(media[mid])
            subprocess.run([str(decoder.resolve()), "-i", "-o", str(target), str(source)],
                           check=True, capture_output=True, timeout=15)
            refs[mid] = read(target, reference=True)
            report["variants"][mid] = {"sha256": values[mid], "length48k": len(refs[mid]),
                                       "aliases": sorted(k for k, v in values.items() if v == values[mid])}
    if len(set(values[mid] for mid in ids)) != len(ids):
        raise ValueError("Reference variants are no longer independent")
    if kind == "hmg" and tuple(map(len, refs.values())) != (EMPIRE_FRAMES if empire_hmg else (9600,)*5):
        raise ValueError("HMG reference durations differ from the selected bank")
    return report, refs


def correlation(x, t):
    n = len(t)
    if len(x) < n or n < 2:
        raise ValueError("Window shorter than reference")
    t = t - t.mean()
    energy = np.linalg.norm(t)
    if energy < 1:
        raise ValueError("Silent reference")
    size = 1 << (len(x) + n - 1).bit_length()
    c = np.r_[0, np.cumsum(x)]
    cc = np.r_[0, np.cumsum(x*x)]
    den = np.sqrt(np.maximum(0, cc[n:] - cc[:-n] - (c[n:] - c[:-n])**2 / n))
    dots = np.fft.irfft(np.fft.rfft(t[::-1], size) * np.fft.rfft(x, size), size)[n-1:len(x)]
    return np.divide(dots, den * energy, out=np.zeros_like(den), where=den > 2*np.sqrt(n))


def reduce_pcm(x, kind):
    factor = 24 if kind == "relay" else 6
    y = x[:len(x)//factor*factor].reshape(-1, factor).mean(1)
    return y if kind == "relay" else np.diff(y)


def peaks(x, t, kind, offset):
    hz, sep = (2000, 3600) if kind == "relay" else (8000, 1000)
    tracks = x.T if kind == "relay" else [x.mean(1)]
    tracks = [reduce_pcm(track, kind) for track in tracks]
    t = reduce_pcm(t, kind)
    result = {}
    for label, template in (("forward", t), ("reverse", t[::-1] if kind == "relay" else -t[::-1])):
        scores = np.stack([correlation(track, template) for track in tracks])
        hits = []
        for _ in range(12):
            channel, i = np.unravel_index(scores.argmax(), scores.shape)
            score = scores[channel, i]
            if hits and score < LIMITS[kind]:
                break
            hits.append(dict(ncc=round(float(score), 6), seconds=round(offset+float(i)/hz, 6),
                             channel=int(channel) if kind == "relay" else "mono"))
            scores[:, max(0, i-sep):i+sep] = -1
        result[label] = hits
    return result


def window(x, kind, refs, start, end):
    if not 0 <= start < end <= len(x)/RATE:
        raise ValueError("Window outside recording")
    part = x[round(start*RATE):round(end*RATE)]
    return {mid: peaks(part, t, kind, start) for mid, t in refs.items()}


def matches(kind, positive, *controls):
    passed = {}
    for mid, row in positive.items():
        barrier = max([row["reverse"][0]["ncc"]] + [negative[mid]["forward"][0]["ncc"] for negative in controls])
        accepted = [hit for hit in row["forward"] if hit["ncc"] >= LIMITS[kind] and hit["ncc"] > barrier + .08]
        if kind == "relay" and mid == 106073361:
            times = sorted(hit["seconds"] for hit in accepted)
            if not any(abs(b-a-4.011) < .03 for a, b in zip(times, times[1:])):
                continue
        if accepted:
            passed[mid] = accepted
    return passed


def replay(folder, kind, refs):
    known = {"relay": ("clones-relay.wav", "bf6c9f9f4e23da13f6696a556e902a03c42bc5eb5f43468e97d378e09d22987b"),
             "hmg": ("clones-hmg.wav", "1cf5d9293d1c93b38b49b416af8fdf2c4d7581bf55747406f51efb39435efda5")}
    name, digest = known[kind]
    clip = folder / name
    if recorder.identify(clip) != digest:
        raise ValueError("Historical positive recording changed")
    x = read(clip)
    wrong_file = folder / ("bridge.wav" if kind == "relay" else "ground.wav")
    wrong = read(wrong_file)
    wrong_event = window(wrong, kind, refs, 0, len(wrong)/RATE)
    if kind == "relay":
        pre = window(x, kind, refs, 0, 23)
        positive = window(x, kind, refs, 32, 53)
    else:
        pre = window(x, kind, refs, 0, 20)
        positive = window(x, kind, refs, 41, 47)
    accepted = matches(kind, positive, pre, wrong_event)
    report = dict(sha256=digest, preTrigger=pre, wrongEvent=wrong_event, wrongSha256=recorder.identify(wrong_file),
                  positive=positive, matched=accepted, peak=int(abs(x).max()), clipped=int(((x == -32768) | (x == 32767)).sum()))
    if kind == "relay":
        report["regressionPassed"] = (18511614 in accepted and 106073361 in accepted
                                      and not matches(kind, pre) and not matches(kind, wrong_event))
    else:
        later = window(x, kind, refs, 87, 90)
        report.update(overlap=later, regressionPassed=len(accepted) == 5 and len(matches(kind, later, pre, wrong_event)) >= 2
                      and not matches(kind, pre) and not matches(kind, wrong_event))
    return report


PERSONAL = "Personal shield pack"


def independent(path, other, kind):
    positive, negative = [json.loads(p.with_suffix(".json").read_bytes()) for p in (path, other)]
    for p, meta in ((path, positive), (other, negative)):
        if (p.absolute().parent != Path(meta["run"])/"audio" or not meta.get("sha256")
                or meta.get("callbackErrors") or meta.get("callbackStatuses") or meta["status"] != "complete"
                or not meta.get("captureId")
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


def observed(args, refs, source):
    control = independent(args.capture, args.negative, args.kind)
    item, item_type = source["item"], source["itemType"]
    marks = recorder.timeline(args.capture, item, item_type)
    manifest = json.loads(args.capture.with_suffix(".json").read_text())
    if manifest["pid"] != args.pid or manifest["session"] != args.session:
        raise ValueError("Capture does not belong to requested session")
    neg = json.loads(args.negative.with_suffix(".json").read_text())
    if (neg["status"] != "complete" or neg["captureId"] == manifest["captureId"]
            or neg["sha256"] == manifest["sha256"]):
        raise ValueError("Missing independent negative")
    recorder.validate(args.negative, neg, manifest)
    x, wrong = read(args.capture), read(args.negative)
    pre = window(x, args.kind, refs, 0, marks["trigger"])
    # A03 stop marks the end of the observed action. Keep the recording tail
    # for the relay ramp and repeated hum. This cannot establish expiration.
    tail = 18 if args.kind == "relay" else 1
    end = min(len(x)/RATE, marks["stop"] + tail)
    positive = window(x, args.kind, refs, marks["trigger"], end)
    negative = window(wrong, args.kind, refs, 0, len(wrong)/RATE)
    accepted = matches(args.kind, positive, pre, negative)
    ok = (18511614 in accepted and 106073361 in accepted) if args.kind == "relay" else bool(accepted)
    for hits in accepted.values():
        for hit in hits:
            hit["audioNs"] = manifest["startNs"] + round(hit["seconds"] * 1e9)
    result = dict(capture=manifest, control=control, times=marks, windowEnd=end, positive=positive, preTrigger=pre, wrongEvent=negative,
                wrongSha256=neg["sha256"], matched=accepted, evidencePresent=ok and
                not matches(args.kind, pre) and not matches(args.kind, negative))
    if item == EMPIRE_HMG:
        # The longer Empire tails can overlap other emitters. Report the first
        # 200 ms separately, never promote a partial match to full evidence.
        short = {k: t[:9600] for k, t in refs.items()}
        burst = window(x, args.kind, short, marks["trigger"], end)
        background = window(x, args.kind, short, 0, marks["trigger"])
        wrong_burst = window(wrong, args.kind, short, 0, len(wrong)/RATE)
        result["exploratoryAttack"] = dict(matched=matches("hmg", burst, background, wrong_burst),
                                            positive=burst, preTrigger=background, wrongEvent=wrong_burst)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tones", type=Path, nargs=2, required=True, metavar=("TONE440", "TONE880"))
    parser.add_argument("--launcher-dir", type=Path, required=True)
    parser.add_argument("--catalog", type=Path, required=True)
    parser.add_argument("--decoder", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--kind", choices=EVENTS, required=True)
    parser.add_argument("--replay", type=Path)
    parser.add_argument("--capture", type=Path)
    parser.add_argument("--negative", type=Path)
    parser.add_argument("--pid", type=int)
    parser.add_argument("--session")
    args = parser.parse_args()
    live = (args.capture, args.negative, args.pid, args.session)
    if (args.replay and any(live)) or (not args.replay and not all(live)):
        parser.error("Choose --replay or supply --capture --negative --pid --session")
    args.out.parent.mkdir(exist_ok=True, parents=True)
    if args.out.exists():
        parser.error("Choose a fresh report path")
    report = dict(format=1, kind=args.kind, threshold=LIMITS[args.kind], minimumControlMargin=.08,
                  pitchSearch=False, runtimeAudioAccepted=False, historical=bool(args.replay))
    try:
        report["toneIsolation"] = isolation(*args.tones)
        report["references"], refs = references(args.launcher_dir, args.catalog, args.decoder, args.kind, args.out.parent)
        if args.replay and report["references"]["selection"]["mode"] != "commandos":
            raise ValueError("Historical recordings were made in the Commandos selection")
        report["comparison"] = replay(args.replay, args.kind, refs) if args.replay else observed(args, refs, report["references"])
        ok = report["comparison"]["regressionPassed" if args.replay else "evidencePresent"]
        report["status"] = "matched" if ok else "inconclusive"
    except Exception as exc:
        report.update(status="invalid", error=str(exc))
        raise
    finally:
        recorder.publish(args.out, report)
    print(args.out, report["status"])
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
