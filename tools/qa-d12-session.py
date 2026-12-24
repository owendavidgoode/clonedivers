#!/usr/bin/env python3
"""Check one finished three-faction D12 smoke mission in a HellForge session directory.

Run with the untouched default cleanup settings. This checks mod telemetry only.
Source counters count dispatches, not successful births. Detailed birth traces
are capped, so reconcile window totals against both fields in the final trace.
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import re
import sys


def rows(path: Path, marker: str) -> list[dict[str, str]]:
    with path.open(encoding="utf-8-sig") as stream:
        return [dict(re.findall(r"(\w+)=([^\s;]+)", line.split(marker, 1)[1]))
                for line in stream if marker in line]


def transport_at_last_summary(path: Path) -> int:
    # ChaosTrackerReserveWave charges cargo to mission_spawned before any
    # actors unload. A mission can end in flight without another spawn row.
    active = at_summary = 0
    with path.open(encoding="utf-8-sig", errors="replace") as stream:
        for line in stream:
            if "CHAOS_WAVE_DISPATCH:" in line:
                match = re.search(r"\bcount=(\d+)", line)
                active = int(match[1]) if match and "mode=transport " in line else 0
            elif "CHAOS_WAVE_COMPLETE:" in line:
                active = 0
            elif "CHAOS_SPAWN_SUMMARY:" in line:
                at_summary = active
    return at_summary


def inspect(root: Path, minimum_age: float = 20.0) -> dict:
    if not math.isfinite(minimum_age) or minimum_age <= 0:
        raise ValueError("Expected a positive minimum age")
    chaos = root / "mod-clonedivers.chaos-invasions.log"
    cleanup = root / "mod-local.faster-corpse-cleanup.log"
    for path in (chaos, cleanup, root / "mod-clonedivers.clean-exit.log"):
        with path.open("rb") as stream:
            if stream.seek(0, 2) == 0:
                raise ValueError(f"Empty trace {path.name}")
            stream.seek(-1, 2)
            if stream.read() != b"\n":
                raise ValueError(f"Truncated trace {path.name}")
    guard_log = root / "mod-clonedivers.clean-exit.log"
    guard_text = guard_log.read_text(encoding="utf-8-sig")
    guards = [g for g in rows(guard_log, "BIKESHED_POOL_GUARD:") if "installed" in g]
    pose_guards = [g for g in rows(guard_log, "PoseOutput guard ") if "installed" in g]
    versions = re.findall(r"\bclean exit (\S+) loaded\b", guard_text)
    result = json.loads((root / "result.json").read_text(encoding="utf-8-sig"))
    if "runId" in result and (result["runId"] != root.name or not re.fullmatch("[a-f0-9]{32}", root.name)):
        raise ValueError("Session identity mismatch")
    waves = rows(chaos, "CHAOS_SPAWN_SUMMARY:")
    traces = rows(chaos, "CHAOS_TRACE_SUMMARY:")
    templates = rows(cleanup, "Cleanup templates:")
    if not waves or len(traces) != 1 or not templates:
        raise ValueError("Expected one completed mission with spawn, trace and cleanup summaries")
    totals = {k: sum(int(w[k]) for w in waves) for k in ("bots", "squids", "bugs")}
    trace = int(traces[0]["birth"]) + int(traces[0]["suppressed_birth"])
    counts = {k: int(waves[-1][k]) for k in (
        "via_transport", "via_breach", "via_dropzone_escort", "via_outpost")}
    portals = [tuple(map(int, r["issued"].split("/")))
               for r in rows(chaos, "CHAOS_BREACH_CLOSE:") if r["reset"] == "0"]
    ages = [float(r["queue_age"]) for r in rows(cleanup, "CC_REMOVE_REQUEST:")
            if r["requested"] == "1"]
    last = templates[-1]
    errors = []
    if any(int(n) < 0 for n in [*counts.values(), traces[0]["birth"], traces[0]["suppressed_birth"]]):
        errors.append("Negative dispatch or birth counts")
    recorded = rows(chaos, "CHAOS_TRACE_BIRTH:")
    if "runId" in result and (len(recorded) != int(traces[0]["birth"]) or not recorded or
                              any(not r.get("entity", "").isdecimal() or not r.get("resource") for r in recorded)):
        errors.append("Detailed birth records absent, unstable or truncated")
    if any(not 0 <= issued <= requested for issued, requested in portals):
        errors.append("Invalid breach totals")
    if result["exitCode"] != 0 or int(str(result["gameExitCode"]), 0) != 0:
        errors.append("Session or game returned a failure code")
    if not all(result[k] is True for k in ("copyExeUnchanged", "copyDllUnchanged",
                                           "installedExeUnchanged", "installedDllUnchanged")):
        errors.append("Game file verification failed")
    # Clean Exit 0.3.4+ dropped two prologue checks. Historical controls still require ten.
    pins = {"0.3.0": "10", "0.3.1": "10", "0.3.2": "10", "0.3.3": "10",
            "0.3.4": "8", "0.3.5": "8", "0.3.6": "8", "0.3.7": "8", "0.3.8": "8"}
    expected = pins.get(versions[0]) if len(versions) == 1 else None
    if not expected or len(guards) != 1 or any(guards[0].get(k) != v for k, v in
                                               (("installed", "1"), ("pins", expected), ("hooks", "5"))):
        errors.append("Task pool guard was not fully active")
    if len(versions) == 1 and versions[0] not in {"0.3.0", "0.3.1", "0.3.2", "0.3.3", "0.3.4", "0.3.5", "0.3.6"}:
        if len(pose_guards) != 1 or any(pose_guards[0].get(k) != v for k, v in
                                        (("installed", "1"), ("pins", "8"), ("failed", "none"))):
            errors.append("PoseOutput guard was not active")
    reserved = int(waves[-1]["mission_spawned"]) - trace
    if trace != sum(totals.values()) or any(
        int(w["window_spawns"]) != sum(int(w[k]) for k in totals) for w in waves
    ):
        errors.append("Window and trace birth totals disagree")
    if not 0 <= reserved <= transport_at_last_summary(chaos):
        errors.append("Unexplained difference between mission budget and confirmed births")
    if any(v <= 0 for v in totals.values()):
        errors.append("Missing a faction in the three-faction exercise")
    if any(int(w[k]) != 0 for w in waves for k in ("visible_bare_ground", "via_occluded_defilade")):
        errors.append("Ground spawn recorded")
    if sum(counts.values()) < trace:
        errors.append("Fewer physical dispatches than births")
    if not portals or not any(issued > 0 for issued, _ in portals):
        errors.append("No successful completed Bug breach")
    if not ages or any(not math.isfinite(a) or a < minimum_age for a in ages):
        errors.append("No removal requests or early removal detected")
    if int(last["writes"]) <= 0 or last["writes"] != last["restores"] or int(last["conflicts"]):
        errors.append("Cleanup templates were not restored cleanly")
    return {"session": root.name, "scope": "D12 telemetry only", "births": trace,
            "recorded_births": len(recorded), "suppressed_births": int(traces[0]["suppressed_birth"]),
            "by_faction": totals, "dispatches": counts,
            "open_cargo_at_last_summary": reserved,
            "completed_portals": len(portals), "issued": sum(a for a, _ in portals),
            "requested": sum(b for _, b in portals), "removals": len(ages),
            "age_range_s": [min(ages), max(ages)] if ages else None,
            "templates_restored": int(last["restores"]), "errors": errors}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("--minimum-age", type=float, default=20.0)
    args = parser.parse_args()
    try:
        report = inspect(args.session, args.minimum_age)
    except (OSError, KeyError, TypeError, ValueError) as exc:
        print(f"Missing or invalid evidence: {exc}", file=sys.stderr)
        return 2
    print(json.dumps(report, indent=2))
    return int(bool(report["errors"]))


if __name__ == "__main__":
    sys.exit(main())
