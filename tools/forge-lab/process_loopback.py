"""Windows WASAPI process-tree backend for the lab recorder. Never opens a default device.

Run one asynchronous activation per helper process. This keeps the COM callback
and its vtable alive even if Windows finishes activation after our timeout.
"""
from collections import deque
import ctypes as c
from datetime import datetime, timezone
from pathlib import Path
import struct
import threading
import time
import uuid
import wave

P, U, Q, H = c.c_void_p, c.c_uint32, c.c_uint64, c.c_int32
ole = c.WinDLL("ole32")
kernel = c.WinDLL("kernel32", use_last_error=True)
mm = c.WinDLL("mmdevapi")
kernel.OpenProcess.restype = P


def guid(text):
    return c.create_string_buffer(uuid.UUID(text).bytes_le, 16)


def check(hr):
    if hr < 0:
        raise OSError("HRESULT 0x%08x" % (hr & 0xffffffff))


def method(obj, index, *types):
    addr = c.cast(obj, c.POINTER(c.POINTER(P)))[0][index]
    return c.WINFUNCTYPE(H, P, *types)(addr)


def invoke(obj, index, types, *args):
    check(method(obj, index, *types)(obj, *args))


audio = guid("1cb9ad4c-dbfa-4c32-b178-c2f568a703b2")
capture = guid("c8adbd64-e71e-48a0-a4de-185c395cd317")
interfaces = [guid(g).raw for g in (
    "00000000-0000-0000-c000-000000000046",  # IUnknown
    "94ea2b94-e9cc-49e0-c0ff-ee64ca8f5b90",  # IAgileObject
    "41d949ab-9862-444a-80f6-c261334da5eb",  # IActivateAudioInterfaceCompletionHandler
)]
done = threading.Event()
result = H(-1)
client = P()


@c.WINFUNCTYPE(H, P, P, c.POINTER(P))
def query(this, iid, out):
    if c.string_at(iid, 16) in interfaces:
        out[0] = this
        return 0
    out[0] = None
    return -2147467262


@c.WINFUNCTYPE(H, P)
def retain(this):
    return 2


@c.WINFUNCTYPE(H, P)
def release(this):
    return 1


@c.WINFUNCTYPE(H, P, P)
def complete(this, op):
    hr = method(op, 3, P, P)(op, c.byref(result), c.byref(client))
    if hr < 0:
        result.value = hr
    done.set()
    return 0


table = (P * 4)(*[c.cast(f, P) for f in (query, retain, release, complete)])
handler = P(c.addressof(table))


def record(pid, expected_image, seconds, path, meta):
    with path.open("xb") as stream, wave.open(stream, "wb") as wav:
        wav.setparams((2, 2, 48000, 0, "NONE", "NONE"))
        stream_process(pid, expected_image, seconds, wav, meta)


def initialize(client, fmt, meta, buffer_ms):
    # WASAPI's duration is in 100 ns units. A request is not a capacity measurement.
    duration = 100 if buffer_ms is None else buffer_ms
    invoke(client, 3, [U, U, Q, Q, P, P], 0, 0x88020000, duration * 10000, 0, fmt, None)
    if buffer_ms is None:
        return
    capacity = U()
    hr = method(client, 4, P)(client, c.byref(capacity))  # IAudioClient::GetBufferSize
    frames = capacity.value if hr >= 0 and capacity.value else None
    meta["reader"] = dict(requestedBufferMs=duration, capacityFrames=frames,
                          capacityMs=frames / 48 if frames else None,
                          capacityResult=f"0x{hr & 0xffffffff:08x}",
                          clock=time.get_clock_info("perf_counter").implementation,
                          packetClock="IAudioCaptureClient.GetBuffer QPC (100 ns)",
                          backgroundThread=threading.current_thread() is not threading.main_thread(),
                          maxPollIntervalNs=0, maxPollAtFrame=0, anomalyCount=0)
    # Keep a bounded history. No PCM or identifiers in the packet diagnostics.
    meta["anomalies"] = deque(maxlen=128)


def verify_creation(proc, expected):
    times = [Q() for _ in range(4)]
    if not kernel.GetProcessTimes(proc, *(c.byref(t) for t in times)):
        raise c.WinError(c.get_last_error())
    if type(expected) is not int or expected <= 0 or times[0].value != expected:
        raise RuntimeError("Bound process creation time changed")


def stream_process(pid, expected_image, seconds, wav, meta, running=None, *, buffer_ms=None, created=None):
    if buffer_ms is not None and (not callable(running) or type(buffer_ms) is not int or not 100 <= buffer_ms <= 1000):
        raise ValueError("Buffer override requires a guarded reader and 100–1000 ms")
    if c.sizeof(P) != 8 or done.is_set():
        raise RuntimeError("Use a fresh 64-bit Windows process for each capture")
    proc = P(kernel.OpenProcess(0x101000, 0, U(pid)))  # SYNCHRONIZE | QUERY_LIMITED_INFORMATION
    if not proc.value:
        raise c.WinError(c.get_last_error())
    op, src = P(), P()
    try:
        name, length = c.create_unicode_buffer(32768), U(32768)
        if not kernel.QueryFullProcessImageNameW(proc, 0, name, c.byref(length)):
            raise c.WinError(c.get_last_error())
        if Path(name.value).resolve(strict=True) != Path(expected_image).resolve(strict=True):
            raise RuntimeError("Process image is not the bound lab game")
        if created is not None:
            verify_creation(proc, created)
            meta["created"] = created
        meta.update(image=name.value, pid=pid)
        check(ole.CoInitializeEx(None, 0))
        try:
            # VT_BLOB containing PROCESS_LOOPBACK, TargetProcessId, INCLUDE_TARGET_PROCESS_TREE.
            params = (U * 3)(1, pid, 0)
            blob = c.create_string_buffer(struct.pack("<H6xI4xQ", 65, 12, c.addressof(params)))
            check(mm.ActivateAudioInterfaceAsync(r"VAD\Process_Loopback", audio, blob, c.byref(handler), c.byref(op)))
            if not done.wait(8):
                raise TimeoutError("Activation timed out")
            check(result.value)
            fmt = c.create_string_buffer(struct.pack("<HHIIHHH", 1, 2, 48000, 192000, 4, 16, 0))
            initialize(client, fmt, meta, buffer_ms)
            invoke(client, 14, [P, P], capture, c.byref(src))
            if kernel.WaitForSingleObject(proc, 0) != 258:
                raise RuntimeError("Target exited before capture")
            if running is not None and not running():
                return
            meta["streamOpenRequestedUtc"] = datetime.now(timezone.utc).isoformat()
            meta["startNs"] = time.perf_counter_ns()
            invoke(client, 10, [])
            try:
                packets(proc, src, seconds, wav, meta, running)
            finally:
                invoke(client, 11, [])
                meta["stopNs"] = time.perf_counter_ns()
        finally:
            for obj in (src, client, op):
                if obj.value:
                    method(obj, 2)(obj)
            ole.CoUninitialize()
    finally:
        kernel.CloseHandle(proc)


def packets(proc, src, seconds, wav, meta, running):
    data, count, flags, pos, qpc, ready = P(), U(), U(), Q(), Q(), U()
    target = round(48000 * seconds)
    start = meta["startNs"]
    frames = 0
    reader = meta.get("reader")
    last_poll = start
    previous_position = previous_count = None
    if reader is not None:
        # Process-loopback virtual devices can repeat a constant position. Track
        # that separately so it cannot evict actual clock and flag incidents.
        device = meta["devicePosition"] = dict(packets=0, zeroPositions=0, repeated=0,
                                             continuous=0, otherSteps=0)
        meta["deviceSteps"] = deque(maxlen=32)
    meta.update(packets=0, gaps=[], trimmedFrames=0, discontinuities=[], timestampErrors=0)
    while frames < target:
        if running is not None and not running():
            return
        poll = time.perf_counter_ns()
        if reader is not None:
            interval = poll - last_poll
            last_poll = poll
            if interval > reader["maxPollIntervalNs"]:
                reader.update(maxPollIntervalNs=interval, maxPollAtFrame=frames)
        if poll - start > seconds * 1e9 + 250000000:
            raise RuntimeError("WASAPI timebase stalled")
        if kernel.WaitForSingleObject(proc, 0) != 258:
            raise RuntimeError("Target process exited during capture")
        invoke(src, 5, [P], c.byref(ready))
        if not ready.value:
            if time.perf_counter_ns() - start > seconds * 1e9 + 30000000:
                break
            time.sleep(.003)
            continue
        invoke(src, 3, [P] * 5, *[c.byref(x) for x in (data, count, flags, pos, qpc)])
        try:
            n = count.value
            if not n:
                raise RuntimeError("Empty audio packet")
            meta["packets"] += 1
            if flags.value & 1:
                meta["discontinuities"].append(frames)
            if flags.value & 4 or not qpc.value:
                meta["timestampErrors"] += 1
                raise RuntimeError(f"Unreliable WASAPI timestamps at frame {frames}, "
                                   f"packet {meta['packets']}, flags={flags.value}, zeroQpc={not qpc.value}")
            # WASAPI reports QPC in 100 ns units. perf_counter uses QPC on Windows.
            at = round((qpc.value * 100 - start) * 48000 / 1e9)
            if reader is not None:
                # Only QPC and the WASAPI flags determine timing. A repeated
                # device position is advisory even if it is nonzero throughout.
                device["packets"] += 1
                device["zeroPositions"] += int(pos.value == 0)
                if previous_position is not None:
                    step = pos.value - previous_position - previous_count
                    if pos.value == previous_position:
                        device["repeated"] += 1
                    elif step == 0:
                        device["continuous"] += 1
                    else:
                        device["otherSteps"] += 1
                        meta["deviceSteps"].append(dict(frame=frames, deviceDeltaFrames=step))
                previous_position, previous_count = pos.value, n
                if abs(at - frames) > 3 or flags.value & 1:
                    reader["anomalyCount"] += 1
                    meta["anomalies"].append(dict(frame=frames, qpcDeltaFrames=at-frames,
                                                  flags=flags.value,
                                                  packetFrames=n, pollIntervalNs=interval))
            if abs(at - frames) <= 3:
                at = frames
            if running is not None and frames and at < frames:
                # A repeated timestamp after startup cannot qualify a marked segment.
                meta["discontinuities"].append(frames)
            if at > frames:
                end = min(target, at)
                meta["gaps"].append([frames, end])
                # Keep loading-screen gaps invalid without allocating minutes of padding.
                while frames < end:
                    if running is not None and not running():
                        return
                    count_gap = min(end - frames, 48000)
                    wav.writeframesraw(bytes(4 * count_gap))
                    frames += count_gap
            skip = min(n, max(0, frames - at))
            meta["trimmedFrames"] += skip
            length = min(target - frames, n - skip)
            if length:
                wav.writeframesraw(bytes(4 * length) if flags.value & 2 else c.string_at(data.value + skip * 4, 4 * length))
                frames += length
        finally:
            invoke(src, 4, [U], count)
    if running is not None:
        return
    if frames < target:
        meta["gaps"].append([frames, target])
        wav.writeframesraw(bytes((target - frames) * 4))
    meta.update(frames=target, rate=48000, channels=2)
