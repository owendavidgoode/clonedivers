"""Four or twelve assisted deployments for R04 return-to-ship diagnostics.

The schedule is fixed at launch. Never advance a debrief, send input or
request a mission from this module. Retain an interrupted trial for review.
This diagnostic cannot determine payment, ordinary-play outcomes or release readiness.
"""
from __future__ import annotations

import argparse
import json
import math
from datetime import datetime
from pathlib import Path

from operation_receipt import ABANDON, CREATE, END, OUTCOMES, START, require
from qa_manifest import digest, read, save_once, sha

RETURN_AT = (422, 862, 1302, 1742)
WINDOW = 1800
MIN_FIELD = 240
NAME = "four-returns-v1"
LONG_WINDOW = 3 * WINDOW
LONG_NAME = "twelve-returns-v1"
LONG_RETURNS = tuple(cycle * WINDOW + t for cycle in range(3) for t in RETURN_AT)


def _number(x):
    return type(x) in (int, float) and math.isfinite(x) and x >= 0


def _utc(row, key):
    stamp = datetime.fromisoformat(row[key].replace("Z", "+00:00"))
    require(stamp.tzinfo and stamp.utcoffset().total_seconds() == 0, "expected UTC clock")
    return stamp.timestamp()


def schedule(duration=WINDOW):
    """The longer run repeats the short cadence in one process with the same absolute clock."""
    require(type(duration) is int and duration in (WINDOW, LONG_WINDOW), "unregistered duration")
    name, times = (NAME, RETURN_AT) if duration == WINDOW else (LONG_NAME, LONG_RETURNS)
    return dict(name=name, duration=duration, returnAtSeconds=list(times),
                minimumFieldSeconds=MIN_FIELD, assistance=True, rewards=False)


def deadline(number, elapsed, *, duration=WINDOW):
    """A late deployment never borrows the next window. Never borrow from a prior block either."""
    times = schedule(duration)["returnAtSeconds"]
    require(type(number) is int and 1 <= number <= len(times), "unexpected round")
    previous = times[number-2] if number > 1 else 0
    previous = max(previous, ((number-1)//len(RETURN_AT))*WINDOW)
    end = times[number-1]
    require(_number(elapsed) and previous <= elapsed <= end-MIN_FIELD, "no full field window")
    return end


def timeline(stages, requests):
    """Check the schedule against receipts before examining performance outcomes."""
    require(stages and stages[0]["event"] == "start" and stages[-1]["event"] == "finished",
            "unfinished schedule")
    first = stages[0]
    expected_schedule = schedule(first.get("duration"))
    window = expected_schedule["duration"]
    returns = expected_schedule["returnAtSeconds"]
    require(first.get("assisted") is True and
            first.get("ordinary") is False and first.get("extraFrames") is False and
            first.get("frameMode") == "presents" and digest(first.get("schedule")) == digest(expected_schedule),
            "unregistered schedule or capture")
    previous = origin = _utc(first, "utc")
    last = -1
    key_rows = []
    for row in stages:
        clock = _utc(row, "utc")
        elapsed = row["elapsed"]
        require(_number(elapsed) and elapsed >= last and clock >= previous
                and abs(clock-origin-elapsed) <= .5, "stage clock mismatch")
        previous, last = clock, elapsed
        require(row["event"] not in ("needs-review", "actor-retired", "state-change",
                                     "missing-frames", "ship-stable"), "unexpected transition")
        if row["event"] in ("start", "board-match", "landed-fixture", "landing",
                            "return-intent", "return", "finished"):
            key_rows.append(row)
    require(first["elapsed"] == 0 and window <= last <= window+10
            and type(stages[-1].get("rounds")) is int and stages[-1]["rounds"] == len(returns)
            and stages[-1].get("observedState") == 3, "incomplete final ship interval")
    expected = ["board-match", "landed-fixture", "landing", "return-intent", "return"]
    require([r["event"] for r in key_rows] == ["start"] + expected*len(returns) + ["finished"],
            "missing, duplicate or reordered field")
    relevant = []
    for row in requests:
        route = row["path"]
        if route not in (START, END, ABANDON, CREATE):
            continue
        require(row.get("status") == 200 and row.get("method") == "POST" and
                row.get("outcome") == OUTCOMES[route], "unaccepted operation transition")
        relevant.append(row)
    require([r["path"] for r in relevant] == [CREATE, START, ABANDON]*len(returns),
            "unplanned mission, natural end or missing abandon")
    records = []
    ship = 0
    for n, end in enumerate(returns):
        board, selected, landed, intent, returned = key_rows[1+5*n:6+5*n]
        fixture = board["fixture"]
        require(digest(fixture) == digest(selected["fixture"]) and fixture["race"] == 3
                and fixture["difficulty"] == 12 and fixture["mission_type"] == 3 and
                digest(fixture["region_tags"]) == digest([1]) and
                all(type(fixture[k]) is int and fixture[k] >= 0
                    for k in ("planet", "mission", "difficulty", "mission_type", "race", "seed",
                              "operation_index", "record_index")) and fixture["seed"] < 2**32,
                "wrong or changed board draw")
        require(all(type(landed[k]) is int and landed[k] == fixture[k]
                    for k in ("planet", "mission", "difficulty"))
                and all(type(r["round"]) is int and r["round"] == n+1 for r in (landed, returned)),
                "mixed landing or return")
        require(deadline(n+1, landed["elapsed"], duration=window) == end and
                intent["state"] == 4 and intent["phase"] == "active" and
                end <= intent["elapsed"] <= end+5 and
                intent["elapsed"] < returned["elapsed"] <= end+50 and
                board["elapsed"]-max(ship, (n//len(RETURN_AT))*WINDOW) >= 8, "field or ship time outside planned window")
        created, started, abandoned = [_utc(r, "timeUtc") for r in relevant[3*n:3*n+3]]
        require(_utc(board, "utc") <= created <= started <= _utc(landed, "utc")
                and _utc(intent, "utc") <= abandoned <= _utc(returned, "utc"),
                "backend event outside the corresponding mission")
        if window == LONG_WINDOW:
            raw_control = landed.get("in_control")
            require(isinstance(raw_control, str), "missing game control")
            controlled = datetime.fromisoformat(raw_control)
            require(controlled.utcoffset() is not None and
                    started-1 <= controlled.timestamp() and
                    0 <= _utc(landed, "utc")-controlled.timestamp() <= 5, "stale control time")
        ship = returned["elapsed"]
        records.append(dict(round=n+1, fixture=fixture, fieldSeconds=round(intent["elapsed"]-landed["elapsed"], 3),
                            returnSeconds=round(ship-intent["elapsed"], 3)))
    require(last-ship >= 8, "incomplete final return")
    return records


def verify_continuous(folder, case):
    """Use the same present chain in every field of the one registered capture."""
    report = case["report"]
    traces = {p.name for p in folder.glob("perf-*") if p.is_dir()}
    require(traces == {"perf-01"}, "extra or restarted capture")
    summary = folder/"perf-01"/"summary.json"
    meta = read(summary)
    require(sha(summary) == report["hashes"][summary.name] and
            meta.get("processExited") is False and meta.get("stopRequested") is False and
            type(meta.get("presentMonExit")) is int and meta["presentMonExit"] == 0 and
            not any(k in meta for k in ("interruption", "retireError", "waitTimedOut",
                                        "recorderExitedAtSeconds", "recorderForced", "frameError")),
            "incomplete recorder retirement")
    chains = set(report["wholeRun"])
    split = report["frameBreakdown"]
    require(len(chains) == 1 and not split["missing"] and
            all(set(group) == chains for group in split["groups"].values()),
            "independent or incomplete display chains")
    require(report["afterWarmup"].get("available") is True, "no sustained growth series")
    start = folder/"stages.jsonl"
    with start.open("r", encoding="utf-8") as f:
        row = json.loads(f.readline())
    require(sha(start) == report["hashes"][start.name] and
            abs(_utc(meta, "startedUtc") - _utc(row, "utc")) <= 3,
            "late or unrelated capture")


def review(folder, *, duration=WINDOW):
    """Bind the timeline to the independent recorder and the exact launcher fixture."""
    import paired_performance as perf
    expected = schedule(duration)
    case = perf.read_case(folder)
    report = case["report"]
    records = case["revisits"]
    require(records and case["schedule"] == expected, "missing or different schedule")
    require(report["requestedSeconds"] == duration and report["frameMode"] == "presents"
            and len(report["fields"]) == len(expected["returnAtSeconds"]), "incorrect capture or field count")
    for key in ("session.json", "restoration.json", "outcome.json"):
        require(sha(folder/key) == report["hashes"][key], "changed session evidence")
    restore = read(folder/"restoration.json")
    outcome = read(folder/"outcome.json")
    require(restore["sessionClean"] is True and restore["unassisted"] is True
            and outcome.get("interrupted") is False and outcome.get("engineLogError") is False
            and restore["guardAssistedQuit"] is False and outcome["clean"] is True
            and outcome["shutdown"]["guardAssistedQuit"] is False and
            outcome["shutdown"]["runnerIntervention"] is False and type(outcome["processCode"]) is int
            and outcome["processCode"] == 0,
            "assistance or failed restoration")
    for row, field in zip(records, report["fields"], strict=True):
        idx = row["round"]
        observation = perf.field(case, idx)
        require(field["round"] == idx and observation["end"] == "return-intent" and
                abs(field["throughSeconds"]-field["startSeconds"]-row["fieldSeconds"]) <= .5 and
                observation["retainedMedian"] is not None, "missing field coverage or post-return memory")
        row["observation"] = observation
    require(sha(folder/"stages.jsonl") == report["hashes"]["stages.jsonl"], "timeline changed")
    if duration == LONG_WINDOW:
        verify_continuous(folder, case)
    return dict(schedule=expected, session=case["session"], match=report["match"],
                hashes=report["hashes"], records=records, coverage=report["coverage"],
                growth=report["afterWarmup"], qualified=False, paymentVerified=False,
                limitation="Scheduled assisted abandons only. Compare like-for-like draws separately.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("case", type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--minutes", type=int, choices=(30, 90), default=30)
    args = ap.parse_args()
    result = review(args.case, duration=args.minutes*60)
    save_once(args.out, result)
    print(result["schedule"]["name"], result["session"], len(result["records"]), "descriptive only")
