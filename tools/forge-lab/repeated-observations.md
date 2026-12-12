# Repeated D12 observations

Use the short four-visit schedule for a 30-minute R04 diagnostic or the twelve-visit schedule for a continuous 90-minute endurance observation. Keep every assisted case separate from progression, human input, terminal reviews and multiplayer evidence. No second launch can fill a gap in the original case.

## Before a run

Register the pack, tier, build, mode, exact changed component and its comparison, schedule, machine and display settings. Use a fresh invitation-only fixture and its launch-bound process record. Retain the hashes of the private adapter, recorder and caller. Store a separate idle observation for at least 30 seconds immediately before launch. Start the system observer against the original process handle and that idle control. Keep a failed case under its original name.

## Measurement

Use one application-present capture per run. Only the presents route accepts 5,400 seconds. The short schedule requests ship returns at 422, 862, 1,302 and 1,742 seconds. The longer run uses those same offsets within three consecutive 1,800-second blocks of the same launch. Hold on the ship through the first eight seconds of the next block. A late field cannot borrow time from another one. Allow at least 240 seconds in each field.

Record the board draw, actual landing, one scheduled abandon, and confirmed ship state per field. A natural end, interruption, unexpected actor retirement, missed recorder window, or missing receipt invalidates the complete schedule. Preserve the prefix for diagnosis. Do not issue a debrief click to make a failed schedule continue.

## Review

After process exit and restoration allow the system observer to finish its five-minute trace. These commands are offline and expect a new output path.

```sh
python -B diagnostic_revisits.py CASE --minutes 90 --out TIMING.json
python -B retirement_review.py CASE --idle IDLE --out MEMORY.json
```

The long cadence rejects display-chain changes, capture restarts and missing frame intervals. Keep each field's frame percentiles, stalls and post-return private readings. Report the warm-window growth estimate alongside planet and mission changes. Keep physical availability, total commit, GPU counters and kernel pool deltas separate. Compare only matching cases and retain unmatched draws. The system review checks the original process identity, idle and exit chronology and the raw observations used in the summaries. Background activity, orphan processes, hardware comparability and the frozen gate decisions require their own review.

## Slow frames

A count of consecutive frames taking at least 900 ms can miss a single long freeze or an uneven burst. The frame report also records the first continuous span averaging at most one application present per second over at least three seconds, using the threshold in criteria-v1.json. Read `frameBreakdown.oneFps` for the whole chain and for each phase. A gap starts a fresh observation. An interval across a field boundary remains in the whole-run results. Only intervals completely inside a field with the defined clock margin count toward that field. Inspect the original timestamps and all stalls. A presentation trace cannot establish whether the scene rendered correctly or why a slowdown occurred.
