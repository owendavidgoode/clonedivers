#!/usr/bin/env python3
"""Index saved FRV loopback audio against physical inputs and screenshots.

Reports PCM quality and short windows around observations. Filenames are evidence
labels, not vehicle-state classifications. This tool never launches a game,
changes assets, infers audio identity, or treats mixed silence as a dropout.
"""

import argparse
from array import array
from datetime import datetime
import hashlib
import io
import json
import math
from pathlib import Path
import sys
import wave


def pcm_stats(samples: array) -> dict:
    if not samples:
        raise ValueError("Empty audio window")
    peak = max(abs(value) for value in samples)
    rms = math.sqrt(sum(value * value for value in samples) / len(samples))
    return {"samples": len(samples), "peakDbfs": 20 * math.log10(peak / 32768) if peak else None,
            "rmsDbfs": 20 * math.log10(rms / 32768) if rms else None,
            "railSamples": sum(value in (-32768, 32767) for value in samples),
            "zeroSamples": samples.count(0)}


def analyze(wav_path: Path, metadata: dict, inputs: list[dict], observations: list[dict]) -> dict:
    # Hash exactly the byte snapshot being decoded. Reopening the path after
    # analysis could bind old PCM statistics to a replacement file's identity.
    wav_bytes = wav_path.read_bytes()
    digest = hashlib.sha256(wav_bytes).hexdigest()
    with wave.open(io.BytesIO(wav_bytes), "rb") as stream:
        if stream.getsampwidth() != 2 or stream.getcomptype() != "NONE":
            raise ValueError("Expected uncompressed signed 16-bit PCM")
        rate, channels, frames = stream.getframerate(), stream.getnchannels(), stream.getnframes()
        samples = array("h", stream.readframes(frames))
    if sys.byteorder != "little":
        samples.byteswap()
    if len(samples) != frames * channels:
        raise ValueError("Truncated PCM frames")
    if any(metadata.get(key) != value for key, value in (("rate", rate), ("channels", channels), ("frames", frames))):
        raise ValueError("Capture metadata differs from WAV")
    start = datetime.fromisoformat(metadata["startedUtc"])
    if start.tzinfo is None:
        raise ValueError("Capture start must include timezone")
    anchor_field = "startedUtc"
    anchor = start
    setup_seconds = None
    if "streamOpenRequestedUtc" in metadata:
        anchor_field = "streamOpenRequestedUtc"
        anchor = datetime.fromisoformat(metadata[anchor_field])
        if anchor.tzinfo is None or anchor < start:
            raise ValueError("Stream request must include timezone and not precede capture setup")
        setup_seconds = (anchor - start).total_seconds()
    # A request timestamp removes measured device-setup delay. It does not
    # identify the first PCM sample, buffering latency, or later wall-clock drift.
    duration = frames / rate

    def offset(stamp: str) -> float:
        moment = datetime.fromisoformat(stamp)
        if moment.tzinfo is None:
            raise ValueError("Evidence timestamp must include timezone")
        return (moment - anchor).total_seconds()

    phases = []
    for row in observations:
        seconds = offset(row["capturedUtc"])
        if not 0 <= seconds < duration:
            continue
        low, high = max(0.0, seconds - .5), min(duration, seconds + .5)
        left, right = int(low * rate) * channels, int(high * rate) * channels
        phases.append({"label": row["label"], "offsetSecondsApproximate": seconds,
                       "image": row.get("image"), "windowSeconds": [low, high],
                       "pcm": pcm_stats(samples[left:right]), "stateAccepted": False})
    actions = []
    for row in inputs:
        seconds = offset(row["time"])
        if 0 <= seconds < duration:
            actions.append({"offsetSecondsApproximate": seconds, "receipt": row})
    return {"wav": str(wav_path.resolve()), "sha256": digest, "durationSeconds": duration,
            "rate": rate, "channels": channels, "pcm": pcm_stats(samples),
            "timelineAnchorField": anchor_field,
            "timelineAnchorUtc": metadata[anchor_field],
            "deviceSetupSecondsBeforeRequest": setup_seconds,
            "firstSampleTimeKnown": False,
            # Preserved partial WAVs are useful evidence, but frame agreement
            # does not erase the recorder's failure or prove completion.
            "recorderStatus": metadata.get("status") or "unknown",
            "recorderReportedComplete": metadata.get("status") == "complete",
            "recorderError": metadata.get("error"),
            "callbackErrors": metadata.get("callbackErrors"),
            "requestedSeconds": metadata.get("requestedSeconds"),
            "elapsedMonotonicSeconds": metadata.get("elapsedMonotonicSeconds"),
            "callbackStatuses": metadata.get("callbackStatuses"), "actions": actions,
            "observations": sorted(phases, key=lambda row: row["offsetSecondsApproximate"]),
            "runtimeAudioAccepted": False,
            "limitations": ["Default output mix may include dialogue, combat or unrelated output.",
                            "SHA256 identifies the analyzed byte snapshot; the source path may change afterward.",
                            ("Offsets use stream-open request time; first-sample/buffering latency and wall-clock drift remain unmeasured."
                             if anchor_field == "streamOpenRequestedUtc" else
                             "Legacy startedUtc precedes device opening; setup and first-sample latency remain unmeasured."),
                            "Input receipts have whole-second timestamps; they do not prove actual vehicle state.",
                            "Recorder status is a retained sidecar declaration, not independent duration or listening acceptance.",
                            "No identity, subjective sound-quality, startup or shutdown acceptance is inferred."]}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wav", type=Path, required=True)
    parser.add_argument("--metadata", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    parser.add_argument("--observations", type=Path, required=True)
    parser.add_argument("--prefix", default="frv-audio-")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    inputs = [json.loads(line) for line in args.inputs.read_text(encoding="utf-8").splitlines() if line.strip()]
    observations = []
    for path in args.observations.glob(args.prefix + "*.json"):
        row = json.loads(path.read_text(encoding="utf-8"))
        row["label"] = path.stem
        observations.append(row)
    report = analyze(args.wav, json.loads(args.metadata.read_text(encoding="utf-8")), inputs, observations)
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"durationSeconds": report["durationSeconds"], "actions": len(report["actions"]),
                      "observations": len(report["observations"]), "pcm": report["pcm"],
                      "timelineAnchorField": report["timelineAnchorField"],
                      "timelineAnchorUtc": report["timelineAnchorUtc"],
                      "firstSampleTimeKnown": False,
                      "recorderStatus": report["recorderStatus"],
                      "recorderError": report["recorderError"],
                      "callbackErrors": report["callbackErrors"],
                      "recorderReportedComplete": report["recorderReportedComplete"],
                      "runtimeAudioAccepted": False}))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
