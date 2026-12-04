# Mission driver stop-boundary review — 2026-11-30

Offline source fix in `tools/forge-lab/mission_driver.py`; no live game actions.
Fixture/navigation agent confirmed ownership was available. Manual QA's existing
trial, alive-avatar and per-step safeguards remain unchanged.

The driver's duration and accepted Mission/end checks formerly ran only at the
outer loop. Two deterministic regressions reproduced unauthorized continuation
relative to that requested step boundary:

- A tactical read returned after the drive deadline; the driver still sent a
  0.7-second W+Shift burst.
- Mission/end arrived while aiming; the driver still sent a 1.1-second fire burst.

`_DriveBoundary` now surrounds the driver's existing tactical reads and each
input, including nested alignment, recovery, stim, reload and fire actions.
Deadline and accepted mission-end checks run before/after tactical reads and
before physical inputs. Deadline is checked again after the backend trace read.
The input reservation includes PlayerInput's release/settle period: requested
duration plus .15 seconds for perform, or plus .3 seconds for fire's conservative
raw-mouse aim and settle path. There is no attempt to fit an incomplete recovery
or shortened firing sequence into the remaining time. Internal stops retain the
accumulated result and return `timeout` or `mission-ended`; other exceptions keep
the existing failed-result and snapshot handling.

The requested duration now starts before constructing input/control helpers.
Shared `face_waypoint` and `aim_at` signatures remain unchanged, so the manual
CLI continues to use its separately qualified guard. The change adds no native
hooks, equipment writes or new telemetry. Physical inputs already in flight are
not asynchronously interrupted by these boundary checks, and a blocking backend
or OS call can still delay function return. The fix prevents subsequent inputs
from using an expired check; it is not a hard real-time scheduler.

Evidence is on C: because D: space was constrained. No backup files or relocation
operations were touched:

- `C:/Users/goode/mission-driver-boundary-before.log`: original source, 16 tests,
  two failures establishing the movement/fire continuations above.
- `C:/Users/goode/mission-driver-boundary-after.log`: both reproduced cases fixed,
  all 16 tests pass.
- `C:/Users/goode/mission-driver-boundary-final.log`: 19 tests pass, including
  recovery alignment exhausting the remaining budget, full-fire reservation
  with a positive control, and slow backend boundary reads.
- `C:/Users/goode/mission-driver-manual-regression.log`: 24 tests pass for the
  existing manual QA step/review suites; those implementation files are unchanged.
- `C:/Users/goode/mission-driver-boundary-review.json`: source hashes and counts.

Commands from `D:/ClaudeWork/clonedivers-dev`:

```powershell
uv run --offline --no-project --python 3.13 --with pillow python -m unittest discover -s tools/forge-lab -p test_mission_driver.py -v
uv run --offline --no-project --python 3.13 --with pillow python -m unittest discover -s tools/forge-lab -p 'test_manual_qa*.py' -v
```

Tests use fake clocks, mocked controls and temporary evidence files. No Linux or
game runtime acceptance is implied. This review does not establish a combat AI
improvement, shorter mission time, enemy kill, safe line of fire, or path around
the failed D12 approaches. Existing travel mode still suppresses firing, active
combat uses bounded aiming and bursts, and objectives still require actual
ordinary gameplay/backend completion evidence.

## Follow-up: recheck after input focus (activated)

Fixture/navigation peer review identified a second timing window: the adapter's
`_focus()` runs after the caller's boundary check and can take time in process
lookup/refocusing. Two new fake-clock cases reproduced an actual W press after
focus either exhausted the deadline or observed Mission/end.

Validated candidates are held at
`C:/Users/goode/Clonedivers-QA/player_input-postfocus-candidate.py` and
`C:/Users/goode/Clonedivers-QA/mission_driver-postfocus-candidate.py` so root can
choose a source-import boundary during run53. The live implementation files were
not changed during candidate testing. The callback contract is
`perform(..., before_send=callback)` and `fire(seconds, before_send=callback)`;
the callback receives hold/settle reserve and may raise to refuse input. It runs
after focus immediately before each gameplay press or movement send. The driver
supplies its existing deadline/mission-end check. Cleanup releases deliberately
bypass the callback, so a refusal between keys or after aim preparation cannot
strand earlier held controls.

`C:/Users/goode/mission-driver-postfocus-before.log` retains the two reproduced
continuations. `C:/Users/goode/player-input-postfocus-before.log` retains the
unsupported-new-API failures against the old adapter.
`C:/Users/goode/postfocus-candidates.log` records **30 PASS** using source loaded
in memory: ten adapter tests plus twenty driver tests. Existing release-failure,
focus-loss and failed-partial-press cleanup tests still pass; new tests cover
guard refusal between keys, before mouse movement, during raw aim preparation,
and before keyboard-alternative fire. No game, real SendInput, or native hook was
used. This narrows the check-to-send window; it does not claim OS real-time
guarantees or prevent every event occurring during an already-held input.

Root subsequently provided an explicit safe import window with no input script
active. Both validated candidates were copied into their owned source files:
`D:/ClaudeWork/clonedivers-lab/holistic-harness/hd2h/player_input.py` and
`D:/ClaudeWork/clonedivers-dev/tools/forge-lab/mission_driver.py`. Fresh tests
against those actual source files passed **10 adapter + 20 driver tests** in
`C:/Users/goode/player-input-postfocus-final.log` and
`C:/Users/goode/mission-driver-postfocus-final.log`. Default `before_send=None`
keeps existing unguarded callers compatible. Root received stable-source
confirmation before its next import. Manual QA integration belongs to the
fixture/navigation agent and is a separate candidate; this activation did not
silently change its behavior or any package pins.
