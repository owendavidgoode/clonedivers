"""Guarded Windows supervisor hook. No launch, input, profile writes or endpoint fallback."""
from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import threading
import time
import uuid
import wave

from qa_locations import canonical_directory
import record_game_audio as recorder
from segmented_audio import binding, timestamp


def _state(paths):
    from hd2h.state import State
    return State(paths.state).load()


def _shot(pid, image):
    from hd2h import capture
    try:
        return capture.shoot(pid, image)
    except capture.CaptureError:
        return None  # Window creation can lag the PID.


def _trim_start(file, meta):
    """Remove only whole startup seconds covering known, contiguous leading padding."""
    gaps = meta["gaps"]
    if not gaps or gaps[0][0] != 0 or gaps[0][1] <= recorder.RATE // 10:
        return file
    rate = recorder.RATE
    cut = (gaps[0][1]+rate-1)//rate
    n = cut*rate
    if (not 0 < cut < meta["requestedSeconds"] or any(a < n for a, _ in gaps[1:])
            or meta["timestampErrors"] or meta["discontinuities"]):
        raise ValueError("Invalid startup padding")
    dest = file.with_name("aligned.wav")
    with wave.open(str(file)) as src, dest.open("xb") as stream, wave.open(stream, "wb") as dst:
        if ((src.getframerate(), src.getnchannels(), src.getsampwidth()) != (rate, 2, 2)
                or src.getnframes() != meta["frames"] or any(src.readframes(gaps[0][1]))):
            raise ValueError("Unexpected startup format or nonzero padding")
        src.setpos(n)
        dst.setparams(src.getparams())
        while block := src.readframes(rate):
            dst.writeframesraw(block)
    meta.update(startupPaddingFrames=gaps[0][1], removedStartupSeconds=cut,
                originalStartNs=meta["startNs"], startNs=meta["startNs"]+cut*10**9,
                requestedSeconds=meta["requestedSeconds"]-cut, frames=meta["frames"]-n,
                gaps=[[a-n, b-n] for a, b in gaps[1:]])
    return dest


class TitleProbe:
    """Wrap one fresh private session.start and call finish before any navigation."""
    def __init__(self, paths, guard, *, label, mode, seconds=120, note=print):
        if (not re.fullmatch(r"[A-Za-z0-9_-]{1,80}", label)
                or mode not in ("empire", "clonedivers", "commandos")
                or type(seconds) is not int or not (45 if mode == "empire" else 80) <= seconds <= 120
                or not callable(guard) or not callable(note)):
            raise ValueError("Expected a title label, Star Wars mode, bounded duration and live guard")
        self.paths, self.guard, self.log = paths, guard, note
        self.label, self.mode, self.seconds = label, mode, seconds
        self.abort = threading.Event()
        self.pool = self.session = self.folder = None
        self.complete = self.linked = False

    def __enter__(self):
        if self.pool or self.abort.is_set() or self.guard() is not True or _state(self.paths) is not None:
            raise RuntimeError("Title evidence requires an idle, fresh QA launch")
        self.pool = ThreadPoolExecutor(max_workers=2)
        return self

    def _check(self):
        try:
            if (self.abort.is_set() or self.guard() is not True
                    or binding(self.manifest, self.paths) != self.session):
                raise RuntimeError("Private QA guard or identity changed")
            canonical_directory(str(self.folder))
            if self.guard() is not True:
                raise RuntimeError("Private QA guard changed")
            return self.session
        except BaseException:
            self.abort.set()
            raise

    def note(self, message):
        match = re.fullmatch(r"game running, pid (\d+)", message)
        if match:
            if not self.pool or self.session or self.abort.is_set() or self.guard() is not True:
                raise RuntimeError("Unexpected startup marker")
            self.manifest = _state(self.paths)
            if not self.manifest or self.manifest.get("pid") != int(match[1]):
                raise RuntimeError("Startup PID mismatch")
            self.session = binding(self.manifest, self.paths)
            root = Path(self.session["run"]) / "audio"
            root.mkdir(exist_ok=True)
            canonical_directory(str(root))
            self.wav, self.json = (root / (self.label + ext) for ext in (".wav", ".json"))
            if self.wav.exists() or self.json.exists():
                raise ValueError("Existing title evidence")
            tag = uuid.uuid4().hex
            folder = root / tag
            folder.mkdir()
            self.folder = folder
            self.raw = folder / "capture.partial.wav"
            self.meta = dict(self.session, scope=recorder.SCOPE, captureId=tag, kind="continuous",
                             evidence="title", mode=self.mode, requestedSeconds=self.seconds,
                             startedUtc=timestamp(), status="recording")
            self._check()
            self.audio = self.pool.submit(recorder.capture, self.session, self.seconds, self.raw,
                                          observe_session=self._check)
            self.images = self.pool.submit(self._frames)
        self.log(message)

    def _frames(self):
        shots, missed = [], 0
        try:
            while not self.audio.done():
                self._check()
                image = self.folder / f"{len(shots):03d}.png"
                start = time.perf_counter_ns()
                result = _shot(self.session["pid"], image)
                stop = time.perf_counter_ns()
                self._check()
                if result is None:
                    missed += 1
                else:
                    shots.append(dict(image=image.name, startNs=start, stopNs=stop,
                                      size=result["size"], sha256=recorder.identify(image)))
                self.abort.wait(max(0, 1-(time.perf_counter_ns()-start)/1e9))
            return shots, missed
        except BaseException:
            self.abort.set()
            raise

    def finish(self, manifest):
        if not self.session or self.complete or binding(manifest, self.paths) != self._check():
            raise RuntimeError("Missing or mismatched startup marker")
        details = self.audio.result(timeout=self.seconds+20)
        shots, missed = self.images.result(timeout=10)
        self._check()
        if "error" in details or not shots:
            raise RuntimeError("Title recording or window capture unavailable")
        self.meta.update(details, shots=shots, missedWindows=missed)
        ready = _trim_start(self.raw, self.meta)
        self.meta.update(recorder.validate(ready, self.meta, self.session))
        self._check()
        self.meta.update(status="complete", finishedUtc=timestamp())
        os.link(ready, self.wav)
        self.linked = True
        self._check()
        recorder.publish(self.json, self.meta)
        self.complete = True
        return dict(capture=str(self.wav), frameCount=len(shots), missedWindows=missed,
                    capturedSeconds=self.meta["requestedSeconds"], runtimeAccepted=False)

    def __exit__(self, *args):
        self.abort.set()
        self.pool.shutdown(wait=True)
        if self.folder:
            canonical_directory(str(self.folder))
            self.raw.unlink(missing_ok=True)
            (self.folder / "aligned.wav").unlink(missing_ok=True)
            if not self.complete:
                if self.linked:
                    self.wav.unlink(missing_ok=True)
                for image in self.folder.glob("*.png"):
                    image.unlink()
                self.folder.rmdir()
