# No-history triage consumer fix

Root corrected the no-history triage branch to retain an unknown exit code and a
neutral summary. Independent consumer review found that its remaining `Clean`
classification still printed a clean-session support report and allowed both host
completion paths to coerce the unknown exit to0 for telemetry.

The complete fix appends `CrashKind.NoSession` without changing prior enum ordinals.
Null/no-history support reports now say that no session record is available, including
the empty-log tail. Windows and Linux hosts return before completion-report creation
for that classification and do not show it as an unexpected-crash home warning.
The shared completion dispatcher also refuses it, even with an inconsistent upload
flag. The published telemetry schema remains unchanged. Existing real clean exits,
known quit faults and actual crash paths retain their distinct behavior.

Evidence is in `C:/Users/goode/Clonedivers-QA/no-session-consumer-fix-review.json`:

- Ten focused consumer checks passed. The exact former `Clean`/null result tuple
  reproduces the clean-report and completion-dispatch ambiguity; `NoSession`
  produces neither session nor crash HTTP calls through the in-memory fake handler.
  Recorded clean and unexpected-crash controls still dispatch correctly.
- All76 focused crash-diagnostic assertions passed, including root's two no-history
  cases with the added explicit classification requirement.
- Windows test compilation and Linux Forge compilation passed with warnings as
  errors. The initial CLI test wrapper used `await` inside synchronous Main; its
  compile failure is retained, and the established synchronous-await pattern fixed it.
- The scoped source diff check passed. Source and log hashes are in the receipt.

The host shared dispatch guard was tested with the fake sender and its call sites
reviewed; no live UI host, game, IPC, network upload or Linux runtime was exercised.
Earlier published/review binaries were not replaced by these builds. No release pins,
feeds or deployment changed. The new focused checks also run in the normal core suite.

## Broad regression and direct-upload peer follow-up

The subsequent frozen-source Windows sweep passed 2,923 assertions and retained
exactly the three existing unreleased-pin mismatches (Chaos r8 source metadata,
embedded localization 0.2.1, embedded Chaos 0.5.2). The Linux suite passed all 290
checks on the Windows host. Both builds had zero warnings and errors. These are
source fixtures, not native Linux or gameplay acceptance.

Root's follow-up review identified the public `SendCrashAsync` overload without
its optional triage guard: a report constructed with `CrashClass=NoSession` still
reached the fake HTTP sender. Two added controls reproduced that defect. The
method now rejects `NoSession` case-insensitively alongside Clean/HarmlessQuit;
all 12 focused consumer assertions pass after the fix, with a clean warnings-as-errors
build. The broad sweep preceded this final small guard delta and was not repeated.

Exact source, test-binary and log hashes, before/after evidence and failure-set
comparison are saved in
`C:/Users/goode/Clonedivers-QA/no-session-broad-review/regression-receipt.json`.
No shipping publish, deployment or release-pin change was performed.

### Later melee source version — anticipated pin delta, not a measured sweep

The recorded 2,923 passes/three mismatches precede the Dedicated Melee Slot
source manifest change to `1.5.2-clonedivers.6`. The r17 embedded artifact remains
`1.5.2-clonedivers.5`. Source review of the exact version comparison in
`Milestone2Tests.cs` therefore anticipates a fourth intentional unreleased-pin
mismatch on a future rebuilt suite. No broad suite was rerun for this Lua/package
change; do not present four as a measured failure count. Release pins remain unchanged.
