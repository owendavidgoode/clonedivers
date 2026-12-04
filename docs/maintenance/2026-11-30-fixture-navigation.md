# Mission fixture and reviewed landing helpers — November 30

Scope: source/read-only saved evidence review and simulated harness tests only.
No live game start, staging, mailbox call, input, deployment, native hook, binary
analysis, or co-op approval occurred in this work. Existing dirty changes remain.

## Findings from saved runs and supported source

- Run46 offered D1/type89, territory46, seed2322527991, region[1]. It confirmed a
  0.657m approach and visible Rover pickup. Beam/damage remains unaccepted.
- Run48 offered types83/86/83 and city105, with different mission identities and
  seeds. Its refusal before selection/drop/Ready was correct; relaunching to reroll
  this catalogue is not the next test.
- Installed-version source is `D:/ClaudeWork/hellforge-engine-0158`, commit
  2436b97483f1ff277ad204ee06b6c2ab4e843efc. `MissionService.cs:36` keeps operation
  difficulty in a per-service dictionary; `Create` (lines133–152) returns reward
  metadata for submitted operations. This service does not offer catalogue replay.
- `Profiles.cs:222` explicitly defines `--war-seed` as the all-planets subfaction/
  SEAF seed. It must not be described as a mission-map seed pin.
- `docs/steam-cloud.md:9` documents equipment/player-card and controls saves.
  The isolated cloud folder presently has `testament_new.sav` and input settings.
  No supported mission-catalogue replay option was found in inspected source,
  profile JSON/config, or launch arguments. This does not prove the game has no
  other persistence; it means restoring/editing user saves is not a justified
  reproducibility method here. No save contents were modified or decoded.
- Same mission family is not the same generated map. Keep exact seed and identity
  receipts; terrain/drop coordinates from an earlier run cannot certify this map.

## Implemented interfaces (separate harness worktree)

`hd2h/mission.py` adds:

- `Deployer.catalogue(planet, difficulty)`: reads an already-focused board and
  returns JSON-safe exact fixture dictionaries: planet, difficulty, operation and
  record indices, territory, type, seed, region tags, race. No input/selection.
- `Deployer.discover_fixture(planets=[...], difficulty=1,
  mission_types=(89,), region_tags=(1,))`: checks the current planet first when
  declared, then visits each remaining declared campaign planet once (maximum12).
  Focus uses the existing Galactic Map action. Returns all visited catalogues and
  the first declared match; stops with `fixture=None` on a miss. It never commits
  a mission or sends Ready and cannot replace an active operation. The caller
  must save its result and must not turn a miss into an automatic relaunch.
- `Deployer.select(1, planet=f['planet'], fixture=f)`: matches the full exact
  current fixture immediately before the ordinary mission commit. Stale seeds,
  completed records, ambiguity, and conflicting rotation options refuse.
- `Deployer.briefing_review(manifest, new_png_path, f)`: after `brief_and_seat`,
  captures the actual full client image, dimensions, SHA256, capture time,
  PID/run, fixture and board provenance. Refuses mismatched selection, non-idle
  briefing, or overwriting existing evidence. Save its JSON result before review.
- `Deployer.verify_current_fixture(f)`: verifies selected planet/mission/type/
  difficulty/operation and exact current seed after ordinary galaxy selection;
  no input or selection occurs. Returns `preview_verified=False` because board
  identity does not qualify the rendered map/difficulty widget.
- `Deployer.confirm_reviewed_cursor(inputs, review=review,
  rationale='actual observed cursor, terrain and hazard separation')`: validates
  image hash, PID/run, selected mission and exact fixture before confirming the
  already-positioned visible cursor, with no further pointing/movement. Records
  returned world coordinates. Failed/nonfinite/untouched-centre results refuse;
  no coordinate setter, fallback, or Ready. An intentionally reviewed centre
  requires explicit `allow_centre=True`. Capture `review` after cursor movement.
- The earlier absolute-pixel `drop_reviewed` path now refuses before input:
  run49 proved `PlayerInput.point()` did not move the map cursor. It remains
  callable only to provide a clear failure/guidance for old callers.
- Legacy `drop()` now refuses a failed confirm. Its former silent native setter
  fallback to `(0,0)` is removed. Legacy untouched-cursor success is still possible,
so bounded QA must use the reviewed cursor helper.

The helper does not infer safe terrain from pixels or promise enemy-free landing.
Root must inspect the current image, choose a clear point, save the rationale,
then inspect confirmation before ordinary loadout/Ready. Capture dimensions are
the client image dimensions from the existing purpose-built capture tool.
Absolute mouse-to-map placement was rejected by run49; keyboard cursor movement
and its resulting visible map location must be reviewed instead.

## Root integration example

```python
discovery = deployer.discover_fixture(
    planets=declared_campaign_planets, difficulty=1,
    mission_types=(89,), region_tags=(1,))
qa.save(discovery_path, discovery)
f = discovery['fixture']
if f is None:
    # Save the miss and stop this test; do not reroll/relaunch.
    raise RuntimeError('Declared fixture unavailable in bounded discovery')
# For visual QA, use ordinary galaxy selection and physical pod entry. Native
# board commit/brief_and_seat does not establish the preview context (see below).
selection = deployer.verify_current_fixture(f)
deployer.wait_for_briefing()
# Use ordinary arrow input to position the visible map cursor, then capture:
review = deployer.briefing_review(manifest, new_briefing_png_path, f)
qa.save(review_path, review)
# Stop here for image review. No drop/Ready yet.
# After inspecting the visible cursor in this exact image, provide rationale:
drop = deployer.confirm_reviewed_cursor(
    inputs, review=review,
    rationale=observed_landing_rationale)
qa.save(drop_path, drop)
# Inspect/snapshot confirmed drop, then verified loadout and ordinary Ready.
```

An explicitly declared alternative available mission can be an asset-only test,
but is a different fixture from run46 and cannot qualify a controlled replay.

## Verification and limits

`uv run --no-project python -m unittest test_mission.Steps test_mission.Decoding -v`
with `PYTHONPATH=.;tests`: **27/27 pass**, saved in
`D:/ClaudeWork/qa/v230-holistic/fixture-navigation-tests.log`.
These include current-board-first discovery, bounded missing fixture, active-op
refusal, exact selection, changed seed/closed mission refusal, image/session/point
and selected-mission guards, confirmed coordinates/provenance, centre/nonfinite
or failed-confirm refusal, and existing mission lifecycle cases. Binary image
qualification tests were deliberately not run; no binary analysis resumed.
`git diff --check -- hd2h/mission.py tests/test_mission.py` passed.

Runtime ownership stays with root. D11/D12 completion, Rover beam/damage, full QA
and release remain open. No main-ledger acceptance rows changed by this work.

## Run49 briefing investigation: capture is not map acceptance

Root's saved `reviewed-rover49-briefing-map-settled.png` shows the upload mission
overlay over ship/hellpod geometry, without a terrain preview. The selected
board is D1/type89/territory38/seed4265098177, while the footer reads12 Clone Wars.
No landing point can be certified from this image. `capture.world=True` only
distinguishes a rendered 3D image from a gray capture; it is not a map detector.
Root reports ordinary exit/reentry changed the background to a galaxy globe,
still without the terrain map. This is not proof that seat timing is the only
problem, nor that the selected gameplay difficulty actually changed to12.

Concrete source evidence: read-only local source
`D:/ClaudeWork/clonedivers-lab/vanilla-plus-megapack-qa/src/components/ship_station_hotkeys/stations.c:522`
documents that seating later than the first idle briefing frame lets the pod
camera replace the map camera (its prior live test). `ServiceSeat` acts in the
game's frame callback. Harness `brief_and_seat` instead polls externally at50ms,
then reads avatar/seater/pod and sends a separate mailbox request. It cannot
guarantee that first-frame timing. This is a supported explanation for the
observed pod camera, not a new native investigation or conclusive sole cause.

SDK source contracts also distinguish the UI context: `DifficultyBarChoose`
operates on the war-table bar, `ShowDifficultyWidget` draws the passed widget
level, and `WarTableHologramUpdate` consumes its preview/level object. Existing
`board_select` commits a mission and verifies board fields; it does not execute
the ordinary UI choices that prepare these objects. The historical ledger also
records stale D12 briefing presentation disappearing after ordinary galaxy
selection. Root is therefore testing normal UI selection, not forcing preview
objects, reseating natively, enabling watchpoints, or accepting an invisible map.

Added `Deployer.wait_for_briefing(timeout=20)` for ordinary physical entry. It
only reads ship/pod/loadout state until occupied+idle, and explicitly returns
`visual_map_verified=False`. No native calls, skip-intro, seating or input occur.
New tests cover delayed entry and missing/launching briefing. The combined
Steps+Decoding+objective-recipe suite passes **33/33**, evidence
`fixture-navigation-tests-v2.log`. Harness README now records the native camera
limitation and removal of centre fallback. Runtime remains owned by root.

## G06 actual objective semantics and completion planning

The SDK names `major_objectives` as secondary/class2 draws, not primary/class0
instances (`docs/sdk-reference.md:10297`). D12 row values1/5 therefore request
one secondary and five optional draws; mission definitions can limit actual
counts. D12 leaves partner mixing restricted to D11, which means one base
mission family, not one mandatory HUD line. The special city ICBM family is
not mixed at either difficulty. HellForge `CityIcbmEntries` declares:

| Class | Definition | Instances | Definition ID |
| --- | --- | --- | --- |
| 0 (main) | Launch ICBM | 3 | `0xb469db1c` |
| 1 (step) | Retrieve launch codes | 1 | `0xbb622974` |
| 1 (step) | Reactivate power generator | 1 | `0xfd5054da` |
| 1 (step) | Start fuel pumps | 1 | `0x6b7a6b8a` |

Rows50/61/133 are the Automaton/Terminid/Illuminate city variants, respectively.
Run44's `nav-rearm-0-landed.png` visibly shows these three Launch ICBM headings
and three steps. The image supports the source semantics; it does not establish
their positions or completion. The former comments asserting one HUD primary
and a universal <=14-marker total were corrected in `ultrakill_d12.h`,
`d12_native_slot.h`, the matching test comments and Chaos README. No code behavior,
difficulty design, archive, version, release pin or test assertion changed.

New pure `hd2h/objective_recipe.py:objective_recipe(fixture)` provides these
expected source-backed stages only for exact known city types/layout3/D11–12.
Other types/layouts/difficulties return unknown with no invented stages or
coordinates; D11 unknown family explicitly requires inspecting the mixed partner.
Every result states completion unaccepted. Four focused tests pass, including
unknown fallback and avoiding mutable shared stage state (`objective-recipe-tests.log`).

### Better next completion fixture than unreviewed city traversal

Run44 actually offered D12 type85 (flag) in both deployments: territory351,
seed354600584/op91 in the first; territory136/seed158531808/op91 and
territory396/seed243535513/op92 in the second. Run45 offered D11 type85,
territory111/seed2049248405/op102 with tags[1,4]. These are historical
availability evidence, not replayable IDs or new-map coordinates. A current
explicit type85 fixture is a reasonable first completion candidate because
ordinary flag input/completion is already proven at D1, whereas the city has
three silos and three distinct prerequisites. Higher difficulty can have more
flag instances; read the current HUD before claiming the scope.

Do not assume Eradicate is an available shortcut: reviewed Hell Forge source
sets NO_ERADICATE, NO_BLITZ and NO_RAPID_ACQUISITION. `difficulty.c` keeps those
families out of the added level; `difficulty_missions.c:263` excludes eradicate
partners when NO_ERADICATE is set. Changing those flags would change the fixture.

Ordinary-input recipe for root, after visible UI/map and exact fixture validation:

1. Inspect the current HUD and open the actual tactical map with its ordinary
   input. Save each required marker/stage and the current player location.
   Choose a short, visible route segment to the first mandatory marker. Do not
   use run42/44 coordinates or change distant destinations every40 seconds.
2. Traverse one persistent segment, reobserve position/readiness and screenshot
   at arrival. On obstruction choose a visible local detour; on control loss,
   death or mission end stop objective input and reacquire current state.
3. For a flag, reach the current marked zone, read and dial its displayed mission
   stratagem, then defend until the actual HUD marks that instance complete.
   Repeat all remaining required flags and any D11 partner objectives. No
   fixed code, fixed count or timer expiry substitutes for that observation.
4. For upload, follow current prompts for data acquisition, carrying and terminal
   upload; use passive travel while carrying. An extra interact can drop cargo
   (earlier ledger failure). For city ICBM, complete current code/power/fuel
   prompts and then all three visible silo stages. Read every keypad/code anew.
5. Once extraction actually unlocks, use existing read-only `landmarks()` for
   the qualified beacon resource and `mission_driver.terminal_approach` for its
   observed face; approach via current terrain, ordinary E, and enter the
   displayed extraction code. Prior `DADWDSAA` is historical only.
6. Wait away from the landing footprint, defend, inspect the actual transport
   ramp/approach and board with ordinary movement. Earlier runs demonstrated
   the shuttle can strike a player waiting beside the terminal. Save landing,
   boarding, debrief and backend receipts. Require `missionSuccess:true` plus
   an actually extracted participant; ship return/abandon alone never qualifies.

Run42's11 recorded driver legs all timed out (two further legs waited for
control); run44's5 legs also timed out. They tested combat/rearming, not routes
or terminals. Their observations contain no qualified objective-coordinate
table. There is no evidenced reason yet to change objective gameplay logic:
the demonstrated completion blockers are incomplete navigation/UI/test execution
and survival, with high-difficulty objective interactions still untested.

## Run49 observed resolution and cursor correction

Root performed normal galaxy UI selection in the same session: Tab; Q11times
from the visibly selected12 to1; Left to the active operation; ordinary J for
operation and mission, then ordinary E pod entry. Exact territory38/type89/
seed4265098177 remained unchanged. After the normal transition,
`reviewed-rover49-normal-map.png` visibly shows the terrain map, extraction and
upload markers, and **1 – TRIVIAL** footer. This qualifies that UI recovery
sequence for this session; the raw number of Q presses is specific to its prior
visible12 and must not be copied blindly for another session.

Root then found `PlayerInput.point(650,325)` plus relative dx1 did not move the
map's in-game M1 cursor, while ordinary LEFT0.4s visibly did. Source `point()`
only uses Windows ClientToScreen/SetCursorPos; its success receipt promises the
OS call, not the game's independent map cursor. No source change to physical
input is justified by assuming OS pixel position equals that cursor. The
absolute-point drop helper was therefore disabled, not presented as qualified.
`confirm_reviewed_cursor` instead preserves the screenshot/session/fixture
receipt and confirms the cursor visible after ordinary movement, with no new
pixel mapping. Root captured `reviewed-rover49-reviewed-cursor.png` before its
one-shot existing map confirm. Runtime actions/results remain in root's receipts.

`verify_current_fixture` is now reused by both briefing capture and cursor
confirmation; it also checks selected operation and active-operation identity.
Updated test suite passes **34/34** (`fixture-navigation-tests-v3.log`), including
read-only ordinary-selection verification, image/seed/session/operation refusal,
confirmation without moving the cursor, and fail-before-input for absolute pixels.

Independent source-only review subsequently reproduced two additional guard
gaps in `tests/test_mission_review.py`: active-operation planet/difficulty could
conflict despite matching index, and phase0 could carry aborted/exiting flags.
`verify_current_fixture` now checks all three active identity fields;
`briefing_review`, `wait_for_briefing`, and `confirm_reviewed_cursor` reject
launching, aborted, or exiting state. Independent verification passed5 new
review tests (10 subcases) and25 existing `test_mission.Steps` tests, including
positive wait/capture/confirmation paths. Saved results are
`D:/ClaudeWork/qa/v230-holistic/gate-audit-mission-review-after.log` and
`D:/ClaudeWork/qa/v230-holistic/gate-audit-mission-existing-steps.log`.
These are simulated source tests; no binary qualification or live calls ran.

## Run50 planet navigation: Luxuriant route unresolved

Root's bounded catalogue discovery returned planet268/type89/territory150, but
ordinary Tab still displayed Nar Haaska after board/request-ship selection.
**No ordinary route to planet268 was qualified.** Root navigated the
normal galaxy UI from Sol with RIGHT through Orion, Mirin, L'estrade, then
Sten; ordinary J zoomed into the sector. The saved full-client screenshot
`D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261130-101525-mods-hellforge/observations/reviewed-rover50-sten-planets.png`
visibly labels **Sten Sector**, selected **Teth**, and **Luxuriant below Teth**.
This image was independently inspected during documentation correction.
Visibility in this sector view did not establish sector membership or
selectability. Subsequent DOWN selected Nar Haaska100, LEFT selected Kubindi,
and DOWN selected Teth; the route to Luxuriant268 remained unresolved.

Neither the earlier source-only Jin Xi route advice nor the later claim of a
qualified Sten route was justified. Local engine `data/planets.json`
names268 **Luxuriant**, in **Jin Xi**, at galaxy position `(0.874, -0.07)`,
biome `deciduous_base`.
`src/HellForge.LocalBackend/planet-sectors.json` independently maps268 to Jin Xi.
The served `D:/HellForge/live-war.json` confirms the position and settings hash
1653510998. Its numeric `sector: 0` is not a Sol mapping: `OpenWar.cs:11`
explicitly says war-data sector numbers are not the galaxy map's sectors.

Nearby labels in that static Jin Xi dataset are Phact Bay217
`(0.758792,-0.019947)`, Gatria173 `(0.825294,-0.132008)`, Gar Haren172
`(0.731220,-0.122421)`, Gacrux171 `(0.730294,0.148008)`, Pandion-XXIV214
`(0.714792,0.063947)`, and Acamar IV129 `(0.624425,0.109540)`. These are source
galaxy coordinates, not client pixels or a qualified route in the pinned UI.
The relationship between static sector mapping and labels visible in this UI
view has not been established; do not assume either proves a selectable route. Verify
the exact fixture after normal operation/mission selection. No ordinary
recenter key was established from the inspected local input binding source.

Root explicitly declared a current-visible alternative before ordinary J
commit in `D:/ClaudeWork/qa/v230-holistic/reviewed-rover50-trial.json`:
**D1 flag, planet100, territory20/type85, seed1856561348**. Root reports active
operation3/index0 on planet100 at D1. This is a declared different fixture,
not a controlled comparison to the prior upload mission; there was no reroll
or relaunch. Exact fixture verification and live outcomes remain in root's
receipts.

Do not substitute `hd2h.galaxy.open_planet_view` for this UI transition. Its
module documentation expressly records a prior deployment crash after its
presenter/scanner shortcut and instructs opening it last in a session. It is a
lobby-scanner workflow, not a qualified mission-preview initialization path.
No runtime operations were performed by this source investigation.

## Run52 ordinary entry into another pod

Root observed a genuine terrain preview/D1/footer and exact current mission
after entering the far-right pod with E, while `wait_for_briefing` timed out on
pod61/state3. Source inspection confirms the old `Probe.hellpod()` selects
deployment slot0 (`system+72984`), not necessarily the pod physically entered.
Existing VPM `stations.c` documents the seater's first word as its seat collection
and explicitly passes a pod ID as that collection in the existing placement.

`Probe.hellpod(pod_id=None)` now optionally resolves that exact ID using the
already-supported manager arrays. Its no-argument behavior remains unchanged.
The ordinary wait reads local avatar→seater seat collection→exact pod and
requires solo players[1,1], matching ID, occupied state4, no seat transition,
and idle/nonlaunching/nonaborted/nonexiting briefing. An arbitrary open state3,
an unmapped seat, another occupied pod, or co-op cannot satisfy it. It still
returns `visual_map_verified:false`; root must inspect the real map separately.

32 focused Steps/independent-review tests passed in `actual-seated-pod-tests.log`;
a direct fake-memory decoding test separately passed in
`actual-seated-pod-decoding-test.log`, proving default slot0 preservation,
alternate existing-array selection, unknown-ID fallback and invalid-ID refusal.
Both logs are under `D:/ClaudeWork/qa/v230-holistic/`. No live reads/calls were
made by this source review. Root owns the subsequent actual-seat witness.

Root's subsequent narrow live read passed in0.07s:
`D:/ClaudeWork/qa/v230-holistic/reviewed-rover52-actual-pod.json` records local
avatar256, seater seat65/transitionfalse/freefalse, exact pod65/mode2/state4/
target4, and idle loadoutphase0. Thus ordinary far-right entry is now observed
through its actual occupied pod while the legacy slot0 probe can remain open.
Root separately reviewed the real map and confirmed drop[88.1176,18.1606].
This qualifies the actual-seat lookup for that session only, not mission
completion, transport/collision behavior, all pods/co-op, or automatic visual
map verification. Launch/call/pickup actions remain solely root-owned.
