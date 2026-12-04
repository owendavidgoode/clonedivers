# Bounded ordinary-input QA steps

`tools/forge-lab/manual_qa_step.py` is a local CLI for root's reviewed, one-step
gameplay. Implementation/testing did not invoke a live game, mailbox or input.
It uses existing `qa.active`, `Controls`, `PlayerInput`, capture, and
`mission_driver.face_waypoint` helpers. There are no new native hooks, objective
state edits, automatic fire, launches or cleanup actions.

Run from `D:/ClaudeWork/clonedivers-dev/tools/forge-lab`:

```powershell
uv run --no-project python manual_qa_step.py --trial TRIAL.json observe
uv run --no-project python manual_qa_step.py --trial TRIAL.json face 12 -34
uv run --no-project python manual_qa_step.py --trial TRIAL.json drive 12 -34 --seconds 5
uv run --no-project python manual_qa_step.py --trial TRIAL.json input W SHIFT --seconds 1
uv run --no-project python manual_qa_step.py --trial TRIAL.json capture --seconds 10
uv run --no-project python manual_qa_step.py --trial TRIAL.json codes
```

The explicit receipt must contain matching `pid`, `run`, timezone-aware
`landedUtc`, and a positive `observationBudgetSeconds`. This CLI never extends
that budget. It rejects future/expired timestamps and receipts already stopped,
restored or returned to ship. It requires available backend lifecycle/crash logs,
no recorded native crash, no accepted Mission/end, and state4 with a ready living
avatar. The guard runs before connecting and again before every physical input;
the ready/avatar check runs after the existing Controls adapter is connected.
Inputs must fit both remaining trial budget and command deadline.

Independent review reproduced a cached-trial gap: a stop marker written after
initial capture was ignored. The corrected guard re-reads the receipt bytes at
each boundary and requires the original SHA256. Any modification (including a
budget extension), deletion or unreadable receipt refuses further work; launch
a new explicit command after reviewing any intentional edit. Identity, logs
and time are rechecked after tactical reads too, preventing slow reads or an
end event during a read from permitting a stale input. The original receipt hash
remains the command's provenance; changed authorization is never silently adopted.

Drive accepts at most10seconds, moves in0.3second increments, and uses a2metre
arrival radius. Each turn uses the existing face helper with guarded reads and
inputs. It records `travel:true`; no combat/recovery/stim loop runs. It does not
call the old long-route `driver.drive`, which constructs unguarded inputs and
can outlast its deadline during recovery. A short step that reaches its deadline
before another safe movement fits returns a refusal with the saved observations;
that is a bounded stop, not proof of a blocked route or failed mission.

Input accepts at most3seconds and only W/A/S/D, SHIFT, SPACE, E, R, V, CTRL,
arrow keys and1–5. No arbitrary code, fire key J, mouse action, console key or
menu-transition key is accepted. Capture accepts at most20seconds and samples
health/tactical data plus full-client PNGs roughly every0.3seconds plus capture
and read overhead. It sends no player input. Codes captures once normally,
holds CTRL briefly, captures the displayed codes, and attempts CTRL release in
`finally`, including key-down/read/image failures. This is not code recognition
or automatic stratagem dialing.

Every command creates a unique directory under `<run>/manual-qa/` containing
`receipt.json` and numbered PNGs. The receipt records input arguments, exact
trial SHA256, PID/run, times, tactical states, images, result/refusal and errors.
Refusals before safe observation still save a receipt but do not force a live
capture. Capture success does not imply navigation/objective/asset acceptance.

Finite action bounds are checked around synchronous existing calls; telemetry,
OS capture or input transport latency is not a hard realtime guarantee. No new
action starts after a detected transition, crash, expired budget or deadline.
Already-held input uses the existing PlayerInput release behavior; codes always
attempts release. A physical release failure is saved as an error and must be
reviewed before more runtime work.

Offline tests: `uv run --no-project python -m unittest test_manual_qa_step -v`.
Saved result: `D:/ClaudeWork/qa/v230-holistic/manual-qa-step-tests.log`.
Updated result: `D:/ClaudeWork/qa/v230-holistic/manual-qa-step-tests-v2.log`:
**17 tests passed**, including the independent review's three terminal-marker
subcases, deleted/invalid/extended receipts, and expiry/mission-end during reads.

Follow-up source review reproduced `face` returning `aligned:false` while the
command still reported completed/exit0. It now refuses nonconvergence. The
18-test suite passed in `manual-qa-step-tests-v3.log`; the failing reproduction
is `manual-face-nonconvergence-before.log`. The crash adapter now reuses the
shared complete-log streaming reader; its focused saved-text test passed in
`manual-crash-adapter-tests.log`. No runtime inputs were used for these checks.

## Run52 timing correction

Saved manual receipts `20261130T165746-7e146875f645` and
`20261130T165750-4ed0215f0ca3` showed the old3s face deadline expiring during
normal reads/turning, and the old input3s+2s total expiring at final capture
after movement was sent. Those historical refusals do not mean no input occurred.

Face now has a10s total ceiling including setup and observation. Other commands
allow up to5s setup; input/drive/capture have total budgets of requested seconds
plus8s (5s setup +3s observation allowance). Observe/codes total8s. Drive and
capture activity windows start after initial observation, still capped at10s
and20s respectively. A single physical input remains capped at3s. Original
trial lifetime/budget and every lifecycle guard remain mandatory throughout.

Every physical action is now saved before and after sending, including key
releases. `inputActionsSent`, `inputMayHaveOccurred`, `actionCompleted`, phase,
and `postObservationComplete` distinguish movement from subsequent evidence.
An error/refusal after an attempted nonrelease input returns **partial**,
never the ambiguous pre-input refusal status. CLI output includes these fields.
CTRL release runs even if saving its receipt would fail. Setup/capture/OS latency
remains synchronous and is not a hard realtime guarantee.

Focused timing regressions are in `manual-qa-step-timing-tests.log`; they cover
normal slow reads,3s movement plus capture, post-input mission end, and receipt
failure during mandatory release. No new live input was performed by this fix.

Subsequent independent review reproduced another boundary gap: a slow intent
receipt write, or a trial stop written during it, could invalidate the preceding
guard. Input now persists a `pending` intent, performs its full guarded read
after that write, and then sends without another intervening write. Refusal
there records `not_sent`; actual/uncertain attempts remain distinguishable.
Mandatory CTRL release bypasses both guard and pre-release persistence. The
older duplicate pre-write tactical read was removed to preserve the short step
budget; the complete check immediately before input remains. **24 tests passed**
in `manual-qa-presend-save-after.log`; the three reproduced failing subcases are
retained in `manual-qa-presend-save-before.log`.

Post-focus integration: PlayerInput's optional `before_send` callback now repeats
the manual step's full guard after focus acquisition and immediately before
gameplay input. This closes the gap where session lookup/refocusing could consume
the deadline or observe a concurrent Mission/end/trial stop after the outer check.
Cleanup releases remain unconditional. The parent authorized activation at a safe
import boundary; no runtime calls were made by the source agent. Actual-source
verification passed 25 offline tests, including four new delay/end/stop/healthy
subcases, in `C:/Users/goode/Clonedivers-QA/manual-postfocus-activated-tests.log`.
The permanent regression is `tools/forge-lab/test_manual_qa_postfocus.py`.
