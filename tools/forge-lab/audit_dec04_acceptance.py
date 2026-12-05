"""Bounded offline gameplay evidence checklist; never certify a release from logs alone."""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from datetime import UTC, datetime
import json
from pathlib import Path
import re

from session_report import native_crashes


def clock(line: str) -> float | None:
    match = re.match(r"(\d\d):(\d\d):(\d\d\.\d+)", line)
    return int(match[1]) * 3600 + int(match[2]) * 60 + float(match[3]) if match else None


def fields(line: str) -> dict[str, str]:
    return {key: value.strip('"') for key, value in re.findall(r'(\w+)=("[^"]*"|\S+)', line)}


def audit(session: Path, difficulty: int, minimum_seconds: float, *,
          expected_version: str | None = None, normal_clone_wars: bool = False) -> dict:
    def lines(name: str) -> list[str]:
        path = session / name
        return path.read_text(encoding="utf-8-sig", errors="replace").splitlines() if path.exists() else []

    chaos, seaf = lines("mod-clonedivers.chaos-invasions.log"), lines("mod-local.heavy-seaf-presence.log")
    init = next((fields(line) for line in chaos if "CHAOS_INIT:" in line), {})
    populations, species, unavailable, payloads, waiting, reclaimed = [], defaultdict(dict), [], [], defaultdict(list), []
    expired, budget_stops, releases = [], Counter(), []
    explicitly_raw_population = False
    for line in chaos:
        value, stamp = fields(line), clock(line)
        if "CHAOS_POPULATION_TARGET:" in line:
            explicitly_raw_population |= value.get("health_filtered") == "0"
            counts = {f: int(value.get(f, 0)) for f in ("bots", "squids", "bugs")}
            total = sum(counts.values())
            populations.append({"secondsUtcDay": stamp, "native": value.get("native"), "counts": counts,
                                "totalRecognized": total, "walkingAi": int(value.get("walking_ai", 0)),
                                "shares": {f: n / total for f, n in counts.items()} if total else {}})
        if "CHAOS_POPULATION_SPECIES:" in line:
            for row, count in re.findall(r"(\d+):(\d+)", value.get("roster_row_live_counts", "")):
                faction = value.get("faction", "unknown")
                species[faction][row] = max(species[faction].get(row, 0), int(count))
        if "CHAOS_HEAVY_UNAVAILABLE:" in line:
            unavailable.append({"faction": value.get("faction"), "row": value.get("row"), "reason": value.get("reason")})
        if "CHAOS_AIR_PAYLOAD:" in line:
            payloads.append({**value, "secondsUtcDay": stamp})
            key = tuple(value.get(k) for k in ("run", "friendly", "profile", "step", "kind", "type"))
            waiting[key].append(int(value.get("rc", -1)))
        if "CHAOS_AIR_PAYLOAD_EXPIRED:" in line:
            expired.append(value)
        if "CHAOS_EMERGENCY_SHED:" in line:
            distance = re.search(r"\(>([\d.]+)m\)", line)
            reclaimed.append({"kind": "emergency", "claimedMinimumDistanceM": float(distance[1]) if distance else None,
                              "walkingBefore": value.get("walking_ai_before"), "count": value.get("recycled"), "line": line})
        if "CHAOS_SKIP:" in line:
            budget_stops[value.get("reason", "unknown")] += 1
        if "CHAOS_PKG_RELEASE:" in line:
            releases.append(value)
    # Replayed rows must not supply independent census evidence. Constant counts at
    # distinct timestamps are valid: a stable population need not change.
    seen_stamps = set()
    unique_populations = []
    duplicate_stamps = 0
    chronology_errors = 0
    for sample in populations:
        stamp = sample["secondsUtcDay"]
        if stamp is None:
            chronology_errors += 1
            continue
        if stamp in seen_stamps:
            duplicate_stamps += 1
            continue
        seen_stamps.add(stamp)
        if unique_populations:
            previous = unique_populations[-1]["secondsUtcDay"]
            if stamp < previous and not (previous >= 86355 and stamp <= 45):
                chronology_errors += 1
                continue
        unique_populations.append(sample)
    populations = unique_populations
    span = 0.0
    continuous = 0.0
    if len(populations) >= 2:
        span = (populations[-1]["secondsUtcDay"] - populations[0]["secondsUtcDay"]) % 86400
        current = 0.0
        for previous, sample in zip(populations, populations[1:]):
            gap = (sample["secondsUtcDay"] - previous["secondsUtcDay"]) % 86400
            current = current + gap if gap <= 45 else 0.0
            continuous = max(continuous, current)
    mature = [p for p in populations if p["totalRecognized"] >= 100 and
              (p["secondsUtcDay"] - populations[0]["secondsUtcDay"]) % 86400 >= 30]
    mature_continuous = 0.0
    current = 0.0
    for previous, sample in zip(populations, populations[1:]):
        gap = (sample["secondsUtcDay"] - previous["secondsUtcDay"]) % 86400
        both_mature = all(p["totalRecognized"] >= 100 and
                         (p["secondsUtcDay"]-populations[0]["secondsUtcDay"]) % 86400 >= 30
                         for p in (previous, sample))
        current = current + gap if both_mature and 0 < gap <= 45 else 0.0
        mature_continuous = max(mature_continuous, current)
    ratio_passes = []
    for sample in mature:
        native = sample["native"].lower() if sample["native"] else ""
        ratio_passes.append(all(abs(share - (.8 if faction == native else .1)) <= .05 for faction, share in sample["shares"].items()))
    ratio_fraction = sum(ratio_passes) / len(ratio_passes) if ratio_passes else None
    accepted_profiles = {int(p["profile"]) for p in payloads if p.get("friendly") == "1" and int(p.get("rc", -1)) in (1, 2, 4)}
    done_profiles = {int(p["profile"]) for p in payloads if p.get("friendly") == "1" and p.get("rc") == "1"}
    unresolved = [list(key) for key, codes in waiting.items() if 3 in codes and not any(code in (1, 2, 4) for code in codes[codes.index(3)+1:])]
    refused = [p for p in payloads if int(p.get("rc", -1)) not in (1, 2, 3, 4)]
    arrivals = [fields(line) for line in seaf if "SEAF_LAAT_ARRIVAL:" in line and "outcome=cargo_released" in line]
    shotdowns = [fields(line) for line in seaf if "SEAF_LAAT_SHOTDOWN:" in line]
    enrollments = [fields(line) for line in seaf if "SEAF_LAAT_ENROLL:" in line]
    extraction_touched = [e for e in enrollments if e.get("res", "").lower() == "0xef3a4136b21592cb"]
    faults = native_crashes(session)
    loader = lines("modloader.log")
    unsupported = [line for line in loader if re.search(r"unsupported.*(?:explosion|projectile)|(?:explosion|projectile).*unsupported", line, re.I)]
    freezes = [line for line in loader if "freeze: the game's clock has not moved" in line.lower()]
    result_path = session / "result.json"
    result = json.loads(result_path.read_text(encoding="utf-8-sig")) if result_path.exists() else {}
    requested_heavies = {"Bots": {"33": "Factory Strider", "56": "Vox Engine"},
                        "Bugs": {"17": "Bile Titan", "28": "Impaler"},
                        "Squids": {"1": "Harvester", "27": "Veracitor", "28": "Gatekeeper"}}
    heavy_missing = [{"faction": f, "row": row, "name": name} for f, rows in requested_heavies.items()
                     for row, name in rows.items() if species[f].get(row, 0) == 0]
    composition_applicable = difficulty == 12 or normal_clone_wars
    heavies_applicable = difficulty == 12 or (normal_clone_wars and difficulty >= 7)
    gates = {
        "candidateVersion": "unknown" if expected_version is None else
            "pass" if init.get("version") == expected_version else "fail",
        "nativeFaults": "fail" if faults else "pass" if (session / "modloader.log").exists() else "unknown",
        "unsupportedActionWarnings": "fail" if unsupported else "pass" if loader else "unknown",
        "gameClockFreeze": "review_required" if freezes else "pass" if loader else "unknown",
        "longTheaterCensus": "not_applicable" if difficulty != 12 else "pass" if continuous >= minimum_seconds else "insufficient",
        "longPopulationCensus": "not_applicable" if not composition_applicable else
            "pass" if not chronology_errors and continuous >= minimum_seconds else "insufficient",
        "primaryComposition": "not_applicable" if not composition_applicable else
            "pass" if not chronology_errors and len(mature) >= 3 and mature_continuous >= 120 and ratio_fraction >= .8 and all(ratio_passes[-3:]) else "insufficient",
        "requestedHeavyRowsObserved": "not_applicable" if not heavies_applicable else "pass" if not heavy_missing else "insufficient",
        "allEightPayloadProfilesApiAccepted": "not_applicable" if difficulty < 11 else "pass" if accepted_profiles == set(range(8)) else "insufficient",
        "waitingRecovered": "fail" if refused or expired else "unknown" if unresolved else "pass" if payloads else "unknown",
        "laatMixedOutcomes": "pass" if arrivals and shotdowns else "insufficient",
        "extractionNotEnrolled": "fail" if extraction_touched else "pass" if enrollments else "unknown",
        "nearDeletionObserved": "fail" if any(r["claimedMinimumDistanceM"] is not None and r["claimedMinimumDistanceM"] < 260 for r in reclaimed) else "unknown",
        "packageRelease": "pass" if releases and all(r.get("retained") == "0" and r.get("owned") == r.get("released") for r in releases) else "unknown",
        "noticesAndJoinerVisuals": "manual_evidence_required",
        "missionCompletionAndGameplayQuality": "manual_evidence_required",
    }
    # Chaos35 labels descriptor counts explicitly. Preserve that historical
    # checklist, but require the separate per-mission health-aware audit before
    # making a living-composition claim. Corpses and unknowns are not live proof.
    if explicitly_raw_population and composition_applicable:
        gates["rawDescriptorComposition"] = gates["primaryComposition"]
        gates["primaryComposition"] = "living_health_audit_required"
    return {"session": str(session.resolve()), "generatedUtc": datetime.now(UTC).isoformat(),
            "difficultyClaimedByCaller": difficulty, "version": init.get("version"),
            "expectedVersion": expected_version, "normalCloneWarsClaimedByCaller": normal_clone_wars, "gates": gates,
            "releaseQualified": False, "population": {"samples": populations, "censusSpanSeconds": span,
                "longestContinuousCensusSeconds": continuous, "maximumCensusGapSeconds": 45,
                "matureSampleCount": len(mature), "matureSamplesWithinToleranceFraction": ratio_fraction,
                "duplicateTimestampRowsExcluded": duplicate_stamps, "chronologyErrors": chronology_errors,
                "longestContinuousMatureCensusSeconds": mature_continuous,
                "thresholds": {"censusFloorSeconds": minimum_seconds, "minimumRecognizedPopulation": 100,
                               "warmupSeconds": 30, "targetTolerancePercentagePoints": 5, "requiredInToleranceFraction": .8},
                "meaning": "Recognized EntityManager ground descriptors, not visual proof or every enemy on the planet."},
            "speciesPeakLiveCountsByRosterRow": dict(species), "requestedHeavyRowsNotObserved": heavy_missing,
            "heavyUnavailable": unavailable, "budgetSkipReasons": dict(budget_stops),
            "air": {"payloadLogCount": len(payloads), "acceptedProfiles": sorted(accepted_profiles),
                    "doneProfiles": sorted(done_profiles), "waitingKeysUnresolved": unresolved,
                    "refused": refused, "expired": expired,
                    "meaning": "DONE/REQUESTED/QUEUED are API statuses, never impact/render/notice proof."},
            "reclamation": {"loggedEvents": reclaimed, "actualPerEntityDistancesObservable": False,
                            "trackerPruneLines": sum("CHAOS_PRUNE_" in line for line in chaos),
                            "meaning": "Tracker pruning does not itself delete entities; aggregate thresholds do not prove no nearby deletions."},
            "laat": {"arrivals": arrivals, "shotdowns": shotdowns, "enrollments": enrollments},
            "packageReleases": releases, "nativeFaults": faults,
            "unsupportedActionWarnings": unsupported, "gameClockFreezeLines": freezes,
            "runnerResult": {key: result.get(key) for key in ("status", "completedUtc", "exitCode", "gameExitCode", "gameCrashed", "stuckQuitting")},
            "unknowns": ["No co-op notice send/receive telemetry exists in these logs; actual host/joiner overlay remains manual.",
                         "No source classification or numeric HIRC/payload action alone proves visual quality or perceived audio.",
                         "No populated log is treated as mission completion; difficulty and normal Clone Wars scope are caller-supplied.",
                         "Expected package version is caller-supplied; a version string is not binary hash verification.",
                         "Ten-minute census floor is a configurable analysis floor, not universal long-QA acceptance."]}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("--difficulty", type=int, required=True)
    parser.add_argument("--expected-version", required=True, help="Exact version from the owned QA plan, not inferred from the log")
    parser.add_argument("--normal-clone-wars", action="store_true", help="Apply composition checks to an independently verified normal Clone Wars preset")
    parser.add_argument("--minimum-seconds", type=float, default=600)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    report = audit(args.session, args.difficulty, args.minimum_seconds,
                   expected_version=args.expected_version, normal_clone_wars=args.normal_clone_wars)
    with args.out.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
        stream.write("\n")
    print(json.dumps({"report": str(args.out), "gates": report["gates"], "releaseQualified": False}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
