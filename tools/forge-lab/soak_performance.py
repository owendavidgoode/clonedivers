"""Measure the three equal exposure windows of one owned D12 process."""
from __future__ import annotations

from bisect import bisect_left, bisect_right
from collections import defaultdict
import json
import math
import re
from statistics import median

import mission_performance
import perf_capture
import population_journal
from operation_receipt import require

MIN_FPS_RATIO = .85
MAX_P95_RATIO = 1.25
MAX_PRIVATE_GROWTH = .25
FRAME_MARGIN_SECONDS = 2  # PresentMon's ETW clock starts shortly after Popen.
WINDOWS = ("early", "middle", "late")
NS = 1_000_000_000


class Timeline:
    """Index half-open QPC intervals, splitting holds that straddle a third."""

    def __init__(self, intervals):
        self.starts, self.ends, self.prefix = [], [], []
        total = 0
        for row in intervals:
            a, b = row["startNs"], row["endNs"]
            require(type(a) is type(b) is int and 0 < a < b and
                    (not self.ends or a >= self.ends[-1]), "invalid combat timeline")
            self.starts.append(a)
            self.ends.append(b)
            total += b-a
            self.prefix.append(total)
        require(total > 0, "no credited combat")
        self.total = total

    def window(self, ns):
        i = bisect_right(self.starts, ns)-1
        if i < 0 or ns >= self.ends[i]:
            return "other"
        elapsed = self.prefix[i] - (self.ends[i] - ns)
        return WINDOWS[3*elapsed // self.total]

    def end(self, index):
        elapsed = (self.total*(index+1)+2)//3
        i = bisect_left(self.prefix, elapsed)
        return self.ends[i] - (self.prefix[i]-elapsed)

    def coverage(self, meta, spans):
        """Each credited hold and its margins must lie in one continuous frame span."""
        margin = FRAME_MARGIN_SECONDS * NS
        origin = meta["originNs"]
        # The parser tolerates clock skew at EOF. It cannot extend the
        # observed lifetime of the game or supply the post-combat margin.
        runs = [(origin + round(a*NS), origin + round(min(b, meta["sampledSeconds"])*NS)) for a, b in spans]
        i = 0
        for start, end in zip(self.starts, self.ends):
            while i < len(runs) and runs[i][1] < end + margin:
                i += 1
            if i == len(runs) or runs[i][0] > start - margin:
                return dict(complete=False, marginSeconds=FRAME_MARGIN_SECONDS, uncoveredStartNs=start, uncoveredEndNs=end)
            if start == self.starts[0]:
                lead = (start - runs[i][0])/NS
        return dict(complete=True, marginSeconds=FRAME_MARGIN_SECONDS, leadSeconds=lead,
                    tailSeconds=(runs[i][1]-self.ends[-1])/NS)


def population(text, meta, timeline, windows):
    # Journal batches flush asynchronously. Map birth ages using nearby LIVE
    # anchors in the same mission epoch, never the batch's flush timestamp.
    lines = text.splitlines()
    segments = population_journal.audit(lines)["segments"]
    origin = mission_performance.utc(meta["startedUtc"]) % 86400
    anchors, births, live = defaultdict(list), [], defaultdict(list)
    measured = set()
    segment = 0
    for line in lines:
        match = population_journal.PATTERN.search(line)
        if not match:
            continue
        kind, payload = match.groups()
        data = dict(re.findall(r"(\w+)=(\S+)", payload))
        if kind == "LEDGER_TOTAL" and data.get("reason") == "reset":
            segment += 1
        elif kind == "LEDGER":
            for event in data["rows"].rstrip("|").split("|"):
                tag, ms, epoch, *_ = event.split(",")
                if tag == "B":
                    births.append(((segment, epoch), int(ms)/1000))
        elif kind == "LEDGER_LIVE":
            h, m, s = line.split()[0].split(":")
            # Nearest UTC day to capture start, including midnight crossings.
            delta = (3600*int(h)+60*int(m)+float(s)-origin+43200) % 86400 - 43200
            stamp = meta["originNs"] + round(delta*NS)
            age, sampled = float(data["age"]), float(data["sampled"])
            require(math.isfinite(age) and math.isfinite(sampled), "non-finite Chaos clock")
            clock = anchors[segment, data["epoch"]]
            require(not clock or clock[-1][0] < age, "Chaos clock reversed")
            clock.append((age, stamp))
            if data["health"] == "1" and 0 <= age-sampled <= 1:
                key = timeline.window(stamp - round((age-sampled)*NS))
                if key != "other":
                    measured.add(segment)
                live[key].append(sum(population_journal.triple(data["known_live"])))
    counts = defaultdict(int)
    for key, age in births:
        clock = anchors[key]
        require(clock, "unanchored Chaos epoch")
        i = bisect_left(clock, (age,))
        a, ns = clock[max(0, i-1)]
        if 0 < i < len(clock):
            b, end = clock[i]
            stamp = ns + round((age-a)*(end-ns)/(b-a))
        else:
            stamp = ns + round((age-a)*NS)
        counts[timeline.window(stamp)] += 1
    complete = bool(measured) and all(segments[i]["closed"] and not segments[i]["error_count"] for i in measured)
    for key, row in windows.items():
        row.update(births=counts[key], birthsPerActiveMinute=counts[key]*60/row["seconds"] if complete else None,
                   liveSamples=len(live[key]), livePopulation=live[key][-1] if live[key] else None,
                   medianLivePopulation=median(live[key]) if live[key] else None)
    require(complete, "unclosed or inconsistent Chaos journal")
    require(all(live[key] for key in WINDOWS), "missing live population samples")


def private_growth(start_bytes, end_bytes):
    delta = end_bytes-start_bytes
    return dict(privateGrowthBytes=delta, privateGrowth=delta/start_bytes)


def gate(windows, start_bytes):
    early, late = windows["early"], windows["late"]
    values = [start_bytes]
    for row in windows.values():
        values.extend(row[k] for k in ("medianFps", "p95Ms", "p99Ms", "privateBytes"))
    require(all(type(v) in (int, float) and math.isfinite(v) and v > 0 for v in values), "invalid performance data")
    ratios = dict(fpsRatio=late["medianFps"]/early["medianFps"], p95Ratio=late["p95Ms"]/early["p95Ms"],
                  **private_growth(start_bytes, late["privateBytes"]))
    require(all(math.isfinite(v) for v in ratios.values()), "non-finite performance ratio")
    failures = []
    if ratios["fpsRatio"] < MIN_FPS_RATIO:
        failures.append("late median FPS")
    if ratios["p95Ratio"] > MAX_P95_RATIO:
        failures.append("late p95 frame time")
    if ratios["privateGrowth"] > MAX_PRIVATE_GROWTH:
        failures.append("private bytes growth")
    return dict(**ratios, failures=failures)


def analyze(folder, pid, created, intervals, chaos):
    """Keep diagnostic numbers from the other sources when one recorder fails."""
    result = dict(windows={}, errors=[], failures=[],
                  frameClock="PresentMon TimeInMs relative to recorder launch (approximate ETW origin)",
                  limits=dict(minFpsRatio=MIN_FPS_RATIO, maxP95Ratio=MAX_P95_RATIO,
                              maxPrivateGrowth=MAX_PRIVATE_GROWTH))
    meta = json.loads((folder / "summary.json").read_bytes())
    capture = json.loads((folder / "capture.json").read_bytes())
    require(meta["pid"] == pid and meta["created"] == created and meta["presentMonSha256"] == perf_capture.PIN
            and meta["frameMode"] == "presents" and re.fullmatch(r"Clonedivers-QA-[0-9a-f]{32}", meta["sessionName"])
            and all(meta[k] == capture[k] for k in ("pid", "created", "presentMonSha256", "sessionName", "frameMode")),
            "foreign performance trace")
    end = result["recorderEnd"] = perf_capture.recorder_end(meta)
    # Older summaries marked even a successful post-exit session stop incomplete.
    if not (meta["untilExit"] is True and end and
            (meta["complete"] is True or (meta["complete"] is False and end == "session-stop"))):
        result["errors"].append("PresentMon recorder did not finish cleanly after game exit")
    if not intervals:
        result["errors"].append("no credited combat")
        return result
    timeline = Timeline(intervals)
    windows = result["windows"]
    for index, key in enumerate(WINDOWS):
        windows[key] = dict(seconds=timeline.total/(3*NS), endNs=timeline.end(index))
    try:
        require(type(meta["originNs"]) is int and meta["originNs"] > 0 and
                math.isfinite(meta["sampledSeconds"]) and meta["sampledSeconds"] > 0, "invalid capture clock")
        frames = mission_performance.field_frames(
            folder / "frames.csv", pid, 0, [], meta["sampledSeconds"],
            window_at=lambda t: timeline.window(meta["originNs"] + round(t*NS)))
        result["oneFps"] = frames["oneFps"]
        chains = set()
        for key, row in windows.items():
            group = frames["groups"].get(key, {})
            require(len(group) == 1, f"{key} missing or ambiguous present chain")
            chain, data = next(iter(group.items()))
            chains.add(chain)
            ms = data["intervalMs"]
            row.update(chain=chain, frames=ms["count"], medianFps=data["medianFps"], p95Ms=ms["p95"],
                       p99Ms=ms["p99"], over50Ms=data["over50Ms"], over100Ms=data["over100Ms"],
                       over250Ms=data["over250Ms"])
        require(len(chains) == 1, "present chain changed during combat")
        result["coverage"] = timeline.coverage(meta, frames["spansByChain"][chain])
        require(result["coverage"]["complete"], "present trace does not cover combat and margins")
    except Exception as exc:
        result["errors"].append(f"frames: {exc}")
    try:
        samples, _ = perf_capture.samples(folder / "memory.jsonl")
        require(all(s["pid"] == pid and type(s["ns"]) is int for s in samples)
                and all(a["ns"] < b["ns"] for a, b in zip(samples, samples[1:])), "mixed memory identity or clock")

        def boundary(ns):
            # Never let a post-return deallocation hide late mission growth.
            sample = next((s for s in reversed(samples) if s["ns"] <= ns), None)
            require(sample and ns-sample["ns"] <= 3*NS, "missing boundary memory sample")
            require(type(sample.get("privateBytes")) is int and sample["privateBytes"] > 0,
                    "invalid process private bytes")
            require(all(sample.get(k) is None or type(sample[k]) is int and sample[k] >= 0
                        for k in ("gpuDedicatedBytes", "gpuSharedBytes")), "invalid GPU bytes")
            return sample

        start = boundary(timeline.starts[0])
        result.update(startPrivateBytes=start["privateBytes"], startMemoryNs=start["ns"])
        for row in windows.values():
            sample = boundary(row["endNs"])
            row.update(memoryNs=sample["ns"], privateBytes=sample["privateBytes"],
                       gpuDedicatedBytes=sample.get("gpuDedicatedBytes"), gpuSharedBytes=sample.get("gpuSharedBytes"))
        if all("medianFps" in row for row in windows.values()):
            result.update(gate(windows, result["startPrivateBytes"]))
        else:
            result.update(private_growth(result["startPrivateBytes"], windows["late"]["privateBytes"]))
    except Exception as exc:
        result["errors"].append(f"memory: {exc}")
    try:
        population(chaos, meta, timeline, windows)
    except Exception as exc:
        result["errors"].append(f"population: {exc}")
    return result
