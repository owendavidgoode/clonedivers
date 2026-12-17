#!/usr/bin/env python3
"""Run independent D10-D12 policy scenarios. No installed game or G04 output needed."""

import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from itertools import product
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
MOD = ROOT / "forge-mods/chaos-invasions"
NAME = "population_d10_d12_scale"
C_SOURCE = MOD / "tests" / (NAME + ".c")
LAB = Path(__file__).resolve().parent
LOCK = [MOD / "tests/population_matrix.c", LAB / "population_matrix.py", LAB / "criteria-v1.json"]
LEVELS = (10, 11, 12)
SHAPES = ((1, 0), (2, 0), (2, 1), (4, 0), (4, 1))
FACTIONS = ("bots", "squids", "bugs")
CATEGORIES = (
    "mounted_ship_drop", "escort_high_alt_popin", "breach_portal_emerge",
    "outpost_unoccluded_apron_popin", "outpost_staggered_door",
    "bare_ground_wave_or_patrol_popin", "escort_low", "outpost_hidden", "bare_hidden",
)
MEASURES = ("live", "near60", "arrivals_min")
Case = tuple[int, ...]
Columns = dict[str, list[float]]


def require(ok: bool, why: str) -> None:
    if not ok:
        raise ValueError(why)


def cases(reps: int) -> list[Case]:
    # Share a seed only across matched levels. Reserve G04 seeds entirely.
    grid = product(range(2), range(3), range(2), SHAPES, (900, 2400))
    return [(p, d, f, u, n, s, duration, 1000000 + i * reps + r)
            for i, (p, f, u, (n, s), duration) in enumerate(grid)
            for r in range(reps) for d in LEVELS]


def digest(path: Path) -> str:
    return sha256(path.read_bytes()).hexdigest()


def build(out: Path, env: dict[str, str], zig: Path, sdk: Path) -> Path:
    expected = json.loads(LOCK[2].read_text())["runtime"]["sha256"]["app/sdk/hellforge_mod.h"]
    require(digest(sdk / "hellforge_mod.h") == expected, "SDK drift")
    flags = [zig, "cc", "-std=c11", "-target", "x86_64-windows-gnu", "-O2", "-Wall", "-Werror",
             "-Wno-unused-function", "-DCHAOS_UNIT_TEST", "-I", sdk, "-I", MOD / "src",
             "-I", MOD.parent / "shared"]
    for source in (LOCK[0], C_SOURCE):
        exe = out / (source.stem + ".exe")
        subprocess.run([*flags, source, "-o", exe], env=env, cwd=out, check=True)
        if source == LOCK[0]:
            result = subprocess.run([exe, "--controls"], env=env, cwd=out, capture_output=True, text=True)
            (out / "controls.log").write_text(result.stdout + result.stderr, encoding="utf-8")
            result.check_returncode()
            lines = result.stdout.splitlines()
            require(len(lines) == 6 and all(x.startswith("PASS ") for x in lines), "G04 controls")
    result = subprocess.run([exe, "--controls"], env=env, cwd=out, capture_output=True, text=True)
    (out / "scale_controls.log").write_text(result.stdout + result.stderr, encoding="utf-8")
    result.check_returncode()
    require(len(result.stdout.splitlines()) == 3 and result.stdout.count("PASS ") == 3, "arrival controls")
    return exe


def run_batch(exe: Path, env: dict[str, str], batch: list[Case]) -> list[str]:
    payload = "".join(" ".join(map(str, c)) + "\n" for c in batch)
    result = subprocess.run([exe], input=payload, cwd=exe.parent, env=env,
                            capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(f"worker exit {result.returncode} {result.stdout[-500:]} {result.stderr[-500:]}")
    lines = result.stdout.splitlines()
    require(len(lines) == len(batch), "short worker output")
    return lines


def describe(values: list[float]) -> dict:
    if not values:
        return {"n": 0, **dict.fromkeys(("min", "p10", "p50", "mean", "p90", "p95", "max"))}
    a = sorted(values)
    n = len(a)
    stats = {"n": n, "min": a[0], "mean": math.fsum(a) / n, "max": a[-1]}
    for p in (10, 50, 90, 95):
        stats[f"p{p}"] = a[(p * n - 1) // 100]
    return stats


def parse(line: str, expected: Case) -> tuple[dict, dict]:
    head, body = line.split("|")
    data = list(map(int, head.split()))
    require(tuple(data[:8]) == expected, f"case mismatch {expected}")
    duration, players = expected[6], expected[4]
    a = list(map(int, body.split()))
    require(len(a) == 75 + 3 * players and min(a) >= 0, f"bad record {expected}")
    (live, foreign, peak, births, chaos, deaths, final, issued, lost, pending,
     visible, high, overflow, apron24, promoted, closed, due) = a[:17]
    counts, gaps, roster = a[17:26], a[26:35], a[35:71]
    require(issued == lost + chaos + pending and sum(roster) == chaos and
            births == deaths + final == sum(counts) and
            births - chaos == counts[5] + counts[8], f"accounting {expected}")
    risk = counts[1] + counts[3] + counts[5]
    require(visible <= risk and max(high, overflow) <= counts[1] <= high + overflow and
            apron24 * 24 <= counts[3] and 0 <= foreign <= live <= peak * duration,
            f"provenance {expected}")
    walk, commit, ceiling, faults = a[-4:]
    require(peak <= walk <= commit <= ceiling <= 546 and faults == 0, "capacity")
    viewers = [a[i:i+3] for i in range(71, len(a)-4, 3)]
    require(all(0 <= c <= x <= y <= live and c <= duration for x, y, c in viewers),
            f"viewer seconds {expected}")
    require(all(0 < t < duration for t in data[8:]), "invalid lull")
    series = {"lull_s": data[8:], "player60": [v[0] / duration for v in viewers],
              "player120": [v[1] / duration for v in viewers],
              "player_duty_pct": [100 * v[2] / duration for v in viewers]}
    non_drop = births - counts[0]
    metrics = dict(peak_walk=walk, peak_commit=commit, ceiling=ceiling, cap_fault=faults, live=live / duration, foreign=foreign / duration, peak=peak,
                   foreign_pct=100 * foreign / live, arrivals_min=births * 60 / duration,
                   chaos_min=chaos * 60 / duration, births=births, chaos=chaos, issued=issued,
                   lost=lost, pending=pending, deaths=deaths, final=final, high=high, overflow=overflow,
                   apron24_batches=apron24, promoted=promoted, valve_closed_s=closed, timer_polls=due,
                   popin=risk, popin_pct=100 * risk / births, visible=visible,
                   visible_pct=100 * visible / births, non_drop=non_drop,
                   non_drop_pct=100 * non_drop / births, species=sum(x > 0 for x in roster),
                   near60=sum(series["player60"]) / players, near120=sum(series["player120"]) / players,
                   duty_pct=sum(series["player_duty_pct"]) / players,
                   starve90=sum(gaps[1::3]), starve120=sum(gaps[2::3]), longest_s=max(gaps[::3]))
    metrics.update(zip(CATEGORIES, counts, strict=True))
    for name, count in zip(CATEGORIES, counts, strict=True):
        metrics[name + "_pct"] = 100 * count / births
    for i, faction in enumerate(FACTIONS):
        for k, label in enumerate(("longest_s", "starve90", "starve120")):
            metrics[f"{faction}_{label}"] = gaps[i*3+k]
        for k in range(12):
            metrics[f"{faction}_slot_{k}"] = roster[i*12+k]
    return metrics, series


def score(levels: list[dict]) -> dict:
    result = {}
    for metric in MEASURES:
        low, mid, high = [d[metric]["mean"] for d in levels]
        require(min(low, mid, high) > 0, "undefined scaling ratio")
        a, b = mid / low, high / mid
        result[metric] = dict(d11_d10=a, d12_d11=b, monotone=low < mid < high,
                              proportional=low < mid < high and max(a, b) <= 1.10 * min(a, b))
    return result


def key(cell: Case) -> str:
    return ",".join(map(str, cell))


def analyze(records: list[str], grid: list[Case]) -> dict:
    levels = {d: defaultdict(list) for d in LEVELS}
    cells: dict[str, dict] = {}
    by_duration = defaultdict(lambda: defaultdict(list))
    current: dict[tuple[int, str], list[float]] = defaultdict(list)
    for i, (line, case) in enumerate(zip(records, grid, strict=True)):
        require(case[1] == LEVELS[i % 3] and case[:1] + case[2:] ==
                grid[i - i % 3][:1] + grid[i - i % 3][2:], "broken level triple")
        metrics, series = parse(line, case)
        level = levels[case[1]]
        for name, value in metrics.items():
            level[name].append(value)
        for name, values in series.items():
            level[name].extend(values)
        for name in (*MEASURES, "foreign_pct", "popin_pct", "duty_pct", "starve120"):
            by_duration[case[1], case[6]][name].append(metrics[name])
        # Each seed triple is contiguous, summaries group all replicates of this cell.
        for name, value in metrics.items():
            current[case[1], name].append(value)
        for name, values in series.items():
            current[case[1], name].extend(values)
        base = case[:1] + case[2:-1]
        if i+1 == len(grid) or base != grid[i+1][:1] + grid[i+1][2:-1]:
            for d in LEVELS:
                cell = key((case[0], d, *case[2:-1]))
                require(cell not in cells, "noncontiguous cell")
                cells[cell] = {n: describe(x) for (difficulty, n), x in current.items() if difficulty == d}
            current.clear()
    difficulty = {f"D{d}": {n: describe(x) for n, x in cols.items()} for d, cols in levels.items()}
    duration = {key(k): {n: describe(x) for n, x in cols.items()} for k, cols in by_duration.items()}
    comparisons = {}
    for case in grid:
        base = key(case[:1] + case[2:-1])
        if base not in comparisons:
            comparisons[base] = score([cells[key((case[0], d, *case[2:-1]))] for d in LEVELS])
    card = score(list(difficulty.values()))
    for name, row in card.items():
        for low, high in ((10, 11), (11, 12)):
            ratios = [y / x for x, y in zip(levels[low][name], levels[high][name], strict=True)]
            field = f"paired_d{high}_d{low}"
            row[field] = describe(ratios)
            start = 0
            for k, cell in comparisons.items():
                pack, rest = k.split(",", 1)
                size = cells[f"{pack},{low},{rest}"][name]["n"]
                cell[name][field] = describe(ratios[start:start + size])
                start += size
            require(start == len(ratios), "unpaired seeds")
        pairs = [x[name] for x in comparisons.values()]
        row.update(strict_cells=sum(p["monotone"] for p in pairs),
                   proportional_cells=sum(p["proportional"] for p in pairs),
                   d11_increases=sum(p["d11_d10"] > 1 for p in pairs),
                   d12_increases=sum(p["d12_d11"] > 1 for p in pairs))
    return dict(difficulty=difficulty, duration=duration, scorecard=card, comparisons=comparisons, cells=cells)


def report(summary: dict) -> str:
    meta = summary["run"]
    rows = ["# D10 through D12 arrival validation", "",
            f"Offline model based on `{meta['git']}`, {meta['missions']:,} missions, "
            f"{meta['reps']} replicates per cell, {meta['workers']} parallel C processes. "
            f"Workers took {meta['simulation_s']:.3f} s. Build through analysis took "
            f"{meta['elapsed_s']:.3f} s. See tuned_summary.json:2 and controls.log:1-6 and scale_controls.log:1-3.",
            "", "## Mission means", "", "| Metric | D10 | D11 | D12 |", "|---|---:|---:|---:|"]
    for name in ("live", "foreign", "near60", "near120", "duty_pct", "lull_s", "arrivals_min",
                 "chaos_min", "foreign_pct", "starve90", "starve120", "species", "births",
                 *CATEGORIES, "high", "overflow", "apron24_batches", "popin", "popin_pct",
                 "visible_pct", "non_drop_pct", "promoted", "valve_closed_s"):
        stats = [x[name] for x in summary["difficulty"].values()]
        for stat in (("p50", "p95", "n") if name == "lull_s" else ("mean",)):
            values = ["NA" if item[stat] is None else f"{item[stat]:.4f}" for item in stats]
            rows.append(f"| {name} {stat} | " + " | ".join(values) + " |")
    rows += ["", "## Paired scorecard", "",
             "| Metric | D11 / D10 | D12 / D11 | D11 up | D12 up | Both up | Proportional |",
             "|---|---:|---:|---:|---:|---:|---:|"]
    for name, r in summary["scorecard"].items():
        rows.append(f"| {name} | {r['d11_d10']:.5f} | {r['d12_d11']:.5f} | {r['d11_increases']} "
                    f"| {r['d12_increases']} | {r['strict_cells']} | {r['proportional_cells']} |")
    rows += ["", "Ratios use equally weighted mission means. Counts compare 120 matched cell triples. "
             "Both steps must grow. The diagnostic proportionality rule allows a 10% relative difference "
             "between step ratios. This is an assumption independent of G04. Paired fields give nearest-rank distributions of within-seed ratios.",
             "", "## Duration split", "",
             "| Level, seconds | Live | Within 60 m | Arrivals/min | Foreign % | Risk % |",
             "|---|---:|---:|---:|---:|---:|"]
    for cell, stats in sorted(summary["duration"].items()):
        rows.append(f"| {cell} | " + " | ".join(f"{stats[k]['mean']:.4f}" for k in
                    (*MEASURES, "foreign_pct", "popin_pct")) + " |")
    rows += ["", "## Capacity and reproducibility", "",
             "| Metric | D10 max | D11 max | D12 max |", "|---|---:|---:|---:|"]
    for name in ("peak_walk", "peak_commit", "ceiling", "cap_fault", "high", "overflow",
                 "outpost_unoccluded_apron_popin"):
        rows.append(f"| {name} | " + " | ".join(str(d[name]["max"]) for d in summary["difficulty"].values()) + " |")
    rows += ["", f"Raw SHA-256 `{meta['raw_sha256']}`. Replayed {meta['replay_equal']} cases in reverse order.",
             "Source digests in tuned_summary.json include the working tree changes on top of the base commit.",
             "", "## Interpretation", "",
             "C refers to forge-mods/chaos-invasions/tests/population_d10_d12_scale.c.",
             "The cell key is pack, difficulty, native, urban, players, split, seconds. Comparisons omit difficulty.",
             "Clones and Empire use 0 and 1. Bots, Squids and Bugs use 0, 1 and 2. Seeds pair the three levels.",
             "Live and pressure average mission seconds and players. Lull percentiles pool completed gaps after first contact.",
             "Starvation counts contiguous zero-live periods per faction over the stated seconds, including initial gaps.",
             "Foreign share divides foreign live seconds by all live seconds. Quantiles use nearest rank.",
             "",
             "C:49-143 uses stationary players, straight-line approaches, sampled speed, lifetime and urban occlusion.",
             "Director pressure uses a 40-unit opening, faction rates and eight-unit patrols gated by capacity.",
             "D10 and D11 use scenario inputs. D12 uses the shipping patrol row and valve.",
             "C:145-252 uses live plus modeled deferred demand, 22 s host descriptor retention, physical source checks,",
             "flat terrain, sampled descent, a 6% carrier loss probability and one-second contact integration.",
             "High means above 14 m. Overflow counts arrivals beyond six per hull. A door faces away from the closest",
             "observer. This geometric proxy does not measure engine line of sight or steep-terrain hover behavior.",
             "C:267-443 adapts mountability, hull slots, breach pulses, timers and a 35% native facility chance.",
             "C:444-516 advances real virtual battalions, adapts promotion and checks capacity every second.",
             "C:517-599 initializes Launcher settings and uses support ceilings as allied load for Clones.",
             "This offline model does not reproduce real navigation, private alias failures, engine scheduling,",
             "network callbacks, frame time or asset availability. Native open-ground risk remains in the totals."]
    return "\n".join(rows) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--zig", type=Path, required=True)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--reps", default=300, type=int)
    parser.add_argument("--workers", default=os.process_cpu_count() or 1, type=int)
    args = parser.parse_args()
    start = time.perf_counter()
    out = args.out.resolve()
    require(not out.is_relative_to(ROOT), "output must be outside checkout")
    require(0 < args.reps <= 10000 and 0 < args.workers <= 256, "invalid grid or worker count")
    out.mkdir(exist_ok=True, parents=True)
    for name in ("tuned_report.md", "tuned_summary.json", "episodes.txt"):
        require(not (out / name).exists(), f"existing result {name}")
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("CHAOS_")}
    env.update(ZIG_GLOBAL_CACHE_DIR=str(out / ".global"), ZIG_LOCAL_CACHE_DIR=str(out / ".local"),
               LOCALAPPDATA=str(out), APPDATA=str(out), TEMP=str(out), TMP=str(out))
    locked = {str(x.relative_to(ROOT)): digest(x) for x in LOCK}
    git = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    exe = build(out, env, args.zig.resolve(), args.sdk.resolve())
    grid = cases(args.reps)
    workers = min(args.workers, len(grid) // 3)
    # Threads feed independent native processes. Keep each triple together.
    shards = [[] for _ in range(workers)]
    for i, case in enumerate(grid):
        shards[(i // 3) % workers].append(case)
    before = time.perf_counter()
    with ThreadPoolExecutor(workers) as pool:
        futures = [pool.submit(run_batch, exe, env, batch) for batch in shards]
        records = [""] * len(grid)
        for j, future in enumerate(futures):
            for k, line in enumerate(future.result()):
                records[(k // 3 * workers + j) * 3 + k % 3] = line
    elapsed = time.perf_counter() - before
    print(f"{len(grid)} episodes in {elapsed:.3f} s", flush=True)
    replay = [*range(11, -1, -1), *range(len(grid)-1, len(grid)-13, -1)]
    require(run_batch(exe, env, [grid[i] for i in replay]) == [records[i] for i in replay],
            "worker order changed result")
    results = analyze(records, grid)
    require(len(results["cells"]) == 360 and len(results["comparisons"]) == 120, "incomplete grid")
    require(locked == {str(x.relative_to(ROOT)): digest(x) for x in LOCK}, "G04 drift")
    raw = out / "episodes.txt"
    raw.write_text("\n".join(records) + "\n", encoding="ascii")
    meta = dict(git=git, missions=len(grid), workers=workers, reps=args.reps, simulation_s=elapsed,
                replay_equal=len(replay), controls_passed=6, arrival_controls=3, locked=locked, raw_sha256=digest(raw),
                production={p.name: digest(p) for p in (MOD / "src").iterdir() if p.is_file()},
                exe_sha256=digest(exe), simulator_sha256=digest(C_SOURCE), runner_sha256=digest(Path(__file__)),
                elapsed_s=time.perf_counter() - start)
    summary = dict(run=meta, **results)
    (out / "tuned_summary.json").write_text(json.dumps(summary, indent=2, allow_nan=False), encoding="utf-8")
    (out / "tuned_report.md").write_text(report(summary), encoding="utf-8")
    print(f"Total including output {time.perf_counter()-start:.3f} s")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
