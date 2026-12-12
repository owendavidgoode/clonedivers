# Guarded ordinary D11/D12 evidence

Use the supervisor's existing isolated Windows fixture and its armed IdleGuard. The fixture is responsible for selection, private startup, clean shutdown and restoration. The helper must begin on a fresh invite-only ship. Never attach it to an existing diagnostic mission.

```python
from ordinary_journey import run_journey
result = run_journey(fixture=f, plan=plan, output=path / "input", guard=guard,
                     mode="empire", timeout=1800, request_focus=True, mark=None)
```

Use mode `clonedivers` or `empire` and a reviewed [ordinary A03 plan](ordinary-actions.md) with difficulty 11 or 12. The mode is a declaration to reconcile against the supervisor's catalog and screenshots. For A04 pass the recording's mark callable with the existing item 22 or 32 plan. The helper never starts recording itself.

## Initial activation

The default passively waits for natural game foreground. Setting request_focus requests normal activation once for the exact visible game window after owner PID, process creation time, executable, session, profile, build and invite-only ship checks. It will not restore minimized windows, inject Alt, click another app or retry on refusal. The initial marker prevents reuse in that run. Do not call initial_foreground separately if using run_journey.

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

For a real extraction set lastStep=true on a final reviewed W or E command, or accept with finish set to extraction when already aboard. The helper immediately enters observation-only mode and waits up to 240 seconds for the accepted end. No more input is permitted. Review the debrief and accept with debriefVisible=true and an observed rationale. Missing evidence, an abandoned mission or a mismatched terminal record fails verification. A reported failure and zero extraction remain failures even when debrief was reviewed.

## Readback

Run `python -B journey_coverage.py <input-directory> [other-input-directory ...]` to check the image chain and group observations by declared mode and difficulty. Cross-check the recorded start and terminal result with the independent [backend receipt](operation-receipt.md). Retain mandatory and optional sites including repeated IDs. The known city ICBM definition is only a planning hint. Review the current operation, map and HUD independently. Neither a field observation nor a successful backend end establishes payout, retained unlocks or overall qualification.

Run `python -B -m unittest test_ordinary_journey test_ordinary_actions test_operation_receipt` offline. The tests exercise simulated desktop permissions, mission telemetry and review files. They do not activate the game.
