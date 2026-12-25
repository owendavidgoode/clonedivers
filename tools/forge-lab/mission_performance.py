"""Summarize complete and interrupted Windows QA performance runs by mission.

A nominal field is bounded by in-control and the first return request or backend
end. The recorder's wall timestamp precedes its ETW clock, so display intervals
near the boundaries are separated. All intervals remain in the whole-run review.
This is diagnostic data only, even if the performance capture finished normally.
"""
from __future__ import annotations

import argparse
from collections import defaultdict, deque
import csv
from datetime import datetime
import json
import math
from pathlib import Path
import statistics

from perf_capture import PIN, frames, memory_summary, samples, stats
from operation_receipt import END, ABANDON, OUTCOMES, require
from qa_manifest import policy, save_once, sha


def utc(value):
    t = datetime.fromisoformat(value.replace("Z", "+00:00"))
    require(t.tzinfo is not None and t.utcoffset().total_seconds() == 0, "need UTC clock")
    return t.timestamp()


def split_fields(stages, backend):
    """A mission that lost its terminal record only has a lower observation bound."""
    ends = [(utc(row["timeUtc"]), row["path"]) for row in backend
            if row["path"] in (END, ABANDON) and row["status"] == 200 and row["method"] == "POST"
            and row["outcome"] == OUTCOMES[row["path"]]]
    fields = []
    current = None
    last = None
    for event in stages:
        t = utc(event["utc"])
        require(last is None or last <= t, "stage clock reversed")
        last = t
        kind = event["event"]
        if kind == "landing":
            require(event["round"] == len(fields)+1 and current is None, "missing or duplicate landing")
            current = dict(round=event["round"], mission=event["mission"], planet=event["planet"],
                           difficulty=event["difficulty"], start=t, through=t, endedBy="last observation")
            fields.append(current)
        elif current and not current.get("retired") and kind == "status" and event.get("state") == 4:
            current["through"] = t
        elif current and kind in ("return-intent", "state-change", "actor-retired") and not current.get("retired"):
            current.update(through=t, endedBy=kind, retired=True)
        elif kind == "return":
            require(current and current["round"] == event["round"], "return without corresponding landing")
            current.update(returned=t)
            current = None
    for f in fields:
        for timestamp, reason in ends:
            if f["start"] <= timestamp < f["through"]:
                f.update(through=timestamp, endedBy=reason)
        f.pop("retired", None)
    require(fields, "no mission control observed")
    return fields


def classify(first, last, fields, margin=2):
    for f in fields:
        if f["start"] + margin <= first and last <= f["through"] - margin:
            return str(f["round"])
    return "other"


class LowRateWindow:
    """Find a continuous span at or below one app present per second.

    For a prefix of n intervals ending at time t, use the score t - n seconds.
    An eligible earlier prefix at or below that score proves the average rate
    over the difference. Retain the minimum as prefixes reach the time limit.
    Per-chain state is bounded by one threshold window, even for a long run.
    """

    SECOND = 1_000_000_000

    def __init__(self, seconds):
        require(type(seconds) is int and seconds > 0, "bad low-rate threshold")
        self.minimum = seconds*self.SECOND
        self.pending = deque()
        self.best = None
        self.count = 0
        self.last = None

    def add(self, begin, end):
        first, last = round(begin*self.SECOND), round(end*self.SECOND)
        require(first < last and (self.last is None or self.last == first), "discontinuous interval")
        self.last = last
        self.pending.append((first-self.count*self.SECOND, first, self.count))
        self.count += 1
        while self.pending and self.pending[0][1] <= last-self.minimum:
            candidate = self.pending.popleft()
            if self.best is None or candidate < self.best:
                self.best = candidate
        if self.best is None or self.best[0] > last-self.count*self.SECOND:
            return None
        _, start, prior = self.best
        n = self.count-prior
        return dict(startSeconds=start/self.SECOND, endSeconds=last/self.SECOND,
                    intervals=n, seconds=(last-start)/self.SECOND, fps=n*self.SECOND/(last-start))


def field_frames(path, pid, start, fields, length, *, window_at=None):
    """Keep swapchains distinct and never lose slow frames to an interval filter."""
    groups = defaultdict(list)
    spans = defaultdict(list)
    previous = {}
    long_frames = []
    rate_limit = policy()["performance"]["maxSustainedOneFpsSeconds"]
    windows, phases, first_low = {}, {}, {}
    missing = defaultdict(int)
    with path.open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream):
            chain = row["SwapChainAddress"]
            require(row["Application"].lower() == "helldivers2.exe" and row["ProcessID"] == str(pid) and chain,
                    "wrong frame process")
            end = float(row["TimeInMs"])/1000
            require(math.isfinite(end) and previous.get(chain, -1) < end and 0 <= end <= length+3,
                    "invalid or unordered frame timestamp")
            last = previous.get(chain)
            previous[chain] = end
            if row["MsBetweenPresents"] in ("NA", ""):
                if window_at:
                    require(window_at(start + end) == "other", "missing combat present interval")
                missing[chain] += 1
                windows.pop(chain, None)
                phases.pop(chain, None)
                continue
            interval = float(row["MsBetweenPresents"])
            require(math.isfinite(interval) and interval > 0, "invalid frame length")
            if last is not None:
                require(abs((end-last)*1000 - interval) <= .5, "frame time mismatch")
            if window_at:
                # Only observed presents can bracket a hold. An NA breaks
                # continuity even if its timestamp falls just outside a hold.
                runs = spans[chain]
                if not runs or runs[-1][1] != last:
                    runs.append([end, end])
                else:
                    runs[-1][1] = end
            point = start + end
            # A combat hold can be shorter than the default field margin.
            # Bucket by present time, retaining the full cost of slow frames.
            phase = window_at(point) if window_at else classify(point-interval/1000, point, fields)
            groups[phase, chain].append(interval)
            if chain not in windows:
                windows[chain] = LowRateWindow(rate_limit)
            if chain not in phases or phases[chain][0] != phase:
                phases[chain] = (phase, LowRateWindow(rate_limit))
            # A first present can report an interval that began before capture.
            # Keep its full reported duration in the stall list. Use only observed
            # time on the application-present clock for the low-rate witness.
            begin = last if last is not None else max(0.0, end-interval/1000)
            for scope, monitor in (("whole", windows[chain]), phases[chain]):
                if begin < end and (chain, scope) not in first_low:
                    hit = monitor.add(begin, end)
                    if hit is not None:
                        first_low[chain, scope] = dict(chain=chain, phase=scope, **hit)
            if interval >= 250:
                long_frames.append(dict(chain=chain, phase=phase, endSeconds=end, intervalMs=interval))
    require(groups, "no frames")
    report = defaultdict(dict)
    for (phase, chain), intervals in groups.items():
        report[phase][chain] = dict(intervalMs=stats(intervals), fps=1000*len(intervals)/sum(intervals),
                                    seconds=sum(intervals)/1000, over50Ms=sum(v > 50 for v in intervals),
                                    over100Ms=sum(v > 100 for v in intervals))
        if window_at and phase != "other":
            report[phase][chain].update(medianFps=statistics.median(1000/v for v in intervals),
                                        over250Ms=sum(v > 250 for v in intervals))
    result = dict(groups=dict(report), missing=dict(missing), slow=long_frames, lastByChain=previous,
                  oneFps=dict(secondsThreshold=rate_limit, flagged=bool(first_low),
                              firstByChainAndPhase=list(first_low.values())))
    if window_at:
        result["spansByChain"] = dict(spans)
    return result


def presentation_tail(last_by_chain: dict[str, float], start: float, meta: dict,
                      process: dict, rows: list[dict], limit: int) -> dict:
    """Report the interval without a subsequent present at the end of the trace.

    A process can remain alive while presents stop. The last row of any swap
    chain counts, even when that row reports no preceding interval. A game exit
    code, an early recorder exit or the capture boundary ends observation. The
    kernel signal can lag the code and must not pad the interval. PresentMon's
    relative origin is approximate. This is a review flag, never an FPS value.
    """
    require(type(limit) is int and limit > 0 and last_by_chain, "terminal interval bounds")
    require(all(k and math.isfinite(v) and v >= 0 for k, v in last_by_chain.items()), "invalid final present")
    last = max(last_by_chain.values())
    duration = meta["sampledSeconds"]
    require(math.isfinite(duration) and duration > 0 and last <= duration+3, "invalid sampling window")
    events = process["events"]
    require(events and events[-1]["event"] == "terminated", "missing terminal event")
    code = events[-1]["code"]
    require(type(code) is int, "non-numeric terminal code")
    signal = utc(events[-1]["utc"])-start
    require(signal >= 0, "terminal clock order")
    endpoints = [(duration, "capture"), (signal, "terminal signal")]
    if "recorderExitedAtSeconds" in meta:
        stopped = meta["recorderExitedAtSeconds"]
        require(type(stopped) in (int, float) and math.isfinite(stopped) and 0 <= stopped <= duration,
                "invalid recorder exit")
        endpoints.append((stopped, "recorder exit observed"))
    previous = None
    observed = None
    for event in events[:-1]:
        stamp = utc(event["utc"])-start
        require((previous is None or previous <= stamp) and stamp <= signal, "process clock order")
        previous = stamp
        if event["event"] != "code":
            continue
        value = event.get("code")
        if value is None:
            require(observed is None, "exit code reversed")
            continue
        require(type(value) is int and value == code and stamp >= 0, "inconsistent exit code")
        if observed is None:
            observed = stamp
            endpoints.append((stamp, "exit code observed"))
    end, source = min(endpoints)
    # The recorder and game use different clocks. Never turn disagreement
    # into an invented final interval or a zero-duration performance pass.
    delta = end-last
    elapsed = delta if delta >= 0 else None
    retained = [r for r in rows if last < r["elapsedSeconds"] <= end]
    engines = [r["gpuEnginePeakPercent"] for r in retained if r.get("gpuEnginePeakPercent") is not None]
    return dict(lastPresentSeconds=last, finalByChain=last_by_chain, observedUntilSeconds=end,
                endSource=source, secondsWithoutRecordedPresent=elapsed,
                exitCodeSeconds=observed, terminalSignalSeconds=signal,
                memorySamples=len(retained), gpuSamples=len(engines),
                zeroGpuSamples=sum(x == 0 for x in engines), secondsThreshold=limit,
                reviewRequired=elapsed is None or elapsed >= limit,
                limitation="Approximate clock alignment. A missing next present can reflect a recorder failure. "
                           "No interval added to frame statistics. Correlate with game and exit logs.")


def growth(rows, warmup=900, minimum=300):
    """Estimate a sustained rate after warmup, across the entire run and per field."""
    pairs = [(r["elapsedSeconds"], r["privateBytes"]) for r in rows if r["elapsedSeconds"] >= warmup]
    if not pairs or pairs[-1][0]-pairs[0][0] < minimum:
        return dict(available=False, samples=len(pairs))
    # Theil-Sen slope of one-minute medians. Equal time buckets avoid bias from
    # different poll rates. Individual samples and peaks are always kept as well.
    buckets = defaultdict(list)
    for t, size in pairs:
        buckets[int((t-warmup)//60)].append((t, size))
    points = [(statistics.median(t for t, _ in bucket), statistics.median(b for _, b in bucket))
              for bucket in buckets.values() if len(bucket) >= 3]
    if len(points) < 5:
        return dict(available=False, samples=len(pairs))
    slope = statistics.median((y1-y0)/(x1-x0) for i, (x0, y0) in enumerate(points) for x1, y1 in points[i+1:])
    rate = slope*3600/2**20
    return dict(available=True, samples=len(pairs), buckets=points, MiBPerHour=rate,
                flagAbove256=rate > 256, spanSeconds=pairs[-1][0]-pairs[0][0])


def memory_check(rows, session, start, duration):
    last = -1
    for r in rows:
        t = r["elapsedSeconds"]
        require(r["pid"] == session["pid"] and math.isfinite(t) and last < t <= duration+3 and
                abs(utc(r["utc"])-start-t) < 1, "wrong sample PID or clock")
        for k in ("privateBytes", "workingSetBytes", "gpuSharedBytes", "gpuDedicatedBytes"):
            require(k not in r or type(r[k]) is int and r[k] >= 0, "invalid memory counter")
        require("privateBytes" in r and "workingSetBytes" in r, "missing process samples")
        last = t


def awaited_coverage(rows, total, duration, requested, complete):
    """Sanity limits for the two-second poller, independent of release criteria."""
    times = [0, *(r["elapsedSeconds"] for r in rows), duration]
    max_gap = max(b-a for a, b in zip(times, times[1:]))
    chain = max(total.values(), key=lambda v: v["observedSeconds"])
    covered = chain["observedSeconds"]
    ok = (complete is True and abs(duration-requested) <= 2 and
          max_gap <= 5 and abs(covered-duration) <= 5 and chain["missingIntervals"] == 0)
    return dict(wholeDuration=ok, maxMemoryGapSeconds=max_gap, longestChainSeconds=covered,
                scope="Single capture. No concatenation across independent display chains or capture restarts.")


def review(root: Path, part="perf-01", *, memory_only=False):
    require(part in ("perf-01", "perf-02"), "unexpected capture name")
    path = root/part
    paths = [root/s for s in ("session.json", "before.json", "after.json", "process.json", "outcome.json",
                              "restoration.json", "stages.jsonl")]
    paths += [path/s for s in ("summary.json", "capture.json", "memory.jsonl")]
    if memory_only:
        require(not (path/"frames.csv").exists(), "frame capture present, use normal review")
        paths.append(path/"presentmon.log")
    else:
        paths.append(path/"frames.csv")
    session = json.loads(paths[0].read_bytes())
    trace = Path(session["hellforge_run"])/"backend"/"requests.jsonl"
    paths.append(trace)
    pins = {p.name: sha(p) for p in paths}
    case, before, after, process, outcome, restore = (json.loads(p.read_bytes()) for p in paths[:6])
    require(session == case and before == after and session["profile"] == "clonedivers-armory" and
            restore["settingsRestored"] is True and restore["profilesRestored"] is True,
            "unbound or unrestored QA session")
    require(process["created"] == session["created"] and process["process"] == session["pid"] and
            process["runId"] == outcome["run"] == trace.parents[1].name and
            process["events"][-1]["event"] == "terminated" and
            process["events"][-1]["code"] == outcome["processCode"], "wrong process exit")
    stages = [json.loads(line) for line in paths[6].read_bytes().splitlines()]
    meta, capture = (json.loads(p.read_bytes()) for p in paths[7:9])
    require(capture["pid"] == session["pid"] and capture["created"] == session["created"] and
            capture["presentMonSha256"] == PIN and all(meta.get(k) == v for k, v in capture.items()),
            "capture identity mismatch")
    frame_mode = capture.get("frameMode", "full")
    require(frame_mode in ("full", "presents") and meta.get("frameMode", "full") == frame_mode
            and stages[0].get("frameMode", "full") == frame_mode,
            "unknown frame route")
    require(stages[0]["event"] == "start" and stages[0]["assisted"] is True and stages[0]["ordinary"] is False
            and stages[0]["tier"] == before["pack"]["texture"] and stages[0]["mode"] == before["pack"]["mode"],
            "missing diagnostic marker or mismatched selection")
    start = utc(meta["startedUtc"])
    duration = meta["sampledSeconds"]
    require(utc(process["events"][0]["utc"]) <= start < utc(process["events"][-1]["utc"]) and
            0 < duration < meta["seconds"]+15, "invalid trace duration")
    fields = split_fields(stages, [json.loads(line) for line in trace.read_bytes().splitlines()])
    rows, _ = samples(paths[9])
    memory_check(rows, session, start, duration)
    require(memory_summary(rows) == meta["memory"], "memory summary mismatch")
    if memory_only:
        require(meta["complete"] is False and meta.get("frameError") and "chains" not in meta,
                "missing frame evidence not acknowledged by recorder")
        total = split = None
        times = [0, *(r["elapsedSeconds"] for r in rows), duration]
        coverage = dict(wholeDuration=False, maxMemoryGapSeconds=max(b-a for a, b in zip(times, times[1:])),
                        longestChainSeconds=None, scope="Memory only. No frame observations or FPS estimate.")
    else:
        total = frames(paths[10], session["pid"])
        require(total == meta["chains"], "frame summary mismatch")
        split = field_frames(paths[10], session["pid"], start, fields, duration)
        coverage = awaited_coverage(rows, total, duration, meta["seconds"], meta["complete"])
        split["terminal"] = presentation_tail(split.pop("lastByChain"), start, meta, process, rows,
                                              split["oneFps"]["secondsThreshold"])
    for f in fields:
        period = [row for row in rows if f["start"] <= utc(row["utc"]) <= f["through"]]
        f["memory"] = memory_summary(period)
        f["afterWarmup"] = growth(period)
        if "returned" in f:
            window = [r for r in rows if f["returned"] <= utc(r["utc"]) < f["returned"]+8]
            f["postReturn"] = memory_summary(window)
        for key in ("start", "through", "returned"):
            if key in f:
                f[key+"Seconds"] = round(f.pop(key)-start, 4)
    require(all(sha(p) == pins[p.name] for p in paths) and
            (not memory_only or not (path/"frames.csv").exists()), "evidence changed during review")
    return dict(qualified=False, session=session["session"], machine=before["machine"], match=before["match"],
                mode=stages[0]["mode"], tier=stages[0]["tier"], assisted=True, hashes=pins,
                extraScreenshots=stages[0].get("extraFrames"), exit=outcome["shutdown"]["reason"],
                sessionOutcome=outcome.get("outcome"), earlyStop=outcome.get("earlyStop"),
                complete=meta["complete"], trialFinished=stages[-1]["event"] == "finished",
                sampledSeconds=duration, requestedSeconds=meta["seconds"], memory=meta["memory"],
                coverage=coverage, memoryOnly=memory_only, frameError=meta.get("frameError"), frameMode=frame_mode,
                afterWarmup=growth(rows), wholeRun=total, fields=fields, frameBreakdown=split,
                limitation="Approximate ETW origin. Other includes transitions and two-second margins. "
                           "Growth across different scenes needs matched repeats. No hardware baseline inferred.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case", type=Path)
    parser.add_argument("--part", choices=("perf-01", "perf-02"), default="perf-01")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--memory-only", action="store_true", help="Retain missing-CSV failures as memory data only")
    args = parser.parse_args()
    result = review(args.case, args.part, memory_only=args.memory_only)
    save_once(args.out, result)
    print(result["session"], result["complete"], result["sampledSeconds"], result["exit"])
