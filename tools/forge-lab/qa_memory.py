"""Early termination criteria for the single Windows QA host, independent of scores.

Read-only analysis. This never starts a game or changes a machine's memory
settings. A guard trip invalidates a test, including a session with code zero.
"""
from collections import deque
from datetime import datetime
import math

GIB = 1 << 30


class Pressure:
    """Detect an unsafe commitment or the post-freeze allocation ramp.

    The local 64 GiB host ran a normal full mission below 35 GiB of private
    memory. A failed run rose by roughly 1 GiB/s immediately after the last
    present. The absolute bounds also apply during startup.
    """
    def __init__(self):
        self.history = deque()
        self.triggered = None

    def feed(self, seconds: float, private: int, free_commit: int | None = None) -> str | None:
        if (not math.isfinite(seconds) or seconds < 0 or type(private) is not int or private <= 0
                or (free_commit is not None and (type(free_commit) is not int or free_commit < 0))
                or (self.history and seconds <= self.history[-1][0])):
            raise ValueError("unusable pressure sample")
        if self.triggered:
            return self.triggered
        while self.history and seconds-self.history[0][0] > 6.5:
            self.history.popleft()
        if private >= 43 * GIB:
            self.triggered = "qa-private-limit"
        elif free_commit is not None and free_commit < 6 * GIB and private >= 24 * GIB:
            self.triggered = "host-commit-reserve"
        elif seconds >= 45 and private >= 37 * GIB and any(
            seconds-at >= 3.5 and private-value >= 3 * GIB and
            (private-value) / (seconds-at) >= 0.70 * GIB for at, value in self.history
        ):
            self.triggered = "rapid-private-growth"
        self.history.append((seconds, private))
        return self.triggered


def replay(rows):
    guard = Pressure()
    first_pid = None
    first = None
    for r in rows:
        if not isinstance(r.get("pid"), int) or r["pid"] < 1 or r["pid"] != (first_pid or r["pid"]):
            raise ValueError("missing or mixed process")
        first_pid = r["pid"]
        at = datetime.fromisoformat(r["utc"].replace("Z", "+00:00"))
        if at.tzinfo is None:
            raise ValueError("missing timezone")
        first = first or at
        elapsed = (at-first).total_seconds()
        trip = guard.feed(elapsed, r["privateBytes"], r.get("freeCommitBytes"))
        if trip:
            return dict(trigger=trip, elapsed=elapsed, utc=r["utc"], privateBytes=r["privateBytes"], qualified=False)
    if first is None:
        raise ValueError("empty memory trace")
    return dict(trigger=None, qualified=False)
