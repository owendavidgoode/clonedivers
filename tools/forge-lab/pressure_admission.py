"""Read passive D12 selection/transport capacity summaries from one closed QA log."""

from __future__ import annotations

from argparse import ArgumentParser
from collections import Counter
from decimal import Decimal
from pathlib import Path
import re
from typing import Any

from qa_manifest import require, save_once, sha

Record = dict[str, Any]
FIELDS = {
    "CHAOS_PRESSURE": (
        "epoch batch lane f start end close lost overflow calls kind invalid bind ties "
        "positive dry common need cargo"
    ),
    "CHAOS_PRESSURE_POINT": (
        "epoch batch lane f i age need room load margin cap walk queue tracker promised "
        "alias other freight ships weight"
    ),
    "CHAOS_PRESSURE_SEAL": "epoch batch mask points",
    "CHAOS_PRESSURE_END": "epoch batches lost handoff age ships",
}
WIDTH = dict(
    kind=6,
    invalid=6,
    bind=5,
    common=3,
    need=3,
    cargo=3,
    load=4,
    margin=5,
    alias=4,
    other=2,
    freight=2,
    ships=3,
    weight=3,
)
PRIOR = "CHAOS_PRESSURE"
EXAMPLE = PRIOR + "_POINT"
FOOT = PRIOR + "_SEAL"
END = PRIOR + "_END"
NAMES = ["walk", "descriptors", "roster", "lifetime", "family"]
OUTCOMES = ["upstream", "reserve", "hull", "unknown", "denied", "sufficient"]
FACTIONS = ["Bots", "Squids", "Bugs"]


def scalar(name: str, text: str) -> int:
    if name in ("age", "start", "end"):
        require(re.fullmatch(r"[0-9]{1,6}\.[0-9]{3}", text), "clock")
        return int(Decimal(text) * 1000)
    if name == "margin":
        require(re.fullmatch(r"-?[0-9]{1,19}", text) and -(1 << 63) <= int(text) < 1 << 63, "margin")
    else:
        require(re.fullmatch(r"[0-9]{1,10}", text) and int(text) < 1 << 32, "count")
    return int(text)


def decode(line: str) -> tuple[str, Record]:
    pieces = line.split()
    require(
        len(pieces) >= 3 and re.fullmatch(r"(?:[01]\d|2[0-3]):[0-5]\d:[0-5]\d\.\d{3}", pieces[0]),
        "UTC prefix",
    )
    code = pieces[1].removesuffix(":")
    require(code in FIELDS and pieces[1].endswith(":"), "unknown pressure record")
    names = FIELDS[code].split()
    require(len(names) == len(pieces) - 2, "column count")
    values: Record = {}
    for key, pair in zip(names, pieces[2:], strict=True):
        name, sep, payload = pair.partition("=")
        require(key == name and sep, "missing or repeated field")
        width = 1 if code == EXAMPLE and key == "need" else WIDTH.get(key, 1)
        cells = payload.split(",")
        require(len(cells) == width, "component count")
        row = [scalar(key, value) for value in cells]
        values[key] = row if width > 1 else row[0]
    require(0 < values["epoch"] < 0xFFFFFFFF, "missing epoch")
    if code in (PRIOR, EXAMPLE):
        require(values["lane"] <= 1 and values["f"] <= 2, "unknown channel")
    return code, values


def counter_row(row: Record) -> None:
    require(row["start"] <= row["end"] and row["close"] <= 1, "window bounds")
    require(not row["lost"] and not row["overflow"], "incomplete diagnostics")
    n = row["calls"]
    _, reserve, hull, invalid, denied, allowed = row["kind"]
    slots, issued, troops = row["cargo"]
    require(sum(row["kind"]) == n and (n or issued), "decision coverage")
    require(sum(row["invalid"]) == invalid, "unknown reason")
    require(sum(row["need"]) == denied + allowed, "measured demand")
    require(
        max(row["bind"]) <= denied
        and row["ties"] <= denied
        and denied + row["ties"] <= sum(row["bind"]) <= denied + 4 * row["ties"],
        "minimum margins",
    )
    require(max(row["positive"], row["dry"], *row["common"]) <= denied, "component exposure")
    require(
        row["common"][1] <= row["common"][0] and row["common"][2] <= denied - row["dry"],
        "unavailable contribution",
    )
    if row["lane"] == 0:
        require(
            not any([*row["cargo"], *row["need"][:2], hull, row["positive"]]), "unexpected carrier in choice"
        )
    else:
        require(
            (row["f"] != 2 or not any((denied, allowed, issued)))
            and not reserve
            and allowed <= slots <= 2 * allowed
            and issued <= troops <= 6 * issued,
            "transport load",
        )


def point(p: Record, row: Record) -> None:
    require(all(p[k] == row[k] for k in ("epoch", "batch", "lane", "f")), "unrelated example")
    require(1 <= p["i"] <= row["calls"] and row["start"] <= p["age"] <= row["end"], "example timing")
    margin = p["margin"]
    require(p["room"] == max(0, min(560, min(margin))) and p["room"] < p["need"], "example decision")
    require(p["promised"] == p["queue"] + p["tracker"], "commitment count")
    requested, hulls, estimated, escort = p["load"]
    if p["lane"]:
        require(
            1 <= hulls <= requested <= 2
            and 1 <= estimated <= 6 * hulls
            and p["need"] == 3 * estimated + 2 * hulls + escort,
            "carrier demand",
        )
    else:
        require(not any(p["load"]) and p["need"] == 1, "eligibility demand")
    pending, known, visible, unseen = p["alias"]
    require(max(0, pending + known - visible) <= unseen <= pending + known <= 560, "alias terms")
    normal, original = p["other"]
    ships, troops = p["freight"]
    require(
        ships == sum(p["ships"]) <= 3
        and max(p["ships"]) <= 2
        and not p["ships"][2]
        and ships <= troops <= 6 * ships,
        "cargo terms",
    )
    if p["lane"]:
        available = min(2 - p["ships"][p["f"]], 3 - ships)
        require(hulls == min(requested, available), "inconsistent carrier allowance")
    weight = unseen + normal + 2 * original + 2 * troops
    require(p["weight"] == [weight, weight + 2 * ships, weight], "common liability")
    require(p["cap"] > 0 and p["cap"] - p["walk"] - weight - p["promised"] == margin[0], "walking limit")
    require(
        all(row["bind"][i] for i, amount in enumerate(margin) if amount == min(margin)), "unrecorded minimum"
    )
    if not ships and not troops:
        require(row["dry"], "empty-cargo denominator")
    if p["room"]:
        require(row["positive"], "available room denominator")


def check_evidence(row: Record, found: list[Record]) -> None:
    """Require aggregates to leave room for every retained and unseen rejection."""
    denied, allowed = row["kind"][-2:]
    unseen = denied - len(found)
    if len(found) == 2:
        require(found[1]["i"] - found[0]["i"] + 1 >= denied, "rejections outside recorded range")

    def enough(p: Record, amount: int) -> bool:
        margins = p["margin"]
        return amount > 0 and min(margins[:3]) + amount >= p["need"] and min(margins[3:]) >= p["need"]

    def fits(total: int, seen: int, label: str) -> None:
        require(seen <= total <= seen + unseen, "example count disagrees with " + label)

    counts = [sum(p["margin"][i] == min(p["margin"]) for p in found) for i in range(5)]
    for i, seen in enumerate(counts):
        fits(row["bind"][i], seen, NAMES[i])
    ties = sum(p["margin"].count(min(p["margin"])) > 1 for p in found)
    fits(row["ties"], ties, "ties")
    other_ties = row["ties"] - ties
    other_minima = sum(row["bind"]) - sum(counts)
    require(unseen + other_ties <= other_minima <= unseen + 4 * other_ties, "unreported ties")
    # A minimum can occur at most once per tied decision. All excess
    # occurrences must occupy distinct single-minimum decisions.
    singles = sum(max(0, total - seen - other_ties) for total, seen in zip(row["bind"], counts, strict=True))
    require(singles <= unseen - other_ties, "impossible minimum assignment")
    dry = sum(not any(p["freight"]) for p in found)
    fits(row["dry"], dry, "dry")
    fits(row["positive"], sum(p["room"] > 0 for p in found), "partial capacity")
    exposed = sum(p["alias"][3] > 0 for p in found)
    alias = sum(enough(p, p["alias"][3]) for p in found)
    cargo = sum(enough(p, 2 * p["freight"][1]) for p in found)
    a, b, c = row["common"]
    fits(a, exposed, "unseen exposure")
    fits(b, alias, "unseen sensitivity")
    fits(c, cargo, "cargo sensitivity")
    require(
        b - alias <= a - exposed and c - cargo <= unseen - (row["dry"] - dry),
        "impossible exposure assignment",
    )
    needs = [sum(p["need"] == v for p in found) for v in (20, 40)]
    needs.append(len(found) - sum(needs))
    for total, seen in zip(row["need"], needs, strict=True):
        require(seen <= total <= seen + unseen + allowed, "recorded demand")


def verify_batch(rows: list[Record], samples: list[Record], close: Record) -> None:
    require(rows and close["points"] == len(samples), "dropped summary or examples")
    mask = 0
    moment = rows[0]
    for s in rows:
        counter_row(s)
        require(all(s[k] == moment[k] for k in ("start", "end", "close")), "mixed windows")
        bit = 1 << (3 * s["lane"] + s["f"])
        require(not (mask & bit), "repeated channel")
        mask |= bit
        found = [p for p in samples if p["f"] == s["f"] and p["lane"] == s["lane"]]
        require(len(found) == min(2, s["kind"][4]), "lost example")
        for p in found:
            point(p, s)
        if len(found) == 2:
            require(found[0]["i"] < found[1]["i"] and found[0]["age"] <= found[1]["age"], "example order")
        check_evidence(s, found)
    require(close["mask"] == mask, "missing channels")
    require(len(samples) == sum(min(2, x["kind"][4]) for x in rows), "extra example")


def summarize(rows: list[Record]) -> dict[str, dict[str, Record]]:
    result: dict[str, dict[str, Record]] = {}
    for lane, title in enumerate(("selection", "transport")):
        result[title] = {}
        for f, family in enumerate(FACTIONS):
            subset = [r for r in rows if r["lane"] == lane and r["f"] == f]
            if not subset:
                continue

            def sums(key: str) -> list[int]:
                return [sum(s[key][i] for s in subset) for i in range(WIDTH[key])]

            result[title][family] = dict(
                calls=sum(x["calls"] for x in subset),
                decisions=dict(zip(OUTCOMES, sums("kind"), strict=True)),
                minimum=dict(zip(NAMES, sums("bind"), strict=True)),
                ties=sum(x["ties"] for x in subset),
                positive=sum(x["positive"] for x in subset),
                noCargo=sum(x["dry"] for x in subset),
                exposure=sums("common"),
                demand=sums("need"),
                cargo=sums("cargo"),
                unknown=sums("invalid"),
            )
    return result


def assess(lines: list[str]) -> dict[int, Record]:
    result: dict[int, Record] = {}
    current: int | None = None
    batches: list[Record] = []
    rows: list[Record] = []
    examples: list[Record] = []
    for line in lines:
        if "CHAOS_PRESSURE" not in line:
            continue
        tag, v = decode(line)
        epoch = v["epoch"]
        if current is None:
            require(epoch not in result, "closed epoch reused")
            current = epoch
        require(current == epoch, "missing boundary")
        if tag == END:
            require(not v["lost"] and not v["handoff"], "ownership change or incomplete summary")
            require(not rows and not examples and len(batches) == v["batches"] > 0, "batch count")
            require(v["age"] >= batches[-1]["rows"][0]["end"], "end age")
            require(max(v["ships"]) <= 2 and sum(v["ships"]) <= 3 and not v["ships"][2], "end cargo limit")
            observed = [s for item in batches for s in item["rows"]]
            result[epoch] = dict(end=v, batches=batches, totals=summarize(observed))
            current, batches = None, []
            continue
        require(v["batch"] == len(batches), "missing or repeated batch")
        if batches:
            require(not batches[-1]["rows"][0]["close"], "repeated final")
        if tag == PRIOR:
            rows.append(v)
        elif tag == EXAMPLE:
            require(rows and rows[-1]["lane"] == v["lane"] and rows[-1]["f"] == v["f"], "unowned example")
            examples.append(v)
        elif tag == FOOT:
            verify_batch(rows, examples, v)
            if batches:
                require(batches[-1]["rows"][0]["end"] <= rows[0]["start"], "overlapping batches")
            batches.append(dict(seal=v, rows=rows, examples=examples))
            rows, examples = [], []
    require(current is None and result, "no complete mission coverage")
    return result


def journal(lines: list[str], data: dict[int, Record]) -> dict[str, Record]:
    """Compare issued counts with journal T rows, independently of carrier identity."""
    counts = {epoch: 0 for epoch in data}
    groups: dict[int, list[Record]] = {epoch: [] for epoch in data}
    closed: dict[int, int] = {}
    current = None
    last = 0
    for line in lines:
        if " CHAOS_LEDGER_TOTAL:" in line and " reason=reset " in line:
            pairs = [w.split("=", 1) for w in line.split()[2:]]
            require(all(len(pair) == 2 for pair in pairs), "journal header")
            header = dict(pairs)
            require(
                len(pairs) == len(header)
                and header.get("ledger_version") == "2"
                and header["reason"] == "reset"
                and {"queued", "open", "dropped", "seen", "sent"} <= header.keys(),
                "unrecognized journal total",
            )
            end = scalar("seen", header["seen"])
            require(
                end == scalar("sent", header["sent"])
                and header["queued"] == header["dropped"] == header["open"] == "0",
                "unclosed journal",
            )
            if current is None:
                require(end == 0, "unowned nonempty reset")
                continue
            require(end == counts[current], "wrong journal length")
            closed[current] = end
            current = None
            last = 0
            continue
        if " CHAOS_LEDGER:" not in line:
            continue
        m = re.fullmatch(r"[^ ]+ CHAOS_LEDGER: start=(\d+) count=(\d+) dropped=0 rows=(.+)", line)
        require(m, "invalid or lossy journal")
        rows = [r.split(",") for r in m[3].removesuffix("|").split("|")]
        require(len(rows) == int(m[2]) and all(len(r) == 9 for r in rows), "journal page length")
        epochs = {scalar("epoch", r[2]) for r in rows}
        require(len(epochs) == 1, "mixed journal")
        epoch = epochs.pop()
        require(epoch in data and epoch not in closed and current in (None, epoch), "foreign journal")
        current = epoch
        require(counts[epoch] == int(m[1]), "journal discontinuity")
        counts[epoch] += len(rows)
        for row in rows:
            require(len(row[0]) == 1 and row[0] in "VQNDWBPRTLAXC", "unknown journal record")
            require(re.fullmatch("[0-9a-fA-F]{1,16}", row[5]), "invalid resource")
            age, f, actor, zone, seats, bound = (scalar("number", row[i]) for i in (1, 3, 4, 6, 7, 8))
            require(last <= age < 0xFFFFFFFF, "journal clock")
            last = age
            if row[0] != "T":
                continue
            require(
                f in (0, 1) and 0 < zone < 0xFFFFFFFF and 1 <= seats <= 6 and bound <= 1, "carrier receipt"
            )
            groups[epoch].append(dict(at=age, f=f, actor=actor, zone=zone, seats=seats, bound=bound))
    require(current is None and list(closed) == list(data), "missing or disordered journal ending")
    answer: dict[str, Record] = {}
    for epoch, entries in groups.items():
        issued = data[epoch]["totals"]["transport"]
        per_family = {}
        actors = Counter(r["actor"] for r in entries)
        zones = Counter(r["zone"] for r in entries)
        for f, name in enumerate(FACTIONS):
            rows = [r for r in entries if r["f"] == f]
            potential, hulls, troops = issued.get(name, {}).get("cargo", [0, 0, 0])
            expected = [len(rows), sum(r["seats"] for r in rows)]
            distinct = all(zones[r["zone"]] == 1 for r in rows)
            missing = sum(not 0 < r["actor"] < 0xFFFFFFFF for r in rows)
            repeated = sum(actors[r["actor"]] > 1 for r in rows)
            bound_count = sum(r["bound"] for r in rows)
            amount = expected == [hulls, troops]
            per_family[name] = dict(
                gateHulls=potential,
                issuedHulls=hulls,
                issuedSeats=troops,
                receipts=expected,
                bound=bound_count,
                distinctZones=distinct,
                missingActors=missing,
                repeatedActorRows=repeated,
                gapHulls=hulls - expected[0],
                gapSeats=troops - expected[1],
                amountsMatch=amount,
                balanced=amount and distinct and not missing and not repeated and bound_count == len(rows),
            )
        answer[str(epoch)] = dict(journalRows=counts[epoch], transports=per_family, events=entries)
    return answer


def retained_limits(p: Record, previous: int | None) -> Record:
    """Bound the common unseen term from previously known, still detached identities.

    Retain lifetime and family limits. Do not subtract liabilities in live play.
    Visible alias slots can cover at most that many prior known obligations.
    At most pending+known-previous of the unseen total can be from newer
    or pending obligations. Boundary reservations may have changed.
    """
    pending, known, visible, unseen = p["alias"]
    require(max(0, pending + known - visible) <= unseen <= pending + known, "alias accounting")
    need = p["need"]
    margin = p["margin"]
    gap = max(0, need - min(margin[:3]))
    other = min(margin[3:]) < need
    if previous is None:
        return dict(prior=None, bounds=None, gap=gap, other=other, assessment="no prior observation")
    require(0 <= previous <= known, "prior identities decreased")
    low, high = max(0, previous - visible, unseen - (pending + known - previous)), min(previous, unseen)
    require(low <= high, "incoherent retained exposure")
    if other:
        result = "other limit"
    elif gap == 0:
        raise ValueError("expected a measured denial")
    elif low >= gap:
        result = "sufficient contribution"
    elif high < gap:
        result = "insufficient contribution"
    else:
        result = "undetermined allocation"
    return dict(prior=previous, bounds=[low, high], gap=gap, other=other, assessment=result)


def retained_exposure(lines: list[str], observations: dict[int, Record]) -> dict[str, Record]:
    """Project only the supplied .74 boundary evidence onto actual denial examples."""
    init = [s for s in lines if " CHAOS_INIT:" in s]
    require(
        len(init) == 1 and " version=0.5.74 build=25480438 sdk=20 " in init[0], "unsupported boundary policy"
    )
    require(
        not any(" CHAOS_HOST_MIGRATION:" in s or " CHAOS_COOP_MISSION_LATCH:" in s for s in lines),
        "ownership evidence changed",
    )
    boundaries: dict[int, Record] = {}
    remaining = iter(observations)
    expected = next(remaining, None)
    started = False
    last_epoch = 0
    completed = 0
    last_known = [0, 0, 0]
    init_line = lines.index(init[0])
    for i, line in enumerate(lines):
        # A boundary must follow its own pressure end and precede the next
        # observation. Ship and loading epochs can also emit boundaries.
        if "CHAOS_PRESSURE" in line:
            require(i > init_line, "observation before initialization")
            tag, record = decode(line)
            require(
                record["epoch"] == expected and record["epoch"] > max(last_epoch, completed),
                "observation crosses a closing boundary",
            )
            started = True
            if tag == END:
                started = False
                completed = record["epoch"]
                expected = next(remaining, None)
            continue
        if " CHAOS_OWNED_ALIAS_BOUNDARY:" not in line:
            continue
        m = re.fullmatch(
            r"\S+ CHAOS_OWNED_ALIAS_BOUNDARY: pending=([0-9,]+) known=([0-9,]+) "
            r"carry=capacity_only current_planning=reset no_cancellation_claim=1 "
            r"closing_epoch=(\d+) detached=1 process_stale_births=(\d+) "
            r"process_stale_health=(\d+) process_stale_kills=(\d+)",
            line,
        )
        require(m, "unrecognized alias boundary")
        epoch = scalar("epoch", m[3])
        require(
            i > init_line
            and not started
            and completed <= epoch
            and last_epoch < epoch < 0xFFFFFFFF
            and (expected is None or epoch < expected),
            "out-of-order alias boundary",
        )
        counts = [[scalar("obligation", x) for x in group.split(",")] for group in (m[1], m[2])]
        require(all(len(row) == 3 for row in counts) and sum(map(sum, counts)) <= 560, "boundary terms")
        require(
            all(a <= b for a, b in zip(last_known, counts[1], strict=True)),
            "unexplained loss of detached obligations",
        )
        last_known = counts[1]
        last_epoch = epoch
        boundaries[epoch] = dict(
            line=i + 1, pending=counts[0], known=counts[1], stale=[scalar("seen", v) for v in m.groups()[3:]]
        )
    require(expected is None and not started, "incomplete observation timeline")
    answer: dict[str, Record] = {}
    prior = None
    for epoch, result in observations.items():
        boundary = boundaries.get(epoch)
        held = sum(prior["known"]) if prior is not None else None
        summaries = []
        for group in result["batches"]:
            for p in group["examples"]:
                summaries.append(
                    dict(
                        batch=p["batch"],
                        lane=p["lane"],
                        family=FACTIONS[p["f"]],
                        index=p["i"],
                        at=p["age"],
                        noCargo=not any(p["freight"]),
                        need=p["need"],
                        **retained_limits(p, held),
                    )
                )
        answer[str(epoch)] = dict(closing=boundary, priorKnown=held, examples=summaries)
        prior = boundary
    return answer


def main() -> None:
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--epochs", required=True, type=int, nargs="+")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    p = args.source.absolute()
    require(
        p.resolve(strict=True) == p
        and p.is_file()
        and 0 < p.stat().st_size < 72 << 20
        and sha(p) == args.sha256,
        "verified closed copy required",
    )
    data = p.read_text(encoding="utf-8-sig").splitlines()
    result = assess(data)
    require(list(result) == args.epochs and sha(p) == args.sha256, "coverage or log change")
    save_once(
        args.out,
        dict(
            epochs={str(k): v for k, v in result.items()},
            sha256=args.sha256,
            receipts=journal(data, result),
            retained=retained_exposure(data, result),
            decision="HOLD",
            scope="Physical gates only. Minimum constraints may tie. Demand and issuance differ. "
            "Sensitivity holds family and lifetime fixed. Missing batches, migrations and lost output require review.",
        ),
    )


if __name__ == "__main__":
    main()
