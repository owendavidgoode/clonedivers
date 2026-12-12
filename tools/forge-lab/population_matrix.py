"""Offline paired G04 population runs and focused G01a/G02 controls on Windows."""
import argparse
from datetime import datetime, timezone
from hashlib import sha256
from itertools import product
import json
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
MOD = ROOT / "forge-mods/chaos-invasions"
CRITERIA = Path(__file__).with_name("criteria-v1.json")
POLICY = "60eed319bd1bae9808b70f718bd6926f001aee76d1431f0766df19b5e8b3ddea"


def require(p, message):
    if not p:
        raise ValueError(message)


def digest(file):
    return sha256(file.read_bytes()).hexdigest()


def criteria(doc):
    h = sha256(json.dumps(doc, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
    require(h == POLICY, "Policy changed. Create a new preregistered comparison.")
    return doc["population"]


def grid(policy):
    start, end = policy["pairedGridSeeds"]
    for pack, diff, native, terrain, count, seed in product(
            range(2), (11, 12), range(3), range(2), (1, 2, 4), range(start, end + 1)):
        for alt, split, episode in product(range(1 + (diff == 12)), range(1 + (count > 1)), range(2)):
            yield pack, diff, native, terrain, count, seed, alt, split, episode


def validate(row, case):
    require(tuple(row["case"]) == case, "case order changed")
    require(row["invalid"] == row["cap_fault"] == 0 and
            row["peak_walk"] <= row["peak_commit"] <= row["ceiling"] <= 546, "source or capacity")
    for f in range(3):
        sub = slice(f * 12, (f + 1) * 12)
        require(row["asked"][f] == row["placement_units"][f] + row["dispatch"][f] ==
                sum(row["requests"][sub]), "request mismatch")
        require(row["dispatch"][f] == row["arrived"][f] + row["interrupted"][f] +
                row["inflight"][f], "pending or cancelled mismatch")
        require(row["arrived"][f] == row["owned"][f] + row["losses"][f] ==
                sum(row["births"][sub]), "birth mismatch")
        require(row["live"][f] == row["owned"][f] + row["outside"][f], "census mismatch")
    require(sum(row["outside"]) + row["director_dead"] == row["director"], "director mismatch")
    vs = row["viewers"]
    require(len(vs) == case[4] and len(row["windows"]) == 3, "coverage")
    require(sum(row["arrived"]) == sum(row["physical_delay"]) == sum(row["by_source"]) ==
            sum(v["births"] for v in vs), "source or viewer mismatch")
    require(sum(row["losses"]) == sum(v["deaths"] for v in vs), "viewer deaths")
    require(sum(row["placement"]) == sum(v["blocked"] for v in vs) and
            sum(row["attempts"]) == sum(v["blocked"] + v["placed"] for v in vs), "attempt mismatch")
    for v in vs:
        require(sum(v["nearest5m"]) == 900 and len(v["roster"]) == 36, "viewer sample")
        require(sum(v["quiet"]) + v["visible"] + v["trailing"] + max(0, v["first"]) == 900,
                "viewer time partition")
    require(len(row["births"]) == len(row["requests"]) == 36, "roster width")
    for i, births in enumerate(row["births"]):
        require(0 <= births <= row["requests"][i] and births == sum(v["roster"][i] for v in vs),
                "unmatched roster")


def write(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf8")


def timestamp():
    return datetime.now(timezone.utc).isoformat()


def source_hashes():
    files = [Path(__file__).resolve(), CRITERIA.resolve()]
    for folder in (MOD / "tests", MOD / "src", MOD.parent / "shared"):
        files += [p for p in folder.glob("*") if p.suffix in (".h", ".inc", ".c")]
    return {p.relative_to(ROOT).as_posix(): digest(p) for p in files}


def run(out, zig, sdk, policy):
    require(not out.is_relative_to(ROOT), "Place results outside the checkout")
    out.mkdir(parents=True, exist_ok=False)
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("CHAOS_")}
    env.update(ZIG_GLOBAL_CACHE_DIR=str(out / ".global"), ZIG_LOCAL_CACHE_DIR=str(out / ".local"),
               LOCALAPPDATA=str(out), APPDATA=str(out))
    def cmd(args, **kwargs):
        return subprocess.run(args, cwd=out, env=env, check=True, **kwargs)

    meta = {"started": timestamp(), "policy": POLICY, "git": subprocess.check_output(
        ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(), "sources": source_hashes(),
        "zig": cmd([zig, "version"], capture_output=True, text=True).stdout.strip(),
        "sdk": digest(sdk / "hellforge_mod.h"), "compiler": digest(zig), "executables": {}}
    write(out / "start.json", meta)
    for name in ("population_matrix", "diegetic_spawns53_test", "chaos_test"):
        exe = out / (name + ".exe")
        cmd([zig, "cc", "-std=c11", "-target", "x86_64-windows-gnu", "-O2", "-Wall", "-Werror",
             "-Wno-unused-function", "-DCHAOS_UNIT_TEST", "-I", sdk, "-I", MOD / "src",
             "-I", MOD.parent / "shared", MOD / "tests" / (name + ".c"), "-o", exe])
        meta["executables"][name] = digest(exe)
        fixture = out / (name + ".fixture")
        fixture.mkdir()
        with (out / (name + ".log")).open("wb") as log:
            cmd([exe, "--controls" if name == "population_matrix" else fixture],
                stdout=log, stderr=subprocess.STDOUT)
        print(name, "controls completed", flush=True)
    exe = out / "population_matrix.exe"
    cases = list(grid(policy))
    require(len(cases) == len(set(cases)) == 9000, "grid size")
    with (out / "runs.jsonl").open("wb") as log:
        cmd([exe], input=encode(cases), stdout=log)
    require(meta["sources"] == source_hashes(), "sources changed during run")
    meta.update(finished=timestamp(), missions=len(cases), sha256=digest(out / "runs.jsonl"))
    write(out / "run.json", meta)
    print("completed", meta["sha256"])


def encode(cases):
    return "".join(" ".join(map(str, c)) + "\n" for c in cases).encode()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out", required=True, type=Path)
    p.add_argument("--sdk", required=True, type=Path)
    p.add_argument("--zig", required=True, type=Path)
    args = p.parse_args()
    doc = json.loads(CRITERIA.read_bytes())
    policy = criteria(doc)
    require(digest(args.sdk / "hellforge_mod.h") == doc["runtime"]["sha256"]["app/sdk/hellforge_mod.h"],
            "SDK drift")
    run(args.out.resolve(), args.zig.resolve(), args.sdk.resolve(), policy)


if __name__ == "__main__":
    main()
