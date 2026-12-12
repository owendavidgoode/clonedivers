#!/usr/bin/env python3
"""Offline Forge memory observations. Python 3.11+, standard library only."""
from __future__ import annotations

import argparse
import json
import math
import os
import re
import stat
import sys
import zipfile
from collections.abc import Sequence
from dataclasses import dataclass
from datetime import datetime, timezone
from typing import Any, NoReturn

MEMBER = "memory-telemetry.json"
LIMIT = 2 * 1024 * 1024
SECOND = 10_000_000  # One DateTimeOffset tick is 100 ns.
MAX_GAP = 30 * SECOND  # Twice the nominal 15-second cadence.
COUNTERS = (
    "AvailableRamBytes", "SystemSwapUsedBytes", "LinuxUnattributedBytes",
    "WorkingSetBytes", "AnonymousResidentBytes", "FileResidentBytes",
    "SharedResidentBytes", "PagefileOrSwapBytes", "DrmResidentVramBytes",
    "DrmResidentGttBytes", "DrmTotalVramBytes", "DrmTotalGttBytes",
    "AmdEvictedVramBytes",
)
Object = dict[str, Any]


class Refused(ValueError):
    """Never attach input text to a diagnostic."""


def require(ok: bool) -> None:
    if not ok:
        raise Refused()


def invalid(_: str) -> NoReturn:
    raise Refused()


def finite(value: str) -> float:
    n = float(value)
    require(math.isfinite(n))
    return n


def unique(pairs: list[tuple[str, Any]]) -> Object:
    obj = dict(pairs)
    require(len(obj) == len(pairs))
    return obj


def number(value: Any, maximum: int = 2**31 - 1) -> int:
    require(type(value) is int and 0 <= value <= maximum)
    return value


def count_bytes(value: Any) -> int | None:
    return None if value is None else number(value, 2**64 - 1)


def ticks(value: Any) -> int:
    require(isinstance(value, str))
    match = re.fullmatch(
        r"[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}"
        r"(?:\.([0-9]{1,7}))?(?:Z|[+-](?:(?:0[0-9]|1[0-3]):[0-5][0-9]|14:00))", value)
    if not match:
        raise Refused()
    moment = datetime.fromisoformat(value).astimezone(timezone.utc)
    offset = moment - datetime(1, 1, 1, tzinfo=timezone.utc)
    fraction = (match[1] or "").ljust(7, "0")
    return (offset.days * 86400 + offset.seconds) * SECOND + int(fraction)


def read_member(path: str) -> Object:
    # Consult the directory, then open only the root member by ZipInfo.
    require(stat.S_ISREG(os.stat(path).st_mode))
    with zipfile.ZipFile(path) as archive:
        found = [z for z in archive.infolist() if z.filename == MEMBER]
        require(len(found) == 1)
        z = found[0]
        require(z.orig_filename == MEMBER and 0 < z.file_size < LIMIT)
        require(stat.S_IFMT(z.external_attr >> 16) in (0, stat.S_IFREG))
        require(z.compress_type in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED))
        with archive.open(z) as stream:
            data = stream.read(LIMIT)
        require(len(data) == z.file_size)
    obj = json.loads(data.decode("utf-8-sig"), object_pairs_hook=unique,
                     parse_float=finite, parse_constant=invalid)
    require(isinstance(obj, dict))
    return obj


@dataclass(frozen=True)
class Point:
    when: int
    games: int
    segment: int | None
    counters: dict[str, int | None]


@dataclass(frozen=True)
class Report:
    when: int
    active: int
    system: dict[str, int | None]
    history: Object | None
    rows: list[Point]
    omitted: int


def read_report(path: str) -> Report:
    obj = read_member(path)
    capture = obj["CapturedAtReportUtc"]
    when = ticks(capture["CapturedUtc"])
    system = capture["System"]
    observed = {}
    for flag, key in (("AvailableRamObserved", "AvailableRamBytes"),
                      ("SwapObserved", "SwapUsedBytes")):
        require(type(system[flag]) is bool)
        value = number(system[key], 2**64 - 1)
        observed[key] = value if system[flag] else None
    observed["LinuxUnattributedBytes"] = count_bytes(system.get("LinuxUnattributedBytes"))
    processes = capture["Processes"]
    require(isinstance(processes, list))
    active = 0
    for proc in processes:
        name = proc["Name"]
        require(isinstance(name, str))
        active += int(name.isascii() and name.lower() in ("helldivers2", "helldivers2.exe"))
    history = obj.get("History")
    points: list[Point] = []
    omitted = 0
    if history is not None:
        require(isinstance(history, dict) and number(history["Format"]) == 1)
        samples = history["Samples"]
        require(isinstance(samples, list) and len(samples) <= 512)
        omitted = number(history["Omitted"])
        require(number(history["SampleCount"]) == omitted + len(samples))
        for row in samples:
            games = number(row["GamesObserved"])
            segment = row.get("Segment")
            if segment is not None:
                segment = number(segment)
                require(segment > 0)
            require((games == 1) == (segment is not None))
            values = {key: count_bytes(row.get(key)) for key in COUNTERS}
            points.append(Point(ticks(row["CapturedUtc"]), games, segment, values))
    return Report(when, active, observed, history, points, omitted)


def intervals(rows: list[Point]) -> Object:
    differences = [b.when - a.when for a, b in zip(rows, rows[1:])]
    return {
        "rows": len(rows),
        "spanSeconds": (rows[-1].when - rows[0].when) / SECOND if rows else None,
        "ordered": all(t > 0 for t in differences),
        "longestIntervalSeconds": max(differences) / SECOND if differences else None,
        "intervalsOver30Seconds": sum(t > MAX_GAP for t in differences),
    }


def segment_stats(rows: list[Point]) -> Object:
    stats = {}
    for key in COUNTERS:
        values = [p.counters[key] for p in rows]
        seen = [n for n in values if n is not None]
        first, last = values[0], values[-1]
        stats[key] = {
            "observed": len(seen), "first": first, "last": last, "peak": max(seen, default=None),
            "delta": last - first if len(rows) >= 2 and first is not None and last is not None else None,
        }
    return {**intervals(rows), "bytes": stats}


def describe(report: Report) -> Object:
    rows = report.rows
    groups: list[list[Point]] = []
    previous: Point | None = None
    for p in rows:
        if p.segment is not None:
            if previous is None or previous.segment != p.segment or p.when <= previous.when:
                groups.append([])
            groups[-1].append(p)
        previous = p
    starts = [group[0].segment for group in groups]
    return {
        "gamesAtReport": report.active, "systemBytes": report.system,
        "historySupported": report.history is not None,
        "omitted": report.omitted if report.history is not None else None,
        "history": intervals(rows),
        "firstSampleGames": rows[0].games if rows else None,
        "lastSampleGames": rows[-1].games if rows else None,
        "multipleGameSamples": sum(p.games > 1 for p in rows),
        "segmentsIncreasing": all(a is not None and b is not None and b > a
                                  for a, b in zip(starts, starts[1:])),
        "withinReportTime": all(p.when <= report.when for p in rows),
        "segments": [segment_stats(group) for group in groups],
    }


def compare(idle: Report, ended: Report, after: Report) -> Object:
    reports = [idle, ended, after]
    snapshots = [describe(r) for r in reports]
    checks = {
        "orderedReports": idle.when < ended.when < after.when,
        "fiveMinutesBetweenReports": after.when - ended.when >= 300 * SECOND,
        "noGameAtReports": all(r.active == 0 for r in reports),
        "historySupported": all(r.history is not None for r in reports),
        "orderedSamples": all(s["history"]["ordered"] and s["withinReportTime"]
                              and s["segmentsIncreasing"] for s in snapshots),
        "unchangedHistory": ended.history is not None and ended.history == after.history,
        "newHistory": bool(ended.rows) and all(idle.when < p.when <= ended.when for p in ended.rows),
        "untruncated": all(r.omitted == 0 for r in (ended, after)),
        "singleGameSegment": all(len(s["segments"]) == 1 and s["multipleGameSamples"] == 0
                                 for s in snapshots[1:]),
        "enoughGameSamples": all(any(g["rows"] >= 2 for g in s["segments"])
                                 for s in snapshots[1:]),
        "noLongGameIntervals": all(not g["intervalsOver30Seconds"]
                                   for s in snapshots[1:] for g in s["segments"]),
    }
    coherent = all(checks.values())
    differences: dict[str, int | None] = {}
    for key, baseline in idle.system.items():
        latest = after.system[key]
        differences[key] = latest - baseline if coherent and baseline is not None and latest is not None else None
    return {
        "format": 1, "observationsCoherent": coherent, "checks": checks,
        "afterMinusIdleSystemBytes": differences,
        "endedToAfterReportSeconds": (after.when - ended.when) / SECOND,
        "idle": snapshots[0], "ended": snapshots[1], "after": snapshots[2],
        "scope": "Observations only. Report spacing does not date game exit or prove launcher continuity.",
    }


class Parser(argparse.ArgumentParser):
    def error(self, message: str) -> NoReturn:
        raise Refused()


def check_output(name: str) -> None:
    require(bool(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,95}\.json", name)))
    if os.name == "nt":
        # Windows device aliases can be special even with an extension.
        require(not re.fullmatch(r"CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9]", name.split(".")[0].upper()))
    if sys.platform.startswith("linux"):
        info = os.stat(".")
        require(info.st_uid == os.geteuid() and stat.S_IMODE(info.st_mode) == 0o700)


def main(argv: Sequence[str] | None = None) -> int:
    try:
        parser = Parser(prog="memory.py", allow_abbrev=False)
        for arg in ("idle", "ended", "after", "out"):
            parser.add_argument("--" + arg, required=True, action="append")
        args = parser.parse_args(argv)
        require(all(len(v) == 1 for v in vars(args).values()))
        name = args.out[0]
        check_output(name)
        report = compare(read_report(args.idle[0]), read_report(args.ended[0]), read_report(args.after[0]))
        encoded = (json.dumps(report, allow_nan=False, indent=2) + "\n").encode("ascii")
        flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_BINARY", 0)
        with os.fdopen(os.open(name, flags, 0o600), "wb") as stream:
            if sys.platform.startswith("linux"):
                os.fchmod(stream.fileno(), 0o600)
            stream.write(encoded)
        return 0 if report["observationsCoherent"] else 1
    except Exception:
        # ZIP, JSON and argument exceptions can include private paths or member contents.
        print("Cannot safely read the reports or create a private summary.", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
