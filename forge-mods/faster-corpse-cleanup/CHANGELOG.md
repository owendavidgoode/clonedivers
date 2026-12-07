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
