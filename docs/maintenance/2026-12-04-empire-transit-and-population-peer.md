# Empire transit frames and Chaos .27 peer review

Read-only review; no game input, source edits, builds or installation changes. Capture evidence: `C:/Users/goode/Clonedivers-QA/dec04-empire-functional-04/ftl-frames-01`, session `94824e85b185480ebba0b6114394bb59`, PID264000. All twelve actual PNGs were inspected alongside their saved snapshot board fields.

## Actual transit frames

| Frames | UTC timestamps | Observed image | Saved board |
|---|---|---|---|
|0–5|08:33:39.760–08:33:50.301|Trandor D1 Restore Air Quality mission map; selection not yet committed|requested ship216, viewed100, selected mission-1|
|6–7|08:33:52.253–08:33:54.298|Bridge/table with explicit yellow **INITIATING FTL JUMP** ribbon; several capital ships visible outside|requested ship100, active op50, selected mission435|
|8|08:33:56.455|External cinematic; large ship/bright rear engines moving out of the top/left view|ship100/op50/mission435|
|9|08:33:58.471|Orbital horizon and star field after the departing ship leaves view|same|
|10–11|08:34:00.478–08:34:02.682|External arrival cinematic, triangular Imperial ship and **TRANDOR** destination title|same|

This is **actual ordinary cross-planet jump initiation/departure/arrival evidence**, not merely a caller phase label or map highlight. No ESC/pause interruption is visible in these frames. It is stronger travel evidence than the previous focus-only and late single-shot attempts.

It does **not** qualify hyperspace fleet anchoring. No continuous onboard tunnel/streak view is captured; the camera changes to a native external cinematic. Several capital silhouettes remain visible through the bridge window during initiation, but individual native/authored resource identities and relative world transforms are not recoverable from these pixels. The departure and arrival cinematic do not establish that the authored static fleet follows correctly, slides incorrectly or disappears at the correct transition. Do not infer an anchoring fix from requested ship planet changing to100 or from the cinematic ship's relative size/position. Root's final ship/pods observation establishes arrival separately. The twelve-frame loop completed and remains bounded; no new capture is requested here.

## Chaos 0.5.27 bounded source review

Reviewed actual `chaos_invasions.c` normal-population selection/admission/dispatch plus existing queue drain/tracker reservation logic and new fixtures in `tests/chaos_test.c`. **No blocking budget or lifecycle defect found in that scope.** No test/build was repeated by this reviewer.

- `ChaosNormalCloneWarsPopulation` applies only explicit Clone Wars intensity on D1–D11; standard/off/other intensity behavior remains separate and does not activate D12 theater configuration.
- Normal waves use the shared recognized EM census and add queued jobs, reserved arrivals and active enemy virtual counts. Friendly/inactive virtual groups are excluded. This accounting does not create virtual groups on lower difficulties.
- Normal admission adds queued jobs to owned live totals/faction totals and mission expenditure. Reserved transports are already included by `ChaosTrackerReserveWave`, which increments `mission_spawned`; this change does not add them twice to mission expenditure. Existing refusal/cap/remaining-squad checks remain.
- Population-wave refusal skips the legacy alternate-foreign fallback. Readiness/positive deficit still determine eligible selection; unavailable species/ordinary native autonomous behavior prevent exact instantaneous percentage guarantees.
- D7+ normal waves enter the existing frame-paced ground queue. The batch preserves Bugs0x24/other0x3C faction flags and wave-overflow priority, limits one added heavy per six, retains low-difficulty/transport infantry exclusions, and drains under existing all-peer faction readiness, heavy package residency, descriptor reserve, walking ceiling and director/headroom checks. D12 surge/floor/valve behavior is not enabled on lower difficulties.
- New fixtures cover explicit preset boundaries, deferred/friendly accounting, queued D6–D11 eligibility and heavy bounds. Existing source reset/migration paths still own queue/tracker lifecycle. Air reports49,117native/1,339Lua/29delivery passes; this review did not independently rerun them. Candidate .27 is not installed or runtime-qualified by this review.

Exact Illuminate labels are in `C:/Users/goode/Clonedivers-QA/project/hellforge-engine-0158/mappings/director.json`, `rosters["illuminate/row_N"].label`:

| Row | Mapping label |
|---:|---|
|4|Voteless - Corrupted|
|5|Voteless - Corrupted V2|
|6|Voteless - Corrupted V3|
|3|Overseer - Guy Staff|
|0|Elevated Overseer - Jet Champion|
|15|Crescent Overseer - Beamer Champion|
|1|Harvester - Tripod|
|8|Fleshmob - Meatglue|
|27|Veracitor - Exomech Melee|
|28|Gatekeeper - Exomech Ranged|
|38|Crusher - Bodyhorror Helmetguy|
|39|Wretch - Bodyhorror Bladed|

The original six rows therefore contain three Voteless variants and three Overseer variants; roster inclusion does not establish their actual live proportions. Added heavy names and dependency eligibility are source facts, while species appearance, perceived difficulty,80/10/10 over time and sustained stability remain runtime gates.

## Superseding .27 lifecycle finding during fresh D11

The earlier no-blocker conclusion was incomplete: fresh normal D11 exposed a native roster initialization dependency that the bounded peer review missed. `PreloadForeignFactionPackagesPaced` resolves the native curated roster only inside its `ChaosIsUltrakillActiveInMission` branch (approximately1638), and the other native resolver is inside `ServiceUltrakillTheater` (approximately4927). Normal D1–D11 Clone Wars selection requires `g_rosters_loaded[native]` but does not otherwise initialize it. Consequently native selection and native curated-species reporting can remain unavailable even though the new branch permits native choices logically.

Fresh run `20261204-030602-mods-hellforge`, HF `a75b5e7b55784661b7790a5d1f015911`, active plan **dec04-clones27-d11-06** (not preserved failed dry-run .05), logs09:21:10.593 census8Bugs/0Bots/0Squids, all native curated row counts0, then chooses four Bots. With all factions available and batch4, the pure deficit helper would prefer Bugs at that count; missing native readiness is consistent with both the source path and observed choice. This is a **source-sealing blocker for the normal primary-selection claim**, not proof the entire planet's population is foreign or a license to edit the live candidate.

Root and air owner were notified immediately. Proposed correction is to resolve native curated rows for explicit normal Clone Wars in the existing owned preload/normal selection lifecycle, with a fresh normal-mission fixture starting `g_rosters_loaded[native]=0`; synthetic tests pre-populating every roster cannot catch this. Any fix requires a fresh immutable candidate identity and new plan; .27 live sourcePins and installed files remain unchanged. No source edits or new tests were performed by this reviewer.
