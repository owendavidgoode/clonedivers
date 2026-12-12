"""Session-bound Windows process loopback. Never opens a microphone or desktop endpoint."""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import multiprocessing
import os
from pathlib import Path
import re
import tempfile
import time
import uuid
import wave
from array import array

RATE = 48000
SCOPE = "wasapi-process-tree"
FIELDS = ("session", "pid", "run", "hellforge_run")


def active():
    import holistic_qa as qa
    manifest = qa.active()
    if (manifest.get("profile") != "clonedivers-armory" or type(manifest.get("pid")) is not int
            or not 0 < manifest["pid"] < 2**32 or not all(manifest.get(k) for k in FIELDS)):
        raise RuntimeError("No isolated lab session")
    if (manifest.get("target") != "hellforge" or manifest.get("preset") != "private"
            or manifest.get("privacy") != "invite" or qa.hellforge.copy_games(qa.paths()) != [manifest["pid"]]):
        raise RuntimeError("Expected one private QA game in the bound installation")
    return {**{k: manifest[k] for k in FIELDS}, "game": str(qa.FORGE / "game/bin/helldivers2.exe")}


def publish(path, value, *, replace=False):
    with tempfile.NamedTemporaryFile(mode="w", dir=path.parent, delete=False, encoding="utf-8") as f:
        tmp = Path(f.name)
        json.dump(value, f, indent=2)
    try:
        if replace:
            tmp.replace(path)
        else:
            os.link(tmp, path)  # Atomic create, never truncate a prior run.
    finally:
        tmp.unlink(missing_ok=True)


def identify(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def audio_metrics(path):
    with wave.open(str(path), "rb") as saved:
        if (saved.getframerate(), saved.getnchannels(), saved.getsampwidth()) != (RATE, 2, 2):
            raise ValueError("Expected 48 kHz PCM16 stereo")
        frames = peak = clipped = 0
        while frames < saved.getnframes():
            # Short blocks keep the interpreter available to concurrent WASAPI polling.
            pcm = array("h", saved.readframes(RATE // 4))
            if not pcm or len(pcm) % 2:
                raise ValueError("Missing or truncated audio")
            frames += len(pcm) // 2
            peak = max(peak, max(pcm), -min(pcm))
            clipped += pcm.count(32767) + pcm.count(-32768)
        if not frames:
            raise ValueError("Missing or truncated audio")
    return dict(peak=peak, clipped=clipped, frames=frames, sha256=identify(path))


def inspect_route(path, meta, session):
    """Verify provenance and timing only. Continuity must be checked separately."""
    if (meta.get("scope") != SCOPE or any(meta.get(k) != session[k] for k in FIELDS)
            or Path(meta["image"]) != Path(session["game"])):
        raise ValueError("Wrong recording PID, session or route")
    measured = audio_metrics(path)
    if not meta["packets"] or measured["peak"] <= 2:
        raise ValueError("Silent or unavailable process route")
    if (meta["rate"] != RATE or meta["channels"] != 2 or meta["frames"] != measured["frames"] or measured["frames"] != RATE * meta["requestedSeconds"]
            or abs((meta["stopNs"] - meta["startNs"]) / 1e9 - meta["requestedSeconds"]) > .25
            or meta["timestampErrors"] or any(not 0 <= p < measured["frames"] for p in meta["discontinuities"])
            or any(not 0 <= a < b <= measured["frames"] for a, b in meta["gaps"])):
        raise ValueError("Timing, frame count or discontinuity error")
    if "sha256" in meta and measured["sha256"] != meta["sha256"]:
        raise ValueError("Recording changed after capture")
    return measured


def continuity_error(meta):
    if meta["discontinuities"]:
        return "Timing, frame count or discontinuity error"
    if any((a != 0 and b != meta["frames"]) or b - a > RATE // 10 for a, b in meta["gaps"]):
        return "Missing capture interval"
    return None


def validate(path, meta, session):
    measured = inspect_route(path, meta, session)
    error = continuity_error(meta)
    if error:
        raise ValueError(error)
    return measured


def worker(pipe, session, seconds, path):
    details = {}
    try:
        import process_loopback
        process_loopback.record(session["pid"], session["game"], seconds, path, details)
    except BaseException as exc:
        details["error"] = f"{type(exc).__name__}: {exc}"
    pipe.send(details)
    pipe.close()


def capture(session, seconds, path, *, observe_session=None):
    # Keep COM activation local to one process. The parent checks the live QA
    # session independently of the time-sensitive packet reader.
    ctx = multiprocessing.get_context("spawn")
    receive, send = ctx.Pipe(duplex=False)
    process = ctx.Process(target=worker, args=(send, session, seconds, path))
    process.start()
    send.close()
    try:
        deadline = time.monotonic() + seconds + 15
        while not receive.poll(.25):
            if (observe_session or active)() != session:
                raise RuntimeError("Recording session changed")
            if time.monotonic() > deadline:
                raise TimeoutError("Process loopback deadline")
        result = receive.recv()
        process.join(3)
        if process.exitcode != 0:
            raise RuntimeError("Process loopback helper failed")
        return result
    finally:
        receive.close()
        if process.is_alive():
            process.terminate()
            process.join()


def record(label: str, seconds: int, *, kind="continuous") -> Path:
    if not re.fullmatch("[a-zA-Z0-9_-]{1,80}", label) or kind not in ("continuous", "triggered"):
        raise ValueError("Invalid recording label or kind")
    if type(seconds) is not int or not 1 <= seconds <= 120:
        raise ValueError("Recording duration must be 1..120 seconds")
    session = active()
    output = Path(session["run"]) / "audio"
    output.mkdir(exist_ok=True)
    path = output / (label + ".wav")
    sidecar = path.with_suffix(".json")
    if path.exists() or sidecar.exists():
        raise ValueError("Recording already exists")
    tag = uuid.uuid4().hex
    meta = dict(session, scope=SCOPE, captureId=tag, kind=kind, requestedSeconds=seconds,
                startedUtc=datetime.now(timezone.utc).isoformat(), status="recording", frames=0,
                callbackStatuses=[], callbackErrors=[])
    publish(sidecar, meta)
    try:
        scratch = output / tag
        scratch.mkdir()
        partial = scratch / "capture.partial.wav"
        if active() != session:
            raise RuntimeError("Recording session changed")
        meta.update(capture(session, seconds, partial))
        if "error" in meta:
            raise RuntimeError(meta["error"])
        if active() != session:
            raise RuntimeError("Recording session changed")
        meta.update(validate(partial, meta, session))
        os.link(partial, path)
        partial.unlink()
        meta.update(status="complete", capturedSeconds=meta["frames"]/RATE,
                    elapsedMonotonicSeconds=(meta["stopNs"] - meta["startNs"])/1e9)
    except BaseException as exc:
        meta.update(status="failed", error=f"{type(exc).__name__}: {exc}")
        raise
    finally:
        meta["finishedUtc"] = datetime.now(timezone.utc).isoformat()
        publish(sidecar, meta, replace=True)
    return path


def mark(label, event, item, item_type, screenshot=False):
    """Bind a live observation to a capture. Does not send input to the game."""
    if not re.fullmatch("[a-zA-Z0-9_-]{1,80}", label) or event not in ("identity", "trigger", "effect", "stop"):
        raise ValueError("Invalid recording or event label")
    session = active()
    folder = Path(session["run"]) / "audio"
    meta = json.loads((folder / (label + ".json")).read_text())
    if meta["status"] != "recording" or any(meta[k] != session[k] for k in FIELDS):
        raise RuntimeError("No matching active capture")
    dest = folder / meta["captureId"]
    row = dict(event=event, item=item, itemType=item_type, timeNs=time.perf_counter_ns(),
               captureId=meta["captureId"], pid=session["pid"], session=session["session"])
    if screenshot or event in ("identity", "effect"):
        import holistic_qa as qa
        image = dest / (uuid.uuid4().hex + ".png")
        qa.capture.shoot(session["pid"], image)
        row.update(image=image.name, sha256=identify(image), imageNs=time.perf_counter_ns())
    if active() != session or json.loads((folder / (label + ".json")).read_text())["status"] != "recording":
        raise RuntimeError("Observation session changed or capture finished")
    publish(dest / (event + ".json"), row)
    return row


def timeline(path, expected_item, expected_type):
    meta = json.loads(path.with_suffix(".json").read_text())
    if (meta["status"] != "complete" or meta.get("kind") != "triggered" or not meta.get("sha256")
            or meta.get("callbackErrors") or meta.get("callbackStatuses")
            or not re.fullmatch("[a-f0-9]{32}", meta["captureId"])):
        raise ValueError("Incomplete capture or unmarked event")
    validate(path, meta, meta)
    dest = path.parent / meta["captureId"]
    marks = {}
    images = set()
    previous = None

    def offset_ns(ns):
        if type(ns) is not int:
            raise ValueError("Invalid event clock")
        elapsed = ns - meta["startNs"]
        position = elapsed * RATE
        if (not 0 <= elapsed < meta["stopNs"] - meta["startNs"]
                or position >= meta["frames"] * 10**9
                or any(a * 10**9 <= position < b * 10**9 for a, b in meta["gaps"])):
            raise ValueError("Observation outside audio or inside a capture gap")
        return elapsed / 1e9

    for event in ("identity", "trigger", "effect", "stop"):
        row = json.loads((dest / (event + ".json")).read_text())
        if (row["event"] != event or row["item"] != expected_item or row["itemType"] != expected_type
                or any(row[k] != meta[k] for k in ("captureId", "pid", "session"))):
            raise ValueError("Wrong item, event or recording")
        marks[event] = offset_ns(row["timeNs"])
        if previous is not None and row["timeNs"] < previous:
            raise ValueError("Invalid event or visual observation order")
        previous = row["timeNs"]
        if event in ("identity", "effect") or "image" in row:
            name = row["image"]
            image = dest / name
            offset_ns(row["imageNs"])
            if (Path(name).name != name or image.suffix.lower() != ".png" or name.casefold() in images
                    or image.is_symlink() or not image.is_file() or not image.stat().st_size
                    or identify(image) != row["sha256"] or row["imageNs"] < row["timeNs"]):
                raise ValueError("Visual identity evidence is missing or changed")
            images.add(name.casefold())
            previous = row["imageNs"]
    if not marks["identity"] <= marks["trigger"] <= marks["effect"] < marks["stop"]:
        raise ValueError("Invalid event order")
    return marks


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("label")
    parser.add_argument("--seconds", type=int, default=30)
    parser.add_argument("--kind", choices=["continuous", "triggered"], default="continuous")
    parser.add_argument("--mark", choices=["identity", "trigger", "effect", "stop"])
    parser.add_argument("--item")
    parser.add_argument("--item-type", type=int)
    args = parser.parse_args()
    if args.mark:
        if not args.item or args.item_type is None:
            parser.error("Markers require --item and --item-type")
        print(mark(args.label, args.mark, args.item, args.item_type))
    else:
        print(record(args.label, args.seconds, kind=args.kind))
