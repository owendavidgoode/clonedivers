"""Read-only diagnostic coverage for the already inspected r22 Windows smokes."""
from pathlib import Path
import re
from statistics import median
import sys

from population_matrix import digest, require, write

SMOKES = {
    "93118766c20b4e789b0c32ce5cb00dad": "empire",
    "507c4884010f451689b9a62a57fe8872": "commandos",
    "c2c278ae43bc4880a107dad053905c32": "empire",
}


def seconds(x):
    h, m, s = map(float, x.split()[0].split(":"))
    return h * 3600 + m * 60 + s


def inspect(file, pack):
    lines = file.read_text(encoding="utf-8-sig").splitlines()
    landing, = [line for line in lines if "CHAOS_LANDING:" in line]
    active = [line for line in lines if "CHAOS_D12_RATIO_TARGET:" in line]
    native = int(re.search(r"native_faction=(\d)", landing)[1])
    summaries = [line for line in lines if "CHAOS_TRACE_SUMMARY:" in line]
    require(len(summaries) == 1, "ambiguous trace")
    trace = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", summaries[0])}
    deliveries = [line for line in lines if "CHAOS_SPAWN_SUMMARY:" in line]
    final = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", deliveries[-1])}
    known = [list(map(int, re.search(r"\bknown=(\d+),(\d+),(\d+)", line).groups())) for line in active]
    above = [v for v in known if sum(v) >= 30]
    return {"pack": pack, "native": native, "source": digest(file),
            "sample_span_s": round(seconds(active[-1]) - seconds(active[0]), 3),
            "samples": len(known), "at_least_30": len(above),
            "diagnostic_median_native_pct": round(100 * median(v[native] / sum(v) for v in above), 2),
            "trace": trace, "trace_births": trace["birth"] + trace["suppressed_birth"],
            "trace_queue": trace["queue"] + trace["suppressed_queue"],
            "last_submission_sum": sum(val for k, val in final.items() if k.startswith("via_")),
            "last_tracker": final["mission_spawned"], "reported_bare": final["visible_bare_ground"],
            "blocked_no_source": final["blocked_no_source"], "eligible_holdout": False}


if __name__ == "__main__":
    base, out = map(Path, sys.argv[1:])
    observations = {k: inspect(base / k / "mod-clonedivers.chaos-invasions.log", p)
                    for k, p in SMOKES.items()}
    write(out, {"smokes": observations, "status": "BLOCKED",
                "reason": "Already examined, no independent viewer contacts or synchronized video. "
                          "Suppression is included. A known-count sample need not be an arrival. "
                          "Submissions are cumulative requests and the last periodic tracker can predate teardown."})
    for k, r in observations.items():
        print(k, r["pack"], r["sample_span_s"], r["trace_births"], r["last_submission_sum"],
              r["diagnostic_median_native_pct"])
