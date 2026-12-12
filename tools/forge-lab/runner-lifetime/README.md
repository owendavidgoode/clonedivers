# R03 · Session retirement regression

This fixture targets HellForge 0.5.0-beta engine 0.1.58 at commit
`2436b97483f1ff277ad204ee06b6c2ab4e843efc`. The review patch stays outside
the upstream checkout. It only changes how the Windows observation and
cleanup paths obtain final status and how diagnostic files are copied.

## Evidence

The archived quit032-01 process watch saw a provisional zero at
03:47:02.691026 UTC on December 12, 2026. The status changed to
`0xB7520003` about 63 ms later. The watch recorded termination about 532 ms
after the first zero. The session outcome reported zero, a runner intervention
and an engine log error. These timestamps measure observations. They do not
locate the exact instant of handle signaling or prove which component caused
the final status.

The fixture replays both that error and a counterpart where retirement finishes
cleanly. A separate hidden .NET child exercises an actual Windows handle.
A writer holding a real file open reproduces the old sharing failure. Tests
cover temporary and persistent exclusive locks, later files, the scrub callback
and preservation of an existing primary failure.

Two later private tests used the same engine source, companion files and
backend digest with a managed development runner. The ship-only test
observed a zero status 929 ms before Windows confirmed the exit. The
post-mission test exhausted the original three-second wait, recorded
the timeout and required a job stop. The process status changed from
zero to `0xB7520003` after 3.122 seconds. This stopped run cannot tell
us when a natural exit would have completed. Both copied logs, restored
settings and left the installed runner unchanged.

## Behavior under review

- Treat `HasExited` as an early hint. Use bounded `WaitForExit(int)` on the
  process handle and refresh the cached code after signaling. A retiring
  process gets at most one 12 s grace interval across observation and cleanup.
  The result records elapsed wait time in `gameExitRetirementWaitMs`.
  Running processes and immediate stops receive no additional wait. The job
  remains supervised and existing stop limits still apply.
- A timeout records `gameExitWaitTimedOut` and `gameExitCodeError`. A later
  signal can provide the final code without removing the timeout evidence.
  A missed signal never produces an inferred zero.
- A preparation failure also checks the process handle before saving its
  status. An early hint leaves the exit field empty for the final cleanup
  observation. This path never waits for grace or replaces the first failure.
- Read a bounded snapshot of each preselected engine log with writer sharing.
  Sharing and lock errors receive up to five 50 ms retries across the entire
  collection. Other files can still be copied after an error. Retain the first
  `engineLogError`, count failures and list successful copies separately.
  Existing selection and privacy transformations remain in the caller.

## Separate launcher evidence

The launcher retains the observed handle until it signals. A provisional
zero is inconclusive even if the job count is absent. If the main receipt
is unreadable or stale, a separate recovery receipt can preserve the
confirmed result without overwriting the first file. Both require the
matching run, PID and session start, and a creation time inside the session.
An unreadable pair cannot certify a clean exit.

A standalone Windows process with delayed cleanup reproduced the timing
gap between a provisional exit status and a signaled process. The two
Commandos title trials also showed intervals of about 1,225 and 576 ms
before termination. Neither observation establishes how the game would
have exited with a different runner.

## Reproduce on Windows

Use PowerShell 7 and a fresh output directory outside all Git worktrees. The
local feed must contain `sharpcompress.0.50.7.nupkg`. The default is the
corresponding package directory under the user's NuGet cache.

```powershell
./Reproduce.ps1 -EngineRepo D:/ClaudeWork/hellforge-engine-0158 `
  -Work D:/ClaudeWork/clonedivers-2.4-qa/persistent/runner-fix/new-run `
  -Sdk D:/ClaudeWork/empire-forge/tie-prerequisites-astra/dotnet-10.0.403
```

The script archives the exact commit, applies the patch inside that copy,
builds the complete managed session project, then runs a separate test assembly
linked to the same helper. Inspect `receipt.json`, `build.log`,
`fixture-build.log` and `tests.log` in the output directory. No game or
HellForge session is started. NativeAOT publication and live session
qualification remain separate. This patch has no effect on installed runners.
