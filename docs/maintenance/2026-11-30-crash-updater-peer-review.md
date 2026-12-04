# Independent crash-triage and updater review

Reviewed the release agent's bounded-log diagnostic and updater preflight fixes.
Work used source, synthetic textual log/result fixtures and disposable filesystem
fixtures only. No game, native executable, crash dump, staging or deployment was
accessed for this review. Existing dirty changes were preserved.

## Reproduced diagnostic defect and correction

The documented quit fault is an access violation (`c0000005`) at the supported
build's address. Detailed triage accepted any crash at that address. Both launcher
and detailed triage also exempted a separate engine exception there by location
alone. Two synthetic scenarios reproduced three failed assertions:

- Modloader `c0000409` at the known address: launcher status correctly retained
  failure, but detailed triage incorrectly called it the known quit fault.
- A documented modloader quit plus engine `[Crash] Integer divide by zero
  (c0000094)` at the same address: both classifiers incorrectly softened it.

`CrashTriage.HasKnownQuitFault` now retains the address check and refuses explicit
different native exception codes. Both relevant classifiers use this check,
including status-notice classification. Existing same-fault engine/modloader,
supported-build scope, unrelated crash, long-log, privacy, GPU/memory, malformed
exit JSON and normal-stop cases remain intact. This is a diagnostic correction,
not a repair or diagnosis of the native crashes themselves.

Evidence under D:/ClaudeWork/qa/v230-holistic:

- peer-quit-exception-before.log:3 failed assertions retained.
- peer-quit-exception-after.log:74 focused diagnostic assertions PASS.
- crash-updater-peer-review.json: exact source hashes and evidence paths.

## Updater recovery

No new production updater defect was reproduced. Added two focused fixtures:
an empty current executable must preserve the valid old copy and downloaded
replacement; a successful swap must place the downloaded bytes at the executable,
retain the exact replaced current bytes as `.old.exe`, and consume `.update.exe`.
All6 updater checks pass, including prior missing-current, missing-download,
empty-download and real second-move sharing-lock rollback cases. Results:
peer-update-recovery.log. SelfUpdate production code was not changed by this
review. Real self-update/Downloads/Windows/Linux release acceptance remains open.

Both focused commands use the existing local .NET SDK10.0.403 with
DOTNET_ROLL_FORWARD=Major and `--no-restore`; no SDK/runtime installation occurred.
The test project runs with `--crash-diagnostics-only` and `--update-recovery-only`.
The full release suite was not repeated, and known candidate/release-pin
mismatches were not modified. Diff whitespace checks pass for edited source/tests.
