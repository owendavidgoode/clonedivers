"""Offline reconstruction of a matched idle, game and five-minute post-exit observation.

Keep process-private, GPU and system-wide measurements separate. This result
cannot qualify an exit, attribute a leak or certify an idle desktop by itself.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
import math
from pathlib import Path, PureWindowsPath

import retirement_memory as system
from qa_manifest import PROFILE, digest, require, save_once, sha


def instant(stamp):
    t = datetime.fromisoformat(stamp.replace("Z", "+00:00"))
    require(t.tzinfo is not None and t.utcoffset() == timezone.utc.utcoffset(t), "expected UTC")
    return t.timestamp()


def series(rows, phase, size):
    """Reconstruct a single monotonic timeline on the recorded wall clock."""
    require(rows and rows[0]["phase"] == phase and len(rows) <= 3600, "unexpected phase or length")
    origin = instant(rows[0]["utc"])
    previous = -1
    for row in rows:
        t = row["t"]
        require(
            row["phase"] == phase and type(t) in (int, float) and math.isfinite(t) and t >= 0,
            "invalid observation",
        )
        now = instant(row["utc"])
        require(now > previous and abs(now - origin - t) < 1, "wall clock discontinuity")
        previous = now
        require(
            all(type(row[k]) is int and row[k] >= 0 for k in system.PAGE_FIELDS)
            and row["available"] <= row["physical"] == size
            and size > 0
            and row["commit"] <= row["limit"],
            "invalid memory counter",
        )
    require(rows[0]["t"] < 0.5, "missing first sample")
    if phase == "idle":
        require(30 <= rows[-1]["t"] <= 303, "short or excessive idle control")
    values = system.summary(rows, phase)
    return dict(first=origin, last=previous, count=len(rows), stats=values)


def review(case: Path, idle: Path):
    case, idle = case.resolve(strict=True), idle.resolve(strict=True)
    post = case / "post-memory"
    require(
        not case.is_relative_to(idle) and not idle.is_relative_to(case), "idle history must be independent"
    )
    paths = {
        "session": case / "session.json",
        "processTrace": case / "process.json",
        "idleSummary": idle / "summary.json",
        "idleSamples": idle / "samples.jsonl",
        "postSummary": post / "summary.json",
        "postSamples": post / "samples.jsonl",
    }
    require(
        all(
            p.is_file() and p.resolve(strict=True) == p and 0 < p.stat().st_size <= 16 * 1024 * 1024
            for p in paths.values()
        ),
        "unexpected receipt or link",
    )
    hashes = {key: sha(p) for key, p in paths.items()}
    session, proc, control, after = (
        json.loads(paths[n].read_bytes()) for n in ("session", "processTrace", "idleSummary", "postSummary")
    )
    require(
        type(after["exitedPid"]) is int
        and type(proc["created"]) is int
        and session["profile"] == PROFILE
        and type(session["pid"]) is int
        and session["pid"] > 0
        and type(session["created"]) is int
        and session["created"] > 0
        and type(proc["process"]) is int
        and session["pid"] == proc["process"] == after["exitedPid"]
        and session["created"] == proc["created"]
        and proc["runId"] == PureWindowsPath(session["hellforge_run"]).name,
        "wrong process lifetime",
    )
    require(
        control["qualified"] is False
        and after["qualified"] is False
        and after["handleExited"] is True
        and control["samplesSha256"] == hashes["idleSamples"] == after["idleSamples"]
        and after["samplesSha256"] == hashes["postSamples"]
        and all(after[k] == hashes[k] for k in ("processTrace", "session")),
        "unpaired observations",
    )
    events = proc["events"]
    require(isinstance(events, list) and len(events) >= 3, "missing process timeline")
    kinds = [e["event"] for e in events]
    require(
        kinds[0] == "attached" and kinds[-1] == "terminated" and all(k == "code" for k in kinds[1:-1]),
        "incomplete process timeline",
    )
    code = events[-1]["code"]
    prior = [e["code"] for e in events[1:-1]]
    require(
        type(code) is int
        and -(1 << 31) <= code <= (1 << 32) - 1
        and type(prior[-1]) is int
        and code == prior[-1]
        and prior in ([code], [None, code]),
        "inconsistent terminal code",
    )
    epochs = [instant(e["utc"]) for e in events]
    require(epochs == sorted(epochs), "process event time reversal")
    created = session["created"] / 1e7 - 11644473600  # Windows FILETIME, not session receipt write time.
    idle_samples = [json.loads(line) for line in paths["idleSamples"].read_bytes().splitlines()]
    samples = [json.loads(line) for line in paths["postSamples"].read_bytes().splitlines()]
    cut = next((i for i, row in enumerate(samples) if row["phase"] == "post"), len(samples))
    size = control["idle"]["physical"]
    before = series(idle_samples, "idle", size)
    active = series(samples[:cut], "active", size)
    retired = series(samples[cut:], "post", size)
    require(
        0 <= created - before["last"] <= 300 and created <= epochs[0] <= created + 120,
        "stale or overlapping idle control",
    )
    require(
        created <= active["first"]
        and abs(active["first"] - epochs[0]) <= 10
        and 0 < retired["first"] - active["last"] <= 4
        and abs(retired["first"] - epochs[-1]) <= 3,
        "observation missed process boundary",
    )
    require(
        digest(before["stats"]) == digest(control["idle"])
        and digest(retired["stats"]) == digest(after["post"]),
        "counter summary mismatch",
    )
    result = system.compare(before["stats"], retired["stats"])
    require(digest(result) == digest(after["comparison"]), "comparison changed")
    require(hashes == {k: sha(p) for k, p in paths.items()}, "receipts changed during review")
    return dict(
        hashes=hashes,
        session=session["session"],
        processExit=events[-1]["code"],
        idle=before,
        active=active,
        post=retired,
        comparison=result,
        qualified=False,
        idleToProcessSeconds=created - before["last"],
        exitToPostSeconds=retired["first"] - epochs[-1],
        limitations="Matched Windows counters only. No orphan, leak, unrelated-load or release verdict.",
    )


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("case", type=Path)
    cli.add_argument("--idle", type=Path, required=True)
    cli.add_argument("--out", type=Path, required=True)
    args = cli.parse_args()
    result = review(args.case, args.idle)
    save_once(args.out, result)
    print(result["session"], result["comparison"]["deltaBytes"], "descriptive only")
