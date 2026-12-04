"""Refine known FX-12 matches and measure a linear waveform projection in saved PCM."""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import re
import wave

import numpy as np
from match_fx12_capture import read_pcm, strongest_match


def db(value: float) -> float | None:
    return float(20 * np.log10(value)) if value > 0 else None


def fit(capture: np.ndarray, reference: np.ndarray, offset: float, rate: int) -> dict:
    low = max(0, int((offset - .008) * rate))
    high = min(len(capture), int((offset + .008) * rate) + len(reference))
    refined = strongest_match(capture[low:high], reference, rate)
    index = low + round(refined["offsetSeconds"] * rate)
    x = reference[:, refined["referenceChannel"]]
    y = capture[index:index + len(x), refined["captureChannel"]]
    x, y = x - x.mean(), y - y.mean()
    gain = float(np.dot(x, y) / np.dot(x, x))
    projected, residual = gain * x, y - gain * x
    rms = lambda samples: float(np.sqrt(np.mean(samples * samples)))
    explained = float(np.dot(projected, projected) / np.dot(y, y))
    return {"offsetSeconds": index / rate, "durationSeconds": len(x) / rate,
            "referenceChannel": refined["referenceChannel"], "captureChannel": refined["captureChannel"],
            "signedCorrelation": refined["signedCorrelation"], "fitGainLinear": gain,
            "fitGainDb": db(abs(gain)), "referenceRmsDbfs": db(rms(x)), "mixRmsDbfs": db(rms(y)),
            "projectedComponentRmsDbfs": db(rms(projected)), "residualRmsDbfs": db(rms(residual)),
            "projectedToResidualDb": db(rms(projected) / rms(residual)), "explainedEnergyFraction": explained}


def excerpt(path: Path, source: Path, start: float, stop: float) -> None:
    with wave.open(str(source), "rb") as stream:
        params = stream.getparams()
        if not all(math.isfinite(value) for value in (start, stop)) or not 0 <= start < stop <= params.nframes / params.framerate:
            raise ValueError("Excerpt must lie within the actual capture")
        first, last = round(start * params.framerate), round(stop * params.framerate)
        if last <= first:
            raise ValueError("Excerpt contains no complete sample frames")
        stream.setpos(first)
        frames = stream.readframes(last - first)
    with path.open("xb") as target:
        with wave.open(target, "wb") as stream:
            stream.setparams(params)
            stream.writeframes(frames)


def excerpt_windows(specifications: list[str], duration: float) -> list[tuple[str, float, float]]:
    windows = []
    labels = set()
    for specification in specifications:
        parts = specification.split(":")
        if len(parts) != 3 or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]{0,79}", parts[0]):
            raise ValueError("Use --excerpt-window LABEL:START:STOP with a safe unique label")
        label, start, stop = parts[0], float(parts[1]), float(parts[2])
        if label in labels or not all(math.isfinite(value) for value in (start, stop)) or not 0 <= start < stop <= duration:
            raise ValueError("Excerpt labels must be unique and windows within the actual capture")
        labels.add(label)
        windows.append((label, start, stop))
    return windows


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--matches", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--media", type=int, action="append", required=True)
    parser.add_argument("--excerpts", type=Path)
    parser.add_argument("--excerpt-window", action="append", default=[], metavar="LABEL:START:STOP",
                        help="Explicit capture-relative seconds; labels are caller-supplied, not verified event semantics")
    args = parser.parse_args()
    if bool(args.excerpts) != bool(args.excerpt_window):
        raise ValueError("--excerpts requires explicit --excerpt-window values, and vice versa")
    matches = json.loads(args.matches.read_text())
    rate = matches["capture"]["originalRate"]
    capture, capture_pin = read_pcm(args.capture, rate)
    if capture_pin["sha256"] != matches["capture"]["sha256"]:
        raise ValueError("Capture differs from the matched snapshot")
    windows = excerpt_windows(args.excerpt_window, capture_pin["seconds"])
    if args.excerpts and args.excerpts.exists():
        raise FileExistsError("Use a fresh excerpt directory")
    results = []
    for media in args.media:
        row = next(row for row in matches["allScores"] if row["media"] == media)
        reference, pin = read_pcm(Path(row["reference"]["path"]), rate)
        if pin["sha256"] != row["reference"]["sha256"]:
            raise ValueError("Reference differs from matched snapshot")
        results.append({"media": media, "reference": pin,
                        "fit": fit(capture, reference, row["forward"]["offsetSeconds"], rate)})
    report = {"capture": capture_pin, "rate": rate, "fits": results, "runtimeAudioAccepted": False,
              "excerpts": [{"label": label, "seconds": [start, stop], "path": str(args.excerpts / (label + ".wav")),
                            "labelSource": "explicit caller window, not inferred event identity"} for label, start, stop in windows],
              "meaning": "Single-template least-squares projection on one output channel, with original PCM amplitudes retained.",
              "limits": ["Residual is the concurrent mix plus any transformed source; this is not calibrated perceptual SNR.",
                         "Overlapping templates are fit separately; explained fractions must not be summed.",
                         "Fit gain includes game mix, attenuation, spatialization and output volume, not only authored bank gain."]}
    with args.output.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
        stream.write("\n")
    if args.excerpts:
        args.excerpts.mkdir(exist_ok=False)
        for label, start, stop in windows:
            excerpt(args.excerpts / (label + ".wav"), args.capture, start, stop)
    print(json.dumps(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
