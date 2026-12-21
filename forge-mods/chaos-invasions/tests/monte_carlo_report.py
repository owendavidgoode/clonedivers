"""Validate the scale fixture output and join it to SDK 20 D12 journals."""

from __future__ import annotations

import argparse
import hashlib
import json
import logging
import math
import re
import statistics
from collections import Counter, defaultdict, deque
from collections.abc import Iterable
from itertools import pairwise, product
from pathlib import Path
from typing import Any

FACTIONS = ("Bots", "Squids", "Bugs")
PROFILES = ("sparse_desert_mesa", "dense_jungle", "urban", "volcanic")
KINDS = ("upstream", "reserve", "hull", "unknown", "denied", "admitted")
AUDIT_FIELDS = ("seed", "split", "local_sum", "live_sum", "arrived", "peak_walk", "peak_commit", "cap",
                "peak_em", "local2", "over70", "deficit", "relief", "crossings", "demands",
                "hull_attempts", "hull_blocks", "hulls")
type Record = dict[str, str]
type Json = dict[str, Any]
type Tags = dict[str, list[Record]]
type Group = tuple[str, str, int, int]


def require(ok: object, message: str) -> None:
    if not ok:
        raise ValueError(message)


def ratio(n: int | float, d: int | float) -> float | None:
    return round(n / d, 8) if d else None


def stats(values: Iterable[float]) -> Json:
    xs = sorted(values)
    if not xs:
        return {"n": 0}

    def percentile(p: float) -> float:
        i = p * (len(xs) - 1)
        return round(xs[int(i)] + (xs[math.ceil(i)] - xs[int(i)]) * (i - int(i)), 5)

    return dict(n=len(xs), min=xs[0], p10=percentile(.1), p50=percentile(.5),
                p90=percentile(.9), max=xs[-1], mean=round(statistics.fmean(xs), 5))


def vector(field: str) -> list[int]:
    return [int(x) for x in field.split(",")]


def factions(numbers: Iterable[Any]) -> Json:
    return dict(zip(FACTIONS, numbers, strict=True))


def second(stamp: str) -> float:
    return 3600 * int(stamp[:2]) + 60 * int(stamp[3:5]) + float(stamp[6:])


def intervals(seconds: list[float]) -> Json:
    spans = [round(b - a, 3) for a, b in pairwise(seconds)]
    return {**stats(spans), "values": spans}


def pressure(tags: Tags) -> Json:
    # field_pressure.h has different denominators for candidate and transport calls.
    lanes: dict[tuple[int, int], Counter] = defaultdict(Counter)
    masks: Counter = Counter()
    windows = []
    for r in tags["PRESSURE"]:
        b, lane, f = (int(r[k]) for k in ("batch", "lane", "f"))
        bit = 1 << (3 * lane + f)
        require(not masks[b] & bit and r["lost"] == r["overflow"] == "0", f"Pressure loss in {b}")
        masks[b] |= bit
        kinds = dict(zip(KINDS, vector(r["kind"]), strict=True))
        require(sum(kinds.values()) == int(r["calls"]), f"Bad pressure counts in {b}")
        cargo = dict(zip(("admitted_hulls", "issued_hulls", "issued_troops"),
                         vector(r["cargo"]), strict=True))
        lanes[lane, f].update(kinds | cargo | {"calls": int(r["calls"])})
        if lane == 1:
            windows.append(dict(batch=b, faction=FACTIONS[f], start_s=float(r["start"]),
                                end_s=float(r["end"]), calls=int(r["calls"]), **kinds, **cargo))
    seals = {int(r["batch"]): int(r["mask"]) for r in tags["PRESSURE_SEAL"]}
    require(dict(masks) == seals and len(seals) == len(tags["PRESSURE_SEAL"]), "Unsealed pressure data")

    def summarize(c: Counter) -> Json:
        return {**c, "hull_block_rate": ratio(c["hull"], c["calls"]),
                "admission_rate": ratio(c["admitted"], c["calls"])}

    def lane_stats(i: int) -> Json:
        total = Counter()
        by_faction = {}
        for f, name in enumerate(FACTIONS):
            if (i, f) in lanes:
                total.update(lanes[i, f])
                by_faction[name] = summarize(lanes[i, f])
        return {"total": summarize(total), "by_faction": by_faction}

    return dict(records=len(tags["PRESSURE"]), sealed_batches=len(seals),
                mission_end=bool(tags.get("PRESSURE_END")), choice_lane_0=lane_stats(0),
                transport_lane_1=lane_stats(1), transport_windows=windows,
                busiest_hull_block_window=max(windows, key=lambda x: x["hull"]),
                basis="Sealed windows only. Calls include repeated probes. Hull and upstream exclusions "
                      "precede the measured capacity decision. Only denied counts measured refusals.")


def combat(rows: list[Record], native: int) -> Json:
    offered = [x for x in rows if int(x["offer"]) > 0]
    made = [x for x in offered if int(x["accepted"])]
    small = [x for x in offered if int(x["offer"]) < 8]
    share = []
    series = []
    for x in rows:
        a = vector(x["hostile"])
        d = vector(x["deferred"])
        f, accepted = int(x["faction"]), int(x["accepted"])
        require(0 <= accepted <= int(x["offer"]) and (f != -1) == (accepted > 0), "Invalid floor row")
        if native != 2 and sum(a):
            share.append(a[2] / sum(a))
        series.append([x["_utc"], *a, int(x["unlocated"]), *d, int(x["offer"]),
                       int(x["tried"]), f, accepted])
    foreign = [x for x in made if int(x["faction"]) != native]
    dominant = []
    for x in foreign:
        a, d, f = vector(x["hostile"]), vector(x["deferred"]), int(x["faction"])
        if 20 * a[f] > 11 * sum(a) and a[f] >= 33:
            others = sum(a) - a[f]
            ceiling = max(11 * others // 9, min(52, max(33, 2 * others)))
            dominant.append(dict(utc=x["_utc"], line=int(x["_line"]), hostile=a, deferred=d,
                                 offer=int(x["offer"]), faction=FACTIONS[f], accepted=int(x["accepted"]),
                                 new_local_room_only=max(0, ceiling - a[f] - d[f])))
    return dict(records=len(rows), zero_offer_heartbeats=len(rows) - len(offered),
                offers=len(offered), accepts=len(made), refusals=len(offered) - len(made),
                positive_without_lane=sum(x["tried"] == "0" for x in offered),
                offered_units=sum(int(x["offer"]) for x in offered),
                accepted_units=sum(int(x["accepted"]) for x in made),
                by_faction=factions(dict(accepts=sum(int(x["faction"]) == f for x in made),
                                          units=sum(int(x["accepted"]) for x in made if int(x["faction"]) == f))
                                     for f in range(3)),
                offers_by_size=Counter(x["offer"] for x in offered),
                sub_batch=dict(offers=len(small), accepts=sum(int(x["accepted"]) > 0 for x in small),
                               refusals=sum(x["accepted"] == "0" for x in small),
                               tried_none=sum(x["tried"] == "0" for x in small),
                               tried_all=sum(x["tried"] == "7" for x in small)),
                foreign_bug_share=stats(share), dominant_foreign_accepts=dominant,
                series_columns=["utc", *FACTIONS, "unlocated", "due_bots", "due_squids", "due_bugs",
                                "offer", "tried_mask", "faction", "accepted"], series=series,
                basis="Accepted offers log immediately. Other rows are throttled to five seconds. "
                      "Counts are logged observations. The replay holds each old census fixed and "
                      "applies only the new local guard, without predicting future deliveries.")


def journal(tags: Tags) -> tuple[Json, list[list[str]], float]:
    rows = []
    for chunk in tags["LEDGER"]:
        require(int(chunk["start"]) == len(rows) and chunk["dropped"] == "0", "Journal sequence gap")
        batch = [x.split(",") for x in chunk["rows"].rstrip("|").split("|")]
        require(len(batch) == int(chunk["count"]) and all(len(x) == 9 for x in batch), "Bad journal row")
        rows.extend(batch)
    last = tags["LEDGER_TOTAL"][-1]

    def births(block: list[list[str]]) -> list[int]:
        counts = Counter(int(x[3]) for x in block if x[0] == "B")
        return [counts[f] for f in range(3)]

    require(births(rows[:int(last["seen"])]) == vector(last["births"]), "Journal disagrees with last total")
    total = births(rows)
    evidence = dict(rows=len(rows), dropped=0, rows_by_kind=Counter(x[0] for x in rows),
                    births=factions(total), total_births=sum(total), bug_birth_share=ratio(total[2], sum(total)),
                    last_summary=dict(utc=last["_utc"], reason=last["reason"], seen=int(last["seen"]),
                                      births=factions(vector(last["births"])),
                                      null_returns=factions(vector(last["null_returns"])),
                                      **{k: int(last[k]) for k in ("alias", "near", "unlocated", "unrelated_or_late")}),
                    basis="All journal B events, including unrelated or late births. The last periodic summary "
                          "may precede the final event. Dispatch, booking and confirmed attribution are distinct.")
    return evidence, [x for x in rows if x[0] == "T"], max(int(x[1]) for x in rows) / 1000


def transports(tags: Tags, flights: list[list[str]]) -> Json:
    # T stores mission milliseconds, hull identity and actual manifest size.
    # A debt row instead reports aggregate capacity after the booking.
    cargo = sorted(tags["D12_CARGO_DEBT"] + tags["D12_CARGO_WINDOW_EXPIRED"],
                   key=lambda x: int(x["_line"]))
    queues = [deque(), deque()]
    by_hull = []
    holds = []
    for r in cargo:
        f = int(r["faction"])
        q = queues[f]
        if "ships" in r:
            t = flights[len(by_hull)]
            require(int(t[3]) == f and r["release"] == "window_60s", "Wrong hull or window")
            window = dict(faction=FACTIONS[f], ship_id=int(t[4]), booked_s=int(t[1]) / 1000,
                          booked_utc=r["_utc"], seats=int(t[7]), expired_s=None)
            q.append(window)
            by_hull.append(window)
            counts = int(r["ships"]), int(r["troops"])
        else:
            w = q.popleft()
            require(w["seats"] == int(r["released_troops"]), "Cargo release mismatch")
            held = round(float(r["age"]) - w["booked_s"], 3)
            require(held >= 59.949, "Release before TTL, allowing 0.1 s log rounding")
            holds.append(held)
            w.update(expired_s=float(r["age"]), expired_utc=r["_utc"], held_s=held)
            counts = int(r["active_ships"]), int(r["active_troops"])
        require(counts == (len(q), sum(x["seats"] for x in q)), "Unreconciled seat count")
        require(len(q) <= 2 and sum(map(len, queues)) <= 3, "Cargo limit exceeded")
    require(len(flights) == len(by_hull), "Missing hull bookings")
    waves = []
    used = 0
    for r in tags["WAVE_DISPATCH"]:
        n = int(r["ships"])
        booked = by_hull[used:used+n]
        used += n
        f = {"droid_invasion": "Bots", "squid_ships": "Squids"}[r["event"]]
        require(len(booked) == n and all(x["faction"] == f for x in booked)
                and sum(x["seats"] for x in booked) == int(r["count"]), "Dispatch mismatch")
        waves.append(dict(utc=r["_utc"], age_s=booked[0]["booked_s"], faction=f,
                          ships=n, mounted=int(r["count"]), queued=int(r["queued"])))
    require(used == len(flights), "Unmatched launch")
    receipts = [dict(utc=r["_utc"], faction=r["faction"], result=r["result"],
                     elapsed_s=float(r["elapsed"].removesuffix("s")), unloaded=r["unloaded"],
                     ships_seen=int(r["ship_seen"])) for r in tags["WAVE_COMPLETE"]]
    decays = tags["D12_CARGO_DEBT_DECAY"]
    return {
        "CHAOS_WAVE_DISPATCH": dict(
            count=len(waves), ships=used, waves=waves,
            intervals_s=intervals([x["age_s"] for x in waves]),
            wall_intervals_s=intervals([second(x["utc"]) for x in waves]),
            intervals_by_faction_s={name: intervals([x["age_s"] for x in waves if x["faction"] == name])
                                    for name in FACTIONS[:2]},
            receipts=receipts, receipt_results=Counter(r["result"] for r in receipts),
            complete_elapsed_s=stats(r["elapsed_s"] for r in receipts if r["result"] == "complete"),
            basis="All logged wave launches were transports. A missing receipt is unresolved. "
                  "The timeout is a tracking deadline and does not establish passenger loss."),
        "CHAOS_D12_CARGO": dict(
            bookings=used, seats_booked=sum(x["seats"] for x in by_hull), window_expirations=len(holds),
            outstanding_hulls=sum(map(len, queues)), outstanding_seats=sum(x["seats"] for q in queues for x in q),
            held_seconds=stats(holds), ratio_decays=len(decays),
            ratio_ttl_s=Counter(x["ratio_ttl_s"] for x in tags["D12_CARGO_DEBT"]),
            retained_on_decay=stats(int(x["capacity_debt_retained"]) for x in decays),
            windows=by_hull,
            basis="Match journal T records to debt in booking order, then FIFO by faction to expirations. "
                  "Expiry age rounds to 0.1 s. Outstanding means no logged expiry at the cutoff.")
    }


def telemetry(path: Path, planet: str) -> Json:
    raw = path.read_bytes()
    require(not raw.startswith((b'\xff\xfe', b'\xfe\xff')) and
            all(b >= 32 or b in (9, 10, 13) for b in raw) and 127 not in raw,
            f"UTF-16 or control bytes in {path}")
    lines = raw.decode("utf-8-sig", errors="strict").splitlines()
    tags: Tags = defaultdict(list)
    all_rows = []
    for i, line in enumerate(lines, 1):
        require(re.match(r"^\d\d:\d\d:\d\d\.\d\d\d ", line), f"Bad timestamp in {path} line {i}")
        record = dict(re.findall(r'(\w+)=("[^"]*"|\S+)', line[13:]))
        record.update(_utc=line[:12], _line=str(i))
        tag = line[13:].split(":", 1)[0].removeprefix("CHAOS_")
        tags[tag].append(record)
        all_rows.append(record)

    landing, gate = tags["LANDING"][0], tags["DIFF_GATE"][0]
    require(gate["live_diff"] == "12" and landing["host"] == "1", "Not a host D12 session")
    native = int(landing["native_faction"])
    periodic = tags["THEATER_TELEMETRY"]
    live = tags["LEDGER_LIVE"]
    observations = [vector(x["known_live"]) for x in live]
    nulls = tags["D12_NULL_PLAN"]
    ledger, flights, last_event = journal(tags)
    last = tags.get("MISSION_RESET", all_rows)[-1]["_utc"]
    age = float(tags["PRESSURE_END"][-1]["age"]) if tags.get("PRESSURE_END") else last_event
    by_minute: dict[int, list[list[int]]] = defaultdict(list)
    for x, observed in zip(live, observations, strict=True):
        by_minute[int(float(x["age"]) // 60)].append(observed)

    def sensors(rows: list[Record]) -> Json:
        return {k: stats(int(x[k]) for x in rows if k in x) for k in ("walking_ai", "em_free")}

    sha256 = hashlib.sha256(raw).hexdigest()
    derived_players = max((int(x["living_players"]) for x in all_rows if "living_players" in x), default=1)
    return dict(
        session_id=path.parents[1].name, planet=planet, native_faction=FACTIONS[native],
        version=tags["INIT"][0]["version"], live_diff=int(gate["live_diff"]),
        director_tech=int(tags["MISSION_CONTEXT"][0]["difficulty"]), players=derived_players,
        path=str(path), bytes=len(raw), sha256=sha256,
        encoding="UTF-8", unexpected_controls=0, lines=len(lines),
        first_utc=lines[0][:12], last_utc=lines[-1][:12], landing_utc=landing["_utc"],
        log_span_s=round(second(lines[-1][:12]) - second(lines[0][:12]), 3),
        landing_to_reset_or_eof_wall_s=round(second(last) - second(landing["_utc"]), 3),
        duration_s=age, ended=bool(tags.get("MISSION_RESET")),
        duration_basis="PRESSURE_END mission age" if tags.get("PRESSURE_END")
                        else "Last journal timestamp. Log ends mid-mission.",
        ground_grace=[dict(age_s=float(x["age"]), until_s=float(x["until"])) for x in tags["D12_GROUND_GRACE"]],
        **sensors(periodic), sensor_basis="Periodic CHAOS_THEATER_TELEMETRY, roughly every five active seconds",
        sensors_all_logged_rows=sensors(all_rows), sensors_floor_only=sensors(tags["COMBAT_FLOOR"]),
        journal=ledger, births=ledger["births"],
        known_live=dict(
            samples=len(live), distribution=factions(stats(v) for v in zip(*observations, strict=True)),
            series_columns=["utc", "age_s", *FACTIONS],
            series=[[x["_utc"], float(x["age"]), *a] for x, a in zip(live, observations, strict=True)],
            by_minute=[dict(start_s=i * 60, samples=len(group),
                            mean=factions(round(statistics.fmean(v), 3) for v in zip(*group, strict=True)))
                       for i, group in by_minute.items()],
            basis="Health-qualified map census from CHAOS_LEDGER_LIVE. Missing time is not interpolated."),
        CHAOS_COMBAT_FLOOR=combat(tags["COMBAT_FLOOR"], native),
        CHAOS_PRESSURE=pressure(tags),
        CHAOS_D12_NULL_PLAN=dict(count=len(nulls), by_faction=Counter(FACTIONS[int(x["faction"])] for x in nulls),
                                 max_aged=max(int(x["aged"]) for x in nulls),
                                 max_pending=max(int(x["pending"]) for x in nulls),
                                 capacity_retained=sum(x["capacity_retained"] == "1" for x in nulls),
                                 basis="Aged and pending are levels. Counts are log events."),
        outpost_dispatches=len(tags.get("OUTPOST_DISPATCH", [])),
        **transports(tags, flights))


type Key = tuple[str, str, int, int, int, int]
type Cells = dict[Key, Json]


def read_model(path: Path, seed_offset: int = 0) -> tuple[Json, Cells]:
    raw = json.loads(path.read_bytes())
    names = raw["columns"].split()
    require(len(names) == len(set(names)), "Duplicate episode fields")
    cells: Cells = {}
    group_indices: dict[Group, int] = {}
    for c in raw.pop("cells"):
        key = (c["biome"], c["pack"], c["native"], c["players"], c["difficulty"], c["seconds"])
        require(key not in cells, f"Duplicate cell {key}")
        gkey: Group = (c["biome"], c["pack"], c["native"], c["players"])
        gidx = group_indices.setdefault(gkey, len(group_indices))
        rows = [dict(zip(names, r, strict=True)) for r in c["episodes"]]
        start, count = (51001, 90) if c["seconds"] == 900 else (161001, 10)
        start += gidx * 1000 + seed_offset
        require([r["seed"] for r in rows] == list(range(start, start + count)), f"Wrong seeds in {key}")
        max_hulls = 3 if c["difficulty"] == 12 else 16
        max_seats = 18 if c["difficulty"] == 12 else 96
        for i, r in enumerate(rows):
            expected_split = c["players"] == 4 and (c["biome"] == "urban" or i % 2)
            require(r["split"] == expected_split, f"Unpaired squad split in {key}")
            require(0 <= r["peak_walk"] <= r["peak_commit"] <= r["cap"] <= 546 and
                    r["peak_em"] <= 750 and 0 <= r["window_peak"] <= max_hulls and
                    0 <= r["cargo_peak"] <= max_seats,
                    f"Capacity exceeded in {key} seed {r['seed']}")
            if r["hulls"] > r["lost_hulls"]:
                require(r["window_peak"] >= 1 and r["cargo_peak"] >= 1,
                        f"Missing active carrier peak in {key} seed {r['seed']}")
            require(r["demands"] == r["probe_holds"] + r["hull_attempts"] and
                    r["hull_blocks"] + r["cooldowns"] <= r["hull_attempts"], "Carrier count mismatch")
            for field, prefix in (("local_sum", "local"), ("live_sum", "live"), ("arrived", "arrivals")):
                require(r[field] == sum(r[prefix + str(f)] for f in range(3)), f"Invalid {field}")
        h = c["local_histogram"]
        floor = {10: 0, 11: 72, 12: 132}[c["difficulty"]]
        require(len(h) == 547 and min(h) >= 0 and sum(h) == count * (c["seconds"] - 59)
                and sum(i * n for i, n in enumerate(h)) == sum(r["local_sum"] for r in rows)
                and sum(h[:floor]) == sum(r["below"] for r in rows)
                and sum((floor - i) * n for i, n in enumerate(h[:floor])) == sum(r["deficit"] for r in rows),
                f"Histogram mismatch in {key}")
        c["episodes"] = rows
        cells[key] = c
    unique_seed_roots = len({r["seed"] for c in cells.values() for r in c["episodes"]})
    require(len(cells) == 192 and len(group_indices) == 48 and unique_seed_roots == 4800 and
            raw["cap_violations"] == 0 and raw["total_runs"] == 13440 and
            raw["monotonic_cells_passed"] == raw["monotonic_cells_total"] == 48,
            "Missing C checks or incomplete simulation")
    raw["sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
    return raw, cells


def histogram_percentiles(h: list[int]) -> Json:
    def at(rank: int) -> int:
        for i, count in enumerate(h):
            if rank < count:
                return i
            rank -= count
        raise ValueError("Rank outside histogram")

    def p(percent: int) -> float:
        i, frac = divmod((sum(h) - 1) * percent, 100)
        return at(i) if not frac else at(i) + frac * (at(i + 1) - at(i)) / 100

    return {"p10": p(10), "p50": p(50), "p90": p(90), "max": p(100)}


def summarize(cells: list[Json]) -> Json:
    rows = [r for c in cells for r in c["episodes"]]
    n = len(rows)
    seconds = sum(c["seconds"] * len(c["episodes"]) for c in cells)
    front = seconds - 59 * n
    h = [sum(col) for col in zip(*(c["local_histogram"] for c in cells), strict=True)]
    sums: Counter = Counter()
    for r in rows:
        sums.update(r)

    def peak(k: str) -> int:
        return max(r[k] for r in rows)

    def sum_native(prefix: str) -> int:
        return sum(r[f"{prefix}{c['native']}"] for c in cells for r in c["episodes"])

    attempts = sums["hull_attempts"]
    eligible = sum(len(c["episodes"]) * (c["seconds"] - 59)
                   for c in cells if c["difficulty"] == 12 and c["players"] == 1)
    foreign_ticks = sum(len(c["episodes"]) * (c["seconds"] - 59) for c in cells if c["native"] != 2)
    non_native_bugs = sum(r["local2"] for c in cells if c["native"] != 2 for r in c["episodes"])
    foreign_front = sum(r["local_sum"] for c in cells if c["native"] != 2 for r in c["episodes"])
    return dict(
        runs=n, actor_sample_seconds=seconds, local_sample_seconds=front,
        mean_local_260=ratio(sums["local_sum"], front), mean_total_live=ratio(sums["live_sum"], seconds),
        mean_arrivals=ratio(sums["arrived"], n), arrivals_per_minute=ratio(60 * sums["arrived"], seconds),
        active_local_260=histogram_percentiles(h),
        mean_local_by_faction=factions(ratio(sums[f"local{f}"], front) for f in range(3)),
        mean_live_by_faction=factions(ratio(sums[f"live{f}"], seconds) for f in range(3)),
        mean_arrivals_by_faction=factions(ratio(sums[f"arrivals{f}"], n) for f in range(3)),
        local_faction_shares=factions(ratio(sums[f"local{f}"], sums["local_sum"]) for f in range(3)),
        foreign_faction_share=ratio(sums["local_sum"] - sum_native("local"), sums["local_sum"]),
        foreign_arrival_share=ratio(sums["arrived"] - sum_native("arrivals"), sums["arrived"]),
        foreign_bug_share=ratio(non_native_bugs, foreign_front),
        foreign_bugs_over_70_rate=ratio(sums["over70"], foreign_ticks),
        max_episode_foreign_bug_share=max((round(r["local2"] / r["local_sum"], 8)
                                           for c in cells if c["native"] != 2 for r in c["episodes"]), default=None),
        longest_faction_drought_s=factions(peak(f"gap{f}") for f in range(3)),
        over90=factions(sums[f"over90_{f}"] for f in range(3)),
        over120=factions(sums[f"over120_{f}"] for f in range(3)),
        combat_floor_deficit=ratio(sums["deficit"], front),
        below_floor_rate=ratio(sums["below"], front),
        oscillation_rate=ratio(sums["crossings"], front - n),
        mean_absolute_step=ratio(sums["swing"], front - n),
        combat_floor=dict(offers=sums["offers"], refusals=sums["refusals"],
                          small_offers=sums["small_offers"], sub_batch_waits=sums["small_holds"],
                          surplus_timer_holds=sums["surplus"], accepted_units=sums["relief"],
                          accepted_foreign_bugs=sums["relief_bugs"], dominant_bug_additions=sums["dominant_adds"],
                          dominant_bug_floor_additions=sums["relief_dominant"],
                          dominant_bug_floor_units=sums["relief_dominant_units"],
                          sparse_exception_uses=sums["scarce"], concentration_violations=sums["post_guard"]),
        carrier_seat_block_rate=ratio(sums["hull_blocks"], attempts),
        carrier=dict(demand=sums["demands"], full_at_demand=sums["full_demands"],
                     full_at_demand_rate=ratio(sums["full_demands"], sums["demands"]),
                     skipped_probes=sums["probe_holds"], probes=attempts,
                     blocked=sums["hull_blocks"], cooldown=sums["cooldowns"], staggered=sums["spaced"],
                     hulls=sums["hulls"], launches=sums["dispatches"], lost_hulls=sums["lost_hulls"],
                     max_same_faction_gap_s=peak("max_hull_gap"),
                     mean_longest_gap_s=ratio(sums["max_hull_gap"], n),
                     solo_both_slots_held_rate={FACTIONS[f]: ratio(sums[f"busy{f}"], eligible) for f in range(2)},
                     solo_global_full_rate=ratio(sums["global_busy"], eligible)),
        peak_walk=peak("peak_walk"), peak_commit=peak("peak_commit"), cap=peak("cap"),
        peak_em_commit=peak("peak_em"), minimum_em_free=3150 - peak("peak_em"),
        peak_active_cargo_hulls=peak("window_peak"), peak_booked_seats=peak("cargo_peak"),
        peak_native_patrol=peak("peak_patrol"),
        observed_inputs=dict(terrain_rejection=ratio(sums["rejected"], sums["terrain"]),
                             outpost_availability=ratio(sums["available"], sums["facilities"]),
                             occlusion=ratio(sums["obscured"], sums["los"])))


def compare(a: Json, b: Json) -> Json:
    # Recalculate strict ordering from paired episode values independently of C and rounded means.
    deltas = {}
    for field, name, divisor in (("local_sum", "local_260", 841), ("live_sum", "total_live", 900),
                                 ("arrived", "arrivals", 1)):
        ds = [y[field] - x[field] for x, y in zip(a["episodes"], b["episodes"], strict=True)]
        require(sum(ds) > 0, f"Non-increasing {name} in {a['biome']} D{a['difficulty']}")
        mean = statistics.fmean(ds) / divisor
        se = statistics.stdev(ds) / (divisor * math.sqrt(len(ds)))
        deltas[name] = dict(mean_delta=round(mean, 6), paired_standard_error=round(se, 6),
                            seeds_increasing=sum(x > 0 for x in ds))
    return deltas


def scenario(group: Group) -> Json:
    biome, pack, native, players = group
    return dict(biome=biome, pack=pack, native_faction=FACTIONS[native], native=native,
                players=players, squad_config="solo" if players == 1 else "coop_4p")


def evidence(c: Json) -> Json:
    return dict(episodes=[[r[k] for k in AUDIT_FIELDS] for r in c["episodes"]],
                local_histogram={i: n for i, n in enumerate(c["local_histogram"]) if n})


def simulation(cells: Cells) -> Json:
    records = []
    groups = []
    for group in product(PROFILES, ("clones", "empire"), range(3), (1, 4)):
        tiers = [cells[*group, d, 900] for d in range(10, 13)]
        stress = cells[*group, 12, 2400]
        for c in tiers:
            d = c["difficulty"]
            row = dict(**scenario(group), difficulty=d, duration_s=900,
                       split_runs=sum(x["split"] for x in c["episodes"]), **summarize([c]), **evidence(c))
            if d == 12:
                row["endurance"] = dict(duration_s=2400, split_runs=sum(x["split"] for x in stress["episodes"]),
                                          **summarize([stress]), **evidence(stress))
                for k in ("mean_local_260", "mean_total_live", "arrivals_per_minute"):
                    require(row["endurance"][k] > records[-1][k], f"Stress scaling failed in {group}")
            records.append(row)
        groups.append(dict(**scenario(group), d10_to_d11=compare(tiers[0], tiers[1]),
                           d11_to_d12=compare(tiers[1], tiers[2]), stress_above_d11=True))
    return dict(cells=records, episode_columns=AUDIT_FIELDS, monotonic_groups=groups,
                aggregate_by_difficulty={f"D{d}": summarize([c for c in cells.values()
                                         if c["difficulty"] == d and c["seconds"] == 900]) for d in (10, 11, 12)},
                aggregate_by_biome_and_faction={
                    b: {name: {f"D{d}": summarize([cells[b, pack, f, p, d, 900]
                               for pack in ("clones", "empire") for p in (1, 4)]) for d in (10, 11, 12)}
                        for f, name in enumerate(FACTIONS)} for b in PROFILES},
                endurance_d12=summarize([c for c in cells.values() if c["seconds"] == 2400]))


def comparison(before: Cells, after: Cells) -> Json:
    def compact(group: list[Json]) -> Json:
        s = summarize(group)
        floor, seats = s["combat_floor"], s["carrier"]
        return dict(mean_local_260=s["mean_local_260"], mean_live=s["mean_total_live"],
                    mean_arrivals=s["mean_arrivals"], mean_shortfall=s["combat_floor_deficit"],
                    crossings_per_minute=round(60 * s["oscillation_rate"], 5),
                    absolute_step=s["mean_absolute_step"], small_offers=floor["small_offers"],
                    floor_refusals=floor["refusals"], foreign_bug_share=s["foreign_bug_share"],
                    worst_episode_foreign_bug_share=s["max_episode_foreign_bug_share"],
                    foreign_bugs_over_70_rate=s["foreign_bugs_over_70_rate"],
                    dominant_bug_additions=floor["dominant_bug_additions"],
                    dominant_bug_floor_additions=floor["dominant_bug_floor_additions"],
                    over90=s["over90"], over120=s["over120"],
                    hull_blocks=seats["blocked"], carrier_seat_block_rate=s["carrier_seat_block_rate"],
                    full_at_demand_rate=seats["full_at_demand_rate"], skipped_probes=seats["skipped_probes"],
                    hulls=seats["hulls"], mean_longest_gap_s=seats["mean_longest_gap_s"])

    result = {}
    for name, difficulty, native, biome, pack, players in (
        ("D11", 11, None, None, None, None), ("D12", 12, None, None, None, None),
        ("D12_solo", 12, None, None, None, 1), ("D12_coop", 12, None, None, None, 4),
        ("D12_solo_Empire_Bugs", 12, 2, None, "empire", 1),
        ("D12_solo_Clones_volcanic_Bots", 12, 0, "volcanic", "clones", 1),
        ("D12_solo_volcanic_Bots", 12, 0, "volcanic", None, 1),
        ("D12_solo_sparse_Bots", 12, 0, "sparse_desert_mesa", None, 1),
        ("D12_solo_sparse_Squids", 12, 1, "sparse_desert_mesa", None, 1),
    ):
        filters = (biome, pack, native, players, difficulty, 900)
        keys = [key for key in after if all(want in (None, got) for want, got in zip(filters, key, strict=True))]
        result[name] = {"pairs": 90 * len(keys), "before": compact([before[k] for k in keys]),
                        "after": compact([after[k] for k in keys])}
    return result


def passing_lines(data: bytes, label: str) -> list[str]:
    lines = data.decode("utf-16" if data.startswith(b"\xff\xfe") else "utf-8-sig").splitlines()
    require(lines and not any(line.startswith("FAIL") for line in lines), f"Empty or failed {label}")
    passed = [line for line in lines if "PASS" in line or "0 failed" in line]
    require(passed, f"No passing evidence for {label}")
    return passed


def build_receipts(paths: list[Path], version: str) -> Json:
    lanes = ("tests population-controls scale-controls combat-floor endurance rocket-tests population_queue-tests "
             "population_trace-tests population_factory-tests voteless-tests carbon51-tests p0_guards52-tests "
             "diegetic_spawns53-tests field_pressure-tests catchup-tests alias-tests telemetry-tests "
             "attribution-tests diagnostic-tests alias_registration-tests alias_publication-tests "
             "kill_credit_guard-tests map_capacity_guard-tests air_notifications-tests unissued-tests "
             "portal-tests respawn-air-tests factory-mode-tests menu-tests").split()
    receipts = []
    payloads = []
    for root in paths:
        status = int((root / "exit.txt").read_text(encoding="ascii"))
        require(status == 0, f"Build failed in {root}")
        report = root.with_suffix(".out").read_bytes().decode("utf-8", errors="replace")
        stamp = dict(re.findall(r"^(Sha256|ContentHash|Bytes)=(\S+)", report, re.MULTILINE))
        payload = (root / f"chaos-invasions-{version}.zip").read_bytes()
        require(hashlib.sha256(payload).hexdigest() == stamp["Sha256"] and len(payload) == int(stamp["Bytes"]),
                "Archive does not match build receipt")
        payloads.append(payload)
        lane_outputs = {}
        for name in [*lanes, "verify"]:
            data = (root / f"{name}.log").read_bytes()
            lane_outputs[name] = {"exit_code": 0, "summary": passing_lines(data, name)[-1],
                                  "sha256": hashlib.sha256(data).hexdigest()}
        receipts.append(dict(exit_code=status, sha256=stamp["Sha256"], ContentHash=stamp["ContentHash"],
                             bytes=len(payload), lanes=lane_outputs))
    require(payloads[0] == payloads[1] and receipts[0]["ContentHash"] == receipts[1]["ContentHash"],
            "Builds differ")
    return dict(builds=receipts, byte_identical=True, unit_and_regression_lanes_per_build=len(lanes),
                unit_and_regression_lanes_passed_per_build=len(lanes), archive=f"dist/chaos-invasions-{version}.zip",
                additional_gates=["Lua archive preparation", "Zig -Wall -Werror DLL", "HellForge build-mod",
                                  "delivery.py verify", "HellForge mod-hash"],
                sha256=receipts[0]["sha256"], ContentHash=receipts[0]["ContentHash"])


def make_report(args: argparse.Namespace) -> Json:
    raw, cells = read_model(args.simulation)
    require(raw["version"] == "0.5.103", "Unexpected mod version")
    empire = telemetry(args.empire, "Overgoe Prime")
    clones = telemetry(args.clones, "Fury-I")
    require(empire["native_faction"] == "Bugs" and clones["native_faction"] == "Bots", "Swapped logs")
    require(empire["session_id"] == "5a4dc525766c4561a81de66138863db9" and
            clones["session_id"] == "63f0ab15ef0844eeb75481545c479b6c",
            "Telemetry findings are pinned to the two v255 D12 reference sessions")
    cb = clones["births"]
    sb_e = empire["CHAOS_COMBAT_FLOOR"]["sub_batch"]
    sb_c = clones["CHAOS_COMBAT_FLOOR"]["sub_batch"]
    small_offers = sb_e["offers"] + sb_c["offers"]
    small_refusals = sb_e["refusals"] + sb_c["refusals"]
    small_accepts = sb_e["accepts"] + sb_c["accepts"]
    small_tried_none = sb_e["tried_none"] + sb_c["tried_none"]
    result = {
        "mod": "clonedivers.chaos-invasions", "version": raw["version"],
        "verification_tier": "static checks only", "total_runs": raw["total_runs"],
        "unique_seed_roots": 4800,
        "paired_900s_runs": 12960, "endurance_2400s_runs": 480, "distinct_cells": 144,
        "monotonic_cells_passed": raw["monotonic_cells_passed"],
        "monotonic_cells_total": raw["monotonic_cells_total"],
        "cap_violations": raw["cap_violations"], "C_checks": raw["checks"], "simulation_sha256": raw["sha256"],
        "real_d12_telemetry": {"Empire r70": empire, "Clones r52": clones},
        "findings": [
            f"Fury-I had {cb['Bots']} Bot, {cb['Squids']} Squid and {cb['Bugs']} Bug journal births. "
            "At 05:41:54.033 the floor accepted 16 more Bugs alongside 14 Bots, 17 Squids and 74 Bugs "
            "with 11 Bot promises. The extra native Bot ship is held for crash safety. Busy Squids left "
            "the zero-hull portal as the last lane. The old local override could exceed ordinary foreign room.",
            "Empire transport batch 11 counted 3,098 Bot and 43 Squid hull exclusions over 30.04 s. "
            "The counters measure probes, not 3,141 lost ships. Neither session recorded a measured "
            "transport capacity denial. An unload estimate or a despawn cannot retire unseen cargo.",
            f"The two logs include {small_offers} positive offers below eight ({small_refusals} refusals and "
            f"{small_accepts} successful Squid offers). {small_tried_none} small rows tried no lane. "
            "Waiting also delays those viable small top-ups.",
            "The floor is a target. A constrained front may stay below it when the only available "
            "source would deepen an imbalance. Deaths can raise the observed share after admission."
        ],
        "policy_changes_0_5_103": {
            "D12": "With at least two living players and the default 55-365 m launcher range, "
                   "draw breach sites at 75-100 m and ship sites at 85-100 m before projection. "
                   "Keep solo and D10/D11 placement, physical delivery, pacing and capacity checks."
        },
        "policy_changes_0_5_102": {
            "combat_floor": "D10 unchanged. Targets remain 72 and 132 within 260 m after 60 s. "
                            "Wait two seconds on a positive gap below eight or a failed offer. "
                            "Successful top-ups retain 6 s D11 and 3 s D12 pacing.",
            "D11": "On a fresh scaled front, skip the full timer wave when its faction is present, "
                   "local plus incoming plus wave would exceed 72, and local plus incoming exceeds "
                   "our commitments by at most 18. No backlog. The first minute is unchanged.",
            "foreign_room": "Apply to new D11/D12 foreign relief and ordinary D12 foreign Bug offers "
                            "on qualified fronts. For O confirmed locals of other factions and target F, "
                            "cap active plus deferred plus new at max(floor(11*O/9), "
                            "min(floor(2*F/5), max(floor(F/4), 2*O))). That is 55% with a bounded "
                            "sparse alternative up to 28 or 52. Other promises never earn share. "
                            "Also clamp D12 floor offers to 110 less global possible and deferred. "
                            "Continue trying independent eligible sources.",
            "carriers": "On a qualified solo D12 front after 60 s, use one hull after the original "
                        "preflight charge. Wait 30 s per faction and 20 s globally, or 15 s globally "
                        "for a faction's first ship. Skip futile probes during the stagger when no "
                        "door or descending escort source is plausible. Preserve native Bot fallback.",
            "invariants": "No early recycling. Two hulls per faction, three global, six mounted per hull. "
                          "60 s escrow can extend while pending. The 22 s planning timeout and null-plan "
                          "aging do not forgive capacity debt. No new source, quota, authority or "
                          "stamped-drain exception. Preserve grace, extraction, host/peer, alias, "
                          "roster, cache, mission, walking and EM checks."
        },
        "biome_profiles": {r["name"]: {k: v for k, v in r.items() if k != "name"} for r in raw["profiles"]},
        "method": {
            "reproduction": ["build-offline.ps1 -CliPath <HellForge.Cli.exe> -ZigRoot <Zig directory>",
                             "build/population_d10_d12_scale.exe --monte-carlo <raw.json>",
                             "python tests/monte_carlo_report.py --simulation <raw.json> --empire <r70.log> "
                             "--clones <r52.log> --output <report.json>"],
            "design": "Group g in 0..47 offsets its 90 paired 900 s seeds to 51001+1000*g..51090+1000*g across "
                      "D10, D11 and D12 (pairing Common Random Numbers within each scenario group while sampling "
                      "4,800 unique seed roots across the 48 groups). D12 also runs 161001+1000*g..161010+1000*g "
                      "for 2400 s per group. Each nonurban 4P cohort is half clustered and half split. Urban 4P "
                      "always splits. Aggregates use 900 s only unless marked endurance.",
            "scaling": "All three strict comparisons use unrounded group means, not a guarantee per seed. "
                       "C checks cross-products. Python independently checks paired differences and "
                       "histograms. Stress is separately compared to D11 at equal time rates. "
                       "Additional controls, timing experiments and repeat builds do not inflate total_runs.",
            "population": "Hostile actors only. Local counts each hostile once within the union of living "
                          "players' 260 m disks, sampled at integer seconds 60 through duration inclusive. "
                          "Total live covers the entire map from second 1. Arrivals are realized Chaos births "
                          "excluding native director input, pending orders, lost ships and virtual units.",
            "pacing": "Deficit is mean max(0,target-local). Below rate counts under-target samples. "
                      "Oscillation is changes of that predicate per adjacent one-second pair. Absolute "
                      "step also measures within-band motion. D10 has no floor. Counts are sums over runs.",
            "drought": "Consecutive whole-map zero-live seconds by faction including opening and terminal "
                       "gaps. over90 and over120 count spells crossing 90 or 120 once, not seconds.",
            "shares": "Fractions of local actor-seconds. Foreign Bug measures exclude Bug-native fronts. "
                      "Over 70% is a fraction of post-grace samples. Dominant additions require a Bug "
                      "share above 55% and at least 33 active before a new D12 commitment. Sparse uses "
                      "count projected shares over 55% permitted by the bounded rule.",
            "carrier": "Demand counts D12 ship-sized requests excluding held native Bots and pending floor "
                       "manifests. Full at demand includes cooldowns. Probes exclude skipped requests. "
                       "The block rate is a hard hull refusal after cooldown per probe. Null means no "
                       "denominator. Occupancy fractions use solo D12 seconds from 60 onward. "
                       "Gaps measure successive same-faction launches, not unload times.",
            "capacity": "One-second and episode checks. Walking includes live enemies, synthetic allies, "
                        "pending actors and twice solo cargo troops. Cap is at most 546. Model starts "
                        "with 3150 descriptor slots after scenery and retains 2400. EM includes walking "
                        "commitments, dead descriptors for 22 s, portals, flights and double hull escrow.",
            "environment": "Patrol limit 0 uses the full fixture cap and D12 valve. Volcanic paired bursts "
                           "are separated by half an interval then a longer lull. Seeds divisible by 3 "
                           "place a quarter of the usual flow on a remote volcanic flank. Native doors "
                           "are drawn once per 12 s release cycle. Rejection is applied to placement. "
                           "LOS cover beyond 75 m delays exposure, never removing a local actor from counts.",
            "limits": "Offline policy exercise with SDK mocks and Total War launcher defaults. Fixed "
                      "viewers, synthetic terrain, survival, travel, 6% hull loss, 7/13 s unload, and "
                      "one-second service are not an engine replay. The model samples separate portals "
                      "without reproducing every attachment or game callback. The live 0.5.101 logs use "
                      "director tech 11. The unscaled Empire hull path is also checked by a dedicated "
                      "fixture. Results do not establish live stability, combat performance or exact ratios.",
            "audit": "Episode arrays follow episode_columns. Divide local_sum and local2 by duration minus 59 "
                     "and live_sum by duration. Arrived is a count. The sparse local histogram maps hostile "
                     "count to sample frequency. Coverage, sums, deficits, limits and scaling can be "
                     "recomputed directly from this report.",
            "percentiles": "Linear interpolation at (n-1)*p. Null denotes an unavailable denominator."
        },
        **simulation(cells)
    }
    if args.revision:
        result["revision"] = dict(zip(("branch", "base", "worktree_head"), args.revision, strict=True))
    if args.repeat:
        require(args.repeat.read_bytes() == args.simulation.read_bytes(), "Unequal raw simulations")
        result["simulation_repeat_byte_identical"] = True
    runs = [r for c in cells.values() for r in c["episodes"]]
    sparse = [r for key, c in cells.items() if key[0] == PROFILES[0] and key[4] > 10 for r in c["episodes"]]
    d12_runs = [r for key, c in cells.items() if key[4] == 12 for r in c["episodes"]]
    sparse_unrelieved_deficit_runs = sum(r["deficit"] > 0 and r["relief"] == 0 for r in sparse)
    d12_carrier_demand_runs = sum(r["demands"] > 0 for r in d12_runs)
    d12_carrier_starved_runs = sum(r["demands"] > 0 and r["hulls"] == 0 for r in d12_runs)
    require(all(bool(r["deficit"]) == bool(r["relief"]) for r in sparse), "Sparse relief mismatch")
    require(sparse_unrelieved_deficit_runs == 0 and d12_carrier_starved_runs == 0,
            f"Starved runs detected: sparse={sparse_unrelieved_deficit_runs}, carrier={d12_carrier_starved_runs}")
    require(all(not (r["post_guard"] or r["small_offers"]) for r in runs), "Unexpected floor offer")
    bot_cases = [r for key, c in cells.items() if key[0] in (PROFILES[0], "volcanic") and
                 key[2] == 0 and key[4] == 12 for r in c["episodes"]]
    episodes_at_or_above_70_pct = sum(10 * r["local2"] >= 7 * r["local_sum"] for r in bot_cases)
    require(episodes_at_or_above_70_pct == 0, "Excessive Bug share")
    result["safety_and_relief"] = dict(
        peak_commit=max(r["peak_commit"] for r in runs), maximum_cap=max(r["cap"] for r in runs),
        lowest_em_free=3150 - max(r["peak_em"] for r in runs), required_em_free=2400,
        sparse_D11_D12_runs=len(sparse), below_target_runs=sum(r["deficit"] > 0 for r in sparse),
        received_relief_runs=sum(r["relief"] > 0 for r in sparse),
        sparse_unrelieved_deficit_runs=sparse_unrelieved_deficit_runs,
        d12_carrier_demand_runs=d12_carrier_demand_runs,
        d12_carrier_starved_runs=d12_carrier_starved_runs,
        starved_runs=sparse_unrelieved_deficit_runs + d12_carrier_starved_runs,
        volcanic_and_sparse_D12_native_bot_runs=len(bot_cases),
        highest_episode_bug_share=max(r["local2"] / r["local_sum"] for r in bot_cases),
        episodes_at_or_above_70_pct=episodes_at_or_above_70_pct)
    if args.reference:
        ref, before = read_model(args.reference)
        require(raw["profiles"] == ref["profiles"], "Different reference profiles")
        result["paired_control"] = {
            "runs_excluded_from_total": ref["total_runs"], "sha256": ref["sha256"],
            "basis": "Same synthetic environment and seeds with pre-tuning 0.5.101 dispatch rules. "
                     "The control adapter was retained separately after version pins changed. "
                     "These are simulated policy differences, not new playtests.",
            "cohorts_900s": comparison(before, cells)}
        require(all(before[k]["episodes"] == cells[k]["episodes"] for k in cells if k[4] == 10),
                "D10 changed in matched control")
        result["paired_control"]["D10_all_episode_fields_unchanged"] = True
    def timing_verdict(g15: Json, g20: Json) -> str:
        t15 = sum(int(v) for v in g15["over90"].values())
        t20 = sum(int(v) for v in g20["over90"].values())
        if t15 < t20:
            return "The 15 s first approach reduced 90 s gaps on solo Bug worlds."
        if t15 == t20:
            return "The 15 s and 20 s first approaches matched on 90 s gaps on solo Bug worlds."
        return "The 15 s first approach increased 90 s gaps on solo Bug worlds."

    require("reduced" in timing_verdict({"over90": {"Bots": 1, "Squids": 0, "Bugs": 0}},
                                        {"over90": {"Bots": 2, "Squids": 0, "Bugs": 0}}) and
            "matched" in timing_verdict({"over90": {"Bots": 1, "Squids": 1, "Bugs": 0}},
                                        {"over90": {"Bots": 0, "Squids": 2, "Bugs": 0}}) and
            "increased" in timing_verdict({"over90": {"Bots": 3, "Squids": 0, "Bugs": 0}},
                                          {"over90": {"Bots": 1, "Squids": 1, "Bugs": 0}}),
            "Timing verdict scalar comparison self-check failed")

    if args.timing:
        primary_seeds = {r["seed"] for c in cells.values() for r in c["episodes"]}
        study = {}
        for gap, path in zip((15, 20), args.timing, strict=True):
            meta, check = read_model(path, 200000)
            holdout_seeds = {r["seed"] for c in check.values() for r in c["episodes"]}
            require(primary_seeds.isdisjoint(holdout_seeds), "Timing holdout seeds overlap primary seeds")
            group = [c for k, c in check.items() if k[2:] == (2, 1, 12, 900)]
            m = summarize(group)
            study[f"first_gap_{gap}s"] = dict(runs=meta["total_runs"], sha256=meta["sha256"],
                                              native_bug_solo_runs=m["runs"], over90=m["over90"],
                                              over120=m["over120"], longest=m["longest_faction_drought_s"],
                                              mean_longest_gap_s=m["carrier"]["mean_longest_gap_s"])
        verdict = timing_verdict(study["first_gap_15s"], study["first_gap_20s"])
        result["timing_holdout"] = dict(
            basis="Disjoint seeds 251001..298090 and 361001..408010. Excluded from total. "
                  f"{verdict} Longer droughts remain possible and differences can vary by threshold.",
            **study)
    if args.builds:
        result["build_offline"] = build_receipts(args.builds, raw["version"])
    if args.additional_checks:
        result["additional_checks"] = [passing_lines(path.read_bytes(), path.name)[-1]
                                       for path in args.additional_checks]
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("simulation", "empire", "clones", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--revision", nargs=3, metavar=("BRANCH", "BASE", "HEAD"))
    parser.add_argument("--repeat", type=Path, help="Second build's raw simulation")
    parser.add_argument("--reference", type=Path, help="Optional raw matched pre-tuning control")
    parser.add_argument("--timing", nargs=2, type=Path, metavar=("FIRST15", "FIRST20"),
                        help="Optional holdouts with seeds offset by 200000")
    parser.add_argument("--builds", nargs=2, type=Path, metavar=("FIRST", "SECOND"),
                        help="Build evidence directories with ZIP, exit.txt, lane logs and adjacent .out files")
    parser.add_argument("--additional-checks", type=Path, nargs="+", help="Additional check transcripts")
    args = parser.parse_args()
    result = make_report(args)
    args.output.write_text(json.dumps(result, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    logging.info("Verified %s runs across %s cells in %s", result["total_runs"], len(result["cells"]), args.output)


if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    main()
