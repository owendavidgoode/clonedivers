"""Compare a closed QA session's shuttle timing with retained slow frame intervals.

Attribution here is temporal. The final request can include other synchronous work.
No collection, game automation or writes to a profile are performed by this reader.
"""

from __future__ import annotations

from argparse import ArgumentParser
from collections import Counter
from datetime import datetime, timedelta
from pathlib import Path
import re
from typing import Any

from qa_manifest import PROFILE, read, require, save_once, sha

Record = dict[str, Any]
CLOCK = re.compile(r"^(\d\d):(\d\d):(\d\d)\.(\d{3,6})\s+(.+)$")
TOTAL = re.compile(r"SEAF call-in: squad ([1-9]\d?) took ([1-9]\d*) ms \(([^()]+)\)")
RESULTS = (
    "sent",
    "not on the ground yet",
    "call-in code mismatch",
    "no landing site",
    "search pending",
    "inactive request",
)
BASE = (
    "lane squad rc valid probes miss bad near hit total_us search_us probe_us worst_us worst_at "
    "dispatch_us other_us"
).split()
MORE = "first turn age_ms version".split()
TIMES = ("search_us", "dispatch_us", "other_us")
MOD = "local.heavy-seaf-presence"
LIMIT = 72 << 20


def parse(line: str, version: int) -> Record:
    """Parse a single diagnostic, requiring an exact, complete field list."""
    require(version in (20, 21, 22) and len(line) < 480 and line.startswith("SEAF_SITE: "), "site header")
    fields = BASE + (MORE if version >= 21 else [])
    pairs = line[len("SEAF_SITE: ") :].split(" ")
    require(len(pairs) == len(fields), "site field count")
    row: Record = {}
    for name, pair in zip(fields, pairs, strict=True):
        key, eq, value = pair.partition("=")
        require(eq == "=" and key == name, "site fields")
        if key == "lane":
            require(value in ("manual", "wave"), "lane")
            row[key] = value
        else:
            require(re.fullmatch("[0-9]{1,20}", value) and int(value) < 1 << 64, "site integer")
            row[key] = int(value)
    count = row["probes"]
    limit = 85 if row["lane"] == "manual" else 165
    require(1 <= row["squad"] <= 99 and row["rc"] in range(4 if version == 20 else 6), "result")
    require(0 <= count <= limit and row["valid"] <= 1 and row["hit"] <= 1, "range")
    require(count == sum(row[k] for k in ("miss", "bad", "near", "hit")), "classification")
    require((1 <= row["worst_at"] <= count) if count else row["worst_at"] == 0, "peak")
    if version >= 21:
        require(count <= 4 and row["first"] + count <= limit, "work budget")
        if count:
            require(row["version"] > 0 and 1 <= row["turn"] <= row["first"] + 1, "turn")
            require(row["turn"] == 1 or row["first"] <= (row["turn"] - 1) * 4, "ordinal")
            require((row["turn"] == 1) == (row["first"] == 0), "first turn")
        if row["rc"] == 4:
            require(count and not row["hit"] and row["first"] + count < limit, "invalid deferral")
    if row["rc"] == 0:
        require(row["hit"] == 1, "sent without a hit")
    if row["rc"] == 3:
        require(row.get("first", 0) + count in (85, limit) and not row["hit"], "incomplete sweep")
    row["dominant"] = None
    if row["valid"]:
        require(0 <= row["total_us"] - sum(row[k] for k in TIMES) <= 2, "elapsed partition")
        require(row["worst_us"] <= row["probe_us"] <= row["search_us"], "nested probes")
        require(not row["dispatch_us"] or row["hit"], "dispatch without site")
        require(count or not row["search_us"], "query without a probe")
        if row["total_us"]:
            name = max(TIMES, key=row.get)
            row["dominant"] = name.removesuffix("_us") if row[name] * 5 >= row["total_us"] * 4 else "mixed"
    return row


def elapsed(message: str, base: float) -> tuple[float, str]:
    match = CLOCK.fullmatch(message)
    require(match, "timing marker without a valid clock")
    h, m, s = (int(match[i]) for i in (1, 2, 3))
    require(h < 24 and m < 60 and s < 60, "impossible time")
    at = 3600 * h + 60 * m + s + float("0." + match[4])
    return (at - base % 86400 + 43200) % 86400 - 43200, match[5]


def calls(lines: list[str], version: int, base: float) -> tuple[list[Record], list[Record]]:
    require(version in (18, 19, 20, 21, 22), "unrecognized timing format")
    sites: list[Record] = []
    totals: list[Record] = []
    prior = -3600.0
    available = False
    for i, raw in enumerate(lines, 1):
        if "SEAF_SITE" not in raw and "SEAF call-in:" not in raw:
            continue
        now, message = elapsed(raw, base)
        require(prior <= now < 14400, "unordered clocks or unexpected run length")
        prior = now
        if message.startswith("SEAF_SITE"):
            sites.append(dict(parse(message, version), end=now, line=i))
            available = True
            continue
        match = TOTAL.fullmatch(message)
        require(match and match[3] in RESULTS and int(match[2]) >= 200, "unknown total")
        rc = RESULTS.index(match[3])
        length = int(match[2])
        record: Record = dict(end=now, ms=length, rc=rc, squad=int(match[1]), line=i, site=None)
        if version >= 20:
            require(available and now - sites[-1]["end"] <= 0.1, "missing or distant preceding site sample")
            site = sites[-1]
            require(site["squad"] == record["squad"] and site["rc"] == rc, "different turn")
            if site["valid"]:
                require(abs(length - site["total_us"] / 1000) <= 25, "timer disagreement")
            site["totalLine"] = i
            record["site"] = len(sites) - 1
            available = False
        else:
            require(rc <= 3, "unknown control result")
        totals.append(record)
    for site in sites:
        if site["valid"] and site["total_us"] >= 225000:
            require("totalLine" in site, "expected slow report is missing")
    return sites, totals


def associate(gaps: list[Record], sites: list[Record], totals: list[Record]) -> list[Record]:
    """Keep an ambiguous or unmatched interval visible. Never reuse a call."""
    rows = []
    seen: set[int] = set()
    for gap in sorted(gaps, key=lambda r: r["endSeconds"]):
        end = gap["endSeconds"]
        length = gap["intervalMs"]
        require(0 <= end < 14400 and 250 <= length <= 14400000, "gap range")
        candidates = []
        for i, item in enumerate(totals):
            stop = item["end"]
            overlap = min(end, stop) - max(end - length / 1000, stop - item["ms"] / 1000)
            if abs(end - stop) <= 0.075 and 1000 * overlap >= 0.8 * min(length, item["ms"]):
                candidates.append(i)
        rows.append(dict(phase=gap["phase"], end=end, ms=length, candidates=candidates))
    counts = Counter(c for row in rows for c in row["candidates"])
    for row in rows:
        indices = row["candidates"]
        row["turn"] = None
        row["timing"] = "unmatched" if not indices else "ambiguous"
        if len(indices) != 1 or counts[indices[0]] > 1:
            continue
        index = indices[0]
        require(index not in seen, "double use")
        seen.add(index)
        turn = totals[index]
        row.update(turn=index, deltaMs=(row["end"] - turn["end"]) * 1000, timing="total only")
        if turn["site"] is not None:
            site = sites[turn["site"]]
            row["timing"] = site["dominant"] or "unresolved"
    return rows


def safe(path: Path, limit: int = LIMIT) -> Path:
    require(path.resolve(strict=True) == path and path.is_file() and not path.is_symlink(), "unexpected file")
    require(0 < path.stat().st_size <= limit, f"unexpected size for {path.name}")
    return path


def review(root: Path, frames: Path) -> Record:
    """Join a reviewed session, its exact frame input and the matching log."""
    root = root.absolute()
    frames = safe(frames.absolute())
    require(root.resolve(strict=True) == root and root.is_dir(), "case root")
    index = {
        "session.json": root / "session.json",
        "process.json": root / "process.json",
        "before.json": root / "before.json",
        "after.json": root / "after.json",
        "outcome.json": root / "outcome.json",
        "restoration.json": root / "restoration.json",
        "summary.json": root / "perf-01/summary.json",
        "frames.csv": root / "perf-01/frames.csv",
    }
    report_hash = sha(frames)
    report = read(frames)
    for name, path in index.items():
        require(sha(safe(path, 512 << 20 if name == "frames.csv" else LIMIT)) == report["hashes"][name], name)
    session, process = read(index["session.json"]), read(index["process.json"])
    outcome, restored = read(index["outcome.json"]), read(index["restoration.json"])
    spec, summary = read(index["before.json"]), read(index["summary.json"])
    require(session["profile"] == PROFILE and session["session"] == report["session"], "QA session")
    require(
        report["assisted"] and report["complete"] and report["coverage"]["wholeDuration"], "completed frames"
    )
    require(
        not outcome.get("interrupted")
        and report["hashes"]["before.json"] == report["hashes"]["after.json"]
        and restored["settingsRestored"]
        and restored["profilesRestored"],
        "incomplete restoration",
    )
    post = safe(root / "post-memory/summary.json")
    require(
        read(post)["handleExited"] and process["events"][-1]["event"] == "terminated", "process not closed"
    )
    run = Path(session["hellforge_run"])
    require(
        run.parent == Path.home() / "Clonedivers-QA/project/HellForge/logs/sessions"
        and re.fullmatch("[a-f0-9]{32}", run.name)
        and process["runId"] == outcome["run"] == run.name,
        "run",
    )
    require(
        process["process"] == session["pid"] == summary["pid"] and process["created"] == session["created"],
        "process identity",
    )
    mod = spec["mods"][MOD]
    version = re.fullmatch(r"1\.2\.0-clonedivers\.(18|19|20|21|22)", mod["version"])
    require(version and re.fullmatch("[0-9a-f]{64}", mod["archive"]), "package or version")
    revision = int(version[1])
    clock = datetime.fromisoformat(summary["startedUtc"].replace("Z", "+00:00"))
    require(clock.utcoffset() == timedelta(), "require UTC")
    file = safe(run / f"mod-{MOD}.log")
    source_hash = sha(file)
    source = file.read_text(encoding="utf-8-sig", errors="strict").splitlines()
    require(source and "times below are UTC" in source[0], "clock source")
    sites, totals = calls(source, revision, clock.timestamp())
    require(revision < 20 or sites, "no placement samples in a diagnostic revision")
    intervals = associate(report["frameBreakdown"]["slow"], sites, totals)
    require(sha(file) == source_hash and report_hash == sha(frames), "log or frame review changed")
    groups: Record = {}
    for field in report["fields"]:
        phase = str(field["round"])
        selected = [r for r in intervals if r["phase"] == phase]
        matches = [totals[r["turn"]] for r in selected if r["turn"] is not None]
        measured = [
            sites[item["site"]]
            for item in matches
            if item["site"] is not None and sites[item["site"]]["valid"]
        ]
        samples = [r for r in sites if field["startSeconds"] <= r["end"] <= field["throughSeconds"]]
        groups[phase] = dict(
            planet=field["planet"],
            mission=field["mission"],
            gaps=len(selected),
            gapMs=sum(r["ms"] for r in selected),
            paired=len(matches),
            callerMs=sum(t["ms"] for t in matches),
            records=len(samples),
            invalid=sum(not x["valid"] for x in samples),
            timedPairs=len(measured),
            componentsUs={k: sum(s[k] for s in measured) for k in TIMES},
            highestProbeUs=max((s["worst_us"] for s in measured), default=None),
            labels=dict(Counter(r["timing"] for r in selected)),
        )
    return dict(
        session=report["session"],
        revision=revision,
        archive=mod["archive"],
        mode=report["mode"],
        tier=report["tier"],
        assisted=True,
        matchedControl=False,
        intervals=intervals,
        trials=sites,
        slowCalls=totals,
        fields=groups,
        unmatchedCalls=[i for i in range(len(totals)) if not any(r["turn"] == i for r in intervals)],
        hashes={"log": source_hash, "review": report_hash, "post": sha(post), **report["hashes"]},
        limitation=(
            "Exploratory time overlap. No event or causal identity. Fast samples are capped. "
            "A dispatch can include synchronous work performed by other components. "
            "No component timing in revisions 18 and 19."
        ),
    )


def main() -> None:
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("frames", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    result = review(args.session, args.frames)
    save_once(args.out, result)
    for phase, field in result["fields"].items():
        print(phase, field)


if __name__ == "__main__":
    main()
