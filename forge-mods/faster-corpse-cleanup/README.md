## 1.0.6-clonedivers.21 - Mission end and squad wipes

Cleanup waits for an active mission and at least one spawned player with an avatar network ID, in both Clones and Empire. The SDK `ChangeState` hook pauses cleanup before the old state exits. Player-down and mission-end events also interrupt a removal batch while the game still reports state 4, even if the hook is unavailable. A wipe clears stored ages and work credit. Respawning starts a fresh scan, and a mission-end event stays closed until the next mission or a state change. The game always receives its queue update. Owned template changes can be restored on the ship.

## 1.0.6-clonedivers.18 - Rapid return to a mission

If a cleanup request returns to the ship or the player loses host authority, cleanup clears the old queue ages and unused work credit immediately. A matching row in the next mission starts with a fresh timer. The settling and pressure limits are unchanged.

## 1.0.6-clonedivers.17 - Wreck queue lifetime

The game can shorten the wreck queue during a cleanup request and leave the previous row bytes in memory. The next request now checks that its row still belongs to the current queue. A retired row or unreadable count stops the batch until a fresh scan. Fixed rows, delay settings, pressure thresholds, host checks and health checks are unchanged.

## 1.0.6-clonedivers.16 - Full queues and pending removals

When all 2,048 tracking slots are occupied, cleanup keeps the existing
owners and skips repeated searches for free slots until a slot opens.
Before a further request, cleanup checks for newly pending bodies even
when the list length stays the same. Invalid entries or a nested queue
update stop further requests until the next normal update. Each game
update still runs once. Disabling cleanup during a request leaves its
original identity in the log without changing the cleared tracking slot.

The default timers, pressure thresholds and host controls are unchanged.

## 1.0.6-clonedivers.15 - D12 cleanup and frame cost

On a fresh Clone Wars Difficulty 12 session with automatic cleanup, the game
handles the 20 second timer while the queue is healthy. Extra removal requests
resume immediately under pressure. Explicit delays, menu edits, turbo and
disabled cleanup keep their previous behavior.

Queue scans now visit occupied slots in order. Pressure checks still measure
the entire current snapshot, but build the lookup table only for uncached
entities. Returning to the ship clears tracked records once.

## 1.0.6-clonedivers.13 - Startup and session shutdown

A game-loaded notification received during setup now waits for an active
dispatcher tick. Late callbacks stop scheduling cleanup after session end.
If a session ends during a batch, no further removals are requested in that
batch. Existing age thresholds, authority checks and retry timing are unchanged.

## 1.0.6-clonedivers.12 - Queue diagnostics across missions

The first 120 detailed queue and removal messages keep their original limits.
CC_LEDGER tracks later phase changes, identity replacements, handoffs, missed
rows and requests in a 512-row ring. CC_LEDGER_TOTAL marks each tracking reset.
A missing final checkpoint, dropped or pending rows mean incomplete evidence.
An unseen queue row or a returned removal call cannot prove when a body stopped
rendering. The log uses existing observations and does not change cleanup policy.

## 1.0.6-clonedivers.11 - Queue ownership across death transitions

The reaper now checks that the selected row still belongs to the exact unit,
entity and phase it classified. Conflicting owners defer cleanup. A recycled
unit starts a new timer. A recognized transition from an owned first phase to
a second-phase wreck wrapper preserves elapsed queue time. The standard 15 s
and theater 20 s defaults, host controls and pressure policy are unchanged.

The bounded \`CC_QUEUE\` log samples phase, handoff, replacement and unseen
events (up to four per tick and 120 per process). Correlate tick, unit and
entity with \`CC_REMOVE_REQUEST\` and video. An unseen row means only that a scan
no longer found the entry. Only a visual observation can confirm disappearance.

## 1.0.6-clonedivers.10 - natural corpse persistence & >75% EM oldest/off-screen reaper

Restores natural 15-second standard and 20-second D12 Clone Wars / Stormtrooper
battlefield corpse persistence so dead enemies and fallen SEAF troopers always
play their full death animation, dismemberment and Havok ragdoll collapse.
Enforces hard ragdoll settle floors (`>= 4.0s` on `HealthComponentData+0x541C`
templates even when `DelaySeconds` is `0`, `>= 3.5s` on Phase-2 removals across
Tiers 0-3, and `>= 1.75s` during `>93%` EM critical danger — never `0.00s`
frame-1 pop-outs). Automatically upgrades legacy `v2.2.0-v2.3.5`
`clonedivers-host-options.json` (`corpseDelaySeconds: 0, corpseTurboReaper: true`)
files to natural `20.0s` decay with turbo off.

Accelerated Phase-2 cleanup engages strictly above 75% `EntityManager`
occupancy (`>= 3,072 / 4,096` live slots or `>= 450` wrecks -> `10.0s`; `82%` ->
`6.0s`; `88%` -> `3.5s`; `<7%` free -> `1.75s`), and `corpseTurboReaper` never
shortens Tier 0 (`<= 75%` occupancy). Decouples Pass 1 tracking/classification
from Pass 2 Oldest + Off-Screen/Far (`>35m` or behind camera) Priority Eviction
with a `<28m` forward view-cone near-player shield in Tiers 1-2, and adds 12
heavy Automaton Hulk, Terminid Charger and Impaler resource hashes for
symmetric Phase-2 wreck cleanup alongside all 36 Chaos `v34` `owned_*` aliases.

## 1.0.6-clonedivers.9 - offline tested; runtime unqualified

Explicit `corpseDelaySeconds: 0` now means zero seconds for template decay and
phase-2 cleanup. Unset delay remains the natural 22-second theater default.
Turbo caps an unset phase-2 delay at 2.5 seconds and raises tiers 0-2 to eight
requests/update at 60 requests/second; explicit delays and stronger emergency
budgets retain precedence. Health sampling shares 256 SDK operations and 12
attempts per update.

Native phase-2 wrecks whose health records have already been removed can be
reaped only after two empty-terminator lookups, stable map header/manager/count,
and matching EngineEntityIndex generations before/after. Live EM descriptor,
authority, native queue row and pending-removal checks still precede the call.
Positive health, nonterminal life, mutations, failed reads, probe limits and
exhausted budgets fail closed. This bounded stability sandwich does not lock
engine writers. All 36 Chaos v34 owned resource hashes are recognized.

Offline tests cover zero/unset delay, turbo, alias membership, actual removal,
positive/nonterminal vetoes, generation/map/manager mutations, every absent-path
read failure and insufficient budget. No game launch or crash-cure claim.

## 1.0.6-clonedivers.8 — isolated, runtime unqualified

Optional factory removal now requires fresh, identity-valid terminal/nonpositive health. Current positive, unknown, stale, or budget-limited candidates wait, including after diagnostic caps expire. The shared64-operation/four-attempt health budget is unchanged; fully validated throughput may be lower and more bodies may remain until native cleanup. Native cleanup, authority, age/resource/queue/actor caps and decay settings are unchanged. Current Clones/Empire package IDs are recognized. This is not a demonstrated disappearance, memory-pressure or crash cure.
# Faster Corpse Cleanup 1.0.6

Shortens how long enemy corpses remain. The Mod Options Menu provides an enable switch, a cleanup delay from 0 to 120 seconds, and Extra corpse cleanup. The default delay is 5 seconds; 120 selects original game timers. Zero requests the earliest cleanup after the game confirms a corpse. Death animations and wreck effects can last longer than the selected delay.

The menu provider owns saved choices. Existing option IDs, defaults, read-only INI defaults and legacy UMM selection priority are preserved. Turning Extra corpse cleanup off keeps timer changes and skips the extra corpse checks and removal requests. Bodies already removed cannot be restored.

## Targets and dependencies

The reviewed target is HellForge 0.3.0-beta, engine 0.1.41, SDK 15, commit 4a5373b88b8d001b58927edc27aa1b998578fe9f; game build 25480438. The native menu target is the separately supplied Bingus Vanilla Plus Megapack 0.2.0 image, DLL SHA256 6205b8c5699b9f07118b334cc4ee3e053a3023c9e973f94de1db18c68b31f02f. No provider is bundled. CLIENT_INTERFACE.md records the interface guards, provenance and limits.

The client uses Shared Callback Manager through client SDK 0.2.0. When the complete startup roster lists the manager, it uses bounded shared admission to the separate Shared Callback Manager 0.1.0 provider, ABI 1.0. A listed but unusable provider leaves cleanup inactive until restart. Proven provider absence permits one direct registration during initialization. There is no late direct fallback or second business callback.

Callbacks remain closed until event setup and startup/ready logging finish. The final atomic publication cannot overwrite a terminal stop. Pending readiness is accepted, and failed admission or cancellation retains callback storage for the session.

## Validation and known limits

The 1.0.6 preparation checks the emitted version banner, a fresh default eight-C Windows build, static DLL metadata, the complete package and a matching rebuild from its actual ZIP source. Only the two version strings and release metadata/prose change from accepted alpha.5. Comparison-proven unchanged cleanup, menu and startup evidence is reused; it is not represented as a fresh full-suite run. Later documentation-only revisions reuse the build and source-rebuild results after verifying that every source, header, build input and DLL byte is unchanged.

Historical alpha.5 evidence includes 30 owned Windows startup cases, the original eight cleanup test groups and menu transport51/binding34/mapping40 checks. Loader/provider/timer boundaries in the startup fixtures are owned substitutes; native menu acquisition is disabled in the owned startup/cleanup fixtures. Three later alpha.5 session logs record successful loading, menu registration, cleanup setup and natural exit0, using shared admission in two sessions and DIRECT in the third. Those observations belong to alpha.5, not this new binary. They include no frame-time or complete corpse-removal measurement, and each session reports sandboxed:false.

No 1.0.6 game, provider DLL or product DLL is executed during this preparation. In-game behavior, complete provider interoperability, persistence across changes, shutdown robustness, sandbox behavior, frame times and co-op are not qualified by these checks. This release preparation claims no confirmed lag or shutdown fix.

## Logs

The menu diagnostic banner now reports 1.0.6. Repeated unchanged diagnostic events are deliberately suppressed; dropped counts alone are not failures. The existing capture limits remain unchanged. DSP entries record startup/ready results and business callback milestones1/120. Numeric thread IDs are sampled observations, can be reused and do not measure live thread counts or frame time. The client adds no HF logging from SDK recovery timers.

## Installation and removal

With the game closed, preserve the current package and menu preferences, then import the complete ZIP through HellForge's mod manager. Enable one Faster Corpse Cleanup version. Keep separately supplied providers unchanged. Installation needs no shell commands or external compilation.

To remove the mod or roll back, close the game and use HellForge's mod manager to disable/remove this package or restore the earlier package. Provider-owned saved values are separate from the client package. Never swap DLLs during play. Do not use official game servers or players.

Complete corresponding source, build configuration and required legal notices are included. BUILDING.md and build.ps1 are developer-only reproduction material. Earlier packages and guides remain historical; no new guide/PDF is included. This preparation performs no installation or game launch and does not publish the package.


## Isolated cleanup7 pre-removal health diagnostic — runtime pending

Uses existing SDK named EngineEntityIndex/HealthManager globals and bounded reads to sample full-EID health before the unchanged final removal guards. Records current/max/life, first/last generation and descriptor identity, monotonic sample/request timestamps and explicit unknown reasons. observed_terminal means the validated native health life field is terminal; native_phase2 or missing kill event alone is not death/alive proof. Sampling failure never changes cleanup decisions.

All samples share64 SDK global/read operations and four attempts per native cleanup update; each hash search stops at32 probes. Process lifetime256 sampling attempts and existing120 removal-log rows bound instrumentation. No health reads occur in kill callbacks, no pointer/history persists across samples, and no health/stat/game writes or HealthRecord native calls are added. After caps or unknown contexts, original cleanup continues and logs explicit unknown status. This is not a disappearance or freeze fix.
