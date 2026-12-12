"""Identify only an outstanding, single-use QA input by its own opaque tag.

Unknown input always pauses. No physical device payload, key, coordinate, device
identifier, or other application's input history is read or logged. The only
payload field inspected is the extra information on an otherwise unattributed
keyboard or mouse notification while a matching local tag is pending.
"""
from __future__ import annotations

from collections import Counter
import ctypes as c
import secrets
import threading
import time


class Header(c.Structure):
    _fields_ = [("kind", c.c_uint32), ("length", c.c_uint32),
                ("device", c.c_void_p), ("flags", c.c_size_t)]


class Posted:
    def __init__(self, clock=time.monotonic):
        self.clock = clock
        self.lock = threading.Lock()
        self.pending = {}
        self.totals = Counter()

    def _trim(self, now):
        self.pending = {k: v for k, v in self.pending.items() if 0 <= now - v[1] <= .75}

    def stamp(self, value):
        """Only for input originating at the active reviewed QA driver."""
        if value.kind not in (0, 1):
            raise ValueError("not a QA keyboard or mouse event")
        body = value.payload.key if value.kind == 1 else value.payload.mouse
        if body.extra:
            raise ValueError("refuse to replace existing event metadata")
        with self.lock:
            now = self.clock()
            self._trim(now)
            tag = secrets.randbits(32)
            while not tag or tag in self.pending:
                tag = secrets.randbits(32)
            body.extra = tag
            self.pending[tag] = (value.kind, now)
            self.totals["posted"] += 1

    def identify(self, kind, device_present, get_extra):
        with self.lock:
            self._trim(self.clock())
            if device_present or kind not in (0, 1):
                self.totals["physicalOrOther"] += 1
                return False
            if not any(k == kind for k, _ in self.pending.values()):
                self.totals["unmatched"] += 1
                return False
            tag = get_extra()
            if tag and tag in self.pending and self.pending[tag][0] == kind:
                del self.pending[tag]
                self.totals["acknowledged"] += 1
                return True
            self.totals["unattributed"] += 1
            return False

    def owns(self, user, handle):
        """Read the header first. Do not infer origin from absent device information."""
        fetch = user.GetRawInputData
        fetch.argtypes = [c.c_void_p, c.c_uint, c.c_void_p, c.POINTER(c.c_uint), c.c_uint]
        fetch.restype = c.c_uint
        first = Header()
        h = c.sizeof(first)
        size = c.c_uint(h)
        if fetch(handle, 0x10000005, c.byref(first), c.byref(size), h) != h:
            self.totals["unknownHeader"] += 1
            return False

        def extra():
            # DWORD ExtraInformation follows 12 bytes in RAWKEYBOARD and
            # 20 in RAWMOUSE. Leave those bytes opaque and clear immediately.
            length = h + (16 if first.kind == 1 else 24)
            if first.length != length:
                return None
            n = c.c_uint(length)
            raw = (c.c_uint32 * (length//4))()
            try:
                if fetch(handle, 0x10000003, raw, c.byref(n), h) != length:
                    return None
                if c.string_at(raw, h) != bytes(first):
                    return None
                return raw[-1]
            finally:
                c.memset(raw, 0, length)

        return self.identify(first.kind, bool(first.device), extra)
