"""G05 fixed offline proposal. Freeze input hashes before opening any reserved seeds."""
import argparse
from collections import defaultdict
from itertools import zip_longest
import json
from pathlib import Path
import shutil
import subprocess

from population_matrix import (CRITERIA, MOD, POLICY, ROOT, criteria, digest, encode, grid,
                               require, source_hashes, timestamp, validate, write)
from population_report import describe


def frozen(exe):
    return {"policy": POLICY, "model": digest(MOD / "tests/population_matrix.c"),
            "binary": digest(exe), "sources": source_hashes(), "experiment": digest(Path(__file__)),
            "report": digest(Path(__file__).with_name("population_report.py"))}


def paired(out, exe, policy, holdout):
    cases = list(grid(policy))
    if holdout:
        start = policy["pairedGridSeeds"][0]
        reserve = policy["holdoutSeeds"]
        require(reserve[1] - reserve[0] == 24 and reserve[0] > start + 24, "invalid holdout")
        cases = [key[:5] + (key[5] - start + reserve[0],) + key[6:] for key in cases]
    require(len(cases) == len(set(cases)) == 9000, "case mismatch")
    result = {"started": timestamp(), "holdout": holdout, "cases": len(cases), "cells": {}}
    for kind in ("base", "experiment"):
        path = out / (kind + ".jsonl")
        args = [exe] if kind == "base" else [exe, "--experiment"]
        with path.open("xb") as stream:
            subprocess.run(args, cwd=out, input=encode(cases), stdout=stream, check=True)
        result[kind] = digest(path)
        groups = defaultdict(list)
        with path.open("rb") as stream:
            for line, key in zip_longest(stream, cases):
                require(line and key, "missing run")
                row = json.loads(line)
                validate(row, key)
                p, d, n, u, c, k, a, b, ep = key
                groups[f"{p}-{d}-{n}-{u}-{c}-{a}-{b}-{ep}"].append(row)
        result["cells"][kind] = {k: describe(v, policy) for k, v in groups.items()}
    changes = defaultdict(lambda: [0, 0, 0, 0, 0, 0, 0])
    with (out / "base.jsonl").open("rb") as base, (out / "experiment.jsonl").open("rb") as alt:
        for x, y in zip(base, alt):
            r, s = json.loads(x), json.loads(y)
            p, d, n, u, c, k, a, b, ep = r["case"]
            affected = d == 12 and ((a and n != 2) or (not a and n == 2 and c == 1))
            require(affected or r == s, "off-target drift")
            target = policy["ratios"][a if d == 12 else 1]
            order = [n] + [j for j in range(3) if j != n]
            t = changes[f"{p}-{d}-{a}-{int(affected)}"]
            t[0] += 1
            t[1] += int(r != s)
            for i, q in enumerate((r, s)):
                t[2 + i] += sum(w[0] == 0 and any(abs(w[f+1]*100 - ratio) > 10.00000001
                                 for f, ratio in zip(order, target)) for w in q["windows"])
                t[4 + i] += int(max(q["raw_max"]) > 120)
            t[6] += sum(s["arrived"]) - sum(r["arrived"])
    result["delta"] = changes
    result["finished"] = timestamp()
    write(out / "paired.json", result)
    for k in sorted(changes):
        if k.endswith("-1"):
            print(k, changes[k])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--exe", type=Path, required=True)
    p.add_argument("--locked-run", type=Path, help="Use the same frozen paired executable for the reserved grid")
    args = p.parse_args()
    out = args.out.resolve()
    require(not out.is_relative_to(ROOT), "output inside checkout")
    policy = criteria(json.loads(CRITERIA.read_bytes()))
    lock = frozen(args.exe)
    if args.locked_run:
        require(json.loads((args.locked_run / "lock.json").read_bytes()) == lock, "proposal changed")
        require((args.locked_run / "paired.json").is_file(), "baseline not run")
    out.mkdir(parents=True, exist_ok=False)
    exe = out / "matrix.exe"
    shutil.copyfile(args.exe, exe)
    write(out / "lock.json", lock)
    paired(out, exe, policy, bool(args.locked_run))
    require(lock == frozen(exe), "input drift")


if __name__ == "__main__":
    main()
