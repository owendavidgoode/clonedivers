"""Reconcile a single full candidate with the frozen request list. No publication or sign-off."""
from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path

from qa_cases import registry
from qa_manifest import POLICY_HASH, digest, require, save_once, sha
import scope_ledger as scope

WORKFLOWS = ("forge-packages", "forge-readiness", "linux-launcher", "nightly-link-check")
UNTESTED = "BLOCKED"
PROTOTYPES: set[str] = set()
OUTCOMES = ("FAIL", "INVALID", "BLOCKED", "PASS")
BOARD = {"Open", "In progress", "Implemented", "Verified locally", "External check", "Failed", "Held"}


def unique_object(fields: list) -> dict:
    obj = dict(fields)
    require(len(fields) == len(obj), "duplicate review field")
    return obj


def load_object(path: Path) -> dict:
    doc = json.loads(path.read_bytes(), object_pairs_hook=unique_object)
    require(isinstance(doc, dict), "expected an object")
    return doc


def binding(ledger: dict, matrix: dict) -> dict:
    """Pair the exact source and payload with the current criteria and all required clients."""
    route = ledger["routes"]["full"]
    require(matrix["criteria"] == POLICY_HASH, "criteria changed")
    require(ledger["plan"] == scope.PLAN_SHA and ledger["audit"] == scope.GATES_SHA, "scope changed")
    require(not any(route["content"]["mandatoryOff"].values()), "unexpected experimental flag")
    require(all(route["content"].get("promoted25", {}).values()), "inactive promoted 2.5 feature")
    require(set(ledger["held"]) == scope.HELD and set(ledger.get("promoted25", ())) == scope.PROMOTED_25
            and not ledger["authorizedForRelease"], "invalid exclusions")
    return {"format": 1, "route": "full", "revision": route["revision"], "ledger": digest(ledger),
            "content": digest(route["content"]), "matrix": digest(matrix), "criteria": POLICY_HASH}


def reviewed(packet: Path, expected: dict, allowed: set[str], cases: dict) -> dict:
    """A named reviewer may submit evidence, never an approval from a project-board entry."""
    doc = load_object(packet)
    require(doc["binding"] == expected, "mixed or outdated review")
    require(isinstance(doc["reviews"], list), "expected reviews")
    base = packet.resolve(strict=True).parent
    result, used = {}, set()
    for row in doc["reviews"]:
        key = row["id"]
        require(key in allowed and key not in result, "unknown or duplicate review")
        require(row["status"] in OUTCOMES and isinstance(row["owner"], str) and
                bool(row["owner"].strip()), "missing reviewer or verdict")
        require(isinstance(row["evidence"], str) and bool(row["evidence"]), "missing evidence")
        name = Path(row["evidence"])
        require(not name.drive and not name.root and ".." not in name.parts, "path outside review")
        evidence = (base / name).resolve(strict=True)
        require(evidence.is_relative_to(base) and evidence.is_file() and evidence != packet.resolve(),
                "expected local evidence")
        require(evidence.stat().st_size > 0 and sha(evidence) == row["sha256"], "stale evidence")
        # Each operational cell has a distinct participant record. Shared summary documents
        # alone cannot certify different runs, platforms, client roles or attempts.
        if key.startswith("case/"):
            report = load_object(evidence)
            require(report["binding"] == expected and report["case"] == key.removeprefix("case/") and
                    report["status"] == row["status"] and row["sha256"] not in used, "wrong case record")
            case = cases[report["case"]]
            if row["status"] == "PASS":
                require(report.get("caseDigest") == digest(case) and report.get("assisted") is False and
                        report.get("restored") is True, "case is incomplete, assisted or unbound")
                participants = report.get("participants", [])
                require([(p["platform"], p["role"]) for p in participants] ==
                        [(p["platform"], p["role"]) for p in case["slots"]] and
                        len({p["machine"] for p in participants}) == len(case["slots"]) and
                        all(isinstance(p["machine"], str) and p["machine"].strip() and
                            p["status"] == "PASS" for p in participants), "missing or shared participant")
            used.add(row["sha256"])
        result[key] = {k: row[k] for k in ("status", "owner", "sha256")}
    return result


def verdict(states: list[str]) -> str:
    return next((status for status in OUTCOMES if status in states), UNTESTED)


def reconcile(ledger: dict, matrix: dict, project: dict | None = None, packet: Path | None = None) -> dict:
    bound = binding(ledger, matrix)
    full = ledger["routes"]["full"]
    required = set(full["required"])
    cases = {c["id"]: c for c in matrix["cases"]}
    require(len(cases) == len(matrix["cases"]) and all(c["gate"] in ("Q01", "Q02") for c in cases.values()),
            "invalid case list")
    allowed = (required | {"case/" + k for k in cases} | {"workflow/" + k for k in WORKFLOWS}
               | {"scope-signature", "qa-signature", "rollback-owner", "W04/empire-origin"})
    records = reviewed(packet, bound, allowed, cases) if packet else {}
    items = {}
    if project is not None:
        require(project["plan"] == ledger["plan"] and set(project["items"]) == required, "stale board")
        items = project["items"]
        require(all(x["state"] in BOARD for x in items.values()), "unrecognized project state")

    def check(name: str) -> str:
        return records.get(name, {}).get("status", UNTESTED)

    jobs = {k: check("workflow/" + k) for k in WORKFLOWS}
    operational = {k: check("case/" + k) for k in cases}
    rows = {}
    for name in sorted(required):
        status = [check(name)] + [operational[k] for k, case in cases.items() if case["gate"] == name]
        progress = items.get(name, {}).get("state")
        if progress == "Failed":
            status.append("FAIL")
        if progress in ("Held", "External check"):
            status.append(UNTESTED)
        if name == "W04":
            status.append(check("W04/empire-origin"))
        if name == "Q03":
            status.extend(jobs.values())
        rows[name] = {"title": ledger["rows"][name]["title"], "progress": progress, "status": verdict(status)}

    def group(members: list[str]) -> dict:
        selected = sorted(required.intersection(members))
        excluded = sorted(set(members) - required)
        state = verdict([rows[key]["status"] for key in selected]) if selected else (
            "DEFERRED" if excluded else "HISTORY")
        return {"status": state, "rows": selected, "excluded": excluded}

    signatures = {k: check(k) for k in ("scope-signature", "qa-signature", "rollback-owner")}
    rows["Q04"]["status"] = verdict([r["status"] for r in rows.values()] + list(signatures.values()))
    gates = {}
    for name, data in full["gates"].items():
        gates[name] = dict(title=data["title"], **group(data["selected"] + data["excluded"]))
        if name in PROTOTYPES:
            require(not gates[name]["rows"], "a prototype entered the stable release")
            gates[name]["status"] = "PROTOTYPE"
    requests = {k: dict(disposition=v["disposition"], **group(v["rows"])) for k, v in ledger["requests"].items()}
    issues = {k: group(v) for k, v in full["issues"].items()}
    totals = dict(Counter(v["status"] for v in rows.values()))
    ready = totals.get("PASS", 0) == len(required)
    return {"binding": bound, "decision": "AWAIT INDEPENDENT REVIEW" if ready else "HOLD",
            "authorizedForRelease": False, "rowTotals": totals, "rows": rows, "gates": gates,
            "requests": requests, "issues": issues, "caseTotals": dict(Counter(operational.values())),
            "cases": operational, "workflows": jobs, "signOffEvidence": signatures, "records": records,
            "prototypes": sorted(PROTOTYPES), "promoted25": ledger.get("promoted25", []),
            "deferred": ledger["held"], "ownerExceptions": [],
            "missingEmpireOrigin": check("W04/empire-origin"), "repair": ledger["routes"]["repair"]["reason"],
            "repairOnly": sorted(scope.REPAIR_ONLY), "excludedFromFull": full["excluded"],
            "note": "Independent signature and content review required. Board progress cannot certify a test."}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", type=Path)
    parser.add_argument("--review", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    ledger = scope.snapshot()
    for job in WORKFLOWS:
        relative = ".github/workflows/" + job + ".yml"
        require(scope.git("show", "HEAD:" + relative).strip(), "missing workflow " + job)
    result = reconcile(ledger, registry(), load_object(args.board) if args.board else None, args.review)
    save_once(args.out, result)
    print(result["decision"], result["binding"]["revision"], result["rowTotals"], result["caseTotals"])
    return 2 if result["decision"] == "HOLD" else 0


if __name__ == "__main__":
    raise SystemExit(main())
