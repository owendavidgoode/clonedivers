# Bounded extraction audit of the functional run

Read-only saved-file review, no new game probes, input, process operations or runtime changes. Evidence snapshot: `C:/Users/goode/Clonedivers-QA/dec04-functional-01/extraction-readonly-audit-01.json`.

Run `20261204-000849-mods-hellforge`, HellForge session `134aa2af759c41c58c8135438643e50b`, root-owned PID 262156. Files were still changing; this is not a final session-exit/restoration receipt.

## Saved avatar sequence

| UTC | Saved observation |
|---|---|
| 06:52:50 | Avatar 561, 125/125 HP, ready. |
| 06:59:05 | Different avatar 4194407, 125/125 HP, ready. The interval is not continuously sampled. |
| 06:59:23 | life 2, not ready: local player not alive. |
| 06:59:30 | life 3, not ready: avatar still spawning. |
| 06:59:53 | New avatar 4194440, 45/125 HP, ready. |
| 07:00:02 | Same avatar, 1/125 HP, ready. |
| 07:00:03 and 07:00:11 | life 1, not ready: local player not alive. |

These changes support repeated avatar lifecycle/damage transitions and explain why the health guard denied input. They do not establish a freeze, guard defect, damage source, extraction collision, friendly fire or enemy attack. The telemetry has no damage-instigator field. `tactical.life` and the nested HealthManager `health.life` are different fields and should not be conflated.

## Actual Patrol delivery

- 06:52:23.589: `SUPPORT_SQUAD_QUEUED: SEAF Patrol Squad`, beacon 1160.
- 06:52:23.591: `SQUAD_CALLED`, shuttle 1161, network 1015; survivor cohort enrolled.
- 06:52:25.142: six passengers tracked.
- 06:52:34.139: `SEAF_LAAT_ARRIVAL`, shuttle 1161, `outcome=cargo_released`, age 10.6 s, HP 1320, synthetic damage 480.

The saved session log contains four cargo-release arrivals and four shotdowns at this snapshot. No extraction resource `ef3a4136b21592cb` was enrolled in the recorded LAAT cohort lines. Root reports the extraction shuttle visibly landed; no screenshot acceptance or successful boarding/mission completion is inferred by this text-log audit.

Delivery is established, not indefinite troop persistence. Later squad-maintenance `entity missing` / `soldier no longer alive` entries exist for other cohorts; these alone cannot distinguish ordinary death/retirement, tracking loss or a disappearance defect.

## Fault scan and limit

The bounded copies of modloader, Chaos, Heavy SEAF and backend-stderr logs contain zero matches for native crash lines, c0000005, game-clock freeze, out-of-memory, fatal, unsupported, or unhandled-exception patterns. Routine `corpse freeze:` counters were explicitly excluded from the game-clock-freeze pattern. `result.json` still reported `observing`, with no completed game exit at review time.

No clean-exit, extraction success, sustained QA acceptance, absence of future faults or restoration claim follows from this snapshot. Root owns final session completion and exact installation restoration.

## Subsequent visual-run death attribution

Separate read-only audit for run `20261204-010641-mods-hellforge`, session `89dc7592f0894289bf95f33e2a37120e`, root-owned PID 260028: `C:/Users/goode/Clonedivers-QA/dec04-visuals-02/deaths-readonly-audit-01.json`. The existing native lab helper enabled read-only SDK damage/kill attribution at 07:07:10Z; no new listener/probe was installed by this audit. Its logged damage amounts are pre-armour and must not be equated mechanically to each observed HP delta.

- Avatar 545 took four 40-point pre-armour hits at 07:25:04.895 / 06.589 / 07.376 / 08.939 from actors 563/568, resource `51eea86bf6997e4e`, a known Bug/Scavenger resource. The last hit has a matching kill record.
- Saved tactical samples show those same targets closing from 8.50/10.68 m at 07:25:02 to 1.57/1.79 m at 07:25:06 while the root was dialing. HP changes 125 -> 85 -> 17 -> not alive. This is direct nearby-enemy exposure, not absence of attackers established by the forward-facing image.
- Avatar 673's 07:26:08 kill is attributed to known Bug resource `be39e313a1e46bb9`.
- Avatar 714 took Bug hits at 07:28:08/10, then was killed at 07:28:12 by a projectile whose owner resource is `604a794ec45bb820` (catalog: Elevated Overseer, Illuminate). Projectile identity and owning shooter identity are kept separate.
- Avatar 774 took 32/33-point projectile hits at 07:30:03/04; owners `4019623142351cb6` and `ae63e525853d7044` are known Bots. Kill recorded at 07:30:04.783.

The audit snapshot contains 25 damage/kill rows and 15 health/lifecycle transitions. Recorded control calls are only inspect (49) and tactical (155); no recorded kill_self, camera_orbit or stratagem-control call appears in that stream. Player-input receipts contain bounded ordinary actions and zero recorded releaseErrors. Source review of the Bingus agent finds mailbox polling, heartbeats and chaining of the prior update, without a built-in movement/combat autopilot. `controls.lua` exposes an explicit kill_self capability, but no invocation is recorded; its optional orbit wrapper changes the camera, not player movement. Physical input and Ctrl dialing retain finally-release code.

These files support active enemy attacks during equipment-test exposure as the explanation for the examined deaths. They do not establish friendly fire, autonomous background player movement, stuck physical keys or a game bug. No live key-state probe was made, and arbitrary unrecorded external actions cannot be excluded solely from file review. No gameplay/source changes were made to suppress danger or bypass the health guard.

## Visuals-02 closed-run objective ledger

Run `20261204-010641-mods-hellforge` / session `89dc7592f0894289bf95f33e2a37120e` was a D1 equipment and appearance test. Root observed **HUD .2 functional PASS** and **neutral02 AT-TE visual PASS**; fleet textured06 was **REJECTED for art**, with textured07 prepared for a later comparison. These are specific functional/visual observations, not mission-objective completion or long-D12 qualification. No mission objective completion is claimed for this run.

Final HellForge result: `completedUtc=2026-12-04T07:36:33.8415263Z`, `status=observed`, `exitCode=0`, `gameExitCode=0x00000000`, `gameExitedNaturally=true`. The bounded closed-run analyser saved `C:/Users/goode/Clonedivers-QA/dec04-visuals-02/acceptance-audit-closed.json`: zero detected native faults, unsupported-action warnings or game-clock freezes; three LAAT cargo releases and one shotdown; no extraction transport enrollment; package release reports zero retained packages. There are no population census or air-payload rows in this D1 log. D12 composition/species/long-duration and eight-profile requirements therefore remain unqualified. Notice replication, nearby disappearance behavior and perceived audio remain outside this text-log acceptance.

No saved memory/sysstat/metrics file was found in this harness run. The result has no memory time series. Thus this closure cannot establish peak working set, private bytes or leak absence; zero matching out-of-memory/fatal patterns is only a bounded fault-scan result.

Initial `stop.log` restoration stopped safely on a concurrent edit to the isolated profile's `input_settings.config`. Root's `input-manual-restoration.json` records preserving the expanded game-written settings (SHA256 `cf0fcc7114ece46e02eda3f0a7d375637c41a9312d5b95f5ea1a6475ded45a26`) and restoring the original input SHA256 `e5bb79044d756fa1030caf6cc78b999826a451373947ff0b5297df45c1122c2f` at 07:39:56Z. At this audit snapshot `stop-final.log` was empty: full installation SHA restoration remains pending the separate root-owned final receipt. This audit performed no game actions or installation writes.

Final root receipt supersedes that pending state: restoration completed **07:40:41Z, all 141 targets SHA256 PASS**. Root independently confirmed original graphics SHA and depth-of-field enabled. The initial conflict and preserved expanded input save remain recorded above; no failed first restore is represented as successful.
