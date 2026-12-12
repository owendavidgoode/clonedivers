"""Read-only Windows system counters alongside the isolated QA game lifetime.

Keep system commit, physical availability, system cache, and kernel pool
accounting separate. These counters alone cannot identify a leak or attribute
unrelated activity. Never look up, inspect or terminate another process.
"""
from __future__ import annotations

import argparse
import ctypes as ct
from datetime import datetime, timezone
import json
from pathlib import Path
import statistics
import time

from perf_capture import Process
from qa_manifest import PROFILE, require, save_once, sha

PAGE_FIELDS = ("commit", "limit", "commitPeak", "physical", "available", "systemCache",
               "kernelTotal", "kernelPaged", "kernelNonpaged")
MIB = 1 << 20


class Performance(ct.Structure):
    # psapi.h PERFORMANCE_INFORMATION. The first nine counters are pages.
    _fields_ = ([("cb", ct.c_uint32)] + [(k, ct.c_size_t) for k in (*PAGE_FIELDS, "pageSize")] +
                [(k, ct.c_uint32) for k in ("handles", "processes", "threads")])


def counters():
    raw = Performance()
    raw.cb = ct.sizeof(raw)
    read = ct.WinDLL("kernel32", use_last_error=True).K32GetPerformanceInfo
    read.argtypes = [ct.POINTER(Performance), ct.c_uint32]
    if not read(ct.byref(raw), raw.cb):
        raise ct.WinError(ct.get_last_error())
    require(raw.pageSize > 0 and raw.physical > 0 and raw.available <= raw.physical
            and raw.commit <= raw.limit, "invalid system performance counters")
    return {**{k: getattr(raw, k)*raw.pageSize for k in PAGE_FIELDS},
            "processes": raw.processes, "threads": raw.threads, "handles": raw.handles}


def summary(rows, phase):
    """Only compare like-for-like periods of at least five observations."""
    chosen = [r for r in rows if r["phase"] == phase]
    require(len(chosen) >= 5, "too few observations")
    require(all(a["t"] < b["t"] and b["t"]-a["t"] <= 4.0 for a, b in zip(chosen, chosen[1:])),
            "missing or reordered system observations")
    if phase == "post":
        require(chosen[0]["t"] <= 2.5 and 300 <= chosen[-1]["t"] <= 303, "missing five-minute endpoint")
        chosen = [row for row in chosen if row["t"] >= 290]
        require(len(chosen) >= 5, "missing final ten seconds")
    require(all(type(r[k]) is int and r[k] >= 0 for k in PAGE_FIELDS for r in chosen), "bad counters")
    return {k: statistics.median(r[k] for r in chosen) for k in PAGE_FIELDS}


def compare(idle, after):
    require(idle["physical"] == after["physical"], "system memory changed")
    diff = {k: after[k]-idle[k] for k in PAGE_FIELDS}
    return dict(deltaBytes=diff, nonpagedOver512MiB=diff["kernelNonpaged"] > 512*MIB,
                commitOver512MiB=diff["commit"] > 512*MIB, qualified=False,
                limitations="System-wide change only. Commit includes reclaimable allocations. "
                            "A matched idle control and unrelated activity review are required.")


def observe(path: Path, *, case: Path | None, seconds, control=None):
    require(10 <= seconds <= 300, "idle period out of range")
    require(not control or case, "control requires a case")
    path.mkdir(exist_ok=False, parents=True)
    rows = []
    with (path/"samples.jsonl").open("x", encoding="utf-8") as output:
        def sample(phase, start):
            row = dict(phase=phase, t=time.monotonic()-start, utc=datetime.now(timezone.utc).isoformat(), **counters())
            print(json.dumps(row), file=output, flush=True)
            rows.append(row)
            return row["t"]

        if case is None:
            start = time.monotonic()
            while sample("idle", start) < seconds:
                time.sleep(2)
            result = dict(idle=summary(rows, "idle"), qualified=False)
        else:
            receipt = case/"session.json"
            receipt_pin = sha(receipt)
            session = json.loads(receipt.read_bytes())
            game = Path(session["hellforge_run"]).parents[2]/"game"/"bin"/"helldivers2.exe"
            require(session["profile"] == PROFILE and type(session["pid"]) is int and session["pid"] > 0 and
                    type(session["created"]) is int and session["created"] > 0 and
                    not (case/"restoration.json").exists(), "inactive or non-QA case")
            process = Process(session["pid"])
            try:
                process.check(session["created"])
                n = ct.c_uint32(32768)
                buf = ct.create_unicode_buffer(n.value)
                require(process.dll.QueryFullProcessImageNameW(process.handle, 0, buf, ct.byref(n)) and
                        Path(buf.value).resolve(strict=True) == game.resolve(strict=True), "different QA image")
                start = time.monotonic()
                while not process.exited():
                    require(sample("active", start) <= 6600, "observer timed out")
                    code = process.dll.WaitForSingleObject(process.handle, 2000)
                    require(code in (0, 258), "lost process handle")
                stop = time.monotonic()
            finally:
                process.close()
            # No process IDs are reopened and no signal is sent to the game.
            while sample("post", stop) < 300:
                time.sleep(2)
            require(sha(receipt) == receipt_pin, "session drift")
            actual = json.loads((case/"process.json").read_bytes())
            require(actual["created"] == session["created"] and actual["process"] == session["pid"] and
                    actual["runId"] == Path(session["hellforge_run"]).name and
                    actual["events"][-1]["event"] == "terminated", "wrong lifetime")
            result = dict(session=receipt_pin, post=summary(rows, "post"), handleExited=True, qualified=False,
                          processTrace=sha(case/"process.json"), exitedPid=session["pid"])
            if control:
                prior = json.loads((control/"summary.json").read_bytes())
                records = control/"samples.jsonl"
                require(sha(records) == prior["samplesSha256"], "idle history changed")
                idle = summary([json.loads(line) for line in records.read_bytes().splitlines()], "idle")
                require(idle == prior["idle"], "idle receipt mismatch")
                result.update(comparison=compare(idle, result["post"]), idleSamples=sha(records))
    result["samplesSha256"] = sha(path/"samples.jsonl")
    save_once(path/"summary.json", result)
    print(json.dumps(result))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    choice = parser.add_mutually_exclusive_group(required=True)
    choice.add_argument("--case", type=Path)
    choice.add_argument("--idle", action="store_true")
    parser.add_argument("--control", type=Path)
    parser.add_argument("--seconds", default=30, type=int)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    observe(args.out, case=args.case, seconds=args.seconds, control=args.control)
