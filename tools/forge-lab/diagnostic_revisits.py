"""Four assisted deployments for the short R04 return-to-ship diagnostic.

The schedule is fixed at launch. Never advance a debrief, send input or
request a mission from this module. Retain an interrupted trial for review.
This diagnostic cannot determine payment, mission success or endurance.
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


def _number(x):
    return type(x) in (int, float) and math.isfinite(x) and x >= 0


def _utc(row, key):
    stamp = datetime.fromisoformat(row[key].replace("Z", "+00:00"))
    require(stamp.tzinfo and stamp.utcoffset().total_seconds() == 0, "expected UTC clock")
    return stamp.timestamp()


def schedule():
    return dict(name=NAME, duration=WINDOW, returnAtSeconds=list(RETURN_AT),
                minimumFieldSeconds=MIN_FIELD, assistance=True, rewards=False)


def deadline(number, elapsed):
    """Return a deadline relative to start. A late deployment never borrows the next window."""
    require(type(number) is int and 1 <= number <= len(RETURN_AT), "unexpected round")
    previous = RETURN_AT[number-2] if number > 1 else 0
    end = RETURN_AT[number-1]
    require(_number(elapsed) and previous <= elapsed <= end-MIN_FIELD, "no full field window")
    return end


def timeline(stages, requests):
    """Check the schedule against receipts before examining performance outcomes."""
    require(stages and stages[0]["event"] == "start" and stages[-1]["event"] == "finished",
            "unfinished schedule")
    first = stages[0]
    require(first.get("duration") == WINDOW and first.get("assisted") is True and
            first.get("ordinary") is False and first.get("extraFrames") is False and
            first.get("frameMode") == "presents" and digest(first.get("schedule")) == digest(schedule()),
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
    require(first["elapsed"] == 0 and WINDOW <= last <= WINDOW+10
            and type(stages[-1].get("rounds")) is int and stages[-1]["rounds"] == len(RETURN_AT)
            and stages[-1].get("observedState") == 3, "incomplete final ship interval")
    expected = ["board-match", "landed-fixture", "landing", "return-intent", "return"]
    require([r["event"] for r in key_rows] == ["start"] + expected*len(RETURN_AT) + ["finished"],
            "missing, duplicate or reordered field")
    relevant = []
    for row in requests:
        route = row["path"]
        if route not in (START, END, ABANDON, CREATE):
            continue
        require(row.get("status") == 200 and row.get("method") == "POST" and
                row.get("outcome") == OUTCOMES[route], "unaccepted operation transition")
        relevant.append(row)
    require([r["path"] for r in relevant] == [CREATE, START, ABANDON]*len(RETURN_AT),
            "unplanned mission, natural end or missing abandon")
    records = []
    ship = 0
    for n, end in enumerate(RETURN_AT):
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
        require(deadline(n+1, landed["elapsed"]) == end and
                intent["state"] == 4 and intent["phase"] == "active" and
                end <= intent["elapsed"] <= end+5 and
                intent["elapsed"] < returned["elapsed"] <= end+50 and
                board["elapsed"]-ship >= 8, "field or ship time outside planned window")
        created, started, abandoned = [_utc(r, "timeUtc") for r in relevant[3*n:3*n+3]]
        require(_utc(board, "utc") <= created <= started <= _utc(landed, "utc")
                and _utc(intent, "utc") <= abandoned <= _utc(returned, "utc"),
                "backend event outside the corresponding mission")
        ship = returned["elapsed"]
        records.append(dict(round=n+1, fixture=fixture, fieldSeconds=round(intent["elapsed"]-landed["elapsed"], 3),
                            returnSeconds=round(ship-intent["elapsed"], 3)))
    require(last-ship >= 8, "incomplete final return")
    return records


def review(folder):
    """Bind the timeline to the independent recorder and the exact launcher fixture."""
    import paired_performance as perf
    case = perf.read_case(folder)
    report = case["report"]
    records = case["revisits"]
    require(records and case["schedule"] == schedule(), "missing schedule")
    require(report["requestedSeconds"] == WINDOW and report["frameMode"] == "presents"
            and len(report["fields"]) == len(RETURN_AT), "incorrect capture or field count")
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
    return dict(schedule=schedule(), session=case["session"], match=report["match"],
                hashes=report["hashes"], records=records, coverage=report["coverage"],
                growth=report["afterWarmup"], qualified=False, paymentVerified=False,
                limitation="Scheduled assisted abandons only. Compare like-for-like draws separately.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("case", type=Path)
    ap.add_argument("--out", required=True, type=Path)
    args = ap.parse_args()
    result = review(args.case)
    save_once(args.out, result)
    print(NAME, result["session"], len(result["records"]), "descriptive only")
