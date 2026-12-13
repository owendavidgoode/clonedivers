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

- Raised natural corpse persistence defaults to `15s` standard (`DelaySeconds=15`)
  and `20.0s` on D12 Clone Wars / Stormtrooper theater, eliminating `10-22ms`
  same-frame corpse vanishes.
- Added hard ragdoll settle floors: `>= 4.0s` on `HealthComponentData+0x541C`
  template decay (even if Mod Options Menu slider is `0`), `>= 3.5s` on Phase-2
  removals across Tiers 0-3, and `>= 1.75s` during `<7%` free EM critical danger.
- Disabled default `corpse_turbo_reaper`, prevented `corpseTurboReaper` from
  ever shortening Tier 0 (`<= 75%` EM occupancy), and added automatic migration
  for legacy `v2.2.0-v2.3.5` `clonedivers-host-options.json` files.
- Gated accelerated Phase-2 reaping strictly above 75% `EntityManager`
  occupancy (`75%` / `450` wrecks -> `10.0s`; `82%` / `650` -> `6.0s`;
  `88%` / `850` -> `3.5s`; `<7%` free -> `1.75s`).
- Decoupled Pass 1 row tracking/classification from Pass 2 Oldest +
  Off-Screen/Far (`>35m`) Priority Eviction with a `<28m` forward view-cone
  near-player shield in Tiers 1-2.
- Added 12 missing heavy Hulk (`cha_lieutenant_*`), Charger (`cha_charger*`)
  and Impaler (`cha_impaler`) resource hashes to supplementary Phase-2 wreck
  recognition, and fixed startup/reload effective delay logging.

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
# Changes

## 1.0.6

- Added support for Shared Callback Manager.
- Fixed a startup issue that could begin cleanup too early.
- Updated Mod Options Menu support for Bingus Megapack 0.2.0.
- Corrected the version shown in menu diagnostic messages.
- Kept the same cleanup options, saved settings and 5-second default.

Long death animations and some wrecks can last longer than the selected delay. Co-op support remains unconfirmed.

## Historical prerelease changes

### 1.0.6-alpha.5

- Fixed the startup issue that could begin cleanup too early.

### 1.0.6-alpha.4

- Added Shared Callback Manager startup support, with direct startup when the manager is absent.
- Preserved existing cleanup options and saved settings.

### 1.0.6-alpha.3

- Updated Mod Options Menu support for Bingus Megapack 0.2.0.
- Preserved the existing menu options and saved settings.

### Since 1.0.4

- 1.0.5 moved saved settings into Mod Options Menu and removed separate private saving.
- 1.0.6-alpha.1 introduced a new menu connection path.
- 1.0.6-alpha.2 updated legacy menu support.
