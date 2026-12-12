"""Optional per-session WASAPI worker. Anonymous pipes only. No files, network or device fallback."""
from contextlib import contextmanager
import json
import os
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time

NS = 1_000_000_000
RATE = 48_000
LEASE_NS = NS // 4
MAX_HEADER = 2**20


def _line(row):
    return (json.dumps(row, separators=(",", ":")) + "\n").encode("ascii")


def _send(data):
    data = memoryview(data)
    while data:
        size = os.write(1, data)
        if not size:
            raise BrokenPipeError()
        data = data[size:]


def _messages():
    # Use raw descriptors in the daemon thread to avoid buffered IO locks at exit.
    buf = b""
    while True:
        part = os.read(0, 4096)
        if not part:
            return
        buf += part
        while b"\n" in buf:
            row, buf = buf.split(b"\n", 1)
            yield json.loads(row)
        if len(buf) > 8192:
            raise ValueError("Excessive control message")


def _config(row):
    pid, image, created, seconds, buffer_ms = (row[k] for k in ("pid", "game", "created", "seconds", "bufferMs"))
    if (type(pid) is not int or not 0 < pid < 2**32 or type(created) is not int or created <= 0
            or type(seconds) is not int or not 30 <= seconds <= 10800 or type(buffer_ms) is not int
            or not 100 <= buffer_ms <= 1000 or not Path(image).is_absolute()
            or tuple(x.lower() for x in Path(image).parts[-3:]) != ("game", "bin", "helldivers2.exe")):
        raise ValueError("Invalid bound game or reader parameters")
    return pid, image, created, seconds, buffer_ms


def _prune(ring):
    # The serving thread is the only consumer. The PCM producer only appends
    # ordered defects. Keep every defect still addressable by the 125 s ring.
    oldest = ring.frames - 125 * RATE
    for field in ("gaps", "discontinuities"):
        entries = ring.meta[field]
        count = 0
        for x in entries:
            if (x[1] > oldest if field == "gaps" else x >= oldest):
                break
            count += 1
        if count:
            del entries[:count]


def _thread_api():
    import ctypes as c
    dll = c.WinDLL("kernel32", use_last_error=True)
    dll.GetCurrentThread.argtypes = []
    dll.GetCurrentThread.restype = c.c_void_p
    dll.GetThreadPriority.argtypes = [c.c_void_p]
    dll.GetThreadPriority.restype = c.c_int
    dll.SetThreadPriority.argtypes = [c.c_void_p, c.c_int]
    dll.SetThreadPriority.restype = c.c_int
    return dll


@contextmanager
def _reader_priority(enabled):
    """One relative priority step on the child capture thread only."""
    if type(enabled) is not bool:
        raise ValueError("Expected an explicit scheduling flag")
    if not enabled:
        yield None
        return
    api = _thread_api()
    thread = api.GetCurrentThread()
    previous = api.GetThreadPriority(thread)
    if previous != 0:
        raise RuntimeError("Expected normal thread scheduling before reader boost")
    if not api.SetThreadPriority(thread, 1):  # THREAD_PRIORITY_ABOVE_NORMAL
        raise RuntimeError("Reader scheduling request failed")
    try:
        actual = api.GetThreadPriority(thread)
        if actual != 1:
            raise RuntimeError("Reader scheduling could not be verified")
        yield dict(threadId=threading.get_native_id(), initial=previous, applied=actual,
                   scope="child-capture-thread", level="above-normal")
    finally:
        if not api.SetThreadPriority(thread, previous) or api.GetThreadPriority(thread) != previous:
            raise RuntimeError("Reader scheduling restoration failed")


def _worker(stream):
    from segmented_audio import Ring
    ring = Ring()
    messages = _messages()
    _send(_line(dict(hello=time.perf_counter_ns())))
    initial = next(messages, None)
    if initial is None:
        return
    pid, image, created, seconds, duration = _config(initial)
    pulse = initial["pulse"]
    priority = None
    stop = threading.Event()
    requests = queue.Queue(1)

    def running():
        if stop.is_set():
            return False
        if not 0 <= time.perf_counter_ns() - pulse <= LEASE_NS:
            raise TimeoutError("Parent guard heartbeat expired")
        return True

    def receive():
        nonlocal pulse
        try:
            for row in messages:
                if not running():
                    break
                if "pulse" in row:
                    now = row["pulse"]
                    if type(now) is not int or not pulse <= now <= time.perf_counter_ns():
                        raise RuntimeError("Invalid parent clock")
                    pulse = now
                else:
                    requests.put_nowait(row["window"])
        finally:
            stop.set()

    def serve():
        try:
            while ring.frames < 7 * RATE:
                if stop.wait(.01):
                    return
            src = ring.meta
            _send(_line({k: src[k] for k in ("image", "pid", "created", "streamOpenRequestedUtc", "startNs")}))
            while running():
                _prune(ring)
                try:
                    a, b = requests.get(timeout=1)
                except queue.Empty:
                    continue
                result = dict(window=[a, b])
                try:
                    obtained = ring.sample(a, b)
                except ValueError as exc:
                    result["error"] = str(exc)
                    obtained = None
                if obtained is None and "error" not in result:
                    _send(_line(result))
                    continue
                result["diagnostics"] = {k: list(src[k]) if k in ("anomalies", "deviceSteps") else dict(src[k])
                                         for k in ("reader", "anomalies", "devicePosition", "deviceSteps")}
                # These are cumulative through sampling, like the reader counters.
                result["diagnostics"].update(workerFrames=ring.frames, trimmedFrames=src.get("trimmedFrames"),
                                             timestampErrors=src["timestampErrors"])
                if priority is not None:
                    result["diagnostics"]["reader"]["scheduling"] = priority
                if obtained is None:
                    _send(_line(result))
                    continue
                chunks, gaps, cuts = obtained
                result.update(gaps=gaps, cuts=cuts, lengths=[len(chunk) for chunk in chunks])
                _send(_line(result))
                # Bound GIL hold time for long windows. Recheck the lease between batches.
                for i in range(0, len(chunks), 64):
                    if not running():
                        return
                    _send(b"".join(chunks[i:i+64]))
                del chunks, obtained
        finally:
            stop.set()

    try:
        threading.Thread(target=receive, daemon=True).start()
        threading.Thread(target=serve, daemon=True).start()
        if running():
            with _reader_priority(initial.get("boostReader", False)) as priority:
                stream(pid, image, seconds, ring, ring.meta, running, buffer_ms=duration, created=created)
        if not stop.is_set():
            raise TimeoutError("Reader deadline reached")
    finally:
        stop.set()
        ring.discard()


def _command():
    # Avoid reimporting the supervisor, its controls and any application entry point.
    return [sys.executable, "-I", "-B", "-S", "-u", str(Path(__file__).resolve())]


class RemoteRing:
    """The parent retains the time origin and diagnostic snapshot, never a rolling PCM copy."""
    def __init__(self, *, boost_reader=False):
        if type(boost_reader) is not bool:
            raise ValueError("Expected an explicit scheduling flag")
        self.boost_reader = boost_reader
        self.frames = 0
        self.meta = {}
        self.send_lock = threading.Lock()
        self.proc = None

    def _write(self, row):
        with self.send_lock:
            self.proc.stdin.write(_line(row))
            self.proc.stdin.flush()

    def _read(self):
        line = self.proc.stdout.readline(MAX_HEADER)
        if not line.endswith(b"\n"):
            raise RuntimeError("Isolated reader stopped or sent an invalid response")
        return json.loads(line)

    def run(self, session, created, seconds, buffer_ms, running):
        init = dict(pid=session["pid"], game=session["game"], created=created, seconds=seconds, bufferMs=buffer_ms)
        if self.boost_reader:
            init["boostReader"] = True
        _config(init)
        if not running():
            return
        before = time.perf_counter_ns()
        proc = self.proc = subprocess.Popen(_command(), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                          creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        errors = []

        def prime():
            try:
                hello = self._read()["hello"]
                after = time.perf_counter_ns()
                if not before <= hello <= after:
                    raise RuntimeError("Incompatible performance clocks")
                self.clock = dict(isolatedProcess=True, processId=proc.pid, guardLeaseMs=LEASE_NS // 1_000_000,
                                  clockBracketNs=after-before, boundCreated=created)
                if not running():
                    return
                pulse = time.perf_counter_ns()
                self._write(dict(init, pulse=pulse))
                started.set()
                origin = self._read()
                if (origin["pid"] != session["pid"] or origin["created"] != created
                        or Path(origin["image"]) != Path(session["game"])
                        or not pulse <= origin["startNs"] <= time.perf_counter_ns()):
                    raise RuntimeError("Unexpected isolated reader binding or clock")
                self.meta.update(origin)
                self.frames = 7 * RATE  # Startup latch only. The child checks each window against actual frames.
            except BaseException as exc:
                errors.append(exc)

        started = threading.Event()
        ready = threading.Thread(target=prime, daemon=True)
        ready.start()
        try:
            while running():
                if errors:
                    raise RuntimeError("Isolated reader failed to prime") from errors[0]
                if proc.poll() is not None:
                    raise RuntimeError("Isolated reader exited")
                if started.is_set():
                    self._write(dict(pulse=time.perf_counter_ns()))
                time.sleep(.005)
        finally:
            with self.send_lock:
                try:
                    proc.stdin.close()
                except OSError:  # Windows may report EINVAL when the reader exited.
                    pass
            try:
                proc.wait(timeout=1)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=2)
            ready.join(2)
            proc.stdout.close()

    def sample(self, first, end):
        if not 0 <= first < end <= first + 120:
            raise ValueError("Invalid segment")
        self._write(dict(window=[first, end]))
        data = self._read()
        if data["window"] != [first, end]:
            raise RuntimeError("Mismatched isolated window")
        if "diagnostics" in data:
            self.meta.update(data["diagnostics"])
            if self.boost_reader and self.meta["reader"].get("scheduling", {}).get("applied") != 1:
                raise RuntimeError("Reader scheduling evidence missing")
            self.meta["reader"].update(self.clock)
        if "error" in data:
            raise ValueError(data["error"])
        if "lengths" not in data:
            return None
        size = (end-first) * RATE * 4
        lengths = data["lengths"]
        if sum(lengths) != size or any(type(n) is not int or n <= 0 or n % 4 for n in lengths):
            raise RuntimeError("Invalid isolated packet lengths")
        pcm = memoryview(self.proc.stdout.read(size))
        if len(pcm) != size:
            raise RuntimeError("Incomplete isolated PCM")
        chunks, pos = [], 0
        for n in lengths:
            chunks.append(pcm[pos:pos+n])
            pos += n
        return chunks, data["gaps"], data["cuts"]

    def interrupt(self):
        # Last resort for a suspended worker that cannot drain its pipe.
        if self.proc is not None and self.proc.poll() is None:
            self.proc.kill()

    def discard(self):
        pass  # The child's finally block owns disposal of the ring.


def _pipes():
    import stat
    for fd in (0, 1):
        if not stat.S_ISFIFO(os.fstat(fd).st_mode):
            raise SystemExit("Anonymous control pipes required")
        if sys.platform == "win32":
            import msvcrt
            msvcrt.setmode(fd, os.O_BINARY)


if __name__ == "__main__":
    if sys.platform != "win32" or not sys.flags.isolated or not sys.flags.no_site:
        raise SystemExit("Use the session-bound Segments wrapper")
    _pipes()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from process_loopback import stream_process
    _worker(stream_process)
