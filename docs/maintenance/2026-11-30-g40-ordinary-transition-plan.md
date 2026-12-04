# G40 ordinary commando-abandon transition — prepared only

No runtime action, staging, source fix or HUD hook was performed. G40 remains
open. This plan implements the existing ledger acceptance: commando abandon →
standard mission clears the stale warning, while legitimate withdrawal remains
functional. “Commando” here is the actual mission family, not switching the
installed overhaul into Commandos mode.

## Reuse and scope

Smallest opportunity: after root completes the run57 FRV evidence, return to
ship ordinarily **without quitting the game**, then keep the same PID, backend
session, installed files, wearer and host options for the transition below.
Record the FRV activity as ended before starting a separate G40 observation
receipt; do not extend the FRV900-second authorization or reuse its audio inputs.
If root has already quit/restored57, this same-process opportunity is gone; use
one later isolated session for the whole G40 chain.

Run57 explicitly excludes Chaos. That supplies a useful ordinary-input
discriminator, but it is not an identical reproduction of run1, whose settings
included Total War/constant SEAF and native board/briefing/host-abandon paths.
Do not change those settings halfway through the chain to chase a result. A
negative result narrows this configuration; it does not establish a code fix.

Use one bounded read-only catalogue observation of the current visible planet
and D1. Declare an actually available commando-family mission and an actually
available standard mission from that saved catalogue before selection. Prefer
the current reachable planet/operation; inspect ordinary briefing title, family,
duration and terrain. Save exact planet/difficulty/operation/mission/type/seed/
tags for both. Do not assume historic planet157/mission387 or planet159/mission60
still exists, or assign a commando type from an unverified numeric guess. If the
needed family is absent, report unavailable and stop; no reroll/navigation loop.

## Root sequence and evidence

| Step | Ordinary action | Required observation and saved evidence |
| --- | --- | --- |
| 0. Baseline | At settled ship after FRV, capture the screen and current identity. | Same PID/backend/session; installed and disabled-mod receipt unchanged. Save current accepted backend-event position as the start of this G40 segment. |
| 1. Commando selection | Ordinary galaxy operation/mission selection and pod entry. Review terrain, choose cursor ordinarily, confirm and select loadout ordinarily. | Exact fixture read-only verification plus real terrain/family/duration/footer screenshot. Actual four UI slots reviewed before a separate Ready; saved `inspect.stratagems` alone is insufficient. |
| 2. Commando start | Ordinary Ready; wait for actual control. | Accepted `Mission/Start` for the declared fixture, landed timestamp, healthy player control, screenshot of mission timer. No forced objective/timer changes. |
| 3. Warning active | Ordinary safe play/wait until the destroyer withdrawal warning genuinely appears. | Two full HUD screenshots about5–10seconds apart, with visible warning value decreasing and current mission timer. Record both values/times. If warning never appears within the declared bound, the reset trigger was not exercised. |
| 4. Ordinary abandon | Before that warning reaches zero, open pause, visually identify **Abandon Mission**, select and confirm its actual prompt. | Screenshot of pause selection, confirmation and return to settled ship. Save physical input receipts and accepted `Operation/Abandon`/other emitted lifecycle records; record an emitted `Mission/end` if present, but do not manufacture or assume it. Do not substitute `squad_abandon` or `deployer.leave` for this discriminator. |
| 5. Standard selection | In the same process, select the already declared standard fixture through ordinary UI; review drop and actual loadout slots, then separate Ready. | Same PID/backend session; accepted new `Mission/Start` with the standard fixture. Verify actual family and mission timer independently of any stale display. |
| 6. Reset observation | At control, then approximately10 and30seconds later, capture the whole HUD; a short ordinary movement can distinguish real gameplay from a frozen frame. | Standard mission timer progresses normally. The prior commando withdrawal warning/value must not persist when the new mission is not actually in its own withdrawal phase. Capture top banner, objectives, timer and stratagem panel in each image. Do not wait12minutes merely to duplicate the old frozen27-second observation. |

Suggested evidence names: `g40-ship-baseline`, `g40-commando-briefing`,
`g40-commando-landed`, `g40-warning-a`, `g40-warning-b`, `g40-pause-abandon`,
`g40-abandon-confirmation`, `g40-returned-ship`, `g40-standard-briefing`,
`g40-standard-landed`, `g40-standard-plus10`, `g40-standard-plus30`.
Every image needs its timestamp, SHA and exact run/fixture context; plain backend
request/result excerpts and input receipts accompany them. No native widget
state is exposed by the supported harness, so screenshots are the banner truth.

## Finite decisions

These are proposed experiment bounds, not newly invented product requirements:
reserve at most10minutes from the commando landing to the warning/abandon, the
existing bounded transition/load waits, and60seconds of standard-world review.
Prefer a genuinely short commando fixture whose displayed duration fits that
bound. If actual duration/state makes the trigger unavailable in time, preserve
partial evidence and stop rather than speeding the timer or extending blindly.
Stop earlier on death, lost control, native fault, unexpected mission end or
unreviewed UI. A failed ordinary selection/Ready must be reconciled explicitly;
do not repeat the input automatically.

- **Reset failure reproduced:** a running commando warning was observed before
  ordinary pause-abandon, the standard mission received an accepted start, and
  its earlier warning/value remains while the new timer/gameplay advances.
- **This transition passes:** the same prerequisites are recorded and the old
  warning is absent in the new mission outside its own legitimate withdrawal
  window. This is scoped to the exact configuration and ordinary path.
- **Inconclusive:** no actual commando warning before abandon, no accepted new
  start, a restart between missions, ambiguous family/timer, or incomplete HUD
  evidence. Ship return alone is not a reset test.

The existing normal-withdrawal requirement remains separate. An already saved
qualified normal case may satisfy it; otherwise, in a separately declared short
mission with enough natural remaining time, observe the legitimate warning
count down through withdrawal and its visible support/timer behavior. Record
what happens, including any continued effects already in flight; do not infer
all stratagem semantics from a single button. The running pre-abandon warning
alone does not prove the actual withdrawal event. Do not wait out a standard
40-minute mission solely to close this control, and do not globally hide the
warning to manufacture a pass.

## Source/evidence boundary

The saved run1 evidence has warning00:45, accepted abandon, accepted standard
start, then warning00:27 frozen across731.369seconds of actual standard gameplay.
Its abandon was the harness host-abandon path, not proven pause-menu input.
`2026-11-30-withdrawal-lifecycle.md` and
`D:/ClaudeWork/qa/v230-holistic/g40-withdrawal-source-review.json` retain exact
screenshots, event times, hashes and source limitations. Reviewed mod/localization
source contains no identified owner of this withdrawal-widget reset. No
concrete source fix is justified by this plan; a live outcome should be recorded
before further diagnosis. Normal root cleanup/complete restoration follows the
whole chain, preserving all FRV and G40 evidence.
