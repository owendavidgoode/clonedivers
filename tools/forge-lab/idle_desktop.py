#!/usr/bin/env python3
"""Pause on activity except for a matching one-use QA event receipt."""
from __future__ import annotations

import ctypes as c
from ctypes import wintypes as w
import os
import sys
import threading
import time
from types import TracebackType


class LastInput(c.Structure):
    _fields_ = [("cbSize", w.UINT), ("dwTime", w.DWORD)]


class RawTarget(c.Structure):
    _fields_ = [("usUsagePage", w.USHORT), ("usUsage", w.USHORT),
                ("dwFlags", w.DWORD), ("hwndTarget", w.HWND)]


def idle_seconds() -> float:
    if os.name != "nt":
        raise RuntimeError("requires an interactive Windows desktop")
    user = c.WinDLL("user32", use_last_error=True)
    kernel = c.WinDLL("kernel32", use_last_error=True)
    state = LastInput(c.sizeof(LastInput), 0)
    if not user.GetLastInputInfo(c.byref(state)):
        raise c.WinError(c.get_last_error())
    return ((kernel.GetTickCount() - state.dwTime) & 0xffffffff) / 1000


class DesktopPause(RuntimeError):
    pass


class IdleGuard:
    """An attempt ends on input. A new attempt requires a fresh quiet period.

    SendInput updates the ordinary idle timestamp. After arming we instead
    latch WM_INPUT notifications for keyboards, mice and controllers. Only
    exact outstanding QA input tags are recognized as our own. No keystrokes,
    cursor coordinates or unrelated window titles are read.
    """
    def __init__(self, minimum_seconds: float = 120.0):
        if not 60 <= minimum_seconds <= 3600:
            raise ValueError("expected a 60–3600 second quiet interval")
        self.minimum = minimum_seconds
        self.interrupted = threading.Event()
        self._ready = threading.Event()
        self._closing = threading.Event()
        self._worker = threading.Thread(target=self._watch, daemon=True)
        self._hwnd = 0
        self._error: Exception | None = None
        self._last_activity: float | None = None
        self._heartbeat = 0.0
        from qa_input_receipts import Posted
        self.receipts = Posted()

    def _watch(self) -> None:
        user = c.WinDLL("user32", use_last_error=True)
        user.CreateWindowExW.restype = w.HWND
        user.CreateWindowExW.argtypes = [w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD, c.c_int, c.c_int,
                                        c.c_int, c.c_int, w.HWND, w.HMENU, w.HINSTANCE, w.LPVOID]
        user.DestroyWindow.argtypes = [w.HWND]
        user.RegisterRawInputDevices.argtypes = [c.POINTER(RawTarget), w.UINT, w.UINT]
        user.DispatchMessageW.argtypes = [c.POINTER(w.MSG)]
        user.DispatchMessageW.restype = c.c_ssize_t
        # A dedicated message-only window never takes focus or changes the cursor.
        usages = [2, 6, 4, 5]
        try:
            self._hwnd = user.CreateWindowExW(0, "STATIC", "QA activity", 0, 0, 0, 0, 0, -3, None, None, None)
            if not self._hwnd:
                raise c.WinError(c.get_last_error())
            devices = (RawTarget * len(usages))(*(RawTarget(1, u, 0x100, self._hwnd) for u in usages))
            if not user.RegisterRawInputDevices(devices, len(usages), c.sizeof(RawTarget)):
                raise c.WinError(c.get_last_error())
            self._heartbeat = time.monotonic()
            self._ready.set()
            msg = w.MSG()
            while not self._closing.is_set():
                while user.PeekMessageW(c.byref(msg), None, 0, 0, 1):
                    if msg.message == 0x00ff and not self.receipts.owns(user, msg.lParam):
                        self._last_activity = time.monotonic()
                        self.interrupted.set()
                    if msg.message == 0x0012:
                        return
                    user.DispatchMessageW(c.byref(msg))
                self._heartbeat = time.monotonic()
                self._closing.wait(.008)
        except Exception as exc:
            self._error = exc
        finally:
            self.interrupted.set()
            self._ready.set()
            if self._hwnd:
                remove = (RawTarget * len(usages))(*(RawTarget(1, u, 1, None) for u in usages))
                user.RegisterRawInputDevices(remove, len(usages), c.sizeof(RawTarget))
                user.DestroyWindow(self._hwnd)

    def __enter__(self) -> IdleGuard:
        if idle_seconds() < self.minimum:
            raise DesktopPause("desktop in use")
        self._worker.start()
        try:
            if not self._ready.wait(3):
                raise DesktopPause("activity monitor unavailable")
            if idle_seconds() < self.minimum:
                raise DesktopPause("activity detected during startup")
            self()
            return self
        except BaseException:
            self.close()
            raise

    def __call__(self) -> bool:
        if self._error:
            raise DesktopPause("activity monitor failed") from self._error
        if self.interrupted.is_set():
            raise DesktopPause("operator input, suspend QA actions")
        if not self._worker.is_alive() or time.monotonic() - self._heartbeat > 1.0:
            raise DesktopPause("activity monitor unresponsive")
        return True

    def quiet_for_cleanup(self) -> bool:
        return (not self._error and self._worker.is_alive() and time.monotonic() - self._heartbeat < 1.0
                and (self._last_activity is None or (time.monotonic()-self._last_activity >= self.minimum
                                                    and idle_seconds() >= self.minimum)))

    def close(self) -> None:
        self._closing.set()
        if self._worker.is_alive():
            self._worker.join(timeout=3)

    def __exit__(self, typ: type | None, err: BaseException | None, tb: TracebackType | None) -> None:
        self.close()


if __name__ == "__main__":
    print("desktop idle seconds", round(idle_seconds(), 2))
    try:
        with IdleGuard() as check:
            time.sleep(.15)
            print("raw activity monitor online", check())
    except DesktopPause as exc:
        print(str(exc))
        sys.exit(3)
