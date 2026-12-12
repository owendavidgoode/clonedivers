# Guarded ordinary D11/D12 evidence

Use the supervisor's existing isolated Windows fixture and its armed IdleGuard. The fixture is responsible for selection, private startup, clean shutdown and restoration. The helper must begin on a fresh invite-only ship. Never attach it to an existing diagnostic mission.

```python
from ordinary_journey import run_journey
result = run_journey(fixture=f, plan=plan, output=path / "input", guard=guard,
                     mode="empire", timeout=1800, request_focus=True, mark=None)
```

Use mode `clonedivers` or `empire` and a reviewed [ordinary A03 plan](ordinary-actions.md) with difficulty 11 or 12. The mode is a declaration to reconcile against the supervisor's catalog and screenshots. For A04 pass the recording's mark callable with the existing item 22 or 32 plan. The helper never starts recording itself.

## Short reviewed recording

For a known D11 or D12 planet and catalogue type, use the supervisor's private fixture and recorder. Example with values from the intended case

```python
result = run_journey(
    fixture=f, guard=guard, output=path / "input", mode=mode, request_focus=True,
    plan=dict(difficulty=12, planet=planet, mission_type=kind, item=item),
    mark=lambda event, name, number: segments.mark(label, event, name, number),
    record_only=True, visual_only_hmg=False)
```

Use a fresh label and ship session per action. The supervisor owns the private recording lifetime including pre-roll and tail. See [audio review](AUDIO-QA.md). The pinned assisted beacon interface supports neither 22 nor 32.

1. Follow [the ordinary review protocol](ordinary-actions.md) through Ready. The carousel request includes focused planet and catalogue candidates when available. Select a matching mission normally. A menu reply such as `{"action":"input","observed":"three entries to the right","input":{"arrow":"RIGHT","count":3}}` authorizes one to four taps of one arrow in carousel or loadout. Each tap rechecks focus, interruption, menu identity and popup state. Use single actions otherwise.
2. After an accepted start and stable avatar, the call-menu reply also confirms landing. Include `inControl=true`, `available=true`, numeric `item`, displayed `code` and exact visible `itemName`. Supported names are FX-12 Shield Generator Relay (22), FWMB-10K Heavy Repeating Blaster (Empire 32) and DC-15LE Heavy Repeater (Clones 32). Stop if identity or the scene is unclear.
3. Confirm deployed identity and delivery. For 32, use reviewed movement and pickup inputs, verify `itemName` again at equipped, explicitly approve the short test action and review its effect. This ends the observation without any field journey or completion claim.
4. Optional `visual_only_hmg=True` permits a separate recording review after 12 seconds without an observable HMG entity. The ordinary delivery window is 45 seconds. At visual-drop require `item=32`, exact `itemName`, `delivered=true`, `visualOnly=true` and a visual rationale. An existing matching object, ambiguous delivery, late matching entity or failed probe blocks fallback. Confirm held identity separately. A successful fallback returns `status="visual-only"`, `qualified=false`, `ordinaryObservation=false` and no deployment evidence. Retain frames, event log and process audio for review.

## Initial activation

The default passively waits for natural game foreground. Setting request_focus requests normal activation once for the exact visible game window after owner PID, process creation time, executable, session, profile, build and invite-only ship checks. It will not restore minimized windows, inject Alt, click another app or retry on refusal. If Windows declines the request, the helper allows up to ten seconds for natural activation, stopping on interruption or a different foreground window. The initial marker prevents reuse in that run. Do not call initial_foreground separately if using run_journey.

The existing foreground-only input adapter guards every action and polls focus and the idle monitor while held. On intervention, lost focus, changed identity, missing control or a diagnostic action, allow the attempt to fail and let the supervisor handle cleanup. Never restart this helper in the same session.

## Review protocol

Use A03 pending.json and ordinary_actions.submit for each fresh image and nonce. A03 verifies carousel selection, board record, drop, four slots, Ready, accepted start, landing and optionally actual item deployment. The field stage follows that verification. Replies require the latest image. Each step needs a new review. Examples for field review follow.

```json
{"action":"input","observed":"Current HUD shows a clear path ahead","input":{"keys":["W"],"seconds":0.5}}
{"action":"input","observed":"Need a side view of the same deployed walker","input":{"dx":100}}
{"action":"recapture","frames":4}
{"action":"accept","observed":"Reviewed walker exit in this frame","finish":"observation"}
```

One movement, interaction or displayed prompt key is allowed per request. Camera deltas are capped at 480. An input containing only a waypoint pair uses the reviewed current map's X,Y within 2–35 m and performs one bounded turn or step. The helper does not choose a destination. Reread the map or HUD before continuing. No automated combat, state writes, old seeds or terminal codes are used. A changed camera or position invalidates the action.

For G07 and W05/W06 the field context includes the deployed resource and observation of the matching nearby entity if present. Additional stills are bounded to six per recapture and are not automatic proof of mounting, effect placement, attribution or damage. Collect separate rear, profile, exit and destruction views. An avatar change stops input.

For a real extraction set lastStep=true on a final reviewed W or E command, or accept with finish set to extraction when already aboard. The helper immediately enters observation-only mode and waits up to 240 seconds for the accepted end. No input is permitted during the terminal review. Review the debrief and accept with debriefVisible=true and an observed rationale. Missing evidence, an abandoned mission or a mismatched terminal record fails verification. A reported failure and zero extraction remain failures even when debrief was reviewed.

### Optional solo return

An operator may request `review_ship_return=True` on a separate ordinary journey before launch. This option is off by default. Recordings, diagnostic journeys and early field observations cannot use it. After the debrief review the adapter checks the active mission receipt, a matching one-person roster at start and end, the invite-only session and stable menu 13. It presents a new 1280 × 720 image for at most 35 seconds. Refuse if the scene is changing, if another player is present or if the selected label is unclear.

Only when the sole player's RETURN TO SHIP button is visibly highlighted, submit `accept` with the exact button text, a fresh observed rationale, the two integer client coordinates of the visible label center and true values for `alone`, `debriefVisible`, `highlighted` and `returnToShip`. Use the ordinary file submission so the original reply can be verified later. The request refuses direct input actions. A single approved click uses the regular cursor and foreground checks. There is no retry or focus acquisition. The adapter verifies the same end receipt and stable menu 0 afterward. A failure or timeout consumes the attempt. The result records the visible return separately from success, payment, exit and profile restoration.

## Readback

Run `python -B journey_coverage.py <input-directory> [other-input-directory ...]` to check the image chain and group observations by declared mode and difficulty. Cross-check the recorded start and terminal result with the independent [backend receipt](operation-receipt.md). Retain mandatory and optional sites including repeated IDs. The known city ICBM definition is only a planning hint. Review the current operation, map and HUD independently. Neither a field observation nor a successful backend end establishes payout, retained unlocks or overall qualification.

Run `python -B -m unittest test_ordinary_journey test_ordinary_actions test_operation_receipt` offline. The tests exercise simulated desktop permissions, mission telemetry and review files. They do not activate the game.
