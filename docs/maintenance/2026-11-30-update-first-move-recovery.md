# Launcher rollback preservation on failed update

Review of the current self-update path found a concrete data-loss edge: Swap
deleted the previous `.old.exe` before attempting to rename the running/current
executable. A sharing lock on the current executable made that first rename fail,
leaving the installed launcher unchanged but discarding the previous rollback.
The isolated Windows fixture reproduced six passing existing checks and one
failure before the fix.

`SelfUpdate.Swap` now moves the previous rollback to a unique same-directory
`.retained` path until both swap moves succeed. Either move failing restores the
current executable where possible and then restores the previous rollback. If
recovery itself fails, retained copies remain on disk; they are not discarded.
Successful swaps still leave the replaced current launcher as `.old.exe`.

All ten focused recovery assertions pass with zero warnings/errors. Coverage
includes missing/empty inputs, successful updates with and without a previous
rollback, first/second move sharing failures, locked previous rollback and absence
of temporary retained files after successful recovery. This uses real filesystem
sharing locks in isolated C fixtures, not a live launcher or installed game.

Source, assembly and all before/after log hashes are in
`C:/Users/goode/Clonedivers-QA/update-first-move-review/review.json`.
Canonical-cache and appearance-intent guards were also read; no additional
concrete defect was established and those files were not edited. No broad suite,
runtime update, publication or pin promotion was performed. A process crash or
sharing failure during recovery may leave a `.retained` copy for recovery;
automatic orphan deletion is deliberately outside this change.

## Startup cleanup overlap found in follow-up review

Root identified a second reachable edge: startup scheduled `CleanupOld` before
constructing the UI, and its twenty delayed attempts kept deleting the shared
`.old.exe` name. A new update in the same process could replace that name before
a delayed attempt. The single-instance mutex and host operation guards do not
serialize this background task with `Swap`.

A deterministic isolated Windows fixture locks the previous file, pauses cleanup
at its first retry using an internal awaitable delay seam, releases the lock,
performs a real swap, then resumes cleanup. Before the fix, the newly created
rollback disappeared (ten passing controls, one failure).

Cleanup now synchronously moves its own previous file to a unique `.cleanup`
name before its first await and before the UI is created. Delayed deletion retries
use only that captured name. If capture is locked, the old file is retained for a
later startup/update; the shared filename is never retried. No mutex was added.
All twelve focused controls pass, with zero warnings/errors. Persistent cleanup
failure may leave a harmless uniquely named copy.

The later source/assembly/log hashes are in
`C:/Users/goode/Clonedivers-QA/update-first-move-review/cleanup-race-review.json`;
the earlier first-move-only receipt is preserved. No broad tests, runtime update,
shipping publish or release-pin change was performed.
