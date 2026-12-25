"""Bounded local performance capture for a known QA game PID. No game launch or uploads."""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import csv
import ctypes as ct
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import statistics
import subprocess
import time
import uuid

PRESENTMON = Path(__file__).resolve().parents[2] / "dist" / "PresentMon.exe"
PIN = "9bec3083069f58f911e6a512f4806db51a27bd096103087bc1d05ef54c80a191"


def utc():
    return datetime.now(timezone.utc).isoformat()


def stats(values):
    if not values:
        return None
    values = sorted(values)
    return dict(count=len(values), median=statistics.median(values), max=values[-1],
                p95=values[math.ceil(.95 * len(values)) - 1],
                p99=values[math.ceil(.99 * len(values)) - 1])


def frames(path, pid):
    # Independent chains must not inflate FPS or hide long intervals.
    streams = defaultdict(list)
    missing = Counter()
    with Path(path).open(encoding="utf-8-sig", newline="") as f:
        rows = csv.DictReader(f)
        if not {"Application", "ProcessID", "SwapChainAddress", "MsBetweenPresents"} <= set(rows.fieldnames or []):
            raise ValueError("Missing PresentMon v1 columns")
        for row in rows:
            if row["Application"].lower() != "helldivers2.exe" or row["ProcessID"] != str(pid):
                raise ValueError("Unexpected PresentMon identity")
            chain = row["SwapChainAddress"]
            if row["MsBetweenPresents"] in ("NA", ""):
                missing[chain] += 1
                continue
            ms = float(row["MsBetweenPresents"])
            if not chain or not math.isfinite(ms) or ms <= 0:
                raise ValueError("Invalid present interval")
            streams[chain].append(ms)
    if not streams:
        raise ValueError("No usable app presents")
    result = {}
    for chain, ms in streams.items():
        streak = longest = 0
        for dt in ms:
            streak = streak + 1 if dt >= 900 else 0
            longest = max(longest, streak)
        result[chain] = dict(intervalMs=stats(ms), missingIntervals=missing[chain],
                             observedSeconds=sum(ms) / 1000, fps=1000 * len(ms) / sum(ms),
                             over50Ms=sum(dt > 50 for dt in ms), over100Ms=sum(dt > 100 for dt in ms),
                             longestConsecutiveAtLeast900Ms=longest)
    return result


def memory_summary(rows):
    result = {}
    for key in ("privateBytes", "workingSetBytes", "gpuDedicatedBytes", "gpuSharedBytes", "gpuEnginePeakPercent"):
        valid = [r[key] for r in rows if r.get(key) is not None]
        result[key] = dict(missing=len(rows)-len(valid), stats=stats(valid),
                           delta=valid[-1]-valid[0] if len(valid) > 1 else None)
    return result


def samples(path):
    rows = [json.loads(line) for line in path.read_text(encoding="utf-8-sig").splitlines()]
    if not rows:
        raise ValueError("Empty sample file")
    times = [datetime.fromisoformat(row["utc"].replace("Z", "+00:00")) for row in rows]
    if any(t.tzinfo is None for t in times) or any(b <= a for a, b in zip(times, times[1:])):
        raise ValueError("Unordered or naive sample clock")
    return rows, times


def memory_archive(path):
    from operation_receipt import receipt
    rows, times = samples(path)
    pid = rows[0]["pid"]
    if type(pid) != int or pid <= 0 or any(row["pid"] != pid for row in rows):
        raise ValueError("Mixed memory trace PID")
    backend = path.parent / "hellforge-session/backend"
    events = []
    if backend.is_dir():
        for i, mission in enumerate(receipt(backend)["missions"], start=1):
            for key in ("start", "end", "abandon"):
                if key in mission:
                    at = datetime.fromisoformat(mission[key]["timeUtc"].replace("Z", "+00:00"))
                    events.append((at, f"mission{i}-d{mission['difficulty']}-{key}"))
    phases = defaultdict(list)
    for t, row in zip(times, rows):
        phase = next((label for at, label in reversed(events) if t >= at),
                     "beforeStart" if events else "unscoped")
        phases[phase].append(row)
    return dict(pid=pid, seconds=(times[-1]-times[0]).total_seconds(), samples=len(rows),
                phases={k: memory_summary(v) for k, v in phases.items()}, qualified=False)


def pool_archive(path):
    rows, times = samples(path)
    capacities = defaultdict(list)
    for row in rows:
        if "capacity" not in row:
            continue
        capacity, used = row["capacity"], row["used"]
        if type(capacity) != int or type(used) != int or capacity <= 0 or not 0 <= used <= capacity:
            raise ValueError("Invalid pool occupancy")
        capacities[capacity].append(used)
    if not capacities:
        raise ValueError("No pool observations")
    return dict(seconds=(times[-1]-times[0]).total_seconds(), samples=len(rows),
                missing=len(rows)-sum(map(len, capacities.values())),
                capacities={k: dict(used=stats(v), peakFraction=max(v)/k) for k, v in capacities.items()},
                qualified=False)


# PDH_FMT_COUNTERVALUE_ITEM_W for 64-bit Python. No instance gives None, never a fabricated zero.
class Item(ct.Structure):
    _fields_ = [("instance", ct.c_wchar_p), ("status", ct.c_uint32), ("value", ct.c_double)]


class Counters:
    def __init__(self, pid):
        self.pid = pid
        self.pdh = ct.WinDLL("pdh.dll")
        self.query = ct.c_void_p()
        self.handles = {}
        if self.pdh.PdhOpenQueryW(None, 0, ct.byref(self.query)):
            return
        for key, suffix in (("gpuDedicatedBytes", r"GPU Process Memory(pid_{}_*)\Dedicated Usage"),
                            ("gpuSharedBytes", r"GPU Process Memory(pid_{}_*)\Shared Usage"),
                            ("gpuEnginePeakPercent", r"GPU Engine(pid_{}_*)\Utilization Percentage")):
            handle = ct.c_void_p()
            if not self.pdh.PdhAddEnglishCounterW(self.query, "\\" + suffix.format(pid), 0, ct.byref(handle)):
                self.handles[key] = handle
        self.pdh.PdhCollectQueryData(self.query)

    def sample(self):
        if not self.query or self.pdh.PdhCollectQueryData(self.query):
            return {}
        result = {}
        for key, handle in self.handles.items():
            size, count = ct.c_uint32(), ct.c_uint32()
            args = (handle, 0x200, ct.byref(size), ct.byref(count))
            rc = self.pdh.PdhGetFormattedCounterArrayW(*args, None)
            if rc & 0xffffffff != 0x800007d2 or not 0 < size.value <= 1048576:
                continue
            buf = ct.create_string_buffer(size.value)
            if self.pdh.PdhGetFormattedCounterArrayW(*args, buf) or count.value * ct.sizeof(Item) > len(buf):
                continue
            values = [s.value for s in (Item * count.value).from_buffer(buf)
                      if s.status in (0, 1) and s.instance.startswith(f"pid_{self.pid}_")
                      and math.isfinite(s.value) and s.value >= 0]
            if len(values) == count.value and values:
                result[key] = max(values) if key.startswith("gpuEngine") else int(sum(values))
        return result

    def close(self):
        if self.query:
            self.pdh.PdhCloseQuery(self.query)


class ProcessMemory(ct.Structure):
    _fields_ = [("cb", ct.c_uint32), ("faults", ct.c_uint32)] + [
        (key, ct.c_size_t) for key in ("peak", "working", "a", "b", "c", "d", "page", "pagePeak", "private")]


class Process:
    def __init__(self, pid):
        self.dll = ct.WinDLL("kernel32.dll", use_last_error=True)
        self.dll.OpenProcess.restype = ct.c_void_p
        # SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION. No process memory access.
        self.handle = ct.c_void_p(self.dll.OpenProcess(0x101000, False, pid))
        if not self.handle:
            raise ct.WinError(ct.get_last_error())

    def check(self, created):
        n = ct.c_uint32(32768)
        name = ct.create_unicode_buffer(n.value)
        times = [ct.c_uint64() for _ in range(4)]
        if not self.dll.QueryFullProcessImageNameW(self.handle, 0, name, ct.byref(n)) or \
                not self.dll.GetProcessTimes(self.handle, *(ct.byref(t) for t in times)) or \
                times[0].value != created or Path(name.value).name.lower() != "helldivers2.exe" or self.exited():
            raise ValueError("QA game process identity mismatch")

    def exited(self):
        value = self.dll.WaitForSingleObject(self.handle, 0)
        if value not in (0, 258):
            raise OSError("Process wait failed")
        return value == 0

    def sample(self):
        m = ProcessMemory()
        m.cb = ct.sizeof(m)
        if not self.dll.K32GetProcessMemoryInfo(self.handle, ct.byref(m), m.cb):
            return {}
        return dict(privateBytes=m.private, workingSetBytes=m.working)

    def close(self):
        self.dll.CloseHandle(self.handle)


def validate_duration(seconds, *, presents_only):
    """Keep the original bounded acquisition, plus a single continuous R04 endurance route."""
    if type(seconds) is not int or type(presents_only) is not bool:
        raise ValueError("Invalid capture duration or mode")
    if not (1 <= seconds <= 3600 or (presents_only and seconds == 5400)):
        raise ValueError("Unsupported capture duration")


def require_presentmon():
    if not PRESENTMON.is_file():
        raise FileNotFoundError(f"PresentMon 2.5.1 required at {PRESENTMON} (no automatic download)")
    if hashlib.sha256(PRESENTMON.read_bytes()).hexdigest() != PIN:
        raise ValueError(f"Expected pinned PresentMon 2.5.1 at {PRESENTMON}")


def capture(session, out, seconds, *, presents_only=False, until_exit=False, cancel=None):
    validate_duration(seconds, presents_only=presents_only)
    info = json.loads(session.read_text(encoding="utf-8-sig"))
    pid, created = info["pid"], info["created"]
    if os.name != "nt" or ct.sizeof(ct.c_void_p) != 8:
        raise ValueError("Windows x64 required")
    if type(pid) != int or not 0 < pid < 2**32 or type(created) != int or created <= 0:
        raise ValueError("Invalid capture identity")
    require_presentmon()
    process = Process(pid)
    try:
        process.check(created)
        out.mkdir(parents=True, exist_ok=False)
        gpu = Counters(pid)
        try:
            return record(process, gpu, pid, created, out, seconds, presents_only=presents_only,
                          until_exit=until_exit, cancel=cancel)
        finally:
            gpu.close()
    finally:
        process.close()


def _retire(child, name, meta, kwargs):
    """Only our own Popen handle and the private ETW session passed to it."""
    if child.poll() is not None:
        meta["presentMonExit"] = child.returncode
        return
    meta["stopRequested"] = True
    try:
        stop = subprocess.run([str(PRESENTMON), "--session_name", name, "--terminate_existing_session"],
                              timeout=5, **kwargs)
        meta["stopExit"] = stop.returncode
    except (OSError, subprocess.SubprocessError) as exc:
        meta["stopError"] = str(exc)
    finally:
        try:
            meta["presentMonExit"] = child.wait(timeout=5)
        except subprocess.TimeoutExpired:
            # A terminated ETW session may leave the timed CLI sleeping. Never
            # look up processes by name or send termination to the game PID.
            meta["recorderForced"] = True
            child.kill()
            meta["presentMonExit"] = child.wait(timeout=3)


def recorder_end(meta):
    """Identify a clean recorder shutdown independently of combat coverage."""
    until_exit = meta.get("untilExit")
    if (type(until_exit) is not bool or meta.get("processExited") is not until_exit
            or type(meta.get("presentMonExit")) is not int or meta["presentMonExit"] != 0
            or any(k in meta for k in ("retireError", "stopError", "recorderForced", "interruption",
                                       "cancelled", "recorderExitedAtSeconds", "frameError"))):
        return None
    if meta.get("stopRequested") is False and "waitTimedOut" not in meta and "stopExit" not in meta:
        return "automatic"
    # --terminate_on_proc_exit can miss a PID exit. Once our process handle
    # signalled, stopping just our named ETW session lets PresentMon flush.
    # A fixed-duration capture must still run to its own scheduled end.
    if (until_exit and meta.get("waitTimedOut") is True and meta.get("stopRequested") is True
            and type(meta.get("stopExit")) is int and meta["stopExit"] == 0):
        return "session-stop"
    return None


def record(process, gpu, pid, created, out, seconds, *, presents_only=False, until_exit=False, cancel=None):
    validate_duration(seconds, presents_only=presents_only)
    name = "Clonedivers-QA-" + uuid.uuid4().hex
    csv_path = out / "frames.csv"
    cmd = [str(PRESENTMON), "--session_name", name, "--process_id", str(pid), "--timed", str(seconds),
           "--terminate_after_timed", "--terminate_on_proc_exit", "--no_console_stats", "--no_track_input",
           "--output_file", str(csv_path)]
    # On some systems no ETW presents are published with the extra GPU and
    # display providers. Use a named, separately paired route on those systems.
    # It measures application presents only. GPU memory counters are independent.
    if presents_only:
        cmd.extend(["--no_track_display", "--no_track_gpu"])
    rows = []
    meta = dict(pid=pid, created=created, startedUtc=utc(), seconds=seconds, presentMonSha256=PIN,
                sessionName=name, qualified=False, frameMode="presents" if presents_only else "full")
    (out / "capture.json").write_text(json.dumps(meta, indent=2))
    meta.update(complete=False, processExited=None, presentMonExit=None, stopRequested=False,
                untilExit=until_exit)
    try:
        process.check(created)
        with (out / "presentmon.log").open("xb") as log, (out / "memory.jsonl").open("x") as f:
            kwargs = dict(creationflags=subprocess.CREATE_NO_WINDOW, stdout=log, stderr=subprocess.STDOUT)
            # Same monotonic clock as the input receipts. PresentMon's relative
            # CSV origin follows Popen by the ETW startup delay.
            t0 = time.monotonic()
            meta.update(originNs=time.perf_counter_ns(), startedUtc=utc())
            child = subprocess.Popen(cmd, **kwargs)
            try:
                while time.monotonic()-t0 < seconds:
                    if process.exited():
                        meta["processExited"] = True
                        break
                    if cancel is not None and cancel.is_set():
                        meta["cancelled"] = True
                        break
                    t = time.monotonic()-t0
                    if child.poll() is not None:
                        meta.setdefault("recorderExitedAtSeconds", t)
                    row = dict(utc=utc(), elapsedSeconds=t, ns=time.perf_counter_ns(), pid=pid,
                               **process.sample(), **gpu.sample())
                    rows.append(row)
                    print(json.dumps(row), file=f, flush=True)
                    time.sleep(max(0, min(t+2, seconds) - (time.monotonic()-t0)))
                if meta["processExited"] is None:
                    meta["processExited"] = process.exited()
                meta["sampledSeconds"] = time.monotonic()-t0
                try:
                    meta["presentMonExit"] = child.wait(timeout=1 if meta["processExited"] and not until_exit else 10)
                except subprocess.TimeoutExpired:
                    meta["waitTimedOut"] = True
            finally:
                if meta["presentMonExit"] is None:
                    try:
                        _retire(child, name, meta, kwargs)
                    except (OSError, subprocess.SubprocessError) as exc:
                        meta["retireError"] = str(exc)
    except BaseException as exc:
        meta["interruption"] = type(exc).__name__ + ": " + str(exc)
        raise
    finally:
        meta.update(finishedUtc=utc(), memory=memory_summary(rows))
        try:
            meta["chains"] = frames(csv_path, pid)
        except (OSError, ValueError, TypeError, AttributeError, KeyError, csv.Error) as exc:
            meta["frameError"] = str(exc)
        meta["complete"] = bool(rows) and recorder_end(meta) is not None
        tmp = out / "summary.json.tmp"
        tmp.write_text(json.dumps(meta, indent=2), encoding="utf-8")
        tmp.replace(out / "summary.json")
    if not meta["complete"]:
        raise RuntimeError("Incomplete capture, inspect summary.json and presentmon.log")
    return meta


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    actions = cli.add_subparsers(dest="mode", required=True)
    live = actions.add_parser("capture")
    live.add_argument("--session", type=Path, required=True)
    live.add_argument("--out", type=Path, required=True)
    live.add_argument("--seconds", type=int, default=1800,
                      help="1 to 3600, or 5400 with --presents-only for a single 90-minute QA trace")
    live.add_argument("--presents-only", action="store_true",
                      help="Record application presents without GPU work or scanout timing")
    archive = actions.add_parser("frames")
    archive.add_argument("--csv", type=Path, required=True)
    archive.add_argument("--pid", type=int, required=True)
    for key in ("memory", "pools"):
        actions.add_parser(key).add_argument("jsonl", type=Path)
    args = cli.parse_args()
    if args.mode == "memory":
        data = memory_archive(args.jsonl)
    elif args.mode == "pools":
        data = pool_archive(args.jsonl)
    elif args.mode == "frames":
        data = frames(args.csv, args.pid)
    else:
        data = capture(args.session, args.out, args.seconds, presents_only=args.presents_only)
    print(json.dumps(data, indent=2))


if __name__ == "__main__":
    main()
