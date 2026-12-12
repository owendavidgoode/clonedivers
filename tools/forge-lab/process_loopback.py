"""Windows WASAPI process-tree backend for the lab recorder. Never opens a default device.

Run one asynchronous activation per helper process. This keeps the COM callback
and its vtable alive even if Windows finishes activation after our timeout.
"""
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


def stream_process(pid, expected_image, seconds, wav, meta, running=None):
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
            invoke(client, 3, [U, U, Q, Q, P, P], 0, 0x88020000, 1000000, 0, fmt, None)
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
    meta.update(packets=0, gaps=[], trimmedFrames=0, discontinuities=[], timestampErrors=0)
    while frames < target:
        if running is not None and not running():
            return
        if time.perf_counter_ns() - start > seconds * 1e9 + 250000000:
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
                raise RuntimeError("Unreliable WASAPI timestamps")
            # WASAPI reports QPC in 100 ns units. perf_counter uses QPC on Windows.
            at = round((qpc.value * 100 - start) * 48000 / 1e9)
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
