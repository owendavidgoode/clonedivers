"""Rank decoded FX-12 waveform matches in saved loopback audio; never certify audibility."""
from __future__ import annotations

import argparse
import hashlib
import io
import json
from math import gcd
from pathlib import Path
import wave

import numpy as np
from scipy.signal import fftconvolve, resample_poly, find_peaks


def read_pcm(path: Path, rate: int) -> tuple[np.ndarray, dict]:
    data = path.read_bytes()
    with wave.open(io.BytesIO(data)) as stream:
        if stream.getsampwidth() != 2 or stream.getcomptype() != "NONE":
            raise ValueError(f"Expected signed PCM16 WAV: {path}")
        source_rate, channels, frames = stream.getframerate(), stream.getnchannels(), stream.getnframes()
        samples = np.frombuffer(stream.readframes(frames), dtype="<i2").astype(np.float64)
    if channels not in (1, 2) or len(samples) != frames * channels:
        raise ValueError(f"Unsupported channels or truncated PCM: {path}")
    samples = samples.reshape(-1, channels) / 32768.0
    factor = gcd(rate, source_rate)
    samples = resample_poly(samples, rate // factor, source_rate // factor, axis=0)
    return samples, {"path": str(path.resolve()), "sha256": hashlib.sha256(data).hexdigest(),
                     "originalRate": source_rate, "channels": channels, "seconds": frames / source_rate}


def correlation_trace(signal: np.ndarray, template: np.ndarray) -> np.ndarray:
    template = template - template.mean()
    norm, n = np.sum(template * template), len(template)
    if norm < 1e-15:
        return np.zeros(len(signal) - n + 1)
    sums, squares = np.r_[0.0, np.cumsum(signal)], np.r_[0.0, np.cumsum(signal * signal)]
    energy = squares[n:] - squares[:-n] - (sums[n:] - sums[:-n]) ** 2 / n
    return fftconvolve(signal, template[::-1], mode="valid") / np.sqrt(np.maximum(energy, 1e-15) * norm)


def strongest_match(capture: np.ndarray, reference: np.ndarray, rate: int) -> dict:
    """Locally normalized waveform correlation, checked independently by channel."""
    n = len(reference)
    if n < rate // 4 or n > len(capture):
        raise ValueError("Reference must be at least 250 ms and fit inside capture")
    best = {"absoluteCorrelation": 0.0, "signedCorrelation": 0.0, "offsetSeconds": None}
    for rc in range(reference.shape[1]):
        template = reference[:, rc] - reference[:, rc].mean()
        norm = np.sum(template * template)
        if norm < 1e-15:
            continue
        for cc in range(capture.shape[1]):
            correlation = correlation_trace(capture[:, cc], template)
            peak = int(np.argmax(np.abs(correlation)))
            score = min(1.0, abs(float(correlation[peak])))
            if score > best["absoluteCorrelation"]:
                best = {"absoluteCorrelation": score, "signedCorrelation": float(correlation[peak]),
                        "offsetSeconds": peak / rate, "captureChannel": cc, "referenceChannel": rc,
                        "matchedDurationSeconds": n / rate}
    return best


def repeated_matches(capture: np.ndarray, reference: np.ndarray, rate: int, channel: int, reference_channel: int) -> list[dict]:
    trace = correlation_trace(capture[:, channel], reference[:, reference_channel])
    indices, properties = find_peaks(np.abs(trace), height=.25, distance=max(1, int(len(reference) * .8)))
    return [{"offsetSeconds": int(index) / rate, "absoluteCorrelation": float(height)}
            for index, height in zip(indices, properties["peak_heights"])][:32]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--sources", type=Path, required=True, help="Existing decode-results.json")
    parser.add_argument("--event-map", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--rate", type=int, default=4000)
    parser.add_argument("--event", type=int, action="append", default=[])
    parser.add_argument("--media", type=int, action="append", default=[], help="Restrict a follow-up control to explicit media IDs")
    parser.add_argument("--top", type=int, default=10)
    parser.add_argument("--window", help="Optional capture-relative start:end seconds, for phase/ambient controls")
    parser.add_argument("--peaks", action="store_true", help="Report separated repeat candidates above descriptive correlation .25")
    args = parser.parse_args()
    if not 2000 <= args.rate <= 8000 or not 1 <= args.top <= 30:
        raise ValueError("Bound rate to 2..8 kHz and report count to 1..30")
    capture, capture_pin = read_pcm(args.capture, args.rate)
    if len(capture) > args.rate * 600:
        raise ValueError("Use a capture of at most ten minutes")
    start, stop = 0.0, len(capture) / args.rate
    if args.window:
        start, stop = (float(part) for part in args.window.split(":"))
        if not 0 <= start < stop <= len(capture) / args.rate:
            raise ValueError("Window must lie within actual capture")
        capture = capture[int(start * args.rate):int(stop * args.rate)]
    events = json.loads(args.event_map.read_text())["events"]
    sources = json.loads(args.sources.read_text())["results"]
    selected = {m["id"] for e in events if not args.event or e["event"] in args.event for m in e["media"]}
    if args.media:
        selected &= set(args.media)
    results, skipped = [], []
    waveform_cache: dict[str, tuple[dict, dict]] = {}
    for source in sources:
        identity = source["id"]
        if identity not in selected:
            continue
        reference, reference_pin = read_pcm(args.sources.parent / f"{identity}.wav", args.rate)
        if len(reference) > len(capture) or len(reference) < args.rate // 4:
            skipped.append(identity)
            continue
        if reference_pin["sha256"] not in waveform_cache:
            forward = strongest_match(capture, reference, args.rate)
            reverse = strongest_match(capture, reference[::-1], args.rate)
            for match in (forward, reverse):
                if match["offsetSeconds"] is not None:
                    match["offsetSeconds"] += start
            waveform_cache[reference_pin["sha256"]] = forward, reverse
        forward, reverse = (dict(match) for match in waveform_cache[reference_pin["sha256"]])
        results.append({"media": identity, "events": [e["event"] for e in events if any(m["id"] == identity for m in e["media"])],
                        "reference": reference_pin, "forward": forward, "timeReversedControl": reverse,
                        "forwardMinusReverse": forward["absoluteCorrelation"] - reverse["absoluteCorrelation"]})
        if args.peaks and forward["offsetSeconds"] is not None:
            peaks = repeated_matches(capture, reference, args.rate, forward["captureChannel"], forward["referenceChannel"])
            for peak in peaks:
                peak["offsetSeconds"] += start
            results[-1]["repeatCandidates"] = peaks
    results.sort(key=lambda row: row["forward"]["absoluteCorrelation"], reverse=True)
    report = {"capture": capture_pin, "captureWindow": [start, stop], "analysisRate": args.rate, "comparedSources": len(results),
              "comparedDistinctWaveforms": len(waveform_cache),
              "skippedSources": skipped, "topCandidates": results[:args.top], "allScores": results,
              "runtimeAudioAccepted": False, "thresholdCalibrated": False,
              "limitations": ["Ranks full-clip waveform similarity, not perceived audibility or source attribution by itself.",
                              "Reverb, pitch, looping, layering and spatial processing can defeat waveform matching.",
                              "Best-of-many searches require listening and event-timed evidence; reverse controls are not p-values.",
                              "A shared/reused audio sample may match another world source; attribution requires a phase control.",
                              "No match cannot establish silence. Nonzero capture energy cannot identify FX-12."]}
    with args.output.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
        stream.write("\n")
    print(json.dumps({"report": str(args.output), "compared": len(results), "runtimeAudioAccepted": False}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
