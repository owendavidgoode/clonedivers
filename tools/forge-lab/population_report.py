"""Validate population_matrix output, extract per-cell distributions and replay worst seeds."""
from collections import defaultdict
from copy import deepcopy
import csv
from itertools import zip_longest
import json
import math
from pathlib import Path
from statistics import median
import subprocess
import sys

from population_matrix import CRITERIA, POLICY, criteria, digest, encode, grid, require, validate, write


def pct(values, q):
    if not values:
        return None
    return sorted(values)[math.ceil(q * len(values)) - 1]


def dist(values):
    v = list(values)
    return [min(v), median(v), pct(v, .95), max(v)] if v else []


def columns(group, key):
    return list(map(sum, zip(*(r[key] for r in group))))


def describe(group, policy):
    base = group[0]["case"]
    def ordered(r, v):
        n = r["case"][2]
        return [v[n]] + [v[j] for j in range(3) if j != n]
    order = range(3)
    target = policy["ratios"][base[6] if base[1] == 12 else 1]
    windows = [[w[0], *ordered(r, w[1:])] for r in group for w in r["windows"]]
    eligible = [w for w in windows if w[0] == 0]
    errors = [(max(abs(ordered(r, w[1:])[f] * 100 - p) for f, p in zip(order, target)), r["case"])
              for r in group for w in r["windows"] if not w[0]] if target else []
    v = [v for r in group for v in r["viewers"]]
    quiet = [x for o in v for x in o["quiet"]]
    attempts, blocked = sum(columns(group, "attempts")), sum(columns(group, "placement"))
    a = [sum(r["arrived"]) for r in group]
    hist = columns(group, "physical_delay")
    near = columns(v, "nearest5m")
    result = {
        "episodes": len(group), "version": group[0]["version"],
        "attempts": attempts, "placement": blocked,
        "placement_fraction": blocked / attempts if attempts else None,
        "placement_gate": ("undersampled" if attempts < policy["placementMinimum"] else
                           "within" if blocked < policy["placementFractionExclusive"] * attempts else "outside"),
        "live_window_count": len(eligible), "low_windows": len(windows) - len(eligible),
        "target": target, "window_median_share_pct": [dist(w[f + 1] * 100 for w in eligible) for f in order],
        "window_error_points": dist(x for x, _ in errors),
        "outside_windows": sum(x > policy["maxMedianErrorPoints"] + 1e-8 for x, _ in errors),
        "worst_ratio": max(errors) if errors else None,
        "live_mean": dist(sum(r["cumulative_live"]) / 900 for r in group),
        "arrivals": dist(a), "physical_delay": dist(i for i, n in enumerate(hist) for _ in range(n)),
        "arrival_histogram": hist, "contact_intervals": len(quiet), "quiet_seconds": dist(quiet),
        "quiet_p95_undersampled": len(quiet) < policy["intervalsPerPack"],
        "first_contact": dist(o["first"] for o in v if o["first"] >= 0),
        "late_or_missing_first": sum(not 0 <= o["first"] <= policy["maxFirstAfterGraceSeconds"] for o in v),
        "right_censored": dist(o["trailing"] for o in v), "nearest5m_histogram": near,
        "over120_raw": sum(max(r["raw_max"]) > policy["maxEligibleAbsenceSeconds"] for r in group),
        "over120_capable": sum(max(r["service_max"]) > policy["maxEligibleAbsenceSeconds"] for r in group),
        "peaks": {key: dist(r[key] for r in group) for key in
                  ("peak_walk", "peak_commit", "peak_queue", "peak_credit", "virtual_target")},
        "sums": {key: columns(group, key) for key in (
            "attempts", "placement", "asked", "placement_units", "dispatch", "interrupted", "inflight",
            "post_loss", "arrived", "losses", "by_source", "requests", "births", "denied_small",
            "denied_cooldown", "denied_full")},
    }
    for key in ("absent", "raw_max", "service_max"):
        result[key] = [dist(ordered(r, r[key])[f] for r in group) for f in order]
        result["worst_" + key] = max((max(r[key]), r["case"]) for r in group)
    return result


def negative(row, doc):
    for key in ("invalid", "cap_fault", "asked", "interrupted", "live", "births", "inflight", "by_source"):
        bad = deepcopy(row)
        if isinstance(bad[key], list):
            bad[key][0] += 1
        else:
            bad[key] += 1
        try:
            validate(bad, row["case"])
        except ValueError:
            continue
        raise ValueError("accepted altered " + key)
    bad = deepcopy(doc)
    bad["population"]["maxMedianErrorPoints"] += 1
    try:
        criteria(bad)
    except ValueError:
        return
    raise ValueError("accepted changed policy")


def report(out):
    meta = json.loads((out / "run.json").read_bytes())
    doc = json.loads(CRITERIA.read_bytes())
    policy = criteria(doc)
    require(meta["policy"] == POLICY and meta["sha256"] == digest(out / "runs.jsonl"), "run drift")
    exe = out / "population_matrix.exe"
    require(meta["executables"]["population_matrix"] == digest(exe), "binary drift")
    groups = defaultdict(list)
    representatives = defaultdict(list)
    by_case = {}
    with (out / "runs.jsonl").open("rb") as stream:
        for line, key in zip_longest(stream, grid(policy)):
            require(line and key, "missing or extra run")
            r = json.loads(line)
            validate(r, key)
            by_case[key] = r
            p, d, n, u, c, k, a, b, ep = key
            groups[f"{p}-{d}-{n}-{u}-{c}-{a}-{b}-{ep}"].append(r)
            representatives[f"{p}-{d}-{a}-{b}"].append(r)
    negative(r, doc)
    cells = {k: describe(v, policy) for k, v in groups.items()}
    summary = {k: describe(v, policy) for k, v in representatives.items()}
    write(out / "cells.json", cells)
    write(out / "summary.json", summary)
    failures = {}
    for label, cell in summary.items():
        for typ in ("ratio", "absent", "raw_max", "service_max"):
            worst = cell["worst_" + typ]
            if worst:
                failures[label + "-" + typ] = worst[1]
        print(label, "N", cell["episodes"], "outside", cell["outside_windows"], "of", cell["live_window_count"],
              "absent/raw/capable", *(cell["worst_" + t][0] for t in ("absent", "raw_max", "service_max")),
              "placement", round(cell["placement_fraction"], 4), "lulls", cell["contact_intervals"])
    write(out / "regressions.json", failures)
    worst_cases = sorted(set(map(tuple, failures.values())), reverse=True)
    replay = subprocess.check_output([exe], input=encode(worst_cases), cwd=out)
    require([json.loads(line) for line in replay.splitlines()] == [by_case[c] for c in worst_cases], "replay drift")
    key = max(by_case, key=lambda c: max(by_case[c]["service_max"]))
    path = out / "trace.csv"
    replay = subprocess.check_output([exe, path], input=encode([key]), cwd=out)
    require(json.loads(replay) == by_case[key], "trace drift")
    with path.open() as data:
        records = defaultdict(list)
        for event in csv.DictReader(data):
            ident = tuple(event[k] for k in ("episode", "ticket", "source", "ordinal", "producer", "faction", "row"))
            records[ident].append(event["event"])
    allowed = [["request", "blocked"], ["request", "dispatch"]] + [
        ["request", "dispatch", k] for k in ("birth", "pre_loss", "birth_post_loss")]
    require(all(seq in allowed for seq in records.values()) and len(records) == sum(by_case[key]["asked"]),
            "trace reconciliation")
    write(out / "checks.json", {"replays": len(worst_cases), "negative": 9, "trace": key,
          "trace_records": len(records), "reporter": digest(Path(__file__)),
          "holdout": "BLOCKED", "unsupported": ["rendered arrivals", "geometry", "peer sync",
          "lethal pressure", "engine timings", "allied/native/scripted provenance"]})


if __name__ == "__main__":
    report(Path(sys.argv[1]).resolve())
