#!/usr/bin/env python3
"""Record single-client attempts without conflating smoke evidence, fixture validity and release acceptance."""
from __future__ import annotations

import argparse
from datetime import datetime, timedelta, timezone
import json
import math
from pathlib import Path
import re
import runpy
import sys

from qa_manifest import (Doc, HERE, PACKS, POLICY_HASH, check_identity, compare, digest,
                         policy, read, require, save_once, sha)
from session_report import shutdown

SMOKE = runpy.run_path(str(HERE.parent / "qa-d12-session.py"))["inspect"]
DIAGNOSTICS = {"pack.zz-harness-agent", "harness.lab-controls"}


def bounded_control(session: Path, log: Path) -> Doc:
    report = SMOKE(session)
    return {"format": 1, "scope": "historical smoke only", "artifact": None,
            "smoke": report, "shutdown": shutdown(session, log), "eligibleForRelease": False,
            "sources": {path.name: sha(path) for path in session.glob("mod-*.log")}}


def stable_identifier(value: str) -> str:
    require(bool(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]{0,94}", value)), "unstable ID")
    return value


def validate_fixture(session: Path, before: Doc, after: Doc, result: Doc) -> list[str]:
    compare(before, after)
    require(result["runId"] == session.name and bool(re.fullmatch("[a-f0-9]{32}", session.name)),
            "cannot bind session identity")
    profile = str(result["profile"]).replace("\\", "/")
    require(result["gameLaunched"] is True and (profile == "clonedivers-armory" or
            profile.endswith("/profiles/clonedivers-armory/profile.json")),
            "unrelated launch or profile")
    require(all(result[k] is True for k in ("copyExeUnchanged", "copyDllUnchanged",
                                          "installedExeUnchanged", "installedDllUnchanged")),
            "runtime changed during launch")
    files = before["runtime"]["files"]
    require(result["gameExeSha256"].lower() == files["game/bin/helldivers2.exe"] and
            result["gameDllSha256"].lower() == files["game/data/game/game.dll"] and
            result["engine"] in {before["runtime"]["engine"], before["runtime"]["engine"] + ".0"},
            "runtime does not match preflight")
    mods = result["mods"]
    require(not mods["problems"] and mods["digest"], "unverified loaded mods")
    loaded = [m.strip().partition(" ") for m in mods["loaded"]]
    expected = set(before["order"])
    require([x[0] for x in loaded if x[0] not in DIAGNOSTICS] == list(reversed(before["activationOrder"])),
            "effective runtime order differs from the staged order")
    for mid, _, version in loaded:
        if mid in before["mods"]:
            require(version == (before["mods"][mid]["version"] or ""), f"loaded version mismatch: {mid}")
    require(len({x[0] for x in loaded}) == len(loaded), "duplicate loaded mod")
    require(PACKS[before["pack"]["mode"]] in expected, "pack identity lost")
    return sorted({x[0] for x in loaded} - expected)


def validate_evidence(evidence: Doc) -> Doc:
    """Link raw evidence privately. Export only digests and relative offsets."""
    assets = []
    for entry in evidence["attachments"]:
        path = Path(entry["path"])
        kind = entry["kind"]
        offset = entry.get("seconds", 0)
        require(kind in {"screenshot", "audio", "video", "memory", "trace", "frame-times", "review", "fixture"}
                and type(offset) in (float, int) and math.isfinite(offset) and offset >= 0, "invalid event")
        require(path.is_file() and path.stat().st_size > 0, "missing or empty sample")
        observed = sha(path)
        require(observed == entry["sha256"], "changed evidence")
        if kind in {"memory", "trace"}:
            with path.open(encoding="utf-8-sig") as stream:
                for line in stream:
                    require(line.endswith("\n") and isinstance(json.loads(line), dict), "truncated trace")
        assets.append({"sha256": observed, "kind": kind, "seconds": offset})
    require(bool(assets), "missing linked evidence")
    return {"attachments": assets, "fixtureValid": evidence.get("fixtureValid") is True,
            "cleanup": all(evidence.get(k) is True for k in ("profilesRestored", "settingsRestored",
                                                              "sessionClean"))}


def process_exit(result: Doc, trace: Doc) -> int:
    """Accept the terminal signal for this game, never an intermediate exit code."""
    require(type(trace.get("process")) is int and trace["process"] == result["gamePid"],
            "different game process")
    if trace.get("runId") is not None:
        require(isinstance(trace["runId"], str) and bool(re.fullmatch("[a-f0-9]{32}", trace["runId"])) and
                trace["runId"] == result.get("runId"), "different monitor run")
    events = trace["events"]
    require(isinstance(events, list) and 2 <= len(events) <= 64, "missing or truncated process evidence")
    last = datetime.fromisoformat(result["startedUtc"])
    end = datetime.fromisoformat(result["completedUtc"])
    require(last.tzinfo is not None and end.tzinfo is not None and end > last, "invalid process interval")
    created = trace.get("created")
    if created is not None:
        # The pinned harness reports 100 ns FILETIME ticks on both platforms.
        require(type(created) is int and 0 < created < 2650467744000000000, "invalid process creation")
        birth = datetime(1601, 1, 1, tzinfo=timezone.utc) + timedelta(microseconds=created // 10)
        require(last <= birth <= end, "process born outside this launch")
        last = birth
    cutoff = False
    for i, event in enumerate(events):
        expected = "attached" if i == 0 else "terminated" if i == len(events) - 1 else "code"
        require(isinstance(event, dict), "invalid process event")
        if expected == "code" and event.get("event") == "pressure cutoff":
            # A pressure annotation is never a terminal signal. It is recorded
            # while the monitor still sees an active, fully identified game.
            require(not cutoff and trace.get("runId") is not None and created is not None
                    and i > 1 and events[i-1].get("event") == "code" and events[i-1].get("code") is None
                    and all(e.get("code") is None for e in events[:i])
                    and event.get("code") in ("host-commit-reserve", "qa-private-limit", "rapid-private-growth"),
                    "invalid pressure cutoff")
            cutoff = True
        else:
            require(event.get("event") == expected, "process monitor never confirmed termination")
        stamp = datetime.fromisoformat(event["utc"])
        require(stamp.tzinfo is not None and last <= stamp <= end, "unrelated process interval")
        last = stamp
    code = events[-1]["code"]
    require(type(code) is int and 0 <= code < 2**32, "invalid process code")
    return code


def process_shutdown(session: Path, guard: Path, result: Doc, trace: Doc) -> Doc:
    code = process_exit(result, trace)
    identity = {key: trace.get(key) for key in ("runId", "created", "process")}
    bound = identity["runId"] is not None and identity["created"] is not None
    report = shutdown(session, guard, code)
    # Retain historic terminal observations and any faults, but do not count
    # a legacy PID-only match as an unaided exit on the current build.
    pressure = next((e["code"] for e in trace["events"] if e["event"] == "pressure cutoff"), None)
    if pressure:
        # The marker records a stop request. A game fault can precede the
        # reading. Keep the original fault or runner reason when present.
        report["pressureCutoff"] = pressure
        if report["clean"]:
            report.update(clean=False, reason="pressure-cutoff")
    if not bound and report["clean"]:
        report.update(clean=False, reason="unbound-process")
    return report | {"processCode": code, "processIdentity": identity, "processBound": bound}


def attempt(session: Path, guard: Path, before: Doc, after: Doc, spec: Doc) -> Doc:
    policy()
    role, case = spec["role"], stable_identifier(spec["case"])
    require(role in {"solo", "host", "joiner", "observer"}, "unknown peer role")
    require(type(spec["attempt"]) is int and spec["attempt"] >= 1 and type(spec["seed"]) is int,
            "attempt number and seed required")
    result = read(session / "result.json")
    expected = spec["expected"]
    require(isinstance(expected, dict) and bool(expected) and spec["rule"] == "exact",
            "explicit measurable expected values required")
    diagnostics = validate_fixture(session, before, after, result)
    linked = validate_evidence(spec)
    process = spec.get("processTrace")
    if process:
        path = Path(process["path"])
        require(sha(path) == process["sha256"], "changed process evidence")
        reason = process_shutdown(session, guard, result, read(path)) | {"trace": process["sha256"]}
        code = reason["processCode"]
        require(type(spec.get("processCode", code)) is int and spec.get("processCode", code) == code,
                "terminal and recorded codes disagree")
    else:
        reason = shutdown(session, guard)
        if reason["clean"]:
            reason.update(clean=False, reason="missing-process-signal")
    start = datetime.fromisoformat(result["startedUtc"])
    finish = datetime.fromisoformat(result["completedUtc"])
    require(start.tzinfo is not None and finish.tzinfo is not None and finish > start, "invalid times")
    require(spec["runId"] == result["runId"] and spec["artifact"] == before["artifact"],
            "attempt belongs to another launch or build")
    observations = spec["observed"]
    require(set(observations) == set(expected) and not any(v is None for v in observations.values()),
            "incomplete observations")
    report = SMOKE(session) if spec["scenario"] == "D12-smoke" else None
    if spec["scenario"] == "D12-smoke":
        require(report is not None and report["recorded_births"] > 0, "no birth observations")
    outcome = "observed"
    if (reason.get("pressureCutoff") or reason["reason"] in {"fault", "guard-assisted", "runner-intervention"}
            or digest(observations) != digest(expected) or (report and report["errors"])):
        outcome = "failed"
    elif not (linked["fixtureValid"] and linked["cleanup"] and reason["clean"]):
        outcome = "incomplete"
    return {"format": 1, "criteria": POLICY_HASH, "case": case, "role": role,
            "scenario": stable_identifier(spec["scenario"]), "seed": spec["seed"],
            "client": stable_identifier(spec["client"]), "attempt": spec["attempt"],
            "reviewer": stable_identifier(spec["reviewer"]), "runId": session.name,
            "start": start.isoformat(), "finish": finish.isoformat(), "artifact": before["artifact"],
            "machine": before["machine"], "source": before["source"], "tier": before["pack"]["texture"],
            "gameplay": before["gameplay"], "match": before["match"], "pack": before["pack"]["manifest"],
            "catalog": before["catalog"], "engine": result["engine"], "game": before["runtime"]["build"],
            "runtimeDigest": result["mods"]["digest"], "diagnostics": diagnostics,
            "settings": digest([before["roleSettings"], before["bindings"], before["settings"]]),
            "shutdown": reason, "telemetry": report, "resultDigest": sha(session / "result.json"),
            "expected": expected, "observed": observations, "rule": spec["rule"],
            "verdict": outcome, **linked}


def combine(attempts: list[Doc]) -> Doc:
    require(bool(attempts), "no samples")
    base = attempts[0]
    seen, launches = set(), set()
    failures, incomplete = [], []
    for rec in attempts:
        check_identity(rec, [base])
        require(rec["format"] == 1 and rec["criteria"] == POLICY_HASH and
                rec["artifact"] == base["artifact"] and rec["source"] == base["source"],
                "cannot pool different builds, sources or protocols")
        key = rec["case"], rec["client"], rec["attempt"]
        require(key not in seen, "duplicate attempt")
        seen.add(key)
        launches.add((rec["runId"], rec["client"]))
        if rec["verdict"] == "failed":
            failures.append(rec["runId"])
        elif rec["verdict"] != "observed":
            incomplete.append(rec["runId"])
    return {"attempts": len(seen), "launches": len(launches), "failed": failures,
            "incomplete": incomplete, "artifact": base["artifact"], "releaseApproval": False}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--session", type=Path, required=True)
    parser.add_argument("--guard-log", type=Path, required=True)
    parser.add_argument("--store", type=Path, required=True)
    parser.add_argument("--control", action="store_true")
    parser.add_argument("--before", type=Path)
    parser.add_argument("--after", type=Path)
    parser.add_argument("--spec", type=Path)
    args = parser.parse_args()
    if args.control:
        result = bounded_control(args.session, args.guard_log)
        path = args.store / "controls" / (stable_identifier(args.session.name) + ".json")
        save_once(path, result)
        print(path.name, result["shutdown"]["reason"], result["smoke"]["errors"])
        return int(bool(result["smoke"]["errors"]))
    if not all((args.before, args.after, args.spec)):
        parser.error("provide before/after manifests and attempt spec")
    result = attempt(args.session, args.guard_log, read(args.before), read(args.after), read(args.spec))
    path = args.store / stable_identifier(result["artifact"]) / result["runId"] / result["client"]
    save_once(path / f"{result['case']}-{result['attempt']}.json", result)
    print(result["case"], result["verdict"], result["shutdown"]["reason"])
    return int(result["verdict"] != "observed")


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
    except (OSError, KeyError, ValueError, TypeError) as exc:
        sys.exit(f"Invalid attempt: {exc}")
