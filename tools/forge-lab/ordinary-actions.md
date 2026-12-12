# A03 · Reviewed ordinary mission observations

Use only the isolated Windows QA fixture for build 25480438, profile `clonedivers-armory`, private preset and invite-only HellForge. No launcher or installation management is included here. The external harness checkout is locally modified. `verify_harness` checks both git HEAD and exact bytes of Python modules, agent scripts and configuration, and native controls DLL and manifest. Review any change before updating the constants, including the live controls revision.

## Inside the authorized supervisor

Use a fresh, private NTFS directory per case. Set `CLONEDIVERS_QA_HARNESS_ROOT` to the pinned checkout and `CLONEDIVERS_QA_AREA` to the QA work area before imports. The caller owns idle detection, isolated setup, an outer timeout, clean shutdown, backups and hash checks. Do not run a second input driver or an ordinary review on a diagnostic session.

```python
from ordinary_actions import run_case

receipt = run_case(
    fixture=fixture,
    plan={"difficulty": 12},
    output=case_dir,
    guard=guard,
    timeout=1200,
)
```

- `fixture.__enter__()` yields `(paths, manifest)` at the foreground ship. It must unwind any partial setup itself. `__exit__` must attempt cleanup on every exit including timeout, record trace paths and status, and set `fixture.restoration`. Require `sessionClean`, `profilesRestored` and `settingsRestored` true and `guardAssistedQuit` false. Session clean means the supervisor finished, hashes match and no forced termination or crash occurred. Report assisted quit separately even after a clean supervisor exit. Let failures propagate.
- `guard()` is a nonblocking, thread-safe interrupt check. Return false or raise immediately when the operator intervenes. Allow only the supervisor's injected input. A pause ends this attempt, releases held controls and hands cleanup back to the owner. Start a fresh reviewed case once idle. The helper never retrieves lost focus. Native calls can block, so the outer watchdog must remain armed. The case budget starts after fixture entry.
- Optional plan fields are `planet`, `mission`, `mission_type` (catalogue type), `slots` (four displayed numeric IDs, in order), and `item` (22 FX-12, 32 MG-206 / DC-15LE / FWMB-10K, 27 EXO-45, 10 EXO-49, 91 EXO-51, 88 EXO-55, 23 Laser Sentry, 121 Machine Gun Sentry, 73 Guard Dog, 115 Rover). The objective route needs no special item. Pick an appropriate D11 or D12 fixture normally. Observing a mission objective makes no claim of objective success or operation completion.
- Optionally pass `mark=functools.partial(record_game_audio.mark, label)` for 22 or 32. Start the separate A04 capture in the same session before accepting the relevant review. Allow capture time for all four marks. Item 22 marks the throw and deployment. Item 32 requires separate pickup and explicit approval for a 1.2 second in-game test action. Have the intended equipment and scene visible. An A03 observation alone does not qualify any audio.
- The helper writes `ordinary-case.json` before fixture entry. Only `status=observed` with `qualified=true` after exit qualifies this observation. Treat missing, running and failed receipts as incomplete. Use `events.jsonl`, immutable request snapshots, replies, PNGs, the backend trace and harness input logs together. Never infer success from an accepted start, the observation-complete event or a legacy completed flag.

## Audio placement

During a marked item observation, review the call menu and terrain. A distant or obstructed field of view may be adjusted with up to three reviewed camera movements. Only integer horizontal and vertical mouse deltas (`dx`, `dy`) of 1 to 1,200 counts in either direction are allowed. Omit stationary axes. Keys and buttons are forbidden. For example, use `{"action":"input","observed":"open ground in the foreground","input":{"dy":340}}` to look down. The key holding the menu is already released. The next review captures the menu again. Verify control, availability and actual item code on this fresh image. Input at this stage is forbidden without a recorder. Multiple new matching entities invalidate deployment attribution, even if the intended shield is visible.

## Separate review process

Read `pending.json` and inspect its PNG. Check the session, stage, evidence and nonce. Respond within 90 seconds using a small UTF-8 file and the exact nonce seen with that image. No foreground application switch is required.

```powershell
python -B ordinary_actions.py reply $caseDir $nonce $answerFile
```

The command binds the answer to the reviewed frame hash and refuses overwritten or stale replies. Wait for a different nonce or a closed inbox. Each decision applies to one frame. Examples of separate reply files follow.

```json
{"action":"input","input":{"keys":["RIGHT"],"seconds":0.1}}
```

```json
{"action":"recapture"}
```

```json
{"action":"accept","observed":"All four icons and the selected landing marker are visible","dropConfirmed":true,"fourVisible":true,"slots":[107,32,22,121]}
```

Use `{"action":"stop"}` to stop. Input requires `inputAllowed` and produces a new image. Use arrow keys to position a map cursor. B is reserved for Ready. ALT and Shift+Tab are blocked. Other supported actions include a client-area `point` or `click` pair, a signed `wheel` count up to 12, or `keys`, `mouse` (left/right), `dx`, `dy` with a hold of 0.03 to 2 seconds. Check each new image before continuing. Carousel and loadout each require reviewed input before acceptance.

Every acceptance requires `action=accept` and a specific nonempty `observed` rationale, plus these stage fields.

| Stage | Evidence and fields |
|---|---|
| ship | Confirm the ship view with `onShip=true`. |
| carousel | Navigate normally, select the desired difficulty and mission, enter the pod and wait for the idle terrain briefing. Set `ordinary=true` and numeric `difficulty`. |
| drop-zone | Review the terrain, visible cursor and hazards. Set `valid=true`, `cursorVisible=true` and `confirm={"keys":["ENTER"]}` or `confirm={"mouse":"left"}` per displayed binding. The physical confirmation must change the drop flag. |
| loadout | Select all four slots through ordinary UI. Inspect names and icons. Supply `dropConfirmed=true`, `fourVisible=true` and `slots` in displayed order. Accepting authorizes one Ready after independent readback. |
| landed | After a fresh accepted local start and stable mission control, verify the HUD with `inControl=true`. |
| objective | For a plan without an item, use reviewed actions to reach the intended observation. Set `objectiveVisible=true` and describe what the screen proves. |
| call-menu | For a deployment, confirm the displayed item, availability and exact sequence. Supply numeric `item`, `available=true`, and the observed WASD `code`. For recordings include the exact displayed `itemName`. Acceptance authorizes the ordinary in-game call. |
| deployed | Supply the reviewed `item`, new `entity` from context and `delivered=true` only if actual delivery is visible. |
| equipped | Optional item 32 audio only. Pick up through reviewed input. Require `item=32`, the same displayed `itemName`, `equipped=true`, `fireApproved=true` for the test action. |
| effect | Optional item 32 audio only. Confirm the observed result with `fired=true`. |

Mission type in the catalogue and in the runtime view are separate fields. An earlier mission 263 showed catalogue 125 and runtime 2. Runtime type, avatar and exact slots must remain stable. Restart on death, level change, mission end, another start, interrupted input, or helper failure. The pinned nearby probe sees only health-bearing entities within 80 units. If the specific resource cannot be observed, the item remains unqualified. A different shield, emplacement, proxy, dial receipt or old entity is insufficient.

## Offline regression checks

Run `python -B -m unittest test_ordinary_actions test_holistic_qa test_mission_driver test_driver_receipt_identity test_driver_session_binding test_combat_loadout_review test_combat_soak` with the harness location configured. Windows input and session boundaries in the new tests are mocked. The December 11 negative cases include missing start at 20:05:45, refused zone at 20:07:52, mixed shield and wrong sequence at 20:09:36, a helper NameError despite a completed flag at 20:14:21, and empty deployed slots at 20:01:25. These remain failures.
