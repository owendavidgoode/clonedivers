Chaos Invasions 0.5.31 (`clonedivers.chaos-invasions`) adds cross-faction battles
and a distinct Difficulty 12 to Helldivers 2 build 25480438 on HellForge 0.5.
It uses the SDK 16 ABI with SDK 20 headers and the relocated EntityManager.

The native network list also needs expansion: a live city snapshot recorded
2,392 entries in its original 2,048-entry arrays, corrupting adjacent flags and
lookup entries. This candidate moves the flag arrays, gives each queue an
8,192-slot lookup allocation, and frees it through the native queue lifecycle.
All 84 affected instructions and both lifecycle functions are pinned before
installation. The list now matches the 4,096 EntityManager slots; gameplay and
ship-return qualification remain pending.

The 0.5.16 candidate expands city bodies and static actors to 524,288 while
retaining bounded combat and ragdoll pools. A separate pinned startup patch
raises the engine scratch reservation from 128 to 512 MiB; pages are committed
on demand. Both changes verify instructions and values before writing and
verify writes afterward. Failed writes restore the original values where
possible and report the rollback result. Live city qualification is pending;
these changes are not a claim that every memory or loading crash is fixed.

The candidate also rejects non-finite ray origins, directions and lengths at
the native physics boundary, returning zero hits without changing the queued
query handle. The observed D12 crash contained NaNs in the origin and length;
these drove native traversal into a stack overflow. Whole-function code pins
gate the guard and its caller diagnostic. The upstream producer is still under
investigation, and live qualification of this mitigation is pending.

The 0.5.16 candidate also guards the internal mesh query path. A later city
crash retained NaN inverse direction vectors below its overwritten traversal
stack. The guard leaves the collector unchanged for invalid queries, permits
legal infinite inverses on axis-aligned rays, and logs the first callers for
source diagnosis. The full 6,508-byte native implementation is pinned. This
mitigation still requires gameplay and upstream-producer qualification.

A traced AI sensor producer requested native node -1 on live one-node units
(scavenger predator/spitter resources), reading before their world-pose arrays.
That specific caller now uses the valid root node when its eye node is missing;
valid node indices are unchanged. Units that are gone or have no nodes produce
an unavailable position, which the ray boundary rejects. Whole-function pins
gate the helpers. This corrects the observed invalid lookup; full city lifecycle
and the separate post-death transition failure still require live qualification.

Difficulty 12 uses one base mission without a mixed partner and requests one
secondary and five optional objectives. A base mission can have several main
instances and prerequisite steps: city ICBM has three silos plus codes, power
and fuel. Difficulty 11 retains its partner-mission policy and eight optional
draws; city ICBM is a special family that is not mixed. Actual objective and
HUD/map counts still require mission qualification. The director counts walking
AI separately from map props and reserves space for foreign factions. Air runs,
autonomous AT-TE support and distant visual battles remain subject to the
configured host limits. Double stratagem counts are not implemented.

Build with `powershell -NoProfile -File build-offline.ps1`. This runs strict
native compilation, policy and failure-path fixtures, Lua menu checks and
package verification. Unit tests do not replace multiplayer, Linux, visual,
audio or complete mission acceptance. The full QA ledger is
`docs/maintenance/2026-11-28-full-qa.md` in the Clonedivers repository.

Earlier implementation changes:

Co-op Ground-Surge & Mission-2+ Preload Re-Arm (0.3.5):
- Routes foreign Automaton waves in multi-player co-op (`player_count > 1`) through
  ground surges (`SpawnUnit` RPCs) rather than foreign `BotDropship` transports
  whose `cargo_faction` is unreplicated to joiners (`game.dll+0x684a70` crash fix).
- Distinguishes inconclusive `PackageStateExe` reads (`-1`) from confirmed unloaded
  packages (`0`) and resets Chaos-owned `ref_count == 1` slots in-place when
  `PackageStateExe == 0` after level teardown so Mission 2+ re-arms foreign preloads.

Bot Drop Deadlock & Mega City Hardening (0.3.4):
- Dynamic partial-headroom wave sizing (`ChaosEffectiveSquadSize`, `total-war`
  `faction_cap=12`) and alternate-faction fallback on per-faction cap so foreign
  drops never deadlock when `total_live < total_cap`.
- Removes non-combatant paired sub-entity `0x426b3df007be9f18` from enemy
  tracking, prunes HealthManager-less phantoms (`>5s`) and Mega City stranded
  units (`>180s` & `>150m` from all living players), prefers street-level
  anchors (`|dz| <= 6m` primary / `<= 12m` fallback) with `20m` anti-clustering,
  and suppresses known corpse-wrapper `CHAOS_SPAWN_UNMAPPED` log noise.

2-4 Player Co-op & D11 Mega City OOM Hardening (0.3.3):
- Strictly defers all foreign package preloading until `HF_STATE_MISSION` (zero
  foreign package requests during `HF_STATE_PREPARE_MISSION` level generation and
  `RenderTerrainLightingMaps`), with a `1.0s` post-drop settle and smooth
  faction-by-faction `RefcountedPackageRequest` pacing (`6` pkgs/sec, max `2`/tick),
  plus SDK 16 `HF_ON_MESSAGE` readiness reporting and late-join preload barrier.
- Strict authoritative Host execution (`Host()` + `hf->is_authority`) for spawns,
  Director scopes, Cargo patches, and perception narrowing.
- Mid-mission host migration continuity via client passive foreign-spawn tracking
  and SDK 16 `HF_ON_SHARE` (`share_set`/`share_get`) without resetting live counts,
  `mission_budget`, preload residency, or landing grace.

Features:
- Fail-closed 32-byte code pins (`hf->read_code`) verifying 13 native game.dll
  functions (`0x953150`, `0x953580`, `0x952EB0`, `0x8B61F0`, `0x8B5C80`,
  `0x13C6D30`, `0xBE1340`, `0x4F8AF0`, `0x12FE350`, `0x12FE680`,
  `0x687E5E`, `0x683E50`, `0x6852F0`) before calls/writes.
- All-peer curated foreign package preloading in `HF_STATE_MISSION` (game thread):
  detects mission faction from `[director+0x518BC]`, preloads base faction packages,
  transport units (`0xDB90077E76FAA025` Dropship / `0x74E2285C01DA4F71` Warp Ship),
  and packages of up to 6 curated non-boss infantry/medium units per foreign faction
  via `0x4F8AF0` and `0x12FE350` while keeping the ref map `<75%` full and gating
  readiness on `ArePackagesIdle(NULL)` (`0x12FE680`) + engine part `state==4`
  (`parts <= 1024`).
- Host/Solo bounded wave spawner respecting `0x952EB0` headroom, `total_cap`,
  `faction_cap`, `mission_budget`, and `0x8B5C80` ground anchor projection (`38..62m`
  from anchor player, `>=28m` from all living players, `|dz| <= 6m` primary / `<= 12m` fallback):
  * Automatons (`CHAOS_BOTS`): `0x8B61F0` Dropship (`0xDB90077E76FAA025`) + smoke flare FX,
    with 22s fallback to staggered `SpawnRosterRow(..., flags=0x3C)` if transport
    slots are busy or yield 0 units.
  * Illuminate (`CHAOS_SQUIDS`): scoped `[director+0x518BC]=4` across synchronous
    `0x8B61F0(..., 0x74E2285C01DA4F71)` (immediately restored), with 22s fallback to
    staggered `SpawnRosterRow(..., flags=0x3C)`.
  * Terminids (`CHAOS_BUGS`): `TriggerParticleFx(0x7B)` + `TriggerBreachBurst(0x7B)` +
    staggered `SpawnRosterRow(..., flags=0x24, kind=3)` over ~3.5s.
- Host/Solo 250ms mutual-hostility perception narrowing on `BHV_PERCEPTION` (`+0x13E8`,
  stride `0x13F8`) leaving `BHV_FACTIONS` (`0x3326CB8`) untouched so players, SEAF,
  Sentries, and up to three enemy factions fight in 3/4/5-way battles.

Kill switch: `chaos.stop` in the staged mod folder (`hf->mod_folder`), latched until
session restart. Menu bridge: `%LOCALAPPDATA%/Clonedivers/ChaosInvasions.values`.
Build & test: `powershell -NoProfile -ExecutionPolicy Bypass -File build-offline.ps1`.

The 0.5.17 candidate handles the SDK projectile result contract. Air-run bolts
that return HF_ACT_WAITING retry without consuming the bolt, with a five-second
burst deadline. Refused/loading/queued projectile calls no longer inflate AT-TE
or virtual-battalion salvo counters. A counted salvo means at least one SDK
DONE/REQUESTED result, not visual confirmation of rounds or damage. This fixes
firing retries and telemetry; it does not resolve or qualify the city crash.

The 0.5.18 candidate requires a validated ground-ring anchor for AT-TE hull
deployment. It no longer uses the air-target helper, whose failed-projection
fallback could place the walker at the dropping player's altitude. Missing or
out-of-range ground defers deployment; ordinary ground deployment and
leapfrogging remain enabled. This addresses a reproduced placement defect;
crash-cause attribution and live qualification remain pending.

Live testing rejected 0.5.18: the projection helper can retain pod altitude, so
projection alone does not establish ground contact. The 0.5.19 candidate also
excludes avatars whose controller still marks them spawning, using the same
readiness condition as the gameplay harness. Grounded teammates remain valid
while another player drops/reinforces. This prevents treating life-state 3
alone as a landed player; live placement and crash qualification are pending.

0.5.25 retries SDK HF_ACT_WAITING at the same Eagle impact and step until accepted/refused or the existing five-second run budget expires. Logs identify exact profile, native payload type, SDK result and expiry; requested/queued is not visual impact proof.

0.5.26 applies the configured initial landing grace to new hostile Vulture/HMP dispatch, freezing their cooldowns during grace while retaining friendly Eagle cadence, owned active effects, WAITING retries and co-op authority. This is dispatch pacing, not protection from existing/native enemies; reinforcement-specific grace is not claimed.

0.5.27 extends population-deficit targeting to ordinary D1-D11 under the Clone Wars preset, retaining normal wave caps/cadence and no D12 surge/floor. D7+ normal variety uses the bounded ground queue with at most one added heavy per six-unit batch; other presets retain their ordinary behavior. Virtual enemy groups count toward composition but are not enabled on lower difficulties. Native autonomous spawning prevents an exact instantaneous ratio promise.

0.5.31 resolves the native curated roster during ordinary Clone Wars mission initialization before composition selection, including the all-foreign-resident fast path. This initializes native readiness without foreign ownership or requests for native packages. The .27 ratio policy and .26 hostile initial grace remain.

Normal Clone Wars census telemetry samples every15 mission-clock seconds independently of wave dispatch, using the existing recognized population sampler and log throttle without changing RNG, wave cooldowns, budgets or spawning.

0.5.31 adds bounded adaptive normal Clone Wars admission: desired foreign descriptors approximate primary/8, capped at32perforeign/64concurrent owned commitments and6ownedprimary. Normal casualty replacements retain150s/max4 cadence rather than stopping forever at36lifetime expenditure. Global AI/descriptor/network/headroom and package/peer gates remain unchanged; no native deletion. Exact equilibria/allzero admit no extra cohort; next-unit deficits support partial1-3 arrivals. Counts are recognized EM descriptors, not independently health-confirmed visible enemies. D12 stays on its existing theater policy even with a stale/clamped director11 row. Saturated safety/capacity is reported honestly; this isolated candidate is not runtime qualified.

0.5.31 adds bounded disappearance diagnostics using existing values and cached snapshots. It changes no spawn, liveness or removal decisions. This isolated diagnostic candidate is not runtime-qualified.
