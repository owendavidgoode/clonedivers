"""Retire a diagnostic field reader before a natural mission end changes the player.

This is a passive guard. Never send an abandon, confirm a reward, or advance a
debrief here. A completed request can precede the scene change by many seconds.
"""
from __future__ import annotations

import json
from pathlib import Path
import time

from operation_receipt import ABANDON, END, OUTCOMES, START, require


class ObservedDeaths:
    """Deduplicate repeated status samples separately from the audio window budget.

    Scope one instance to one field. A skipped audio window must not hide an
    observation. A new avatar may be lost well within the prior window.
    """

    def __init__(self):
        self.seen = set()
        self.current = None

    def first(self, actor):
        life = actor.get("life")
        if life != 2:
            if life == 3:
                self.current = None
            return False
        avatar = actor.get("avatar")
        if type(avatar) is not int or not 0 < avatar < 0xffffffff:
            # A missing ID during an open episode cannot establish a second loss.
            if self.current is not None:
                return False
            self.current = 0
            return True
        first = avatar not in self.seen and self.current != 0
        self.seen.add(avatar)
        self.current = avatar
        return first


class DiagnosticField:
    """Follow one deployment using only the new bytes in its own backend trace."""

    def __init__(self, log: Path):
        self.log = log
        self.prefix = log.read_bytes()
        require(not self.prefix or self.prefix.endswith(b"\n"), "cannot arm during a partial request")
        self.started = False
        self.terminal = None

    def poll(self):
        raw = self.log.read_bytes()
        require(raw.startswith(self.prefix), "diagnostic backend trace changed")
        delta = raw[len(self.prefix):]
        if delta and not delta.endswith(b"\n"):
            return "pending"
        for line in delta.splitlines():
            record = json.loads(line)
            route = record.get("path")
            if route not in (START, END, ABANDON) or record.get("status") != 200:
                continue
            require(record.get("method") == "POST" and record.get("outcome") == OUTCOMES[route],
                    "unknown diagnostic lifecycle outcome")
            if route == START:
                require(not self.started and self.terminal is None, "new mission arrived during diagnostic")
                self.started = True
            elif self.started:
                # The operation may be retired after a mission loss. The original
                # mission end is still the reason we stopped observing the actor.
                self.terminal = self.terminal or ("ended" if route == END else "abandoned")
        self.prefix = raw
        return self.terminal or ("active" if self.started else "unstarted")

    def phase(self, hold, *, attempts=20):
        """A partial backend write never permits an actor request."""
        for _ in range(attempts):
            state = self.poll()
            if state != "pending":
                require(state != "unstarted", "missing mission start")
                return state
            hold(.05)
        raise ValueError("diagnostic backend request stayed partial")

    def inspect(self, lookup, hold, transition_error):
        """Only suppress a transient player error after an accepted terminal request."""
        if self.phase(hold) != "active":
            return None
        try:
            row = lookup()
        except transition_error as exc:
            if "session is transitioning" not in str(exc):
                raise
            for _ in range(10):
                hold(.1)
                if self.phase(hold) != "active":
                    return None
            raise
        return row if self.phase(hold) == "active" else None


def await_ship(status, hold, *, timeout=120, clock=time.monotonic):
    """Wait for three ship observations without giving the game any input."""
    consecutive = 0
    until = clock() + timeout
    while clock() < until:
        consecutive = consecutive + 1 if status() == 3 else 0
        if consecutive == 3:
            return
        hold(.5)
    raise TimeoutError("natural mission transition did not reach a stable ship")
