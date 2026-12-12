"""Compare two archived performance diagnostics without declaring a pass.

Never pool different missions or separate swapchains. Require a single declared
change and retain the reason if otherwise comparable board draws differ. The
budget flags are descriptive. A hardware baseline and background load review
are independent requirements.
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path

import mission_performance as performance
import qa_manifest as qa

PAYLOAD = ("runtime", "catalog", "order", "mods", "activationOrder", "pack", "match", "gameplay")
LOCKS = ("format", "criteria", "source", "runtime", "catalog", "order", "mods", "activationOrder",
         "match", "gameplay", "roleSettings", "machine", "region", "bindings", "profileSchema",
         "profileSha", "profileTree", "settings")
DRAWS = ("planet", "difficulty", "mission_type", "race", "region_tags", "mission", "seed")


def selected(freeze):
    qa.require(qa.digest({k: freeze[k] for k in PAYLOAD}) == freeze["artifact"], "unbound freeze")
    pack = freeze["pack"]
    rows = pack["files"]
    files = {name: (size, pin) for name, size, pin in rows}
    qa.require(files and len({name.casefold() for name in files}) == len(rows), "duplicate file")
    return files


def delta(left, right, *, names=(), tier=False):
    for key in LOCKS:
        qa.require(qa.digest(left[key]) == qa.digest(right[key]), "changed " + key)
    a, b = left["pack"], right["pack"]
    for key in ("mode", "options"):
        qa.require(a[key] == b[key], "changed " + key)
    files, other = selected(left), selected(right)
    qa.require(list(files) == list(other), "changed file order")
    diff = [k for k in files if files[k] != other[k]]
    if tier:
        qa.require(not names and a["texture"] != b["texture"] and diff and
                   all(a[k] == b[k] for k in ("manifest", "version")), "not a tier-only change")
    elif names:
        qa.require(a["manifest"] != b["manifest"] and a["texture"] == b["texture"]
                   and sorted(diff) == sorted(names), "unexpected pack changes")
    else:
        qa.require(a == b and not diff, "not an identical repeat")
    return dict(files=diff, count=len(diff), deltaBytes=sum(other[k][0]-files[k][0] for k in diff),
                before=left["artifact"], after=right["artifact"])


def boards(events, fields):
    draws = [e["fixture"] for e in events if e["event"] == "board-match"]
    qa.require(len(draws) == len(fields) > 0, "missing mission board receipt")
    for i, (draw, field) in enumerate(zip(draws, fields), 1):
        qa.require(field["round"] == i and all(draw[k] == field[k] for k in ("planet", "mission", "difficulty"))
                   and all(type(draw[k]) is int for k in DRAWS if k != "region_tags")
                   and 0 <= draw["seed"] < 2**32 and isinstance(draw["region_tags"], list)
                   and len(draw["region_tags"]) == 1 and type(draw["region_tags"][0]) is int,
                   "mission identity")
    return [{k: d[k] for k in DRAWS} for d in draws]


def read_case(root: Path):
    report = performance.review(root)
    freeze = qa.read(root/"before.json")
    qa.compare(freeze, qa.read(root/"after.json"), restored=True)
    stages = [json.loads(line) for line in (root/"stages.jsonl").read_bytes().splitlines()]
    for key in ("before.json", "after.json", "stages.jsonl"):
        qa.require(qa.sha(root/key) == report["hashes"][key], "changed case")
    draw = boards(stages, report["fields"])
    schedule = stages[0].get("schedule")
    revisits = None
    if "schedule" in stages[0]:
        selected(freeze)
        from diagnostic_revisits import timeline
        rows = Path(qa.read(root/"session.json")["hellforge_run"])/"backend"/"requests.jsonl"
        revisits = timeline(stages, (json.loads(line) for line in rows.read_bytes().splitlines()))
        qa.require(qa.sha(rows) == report["hashes"]["requests.jsonl"], "changed revisit requests")
    runner = root/"private-runner.json"
    trace = root/"harness-pin.json"
    qa.require(report["exit"] == "unassisted-quit" and report["complete"] is True and
               report["coverage"]["wholeDuration"] is True and report["trialFinished"] is True and
               report["extraScreenshots"] is False and stages[0]["duration"] == report["requestedSeconds"],
               "incomplete or nonstandard diagnostic")
    return dict(freeze=freeze, draws=draw, report=report, session=report["session"], schedule=schedule,
                revisits=revisits, harness=qa.sha(trace), runner=qa.sha(runner) if runner.is_file() else None)


def field(case, number):
    report = case["report"]
    values = report["fields"][number-1]
    frame = report["frameBreakdown"]
    chains = frame["groups"][str(number)]
    qa.require(len(chains) == 1, "multiple field display chains")
    data = next(iter(chains.values()))
    span = values["throughSeconds"]-values["startSeconds"]
    qa.require(span >= 90 and abs(data["seconds"] - (span-4)) <= 5, "insufficient field duration or coverage")
    v = data["intervalMs"]
    qa.require(all(math.isfinite(x) and x > 0 for x in (v["p95"], v["p99"], v["max"])), "bad frame times")
    stalls = [e for e in frame["slow"] if e["phase"] == str(number)]
    memory = values.get("postReturn", {}).get("privateBytes", {}).get("stats")
    return dict(seconds=data["seconds"], fps=data["fps"], p95=v["p95"], p99=v["p99"], maximum=v["max"],
                over250Inclusive=len(stalls), perMinute=len(stalls)*60/data["seconds"],
                retainedMedian=memory["median"] if memory and memory["count"] >= 3 else None,
                end=values["endedBy"], growth=values["afterWarmup"])


def compare(left, right, *, names=(), tier=False):
    qa.require(left["session"] != right["session"] and
               left["report"]["hashes"]["session.json"] != right["report"]["hashes"]["session.json"],
               "reused session")
    qa.require(left["harness"] == right["harness"] and left["runner"] == right["runner"], "different runner")
    qa.require(qa.digest(left.get("schedule")) == qa.digest(right.get("schedule")), "different return schedules")
    mode = left["report"]["frameMode"]
    qa.require(mode in ("full", "presents") and mode == right["report"]["frameMode"], "different frame route")
    change = delta(left["freeze"], right["freeze"], names=names, tier=tier)
    qa.require(left["report"]["requestedSeconds"] == right["report"]["requestedSeconds"], "different duration")
    result = []
    for i in range(max(len(left["draws"]), len(right["draws"]))):
        a, b = [c["draws"][i] if i < len(c["draws"]) else None for c in (left, right)]
        record = dict(round=i+1, baseline=a, candidate=b, matched=False)
        result.append(record)
        if not a or not b:
            record["unmatched"] = ["no corresponding round"]
            continue
        record["unmatched"] = [k for k in DRAWS if a[k] != b[k]]
        frames = [field(c, i+1) for c in (left, right)]
        record["observations"] = frames
        base, test = frames
        if abs(base["seconds"]-test["seconds"]) > .05*base["seconds"]:
            record["unmatched"].append("field duration")
        if base["end"] != test["end"]:
            record["unmatched"].append("field termination")
        if record["unmatched"]:
            continue
        record["matched"] = True
        flags = {}
        for key, threshold in (("p95", 10), ("p99", 15), ("retainedMedian", 10)):
            x, y = base[key], test[key]
            flags[key] = (dict(deltaPercent=(y/x-1)*100, above=y*100 > x*(100+threshold))
                          if x is not None and x > 0 and y is not None else None)
        record["referenceFlags"] = flags
    return dict(qualified=False, frameMode=mode, schedule=left.get("schedule"), change=change, rounds=result,
                paired=sum(r["matched"] for r in result),
                sessions=[v["session"] for v in (left, right)],
                receipts=[v["report"]["hashes"] for v in (left, right)],
                runner=left["runner"], harness=left["harness"],
                limitation="Assisted diagnostics only. Matching a board draw does not establish equivalent load, "
                           "unrelated activity, a healthy reference, or release readiness.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    change = parser.add_mutually_exclusive_group()
    change.add_argument("--file", action="append", default=[])
    change.add_argument("--tier", action="store_true")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    output = compare(read_case(args.baseline), read_case(args.candidate), names=args.file, tier=args.tier)
    qa.save_once(args.out, output)
    print(output["paired"], "matched of", len(output["rounds"]), "rounds")
