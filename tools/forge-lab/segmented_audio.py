"""Private QA only. In-memory Windows game loopback with guarded, marker-selected exports."""
from __future__ import annotations

from collections import deque
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import re
import threading
import time
import uuid
import wave

from qa_locations import canonical_directory
import record_game_audio as recorder

NS = 1_000_000_000
RATE = recorder.RATE
ORDER = ("identity", "trigger", "effect", "stop")


def window(origin, marks):
    identity, trigger, effect, stop = (row["timeNs"] for row in marks)
    if not origin <= identity <= trigger <= effect < stop:
        raise ValueError("Invalid marker order")
    first = (min(identity - NS // 4, trigger - 6 * NS) - origin) // NS
    end = (max(stop + NS, trigger + 18 * NS) - origin + NS - 1) // NS
    if first < 0 or end - first > 120:
        raise ValueError("Insufficient pre-roll or action longer than the ring")
    return first, end


class Ring:
    """Only the capture thread appends. Keep up to 125 seconds of aligned stereo frames."""
    def __init__(self):
        self.parts = deque()
        self.lock = threading.Lock()
        self.frames = 0
        self.meta = {}

    def writeframesraw(self, data):
        if not data or len(data) % 4:
            raise ValueError("Misaligned process audio")
        with self.lock:
            at = self.frames
            self.frames += len(data) // 4
            self.parts.append((at, self.frames, data))
            while self.parts[0][1] <= self.frames - 125 * RATE:
                self.parts.popleft()

    def take(self, first, end):
        result = self.sample(first, end)
        if result is None:
            return None
        chunks, gaps, discontinuities = result
        if gaps or discontinuities:
            raise ValueError("Segment includes a process capture gap or discontinuity")
        return chunks

    def sample(self, first, end):
        """Return PCM and the exact sample-relative defects. Invalid timestamps never qualify."""
        a, b = first * RATE, end * RATE
        if not 0 <= first < end <= first + 120:
            raise ValueError("Invalid segment")
        with self.lock:
            if self.frames < b:
                return None
            if not self.parts or self.parts[0][0] > a:
                raise ValueError("Pre-roll expired")
            blocks = [(x, y, data) for x, y, data in self.parts if y > a and x < b]
        if self.meta["timestampErrors"]:
            raise ValueError("Unreliable process capture timestamps")
        gaps = [[max(0, x-a), min(b, y)-a] for x, y in self.meta["gaps"] if x < b and y > a]
        cuts = [pos-a for pos in self.meta["discontinuities"] if a <= pos < b]
        return [data[4*max(0, a-x):4*(min(b, y)-x)] for x, y, data in blocks], gaps, cuts

    def discard(self):
        with self.lock:
            self.parts.clear()


def binding(manifest, paths):
    """Use the caller's exact State directory, never implicit harness-home defaults."""
    from hd2h import hellforge
    from hd2h.state import State
    canonical_directory(str(paths.state))
    root = canonical_directory(str(paths.hellforge))
    canonical_directory(str(paths.exe.parent))
    current = State(paths.state).load()
    if (not current or paths.target != "hellforge" or paths.profile != "clonedivers-armory"
            or current.get("target") != paths.target or current.get("profile") != paths.profile
            or current.get("preset") != "private" or current.get("privacy") != "invite"
            or any(not current.get(k) or current[k] != manifest.get(k)
                   for k in (*recorder.FIELDS, "target", "profile", "preset", "privacy"))
            or current.get("created") is None
            or any(current.get(k) != manifest.get(k) for k in ("created", "runner_pid", "hellforge_run_id"))
            or type(current["pid"]) is not int or not 0 < current["pid"] < 2**32
            or hellforge.copy_games(paths) != [current["pid"]]):
        raise RuntimeError("Expected one matching private QA game")
    run = canonical_directory(current["run"])
    native = canonical_directory(current["hellforge_run"])
    if (run.parent != paths.runs or native.parent != root/"logs"/"sessions"
            or paths.exe != root/"game"/"bin"/"helldivers2.exe" or paths.exe.resolve(strict=True) != paths.exe
            or run.is_relative_to(root) or root.is_relative_to(run)):
        raise ValueError("Unexpected QA locations")
    result = native/"result.json"
    if result.exists():
        state = json.loads(result.read_bytes())
        if state.get("completedUtc") or state.get("gamePid") not in (None, current["pid"]):
            raise RuntimeError("Native session completed or its game PID changed")
    return {**{k: current[k] for k in recorder.FIELDS}, "game": str(paths.exe)}


def timestamp():
    return datetime.now(timezone.utc).isoformat()


class Segments:
    """One activation per fresh Windows harness process. Never starts or controls a game."""
    def __init__(self, manifest, paths, check, *, seconds=3600, keep_partial=False, buffer_ms=None,
                 isolated=False, boost_reader=False):
        if type(boost_reader) is not bool or (boost_reader and isolated is not True):
            raise ValueError("Reader boost requires process isolation")
        if type(isolated) is not bool or (isolated and buffer_ms is None):
            raise ValueError("Isolated reader requires an explicit diagnostic buffer request")
        self.isolated = isolated
        if buffer_ms is not None and (type(buffer_ms) is not int or not 100 <= buffer_ms <= 1000):
            raise ValueError("Segment buffer must be 100–1000 ms")
        self.buffer_ms = buffer_ms
        if type(keep_partial) is not bool:
            raise ValueError("Partial audio retention requires an explicit boolean")
        self.keep_partial = keep_partial
        if not callable(check) or type(seconds) is not int or not 30 <= seconds <= 10800:
            raise ValueError("Supply a live idle guard and 30–10800 second deadline")
        self.guard, self.seconds = check, seconds
        self.manifest, self.paths = dict(manifest), paths
        if isolated:
            from isolated_audio import RemoteRing
            self.ring = RemoteRing(boost_reader=boost_reader)
        else:
            self.ring = Ring()
        self.ending = threading.Event()
        self.jobs = {}
        self.lock = threading.Lock()
        self.error = None
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.monitor = threading.Thread(target=self._watch, daemon=True)

    def _guard(self):
        try:
            if self.guard() is not True:
                raise RuntimeError("QA activity guard refused recording")
        except BaseException as exc:
            self._abort(exc)
            raise

    def _check(self):
        if self.error:
            raise RuntimeError("Segment recorder interrupted") from self.error
        if self.ending.is_set():
            raise RuntimeError("Recorder stopped")
        self._guard()
        try:
            if binding(self.manifest, self.paths) != self.session:
                raise RuntimeError("Live QA session changed")
            canonical_directory(str(self.output))
        except BaseException as exc:
            self._abort(exc)
            raise
        self._guard()

    def _running(self):
        if self.ending.is_set():
            return False
        self._guard()
        if time.monotonic() - self.heartbeat > 2:
            raise TimeoutError("Recorder monitor stalled")
        return True

    def _abort(self, exc):
        if self.error is None:
            self.error = exc
        self.ending.set()

    def _read(self):
        try:
            if self.isolated:
                self.ring.run(self.session, self.manifest["created"], self.seconds, self.buffer_ms, self._running)
                return
            import process_loopback
            options = {} if self.buffer_ms is None else {"buffer_ms": self.buffer_ms}
            process_loopback.stream_process(self.session["pid"], self.session["game"], self.seconds,
                                            self.ring, self.ring.meta, self._running, **options)
            if not self.ending.is_set():
                raise TimeoutError("Recorder deadline reached")
        except BaseException as exc:
            self._abort(exc)
        finally:
            self.ring.discard()

    def _watch(self):
        try:
            while not self.ending.wait(.15):
                self._check()
                self.heartbeat = time.monotonic()
                with self.lock:
                    pending = [j for j in self.jobs.values() if j.get("window") and not j["finished"].is_set()]
                for job in pending:
                    try:
                        sample = self.ring.sample(*job["window"])
                    except ValueError as exc:
                        job["error"] = exc
                        self._dropped(job, str(exc))
                        job["finished"].set()
                        continue
                    if sample is not None:
                        chunks, gaps, cuts = sample
                        if gaps or cuts:
                            job["error"] = ValueError(
                                f"Segment includes {len(gaps)} process gaps and {len(cuts)} discontinuities")
                            if self.keep_partial:
                                self._save(job, chunks, gaps, cuts)
                            else:
                                self._dropped(job, "missing interval or discontinuity", gaps, cuts)
                        else:
                            self._save(job, chunks)
                        del chunks, sample
                        job["finished"].set()
        except BaseException as exc:
            self._abort(exc)

    def __enter__(self):
        self._guard()
        self.session = binding(self.manifest, self.paths)
        self.output = Path(self.session["run"])/"audio"
        self.output.mkdir(exist_ok=True)
        self._check()
        self.heartbeat = time.monotonic()
        self.monitor.start()
        try:
            self.reader.start()
            until = time.monotonic() + 18
            while self.ring.frames < 7 * RATE:
                self._guard()
                if self.ending.wait(.05) or time.monotonic() > until:
                    raise RuntimeError("Unable to prime process audio") from self.error
            self._check()
            return self
        except BaseException:
            self.close()
            raise

    def close(self):
        self.ending.set()
        if self.isolated and self.reader.is_alive():
            self.reader.join(2)
            if self.reader.is_alive():
                self.ring.interrupt()
        for thread in (self.reader, self.monitor):
            if thread.is_alive():
                thread.join(10)
        self.ring.discard()

    def __exit__(self, typ, err, tb):
        try:
            if typ is None:
                for label in self.jobs:
                    self.wait(label)
                self._check()
        finally:
            self.close()

    def _begin(self, label, kind):
        if not re.fullmatch("[A-Za-z0-9_-]{1,80}", label):
            raise ValueError("Invalid label")
        path = self.output/(label+".wav")
        if (any(path.with_suffix(ext).exists() for ext in (".wav", ".json", ".partial.wav", ".partial.json", ".dropped.json"))
                or label.casefold() in self.jobs):
            raise ValueError("New recording label required")
        tag = uuid.uuid4().hex
        (self.output/tag).mkdir()
        job = dict(path=path, captureId=tag, marks=[], kind=kind, finished=threading.Event())
        with self.lock:
            self.jobs[label.casefold()] = job
        return job

    def control(self, label, seconds=30, *, pre_roll=0):
        """Keep a bounded segment, optionally including existing guarded game audio.

        With pre-roll, round back to the previous second so the requested
        history is never shortened. The total duration includes the history.
        """
        self._check()
        if type(seconds) is not int or not 1 <= seconds <= 120:
            raise ValueError("Invalid control length")
        if type(pre_roll) is not int or not 0 <= pre_roll <= 10 or pre_roll >= seconds:
            raise ValueError("Invalid control pre-roll")
        elapsed = time.perf_counter_ns() - self.ring.meta["startNs"]
        first = elapsed // NS - pre_roll if pre_roll else (elapsed + NS - 1) // NS
        if elapsed < 0 or first < 0:
            raise ValueError("Insufficient guarded audio history")
        job = self._begin(label, "continuous")
        job["window"] = (first, first + seconds)

    def mark(self, label, event, item, item_type):
        self._check()
        job = self._begin(label, "triggered") if event == "identity" else self.jobs[label.casefold()]
        marks = job["marks"]
        if (job["kind"] != "triggered" or len(marks) >= len(ORDER) or event != ORDER[len(marks)]
                or not item or type(item_type) is not int or marks and
                (marks[0]["item"] != item or marks[0]["itemType"] != item_type)):
            raise ValueError("Wrong item or marker sequence")
        dest = canonical_directory(str(self.output/job["captureId"]))
        row = dict(event=event, item=item, itemType=item_type, timeNs=time.perf_counter_ns(),
                   captureId=job["captureId"], pid=self.session["pid"], session=self.session["session"])
        if event in ("identity", "effect"):
            from hd2h import capture
            image = dest/(uuid.uuid4().hex+".png")
            capture.shoot(self.session["pid"], image)
            row.update(image=image.name, sha256=recorder.identify(image), imageNs=time.perf_counter_ns())
        self._check()
        recorder.publish(dest/(event+".json"), row)
        marks.append(row)
        if event == "stop":
            job["window"] = window(self.ring.meta["startNs"], marks)
        return row.copy()

    def wait(self, label):
        job = self.jobs[label.casefold()]
        if "window" not in job:
            raise ValueError("Incomplete sequence of markers")
        deadline = time.monotonic() + 125
        while not job["finished"].wait(.1):
            self._running()
            if self.ending.is_set() or time.monotonic() > deadline:
                raise RuntimeError("Segment capture interrupted") from self.error
        if "error" in job:
            raise job["error"]
        return job["path"]

    def _diagnostics(self, job):
        if self.buffer_ms is None:
            return {}
        src = self.ring.meta
        first, end = (t * RATE for t in job["window"])
        # Counters and the high-water mark are cumulative through the snapshot.
        # Incident details are window-relative and bounded independently of gap lists.
        reader = dict(src["reader"])
        history = list(src["anomalies"])
        incidents = []
        for item in history:
            start = item["frame"]
            if start < end and start + max(0, item["qpcDeltaFrames"]) >= first:
                incidents.append(dict(item, frame=start-first))
        result = dict(reader=reader, readerWindowStartFrame=first, readerAnomalies=incidents,
                      readerHistoryTruncated=reader["anomalyCount"] > len(history))
        if "devicePosition" in src:
            device = dict(src["devicePosition"])
            steps = list(src["deviceSteps"])
            result.update(readerDevicePosition=device,
                          readerDeviceSteps=[dict(row, frame=row["frame"]-first) for row in steps
                                             if first <= row["frame"] < end],
                          readerDeviceHistoryTruncated=device["otherSteps"] > len(steps))
        return result

    def _dropped(self, job, reason, gaps=(), cuts=()):
        if self.buffer_ms is None:
            return
        self._check()
        failure = dict(status="dropped", reason=reason, captureId=job["captureId"], kind=job["kind"],
                       gaps=list(gaps), discontinuities=list(cuts), **self._diagnostics(job))
        self._check()
        recorder.publish(job["path"].with_suffix(".dropped.json"), failure)

    def _save(self, job, chunks, gaps=(), cuts=()):
        self._check()
        partial = bool(gaps or cuts)
        if partial and not self.keep_partial:
            raise ValueError("Partial capture retention disabled")
        a, b = job["window"]
        src = self.ring.meta
        path = job["path"].with_suffix(".partial.wav") if partial else job["path"]
        start = src["startNs"] + a * NS
        tag = job["captureId"]
        temp = canonical_directory(str(self.output/tag))/"capture.partial.wav"
        stamp = datetime.fromisoformat(src["streamOpenRequestedUtc"]).timestamp() + a
        meta = dict(self.session, scope=recorder.SCOPE, image=src["image"], captureId=tag,
                    rate=RATE, channels=2, kind=job["kind"], requestedSeconds=b-a, frames=(b-a)*RATE,
                    startNs=start, stopNs=start+(b-a)*NS, segmented=True, packets=len(chunks),
                    startedUtc=datetime.fromtimestamp(stamp, timezone.utc).isoformat(),
                    timestampErrors=0, gaps=list(gaps), discontinuities=list(cuts), callbackErrors=[], callbackStatuses=[])
        meta.update(self._diagnostics(job))
        published = created = False
        try:
            with temp.open("xb") as stream, wave.open(stream, "wb") as wav:
                created = True
                wav.setparams((2, 2, RATE, 0, "NONE", "NONE"))
                for chunk in chunks:
                    wav.writeframesraw(chunk)
            verify = recorder.inspect_route if partial else recorder.validate
            meta.update(verify(temp, meta, self.session))
            self._check()
            os.link(temp, path)
            published = True
            meta.update(status="partial" if partial else "complete", finishedUtc=timestamp(), capturedSeconds=b-a,
                        elapsedMonotonicSeconds=b-a)
            self._check()
            recorder.publish(path.with_suffix(".json"), meta)
        except BaseException:
            if published:
                path.unlink(missing_ok=True)
            raise
        finally:
            if created:
                temp.unlink(missing_ok=True)
