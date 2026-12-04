# G40 withdrawal banner and offline lifecycle review

G40 remains reproduced but unresolved. No owned withdrawal-widget/reset source
was identified, and no speculative HUD hide/reset or new native hook was added.
No staged artifact, runtime process, timer, health, ammo, objective state or
release pin was changed by this review.

## Saved evidence

Run1: `D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261128-165438-mods-hellforge`,
Forge session `5ea1e15fe7ec4fa8932e704f8fb55a8b`.

| Evidence | UTC | Selected mission | Visible banner |
| --- | --- | --- | --- |
| `observations/actual-kit-ground.png` |23:13:42.449271|planet157, territory387, D1; Extract Intel / Retrieve Keycard|withdraws in00:45|
| accepted Operation/Abandon body |23:13:59.682|operation4|abandon acknowledged|
| physical B receipt |23:16:08|next standard briefing|ordinary Ready input|
| accepted Mission/Start body |23:16:10.835|planet159, territory60, operation5|new mission started|
| `observations/standard-landed.png` |23:16:41.686814|planet159, territory60, D1|withdraws in00:27|
| `observations/fuel-base.png` |23:28:53.055603|same standard mission|withdraws in00:27|

The two standard images are731.369seconds apart. The first shows both Destroy
Stockpiled Ammunition and Destroy Fuel Reserves; the later image shows ammunition
completed and fuel outstanding, plus stratagem controls. This supports a stale
visible banner across real gameplay, rather than a static duplicate screenshot.
The prior45seconds and later27seconds differ by roughly the time until abandon,
consistent with a stopped prior-mission display; this is an inference, not a
read of the native widget's retained state.

The standard launch used ordinary B and an accepted backend start, so this
instance cannot simply be dismissed as no Mission/Start. Abandon came through
the harness host-abandon path, not a demonstrated physical pause-menu selection.
The run also contained native board/briefing selection and inherited Total War /
constant SEAF host settings, as the ledger records. Their causal contribution
has not been isolated. Subsequent standard launches in other processes do not
test this same-process commando→standard transition.

Evidence JSON, image SHA256s, exact times and limitations:
`D:/ClaudeWork/qa/v230-holistic/g40-withdrawal-source-review.json`.

## Source boundary

- Current Clonedivers mod source and VPM components contain no identified
  withdrawal-banner state machine, widget ownership or abandonment reset.
- `starwars_localization.c:SwTextDetour` supplies a string-table lookup and
  forwards misses. It contains no withdrawal/countdown cache or reset. This
  does not qualify every localized resource, but provides no concrete state
  defect to patch there. Suppressing the warning string would conceal both
  stale and legitimate withdrawal warnings rather than repair lifecycle.
- Reviewed HellForge0.1.58 `difficulty_countdown.c` documents mission-local
  HiveMind duration deltas and level-specific display values; it explicitly
  leaves shared definitions unchanged. The captured failing transition was D1.
  No source evidence identified that added-level duration code as the banner's
  stale-state owner, and no gameplay timer change was attempted.
- Harness `squad_abandon` calls the existing guarded host-abandon entry once;
  `leave` waits for ship/settled state. It has no qualified banner reset API.
  A synthetic fake that merely clears a newly invented banner variable would
  not reproduce or fix the native defect and was not added as a passing test.

Useful future live discriminator, under root runtime ownership: in one process,
ordinary UI selection/Ready into an actual commando-family mission; capture its
running withdrawal warning; ordinary pause-menu abandon; ordinary standard
selection/Ready; compare the top banner and actual mission timer. Keep all other
settings fixed and require a correct normal withdrawal case too. Do not reset
or freeze timers, force mission completion, hide the widget globally, or reopen
the stopped binary/native-hook investigation to manufacture acceptance.

## Harness lifecycle regression verification

Source/fake-state suites were broadened once because fixture/briefing/cursor
handling changed. They cover exact catalogue identity, active-operation refusal,
ordinary-entry observation, source receipt persistence, missing/invalid drops,
process exit, ship/loading/spawn tactical states, signed health, input releases,
mailbox interprocess ownership, mission-end input stops, navigation recovery,
and failed-run evidence. No binary image/prologue qualification tests ran.

- `harness-lifecycle-source-tests.log`:60tests,59passed and1Lua fixture skipped
  because the first environment path pointed at `D:/HellForge/bin/lua51.dll`.
- `harness-lifecycle-lua-followup.log`: the sole skipped tactical Lua test passed
  after using the actual `D:/HellForge/game/bin/lua51.dll` with the existing
  external Lua runner. It executes local source fixtures outside the game.
- `forge-lifecycle-source-tests.log`:20/20passed for mission driver, fixture
  selection and session-report evidence handling.

Result: **80 unique tests passed**, no unresolved test failure and no further
evidenced lifecycle defect found in this review. These tests do not validate the
game's unexposed G40 banner state or claim its reset is fixed. Runtime remained
owned exclusively by root throughout; no game mailbox or physical input was sent.
