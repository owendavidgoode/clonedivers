#!/usr/bin/env python3
"""Generate the live case registry and evaluate independent recurrence trials."""
from __future__ import annotations

import argparse
from collections import Counter
from itertools import product
import math
from pathlib import Path
import sys

from qa_manifest import Doc, POLICY_HASH, policy, require, save_once


def qualification(failures: int, attempts: int, minimum: int, *, amplified: bool = False) -> Doc:
    """One-sided exact binomial lower bound, then the smallest n with (1-p)^n < alpha."""
    test = policy()["trial"]
    require(all(type(x) is int for x in (failures, attempts, minimum)) and
            0 <= failures <= attempts and minimum > 0, "invalid trial counts")
    if attempts < test["baselineAttempts"]:
        return {"state": "more-controls"}
    if failures == 0:
        return {"state": "unreproduced"}
    alpha = 1 - test["confidence"]
    lo, hi = 0.0, 1.0
    for _ in range(70):
        mid = (lo + hi) / 2
        tail = math.fsum(math.comb(attempts, k) * (mid ** k) * (1-mid) ** (attempts-k)
                         for k in range(failures, attempts+1))
        if tail >= alpha:
            hi = mid
        else:
            lo = mid
    n = math.floor(math.log(alpha) / math.log1p(-lo)) + 1
    state = "collect"
    if n > test["candidateMax"]:
        state = "inconclusive" if amplified else "new-amplified-control"
    return {"state": state, "lower": lo, "statistical": n, "required": max(minimum, n)}


def registry() -> Doc:
    matrix = policy()["matrix"]
    cells = []

    def add(gate: str, label: str, pack: str, machines: str, minutes: int, **params: object) -> None:
        solo = machines == "W"
        roles = ["solo"] if len(machines) == 1 else ["host", "joiner", "observer"][:len(machines)]
        cells.append({"id": f"{gate}-{label}-{pack}-{machines}", "gate": gate, "pack": pack,
                      "slots": [{"role": role, "platform": "Windows" if machine == "W" else "Linux+Proton",
                                 "operator": ("Clonedivers 2.4" if solo else "Ethan (handoff)"
                                              if machine == "L" and len(roles) == 1 else "unassigned")}
                                for role, machine in zip(roles, machines, strict=True)],
                      "status": "idle-window" if solo else "external",
                      "durationMinutes": minutes, **params})

    for gate, pack in product(("Q01", "Q02"), matrix["packs"]):
        for index, (pair, phase, turn) in enumerate(product(matrix["pairs"], matrix["phases"],
                                                            range(matrix["departuresPerCell"]))):
            add(gate, f"departure-{phase}-{turn+1}", pack, pair, matrix["departureMinutes"], level=12,
                phase=phase, attempt=turn+1, mode="abrupt" if index % 2 else "orderly",
                join=["new", "busy-ship", "late-mission"][turn], swapAffectedClient=turn == 1,
                require=["survive two transitions", "player action", "launch next mission"])
        for pair in matrix["pairs"]:
            add(gate, "no-departure", pack, pair, 60, level=12, require=["extraction", "debrief", "restart"])
        add(gate, "split", pack, "WLW" if pack == "commandos" else "LWL", 60, level=12,
            require=["synchronized viewer records", "host migration", "observer action", "second mission"])
        for system, level, terrain in product(("W", "L"), matrix["levels"], matrix["terrain"]):
            add(gate, f"operation-{level}-{terrain}", pack, system, 60, level=level, terrain=terrain,
                require=["ordinary selection", "native objectives", "extraction", "one debrief",
                         "persistent rewards", "second mission", "unassisted quit"])
        for system in ("W", "L"):
            add(gate, "regular", pack, system, 40, level=6,
                require=["Commando abandon", "regular operation", "no leaked timers"])
        if gate == "Q02":
            for system, tier in product(("W", "L"), matrix["soloTiers"]):
                add(gate, f"soak-{tier}", pack, system, matrix["soloMinutes"], tier=tier,
                    require=["two consecutive missions", "private memory", "frame times", "post-exit sample"])
            add(gate, "mixed-soak", pack, "WL" if pack == "commandos" else "LW",
                matrix["mixedMinutes"], require=["two missions", "per-client pressure"])
    require(len({case["id"] for case in cells}) == len(cells), "duplicate case")
    counts = Counter(case["gate"] for case in cells if "phase" in case)
    require(dict(counts) == {"Q01": 96, "Q02": 96}, "incomplete departure matrix")
    return {"format": 1, "criteria": POLICY_HASH, "cases": cells, "departures": dict(counts),
            "plannedParticipantHours": sum(len(c["slots"]) * c["durationMinutes"] for c in cells)/60,
            "extraTrialRule": "Per signature add 20 independent controls and up to 60 candidate launches. "
                              "If amplified, repeat on a fresh control. Preserve all functional cases."}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = registry()
    save_once(args.output, data)
    print(len(data["cases"]), "functional cases,", data["plannedParticipantHours"], "participant-hours")
    return 0


if __name__ == "__main__":
    sys.exit(main())
