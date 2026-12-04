# Empire .31 D5 run20 closure

Natural MISSION FAILED displayed10:52; pilot reports0 main objectives, no extraction, and useful15-minute target unmet. Ordinary AT-ST call/E prompt/mount/move/J+K inputs are recorded; later loss/ejection cause is unknown. Player-damage telemetry does not measure vehicle health or prove what destroyed/ejected the walker. FX12 was not deployed; no dome, controlled impact/audio or perceptual-audio acceptance. No D11/D12 or TIE/all8profile qualification follows from this D5 trial.

Run20261204-123416-mods-hellforge, PID278616, HF2ae14a83992849129f658265b0362b8f. Empire startup uses Chaos0.5.31, Heavy.10, r56 corrected Lighter144; passive helper exports[] and active Empire mode checked. Actual ordinary BugsD5 fixture: planet76/op12/record18/mission14/type94/seed3609984532/tags[1]/race2. Landing18:46:41.479377Z; native CHAOS_LANDING18:46:40.210 with45-second grace.

Runner quit normally18:57:59.7918879Z/exit0. Actual restoration18:58:03.463871Z:10/10 targets allSHApass/allRestored, SHA25641c1e747f281dea83cb3dd850b373c4ee8afa8855593d1fc3639d79743816c0d. Root/pilot controlled all gameplay; auditor made no game calls.

## Population and diagnostic trace

Version-matched acceptance-audit-closed.json uses expected0.5.31/D5/explicit normalCloneWars.45 census rows/660.262 continuous seconds pass unchanged600 floor; no mature100-descriptor sample, so80/10/10 composition remains insufficient. Recognized descriptor peaks Bots2/Squids3/Bugs31, walkingAI46; descriptors are not independently health-confirmed live counts. Complete foreign transports1Bot/3Squids/1Bot/3Squids yield8unique births. LastSquid1proposal after finaldeath did not complete before mission reset. No observed admission-cap violation or basis for speculative tuning.

New trace summary is8birth/0queue/8prune, zero suppressions/overflow, zero remove_requested. D5 legacy transports correctly report queue_job0 rather than fabricated synchronous job ownership. Seven prunes have already-read HP<=0:861 corrupted_v3(-30/life1),858+862 beamer_champion(0/life2),970 berserker(0/life2),1089 beamer_champion(0/life2),1093 Illuminate staff(0/life2),1092 corrupted_v2(-4/life1). All seven still appear in the cached descriptor snapshot with explicit snapshot age0.007–0.167seconds. This establishes original health-gate untracking after nonpositive HP; it does not identify attacker, visible deletion, corpse removal or why engine state later disappears.

Last Marauder698 prune18:57:44.623 is bulk_generation_mismatch, health_unknown, cached_present1/age0.031. It occurs just before trace reset18:57:44.999 and package release18:57:45.000, after the final player died. It is not evidence of an unexplained mid-combat live deletion. Its individual death/engine cleanup cause is unknown. No Chaos remove request occurred; this does not certify every other mod/engine cleanup path.

Five LAAT cargo releases/two shotdowns; packages32/32released, zero skipped/retained. No native fault, unsupported-action warning or game-clock freeze found by final analyzer. No new source defect established.

## Fatal sources

Amounts are pre-armour event values, not UIHP loss. Exact raw logs retained in telemetry-closed-snapshot and structured events in closure-audit-receipt.json.

|Avatar|Fatal UTC|Source|
|---|---|---|
|655|18:48:43.058|Weapon699/bcb3210cf8ef49d3 owned tracedMarauder698/0002ba767df856f3; repeated32hits|
|826|18:50:22.112|SameMarauder698-owned weapon699|
|876|18:55:22.493|Dealer1091/212710da2e8366f5 owned tracedbeamer_champion1089/e8f19a0aa958e46d; final40, preceding30/40hits and corrupted25|
|1170|18:55:48.863|Warrior tier2 actor697/32541fc4ec7c9cdc,55|
|1262|18:56:34.435|SameWarrior697; repeatedWarrior/HiveGuard55hits|
|1282|18:57:13.642|Bug scavenger_predator694/aab438596f5e8fd9,40, precededWarrior55|

Two deaths are tracedBot-owned, one tracedIlluminate-owned, three native-faction Bug-family melee. Exact actor origin is established for those traced foreign actors, not inferred for every Bug. No friendly-owned fatal source is established. Pressure and operator observation/input latency do not establish a software targeting/despawn defect or justify bypassing health guards.

## Diagnostic-code recommendation

Recommend qualifying .31 as a bounded diagnostic instrumentation patch: reviewed source/strictbuild/targeted boundary fixtures plus actual8birth/8reasonedprune events, exact summary, no own removal/fault/freeze, and>600seconds continuity provide meaningful runtime evidence. This is **not** a disappearance fix or full-mission acceptance. Actual ground-queue/reentrant constructor tracing remains unqualified by this D5 legacy-transport run; visible disappearance and engine-removal cause remain unknown. Root owns integration timing after current21 pin ownership; auditor changed no canonical source.

Memory-review.json preserves all four views independently (private/working/GPUdedicated/GPUshared), first/last/min/max and missing counters.124samples:63premission/60mission/1postmission,18:35:09.668–18:57:54.123Z, using native landing/reset boundaries. Do not sum views as total physical memory or infer a leak from this phase-changing finite run. Gameplay outcome remains failed/unaccepted; releaseQualifiedfalse.
