"""Verify a complete game-only title interval while preserving the original take's status."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import tempfile
import wave

from qa_locations import canonical_directory
import record_game_audio as recorder
import title_check as check

RATE = recorder.RATE
MARGIN = RATE // 2


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def bounds(meta, result, template_length):
    require(result["audioMatched"] and result["frameCoverage"] and result["intervalUnbroken"]
            and result["intervalCandidate"], "No complete, frame-supported film match")
    # Correlation lags are integral samples on the 2 kHz grid. Use integer
    # 48 kHz boundaries including the 16 ms Empire WEM tail, without resampling.
    start = round(result["startSec"] * check.HZ) * (RATE // check.HZ)
    stop = start + template_length * (RATE // check.HZ)
    a, b = start - MARGIN, stop + MARGIN
    require(0 <= a < b <= meta["frames"] and stop == round(result["stopSec"] * RATE),
            "Incomplete or inconsistent title margins")
    require(not meta["timestampErrors"] and meta.get("trimmedFrames") == 0
            and not any(left < b and right > a for left, right in meta["gaps"])
            and not any(a <= t < b for t in meta["discontinuities"]),
            "Capture gap, trimming or discontinuity in title evidence")
    return a, b


def digest(paths):
    require(all(p.is_file() and not p.is_symlink() for p in paths), "Expected regular evidence files")
    return {p.name: recorder.identify(p) for p in paths}


def reader_receipt(session, note, meta):
    if not any(key in data for key in ("isolatedTitle", "boostReader") for data in (note, meta)):
        return {}
    reader = meta.get("reader", {})
    boost = meta.get("boostReader")
    schedule = reader.get("scheduling")
    require(meta.get("isolatedTitle") is True and note.get("isolatedTitle") is True
            and type(boost) is bool and note.get("boostReader") is boost
            and reader.get("isolatedProcess") is True and type(session.get("created")) is int
            and reader.get("boundCreated") == session["created"] > 0
            and type(reader.get("processId")) is int and 0 < reader["processId"] != session["pid"]
            and meta.get("readerWindowStartFrame") == 0
            and meta["markerNs"] <= meta["startNs"] <= meta["markerNs"] + 11_000_000_000
            and meta["stopNs"] - meta["startNs"] == meta["requestedSeconds"] * 1_000_000_000
            and meta["stopNs"] <= meta["fetchedNs"] <= meta["stopNs"] + 4_000_000_000
            and meta["frames"] <= meta["workerFrames"] <= meta["frames"] + 4 * RATE,
            "Title reader identity, bounds or timing changed")
    require((not boost and schedule is None)
            or (boost and isinstance(schedule, dict) and schedule.get("scope") == "child-capture-thread"
                and schedule.get("applied") == 1 and schedule.get("initial") == 0),
            "Title reader scheduling evidence changed")
    return dict(sourceReader=reader, sourceMarkerNs=meta["markerNs"], sourceFetchedNs=meta["fetchedNs"],
                sourceWorkerFrames=meta["workerFrames"])


def receipt(directory, catalog, export):
    session_path, note_path, prior_path = [directory / n for n in ("session.json", "title.json", "before.json")]
    supervisor = digest([session_path, note_path, prior_path])
    session, note, prior = [json.loads(path.read_bytes()) for path in (session_path, note_path, prior_path)]
    native = Path(session["hellforge_run"])
    require(session["profile"] == "clonedivers-armory" and native.parent.parts[-2:] == ("logs", "sessions"),
            "Unexpected supervisor session")
    owner = dict(session, game=str(native.parents[2] / "game/bin/helldivers2.exe"))
    path = Path(note["capture"])
    require(re.fullmatch(r"[A-Za-z0-9_-]{1,80}(?:\.partial)?\.wav", path.name)
            and canonical_directory(str(path.parent)) == Path(owner["run"]) / "audio",
            "Unbound supervisor recording")
    sidecar = path.with_suffix(".json")
    files = [session_path, note_path, prior_path, path, sidecar]
    initial = digest(files)
    meta = json.loads(sidecar.read_bytes())
    require(meta["game"] == owner["game"] and not meta.get("callbackErrors")
            and all(note.get(k) == meta.get(k) for k in ("status", "gaps", "discontinuities", "continuityError"))
            and note["frameCount"] == len(meta["shots"]) and note["capturedSeconds"] == meta["requestedSeconds"]
            and note["runtimeAccepted"] is False, "Supervisor, route or title sidecar mismatch")
    recorder.inspect_route(path, meta, owner)
    provenance = reader_receipt(session, note, meta)
    assets, template = check.reference(catalog, export)
    selection, deployed = assets["selection"], prior["pack"]
    expected = json.loads((export / "clonedivers-export.json").read_bytes())["Selection"]
    require(deployed["manifest"] == selection["catalogSha256"] and deployed["mode"] == selection["mode"]
            and deployed["texture"] == selection["texture"] and deployed["options"] == selection["options"]
            and sorted(deployed["files"]) == sorted([r["Name"], r["Size"], r["Sha256"]] for r in expected["Files"]),
            "Appearance selection differs from the launch")
    result = check.compare(path, selection["mode"], owner["session"], owner["pid"], template)
    a, b = bounds(meta, result, len(template))
    with wave.open(str(path)) as wav:
        wav.setpos(a)
        data = wav.readframes(b-a)
        require(len(data) == 4*(b-a), "Truncated source interval")
    require(digest(files) == initial and supervisor.items() <= initial.items(), "Source changed during verification")
    record = dict(kind="title-excerpt", status="excerpt-complete", sourceStatus=meta["status"],
                  sourceHashes=initial, sourceCaptureId=meta["captureId"], scope=meta["scope"],
                  sourcePid=owner["pid"], sourceStartNs=meta["startNs"], sourceGaps=meta["gaps"],
                  sourceDiscontinuities=meta["discontinuities"], rate=RATE, channels=2,
                  firstFrame=a, endFrameExclusive=b, marginFrames=MARGIN, frames=b-a,
                  pcmSha256=hashlib.sha256(data).hexdigest(), assets=assets, playback=result,
                  fullSessionAccepted=False, runtimeAccepted=False, **provenance)
    return record, data


def verify(folder, expected, data):
    wav, sidecar = folder/"excerpt.wav", folder/"excerpt.json"
    require(not sidecar.is_symlink() and not wav.is_symlink(), "Unexpected excerpt link")
    saved = json.loads(sidecar.read_bytes())
    with wave.open(str(wav)) as fp:
        require((fp.getframerate(), fp.getnchannels(), fp.getsampwidth(), fp.getnframes()) ==
                (RATE, 2, 2, expected["frames"]) and fp.readframes(fp.getnframes()) == data,
                "Excerpt is not the exact source interval")
    measured = recorder.audio_metrics(wav)
    require(measured["peak"] > 2 and saved == json.loads(json.dumps(dict(expected, measured=measured))),
            "Excerpt hashes, provenance or receipt changed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("supervisor", "catalog", "launcher-dir", "out"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if not args.verify and args.out.exists():
        parser.error("Choose a fresh output directory or use --verify")
    expected, data = receipt(args.supervisor, args.catalog, args.launcher_dir)
    if not args.verify:
        with tempfile.TemporaryDirectory(dir=args.out.parent) as temp:
            stage = Path(temp)/"evidence"
            stage.mkdir()
            wav = stage/"excerpt.wav"
            with wave.open(str(wav), "wb") as fp:
                fp.setparams((2, 2, RATE, 0, "NONE", "NONE"))
                fp.writeframes(data)
            recorder.publish(stage/"excerpt.json", dict(expected, measured=recorder.audio_metrics(wav)))
            verify(stage, expected, data)
            stage.rename(args.out)
    verify(args.out, expected, data)
    print("Verified excerpt", expected["frames"], "frames. Source status", expected["sourceStatus"])


if __name__ == "__main__":
    main()
