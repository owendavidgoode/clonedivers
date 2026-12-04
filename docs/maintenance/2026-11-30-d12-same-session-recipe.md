# D12 ordinary completion in the existing run52 session

Prepared offline from source and saved evidence. No game query, input, staging,
launch, catalogue reroll or mission completion was performed by this preparation.
The live root owns all actions below. No current D12 fixture is assumed.

Subsequent root observation: the actual saved current fixture is planet100/D12,
operation91/record99, mission65/type85, seed3468407709, tags[1,4]. Ordinary board
selection was verified. Its visible mission card shows72minutes, so root recorded
a prelaunch **5400s** observation bound and rationale in the separate D12 trial.
That recorded bound supersedes the initial2700s scaffold below for this fixture;
no game mission timer was changed. Do not reset this trial to the initial default.

## Policy and choice

Declare planet100 only, difficulty12, family priority **85 flag, then89 upload**,
outdoor region tuples exactly `[1]` or `[1,4]`. This avoids the unresolved ordinary
route to planet268 and does not introduce eradication/blitz as an easier substitute.
Read the existing planet100 catalogue once; save all rows, including a miss.
A miss stops this declared attempt rather than relaunching or regenerating it.

Chaos0.5.19 `src/ultrakill_d12.h` documents no mixed partner mission on D12.
`UltrakillApplyDifficultyRow12` sets optional_objectives=5 and major_objectives=1,
but the latter is the SDK secondary-objective draw count. **It does not reduce
the base mission's mandatory instances or prerequisites to one.** D12 preserves
those base stages. A flag might have multiple required sites; upload might have
prerequisites. Neither count is known until the current HUD/map is inspected.
Record every required stage/site after landing; unknown stages remain required.
The earlier city definition explicitly has three main ICBMs plus code/power/fuel
steps and is not part of this declared search. No difficulty design is changed.

Prefer flag because its ordinary call/proximity/defense interaction was observed
in accepted D1 runs14/15. Upload is the second choice because run7 demonstrated
terminal entry and successful extraction. This is a feasibility inference, not
D12 qualification or a promise that either family is currently available.

## Same-session handoff and read-only catalogue

1. Complete D1 first: save its accepted HTTP200 Mission/end body, same UUID as
   its Start, success/objective/extracted fields and visible debrief/statistics.
   Advance through the actual debrief using its displayed ordinary prompts.
   Confirm ship state3. Preserve the original D1 trial and mark its return/end;
   do not extend that trial's landedUtc or erase the lifecycle history.
2. Check the active PID/run/backend session still match run52, and full text
   native-fault report is empty. Do not stage or start another game. An active
   unfinished D1 operation is a blocker to replacing it: finish its operation
   transition through normal UI; do not use fixture discovery to bypass it.
3. With planet100 already focused, root can save this **read-only** envelope
   using its existing context. A context connection is not a UI transition.

```python
manifest = qa.active()
prior = json.loads((qa.AREA/'reviewed-rover52-trial.json').read_text())
assert all(manifest[k] == prior[k] for k in ('pid', 'run', 'hellforge_run'))
assert not session_report.native_crashes(Path(manifest['hellforge_run']))
_, _, reader, deployer = qa.mission._context(qa.paths(), manifest, qa.log)
try:
    assert deployer.game_state() == 3
    board = deployer.probe.board()
    assert board['ready'] and board['host'] and board['op_array_planet'] == 100
    assert not board['active_op'], 'Finish the previous operation UI first'
    rows = deployer.catalogue(100, 12)
    envelope = {k: manifest[k] for k in ('pid', 'run', 'hellforge_run')}
    envelope.update(capturedUtc=datetime.now(UTC).isoformat(), board=board, missions=rows)
    # Choose a fresh path and refuse overwrite before saving it.
    assert not Path(new_catalogue_path).exists()
    qa.save(new_catalogue_path, envelope)
finally:
    reader.close()
```

The standalone **offline** preparer consumes that envelope within five minutes:

```powershell
uv run --no-project python prepare_same_session_d12.py --prior D:/ClaudeWork/qa/v230-holistic/reviewed-rover52-trial.json --catalogue D:/ClaudeWork/qa/v230-holistic/reviewed-d12-run52-catalogue.json --out D:/ClaudeWork/qa/v230-holistic/reviewed-d12-run52-trial.json
```

Run from `D:/ClaudeWork/clonedivers-dev/tools/forge-lab`. It never imports the
live harness. It checks session identity, freshness, exact planet/difficulty and
complete fixture fields; rejects stopped/restored sessions; prefers85 over89;
saves input SHA256 provenance and refuses output overwrite. It records a miss
without inventing a fixture. Prior ordinary return to ship is allowed because
this is a new trial in the same running game. It does **not** independently
certify D1 success, ship state or current map; the root checks above are required.

The new receipt is a scaffold, deliberately without landedUtc or a mission UUID.
Its pending checks and empty observedMandatoryObjectives must be filled with
actual evidence. Its authorized landing-to-end observation bound is **2700s**,
allowing a real40-minute mission; no automatic timer/objective manipulation.

## Ordinary UI and reviewed landing

1. Open the normal galactic map with Tab. Inspect its actual difficulty label.
   From visible `1 - TRIVIAL`, ordinary E increases difficulty: eleven separate
   E taps reach12. Q decreases it. Confirm the visible `12 - CLONE WARS` footer;
   do not assume the widget follows native board writes. If already on another
   difficulty, use the displayed value to determine bounded taps instead.
2. Keep the ordinary planet100/Nar Haaska view. Use displayed navigation/arrows
   to the operation containing the saved fixture; normal J enters the operation,
   then navigate to its exact mission and normal J commits it. The numeric
   operation_index is a catalogue index, not an assumed count of arrow taps.
   Root must inspect the current icons/selection at each transition. Do not use
   native select/brief_and_seat as a substitute: runs49/50 established that board
   selection alone can leave the globe/ship under a stale briefing overlay.
3. `deployer.verify_current_fixture(fixture)` must match selected AND active
   planet/difficulty/operation plus mission/type/seed/record/tags. An ordinary
   chosen mission that differs from the receipt refuses this attempt; do not
   relabel a different mission after launch.
4. Walk to a real pod and ordinary E. Use `wait_for_briefing` to check the local
   avatar's actual occupied pod, idle loadout, no abort/exit/launch and solo
   players. Root still must see genuine terrain and D12 footer, not a globe or
   ship beneath the overlay. Local-pod probing was narrowly witnessed in run52.
5. Move the real M1 map cursor using arrows in short reviewed holds. Absolute
   PlayerInput.point did not move it in run49. Select visible clear terrain with
   an approach to the first mandatory site, away from red danger/obstructions.
   Capture a fresh `briefing_review` AFTER positioning, save its image hash,
   dimensions and fixture provenance, inspect image, then root alone calls
   `confirm_reviewed_cursor` once with the actual rationale. No silent center.
6. Select ordinary loadout and Ready. Verify accepted new Mission/Start (D12 and
   the exact chosen mission); record its new UUID. Wait for real avatar control,
   save actual landedUtc/tactical/map/HUD and every mandatory marker/stage.
   Recheck unchanged candidate/session/source provenance before gameplay.

## Bounded completion and extraction

Use the manual CLI with this new receipt after landedUtc exists: observe,
face current waypoint, drive up to10s, input up to3s, capture up to20s. Review
each result/image and use only current-map short paths. The CLI rereads receipt
identity/time, session, native faults and backend lifecycle before each input.
It reports partial input accurately after a post-action observation failure.
No long blind route or repeated launch loop is part of this recipe.

- **Flag85:** approach the actual required site. Display codes with CTRL, read
  the current flag sequence. Saved D1 sequence was SWSW (down/up/down/up), not
  a guaranteed current sequence. Ordinary dial/throw is root-owned; the manual
  CLI intentionally has no fire/J command. Confirm delivery, then remain close
  to the actual flag and defend until HUD completion. An inbound countdown is
  not a proven cooldown; inspect readiness before retry. Repeat every required
  flag/site until extraction is actually available.
- **Upload89:** inspect current prerequisites and complete them in HUD order.
  At the actual terminal prompt press E, then read current arrows and tap WASD
  without CTRL. Run7's ADWWW was historical only. Reinspect each stage/transfer
  prompt and defend as required; a successful keypad alone is not completion.
- **Extraction:** after HUD unlock, approach the current beacon console from
  its visible front (existing terminal_approach gives about2m stand-off). E,
  current displayed arrow code without CTRL, then confirm inbound timer.
  Stay inside the current radius and outside landing footprint. Inspect actual
  rear ramp and walk aboard after landing. Stop gameplay on Mission/end.

Accept only the new mission's successful HTTP200 Start/end pair with
missionSuccess=true, required objectives succeeded and participant extracted,
plus visible debrief/statistics/rewards. Do not count optional objectives or
survival as completion. Record any ordinary failure separately. Mission/end
stops the old trial; existing mission_driver.mission_ended clears that latch
only on a later accepted Start, so it supports this second same-session mission
without deleting the prior lifecycle trace. No crash permits continuation.

## Focused offline validation

`same-session-d12-preparation-tests.log` under the QA root records5 passing tests:
flag priority/exact seed preservation; upload fallback and no-match refusal;
stale/changed-session/malformed fixture refusal; prior-return versus stopped/
restored session handling; existing accepted-end/new-accepted-start lifecycle.
All use synthetic catalogue or temporary text files. No runtime test was run.
