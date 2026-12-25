# Chaos Invasions 0.5.106

## Changes in 0.5.106

- Added 2-second throttled `mtime` + file-size hot-reload of `mods/clonedivers-host-options.json` on host/solo (both on ship and mid-mission) while remaining a strict no-op on `HF_SESSION_JOINER`.
- Added Dynamic Galactic Battle Director modes (`directorMode`: `"standard"`, `"campaign-arc"`, `"adaptive-frontline"`, `"behind-enemy-lines"`):
  - `"standard"`: Preserves deterministic D12 / Clone Wars / standard wave pacing unchanged.
  - `"campaign-arc"`: 3-phase battle escalation (*Recon/Beachhead* -> *Counter-Attack Surge* -> *Extraction Siege Climax*) plus cross-mission session Operation Momentum (`[-3, +3]`).
  - `"adaptive-frontline"`: Live frame-time EMA and squad-spread self-balancer scaling outer virtual-regiment firefights, salvo rates, spawn ring radii, and lone-split-player wave sizes.
  - `"behind-enemy-lines"`: Commando infiltration tightening ambush rings, suppressing autonomous AT-TE armor columns, and shifting horizon skirmishes to enemy-held patrols.

## Changes in 0.5.105

- Hosts wait for a complete, unique squad roster before admitting auxiliary units or foreign cargo. A failed roster read preserves existing readiness.
- Queued foreign ground reinforcements wait for a complete roster. Hosts still allow ten seconds for a new player’s first readiness message.
- Clients repeat their current readiness every five seconds, even after loading finishes. Hosts block strict remote admissions if the message subscription fails.
- Reloading host settings keeps D12 patrols stopped until the director reopens them, including on the D11 fallback.
- D12 faction ratios reuse the current walking counts and still include newly queued and reserved units.
- Emergency cleanup rotates through distant enemies so known corpses behind living units get checked. Both identity checks and current health evidence still apply.
- Offline builds reject a stale compiler junction or a Zig version other than 0.17.0 and stage fresh SDK headers.

## Mission transitions and reinforcements in both packs

Chaos checks the mission and squad before issuing work. The SDK `ChangeState` hook closes admission before the old state exits. Mission events and world checks remain active if the hook is unavailable. A wipe suspends requests, retires warnings and cancels unsent orders. A living squad can resume. Mission end detaches issued identities and drains owned package references in batches of up to 12. A failed read or changed manager keeps the remaining claims charged to their original owner. A new mission cannot borrow them. `CHAOS_MEMORY` reports process-wide private commit alongside package and alias counts at transitions and once a minute.

With the Clones or Empire presets, the first minute of D12 reserves Chaos arrivals for the planet faction, subject to landing grace. Through minute six the ordinary D12 rotation gives each supporting faction at most one place per four confirmed nearby defenders, including outstanding orders. The approach still requires a real dropship, warp ship, breach or outpost. On solo Bot planets, spare places follow an observed native drop instead of requesting the extra Bot hull implicated in previous crashes. D11 gives the native faction the first minute and then two of every three opening choices.

After the first minute the host checks for fewer than 72 walking enemies on D11 or 132 on D12 within 260 m of any living player. Each confirmed enemy counts once. Unlocated live enemies and passengers already promised reduce the request. A new relief formation needs room for at least eight enemies while preserving 2,400 free entity slots. Small gaps and blocked offers wait two seconds before retrying. On sparse D11 fronts the timer defers an overlapping wave if the chosen faction is present and the full wave would overshoot 72. The usual roster, ownership, peer, mission, hull and placement limits still apply. A wipe, extraction or teardown stops these extra requests. See `CHAOS_COMBAT_FLOOR` for observed counts and admissions. Empire skips the extra CIS gunship preload and retains shared roster packages.

Relief favors a 50/25/25 split and tries another faction when a carrier is busy. Foreign relief and ordinary D12 foreign Bug breaches count their own outstanding orders against a projected 55% local share. Sparse fronts can instead support a quarter of the target or two per other fighter, capped at 28 on D11 and 52 on D12 for this exception. D12 foreign relief also respects the 110-unit world ceiling. A front without a suitable source can stay below target.

After the first minute, a fresh solo D12 front schedules one hull per launch. A faction waits 30 seconds between launches. The shared gap is 20 seconds, or 15 seconds for a faction's first launch. Doors and descending ships remain eligible. Every hull keeps its full 60-second cargo reservation and a pending manifest can extend that hold.

On solo D11 and D12, an existing nest or flying cohort can support up to two Shriekers within the shared process budget for native variants. This requires a positive roster weight, a cached unit and resident packages. The stalled-unit check is limited to owned solo infantry more than 260 m away. It needs 90 seconds of negligible movement and unchanged health, with the actor behind the avatar for at least eight seconds. A removal request alone gives no spawn credit.

Venators and Imperial Star Destroyers now use terrain-projected 120 mm impacts and an orbital precision finisher. `CHAOS_SKYBOX_FIRE` records one new explosion queue entry for the round. Check the actual blast and damage in game. The brief bolt follows the live hull direction. An invalid target, unavailable payload or refused queue entry produces no bolt. Air passes use a grounded beam and closing ring. Inbound text updates silently.

## Launcher Total War with Clone Wars theater

With two or more living players on D12, the launcher's default 55–365 m setting now draws breach sites at 75–100 m and ship landing sites at 85–100 m before terrain projection. This shortens the approach without increasing wave sizes or changing cooldowns. Solo, D10, D11 and custom ranges retain their previous placement rules.

At D10 the timer offers ten units every 25 seconds with a mission budget of 3,600. D11 rotates its opening drops between living players, then offers ten units every ten seconds with a budget of 10,000. D12 retains the 25,000 budget and shifts more arrivals to carriers, breach portals and outpost doors. The D12 director patrol setting is 60 with a 24-second interval. See src/chaos_invasions.c (ChaosScaleDefaults and ChaosTierChoice) and src/ultrakill_d12.h.

Physical delivery remains conditional on source availability and capacity. A ship can mount six passengers. A low hovering hull releases escorts individually, at least 0.45 seconds apart. On steep terrain a stable hull up to 22 m above the landing point can qualify after 6.5 seconds. A factory dispatch queues at most eight units on the far side, 1.5 seconds apart. The native director still creates ground patrols.

## Verified same-mission owned-alias DestroyEntity retirement

Active solo D12 `owned_alias` units culled or despawned by the native director via `RemoveEntity` -> `DestroyEntity` (without emitting `KillDispatch` / `HF_ON_KILL` or leaving a `HealthManager` corpse row for 250 ms tracker polls) now retire their active same-mission `g_owned_alias` slot once `DestroyEntity` runs on the authoritative game thread and both `EngineEntityIndex` generation advancement and `EntityManager` descriptor clearing are confirmed in the same mission epoch. Refused `forced == 0` calls, partial mutations, off-thread calls and prior-mission (`detached == 1`) reservations remain untouched.

## Ground-projected Bug virtual-march promotions

Promoted outer-ring Bug virtual regiments now project their 2D march coordinates onto playable terrain via `CallProjectAnchor` and validate horizontal snap (`<= 36 m`), player range (`38..275 m`) and vertical separation (`<= 42 m`) before opening a Bug Breach portal. Ungroundable water, cliff or off-navmesh march points keep the regiment marching instead of opening floating or buried portals that fail native roster materialization and accumulate unretirable `pending[2]` alias debt.

## Transport reservation retirement and D12 foreign spare escorts

In-flight transport wave timers keep advancing and retire cleanly at 22 seconds during solo D12 respawn grace, and drop-zone expiry retires the owning transport receipt once its last bound drop zone expires so 60-second cargo windows cannot stay pinned across chained respawns. Uncached resource hashes enter the 2.5-second in-flight cache tracker only when a carrier or queued constructor commits, preventing aborted preflights or waiting jobs from occupying cache slots. Foreign spare-escort top-ups onto descending carriers now also run when a verified solo D12 mission reports a tier-11 director on Clonedivers or EmpireDivers.

## Exact Warp passengers, Bug variety and handoff safety

Exact Warp Ship passenger manifests check their own cache eligibility directly instead of being replaced or vetoed by a different cached Squid entry. Missing Bug species receive a bounded second-batch draw on ordinary solo D12 rings. Contiguous roster reads combine during private spawn checks, and stale alias, variety, and interrupted breach callbacks are rejected before changing successor mission state.

## D12 deliveries and mission handoff

Solo D12 missions can use a tier 11 director. A Warp ship can deliver a smaller group when the full formation will not fit. The same capacity limits apply. An enemy's last health reading can now confirm a death between routine checks if its identity still matches the earlier living actor.

Distant groups keep moving and firing. Only enemies close enough to arrive need the full arrival checks. If a mission ends during an update, the replacement mission keeps its own totals. Joining players who become host during a retry leave the previous mission's aircraft alone.

A Bug breach with two inconclusive first attempts waits for an existing pair of scheduled retries before accepting another order. Cleanup of interrupted reinforcement markers can retry without touching newer warnings.

On solo Clone Wars D12 Bot worlds with all three factions present and ready, extra Bot orders can wait when Bots hold at least 60% of a population of 30 or more. The opening minute and existing orders stay unchanged. Autonomous walkers retry only unresolved support slots and stop on vehicle or mission changes.

Package callbacks recheck ownership and the reference table. Failed releases retry once a second on the game thread, including a direct return to mission preparation. A partial release leaves the remaining claims with their original owner.

When the live D12 director reports tier 11 and the private unit cache is crowded, ordinary Bug breaches and Squid escorts prefer eligible entries already in that cache. Transport manifests still use their original roster.

## D12 Bug reinforcements

In solo Clone Wars on a Bot world, the default theater can place an automatic Bug breach so far away that its units immediately disappear from tracking. Automatic surge placement now keeps rolls out to 275 m, redistributes more distant rolls inside that radius, and allows up to 12 m for terrain projection. Existing close placements, explicit orders, custom ranges, timed waves and co-op keep their previous rules. Losing sight of a unit never refunds its reservation.

## Crowded D12 missions and air warnings

A solo Clone Wars march on D12 can use one Warp Ship when the normal pair has been waiting for room and the smaller crew passes all arrival checks. Units still marching after a partial arrival count toward the remaining force. The usual limits on units and ships still apply.

Bug reinforcements wait for the rest of a troubled opening wave before ordering more troops. An original-variant request refused before it enters the world can return its reservation if the world and reservation are unchanged. Air warnings gain a dark background on displays that can measure the text.

## Warning handoff, escort checks and D12 registration

A warning that cannot transfer to the main display stays with its original owner until the display returns or the normal cleanup conditions apply. Each eligible escort gets a fresh check during arrival. A mission ending during the check stops the old delivery, even if the check declines the request.

If another writer briefly locks the new D12 registry, registration rechecks which file it received and what the file contains before recovering a pending entry. Removing that registry also retires the previous entry.

## Mission cleanup, D12 registration and escort arrivals

The air warning renderer retains its own line list if the engine declines to remove it. It can reuse that list in the same world. A failed call with unknown results blocks reuse until the world is gone. Cleanup makes at most four spaced attempts per idle period plus shutdown. D12 registration also keeps a newer complete registry when a writer changes the content without changing the file size.

In solo D12 Clone Wars on a native Bots planet, a timer escort arriving on the one-hull route after a slot expires may find its Voteless variant missing. After verified touchdown it can use an already cached, equally weighted Voteless variant from the same group. All existing placement and population limits still apply.

## Solo D12 capacity

A solo Clone Wars surge asking for twelve to eighteen Squids can now fit four seats when the faction quota allows six to nine, space will not accommodate six and no other carrier or gateway can take the request. The existing dry spell rules still apply. The director rechecks available space, quota, mission and cooldowns after placement and before committing a smaller ship. Capacity checks count current identities together and reuse the result between adjacent measurements only when no cargo window expired.

## Returning to the ship

If a mission ends while the game is loading a package, the old mission stops requesting further packages. Cleanup waits for the active request to finish before checking its reference. Nested callbacks cannot restart the old load. Replaying the difficulty registry recognizes an existing D12 item even after reformatting, and keeps newer sibling entries from a complete concurrent rewrite.

## Mission transitions

On a world change, the director removes redundant dead entries from its active search once both the identity and faction are on record. Unresolved arrivals still count. If the current world rejects a request to clear a warning, the display retries on the same drawing list and stops using it when that world ends.

## Solo D12 on Bot worlds

When an automatic Clone Wars reinforcement needs two full Warp Ships and only one fits, the director can send six eligible passengers on that ship. If space only permits four, the director can use the existing four-seat minimum at the start of a mission or after 15 seconds without a Squid delivery. It keeps eligible passenger draws, uses the same roll to resolve an unsuitable seat, then rechecks the ship, passengers and mission. When the faction quota trims a request of at least twelve to ten or eleven, the same one-ship option is available only if the director sees no gateway or bound ship that could take the original request. Explicit orders, smaller requests and multiplayer keep their existing rules.

## Population and status

The director reuses the per-species counts from each 200 ms population snapshot. It reads current promises and capacity for every decision and still counts unresolved actors from previous missions. An unreadable faction on a live commitment blocks new private admissions. The mod status updates as soon as foreign packages are ready and can warn when solo D12 ground arrivals are limited for the session.

When the enemy cache is full and none of a new automatic Bot factory group can enter, the director leaves the group out of the queue. Mixed groups retain their original draw and every queued passenger still gets its final cache check.

Each capacity check now reuses the walking counts in the current entity snapshot. Roster changes force a fresh count until the next snapshot.

When every Bug request from a portal has returned an empty slot, the director waits for a second scheduled burst. After at least three empty slots in total and two at or after the second burst, the director stops sending new passengers to that portal. Any accepted slot keeps the portal eligible. Existing requests keep their reservations, and other portals keep their place in the queue.

Transport launches and queued passengers now discard results from missions that ended during the request. Confirmed effect packages are reused within a mission. Pending or refused packages are checked again.

Four private Windows runs failed about seven seconds after an extra Bot carrier launched. As a precaution, the Clone Wars director now routes its additional native Bot groups through a verified factory or holds the request when there is no eligible source. The game still sends its own dropships. A destroyed factory cancels the outstanding jobs. Fields without a suitable factory may have fewer reinforcements. The failure mechanism remains unconfirmed.

This change leaves other planets, foreign transports, multiplayer and lower difficulty flight selection unchanged.

## Solo D12 squad selection at the Cache64 limit

When the private enemy cache budget fills, ordinary escorts and ground groups prefer available species from the same faction. An unavailable light unit can only be replaced by another light unit. Heavy slots prefer another eligible heavy. Explicit orders and the two separately budgeted original variants keep their species. Carrier manifests keep the original draw.

If the selected private resource fails its final cache check, that passenger is cancelled with `END_CACHE` before a constructor call. This can reduce variety or leave a group short. Mission summaries count these cancellations under `CHAOS_OWNED_CACHE_REFUSAL`. Host, co-op and D7–11 policies are unchanged.

## D12 capacity checks

Each entity snapshot records the three private faction counts once. Later admission decisions reuse those counts while still checking current reservations and roster rules. Empty slots are skipped before classification.

## Air warnings

Returning to a mission after a respawn cannot resume a warning that expired while the mission director was unavailable. A brief outage with a living player preserves the active warning. The visual receipt follows the aircraft identities, including replacements within a single frame. A rejected transform withdraws that aircraft. When the world list is unavailable the bridge suspends its visuals. It retries retirement as soon as it has a reliable update and leaves expired worlds untouched. Retiring aircraft count toward the existing limit of eight. Persistent receipt failures retry at most once every 100 ms after the first two attempts.

## Mission callbacks and package lifetime

Only startup and game-thread updates check `chaos.stop`. A stop takes effect at the next update and stays latched until restart. Callbacks that arrive during a mission reset leave the reset to its original caller. Resident support bundles skip repeated lookups until the mission clears their readiness flags. If retained package references fill the tracking table, new requests wait for a free record so each reference can still be released.

## D12 transport accounting

When one ship's capacity reservation expires, the other ship retains its original planning deadline. An expired hold stays expired. Each remaining capacity reservation is still counted until its own window closes. Pending transports still block expiry.

## Solo D12 Clone Wars reinforcements

An ordinary surge can assign one to five extra foreign escorts to a living dropship or warp ship already on approach. A full fit takes priority. If no descending ship can take the whole escort group, a partial fit can fill unused places up to the existing limit of 14 escorts per ship. The approach window closes 0.35 seconds before scheduled touchdown. These jobs still need a verified touchdown, and destroying the carrier can cancel them. Small deficits alone cannot launch a new ship.

After 15 seconds without a Bug dispatch, a surge can use an exact remaining quota of six or seven Bugs at a new ring breach. This requires at least 30 confirmed natives, no active breach, no deferred Bugs and no viable minimum ship formation for the other foreign faction. At or below the walking soft ceiling, confirmed natives must outnumber both foreign factions combined, including their possible and deferred members, and confirmed Bugs must be below 25% of known troops. Above the ceiling the existing stricter rule requires over 60% native share against possible foreign troops and no minimum native ship formation either.

The three timed groups each schedule at least two arrivals. The usual eight-member floor applies to other fresh breaches. These changes preserve quotas, physical caps, co-op rules, explicit locations, timed waves and the existing source and ownership checks.

The marker renderer reuses geometry during active warnings and reduces idle world polling. Cleanup includes active markers at shutdown.

A private D12 observation summarizes physical selection and transport admission by faction. Existing checks, including the separate alias and cargo accounting rules, still determine game behavior. Aggregate counts distinguish early exclusions, rejected reservation checks, unavailable ships, unresolved measurements, capacity denials and sufficient capacity. Sufficient capacity does not imply a dispatch. Compare the requested carrier load with actual cargo issuance and the corresponding journal independently.

Each observation period retains the first and last denied request, the individual room margins and combined obligations. Tied constraints can each be counted. The common-margin sensitivity is an arithmetic check with the lifetime and family limits held fixed. It never grants extra room. Missing, inconsistent, stale and incomplete records block attribution. The output contains no player names or saved game addresses.

When the host cannot queue the end of an air warning, it retries only the refused visual or HUD closure at 125 ms intervals for up to 1.25 seconds. New warnings wait for those closures. A mission or host change clears the retries. Opening notices and gameplay requests are never retried by this logic. CHAOS_AIR_RETIRE reports local queue status. Peer display still requires a separate observation.

Breach opening records now include the placement route, sampled horizontal distance and height difference when available. Logs distinguish a rejected warning receipt from a missing emitter and identify why a pending orbital was cleared. These observations keep the existing population and effect limits.

## 0.5.64

Incoming reinforcements use an existing breach only when its physical source can be verified at selection. The closest verified source in range remains eligible. Queued passengers still recheck their source at delivery. The controller retains all outstanding reservations. Population targets, supported settings and runtime limits are unchanged.

CHAOS_BREACH_ATTACH_SKIP reports the first failed attachment check per breach. CHAOS_RAY_WINDOW reports malformed samples separately at enqueue and at the physics boundary. The four bins are masks 0x7f, 0x7, 0x40 and other. The windows are observational. The counters cannot identify an actor or prove a visual fault.

## 0.5.63

Air runs require an eligible non-player source before announcing a warning. The bounded source probe has its own cursor per side. Actual requests still verify the current source and all existing safety checks. A failed request ends that run instead of resuming partway through. Waiting for a package retains the step. A successful request does not prove an impact.

## 0.5.62

Record a terminal cancellation for each unsent passenger discarded when a Bug breach closes or resets. Preserve unrelated jobs and account for any failed requeue. No population or placement change.

## 0.5.61

A run can retire independently during another aircraft’s climb. After the last marker, a transparent drawing replaces the last visible packet for one second before the list is freed. This prevents an old red or blue ring from remaining visible.

## 0.5.60

Autonomous air runs use one terrain-anchored blue or red visual with the incoming HUD notice. They never throw a stratagem or intercept player calls. The air wing must report both a moving aircraft and a submitted marker before payload release. A missing or stale receipt from a connected peer cancels the run. A submission receipt cannot confirm visibility through terrain or weather. Capital-ship salvos keep the separate surprise policy.

## 0.5.59

The bounded ground journal follows each queued passenger from admission (V) through constructor entry (Q or N), pre-entry cancellation (D) or bulk queue clear (W). The key is the host epoch plus passenger number. Retry keeps that key. Bulk clears close all outstanding keys in the same epoch and carry the exact count. Native seats, delayed callbacks and returned entity handles remain separate evidence. A balanced queue cannot prove a visible arrival or identify a native callback parent.

## 0.5.58

Surface orbital strikes read the current fleet unit's world position and require the same ship, kind and formation generation. A missing or refused primary projectile cancels follow-up effects for that round. The existing surprise notice stays in place. There is no ground marker for these salvos. Empire origins stay unavailable pending a proven provider.

Mission and authority changes detach known private actors from the next tracker. Their capacity stays charged. A reused ID, stale health or late kill cannot settle a detached identity. Emitter caches clear on both transitions. Unresolved aggregate requests still carry between missions. A fresh private birth does not prove which request produced it.

The compact delivery journal records attempted physical sources separately from observed births. It uses a bounded queue of 512 rows, writes at most one batch every 125 ms during play, and reports the remaining queue and any lost rows at reset. The older per-event logs keep their original limits. A missing or delayed passenger callback cannot authorize a new spawn. Aircraft result summaries distinguish a requested effect from a verified impact. A failed emitter search never assigns damage to the local player.

Empire uses its existing friendly fighters. Hostile runs without a compatible visual provider and hull-dependent strikes without a verified live surface source are suppressed. Clones hull salvos retain their short HUD notice without a ground marker.

This candidate targets Helldivers 2 build 25480438 with HellForge SDK 20. It adds cross-faction battles and a distinct Difficulty 12.

All Chaos ground reinforcements require a physical source in solo and co-op, on every map size. Bots and Squids arrive aboard transports, under a carrier at its landing zone, or beside a live factory or gateway. Bugs emerge through one of four breach portals. Queued units recheck the source before spawning. The mod never treats a distance threshold, a terrain sample or missing camera data as permission to spawn on open ground.

In solo D12 Clone Wars, a private spawn request that returns no slot can delay a faction refill for 60 seconds. After that, the director can plan a replacement through a physical source. The original request still counts against every hard capacity limit and can still produce a late arrival. A long run with many unresolved requests may reach those limits. The delivery counters record requests. Use birth summaries to count actual arrivals.

Normal Clone Wars keeps its 80/10/10 population target and D7–11 catch-up cadence. D12 Clone Wars aims for 50/25/25 under normal load. A busy channel may delay a wave. Population, peer readiness, package residency and capacity limits still apply. Native game spawners and other mods have their own rules.

On an authority change, the old host drops unsent work and detaches its local breach records without removing entities from the new host's world. The new host requests fresh residency reports. A survivor with unknown prior ownership cannot safely run accelerated normal waves until mission reset. Exact IDs for confirmed deaths are retained separately from the active roster. The process stops accepting private reservations after 49,152 distinct tombstones.

The ground summary reports candidate matches separately from confirmed births. SDK 20 supplies no carrier parent in a spawn callback. A foreign birth without a transform can be estimated against one available flight. Multiple candidates and conflicting positions leave seats untouched. This estimate never releases an outstanding private reservation.

The spawn summary counts requested transport passengers and submitted roster calls separately. The blocked_no_source field records rejected queue jobs. These counters cannot confirm what every player's camera rendered. Co-op timing, carrier approach heights and observed population shares still need a live playtest.

## Earlier changes

The notes below describe earlier builds. The physical delivery rules above supersede earlier descriptions of direct ground waves and timeout fallback.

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

Place `chaos.stop` in the staged mod folder (`hf->mod_folder`) to stop the session. Menu bridge: `%LOCALAPPDATA%/Clonedivers/ChaosInvasions.values`.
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


0.5.32 isolated candidate adds20s bounded deficit catch-up ONLY for explicit normal Clone Wars D7-D11 groundqueue waves. D1-D6 retain0.5.31 admission/cadence/legacytransport behavior. D12 theater remains unchanged. Uncertain accepted ground constructors reserve permanent per-factionU; only validated returned identity releases their own U, never later uncorrelated births/deaths/time. Safety addsU after recognized/tracked/deferred reconciliation and reserves possible later births plus walking/descriptor/roster headroom. Default45s grace/max4burst/64total/32foreign/6ownedprimary and existingnetwork/peer/package/placement guards remain. Controlled98native EID0/job0 fixtures reach ~81.67/10/8.33 at126s;256native saturates ~92.09% primary and fails ratio. Casualties eventually fillU32 and stop; no indefinite replacement/universalratio claim. Host transition or mission-hotload with unknown prior escrow blocks new accelerated admissions until clean lifecycle. Separate bounded read-only D12 cap/config/code observation adds no unlock/write/newhook. Source candidate NOT packaged/integrated/runtime qualified.


0.5.33 is an UNPACKAGED limited-provenance experiment, NOT the requested full mixed-roster ratio fix. Atmost3static SDK17 base-copy aliases use private unused groups, solo explicitCloneWars D7-D11 groundqueue only, and4peralias/8total inside existing64/32/global governors. Actual original curatedslot0 basehash must match before activation; speculative human labels are not readiness proof. Original nativecurated rows and weights remain unchanged. Ownrowcost6/budget1/size0/cap4 are explicit experiment fields, not native-rowequivalence. All other slots use32 unchanged ownership/U logic. Anonymousalias pending survives missing callbacks/ambiguous epochs; only first authoritative uniquealias birth adopts, confirmedkill or prior-positive→deadhealth retiresknownactor. ReturnedEID is provisional; tombstones finite/failclosed. Co-op fallsback32.14existingD12bounds are observed read-only; no unlock/newhook. Controlled forcedslot0 replacement works; MIXED12row/98native/async30s-casualty fixture saturates fallback32U at355s and FAILS sustainedratio. No packaging/runtime/production acceptance.

##0.5.34 isolated candidate — runtime unqualified

Full36 curated private aliases preserve actual supported native metadata/positive-level eligibility and own all queued actors in solo normal Clone Wars D7–11. Existing global64/foreign32/primary6,45sgrace/20smax4 cadence, network/descriptor/package/placement barriers remain. Unready current-native/private-row metadata or package jobs wait in the finite queue; no permanent unowned fallback debt is created in this lane. Authoritative private birth and confirmed death reconcile ownership; missing callbacks and ambiguous lifecycle remain blocked conservatively. OldSDK/co-op/D1–6/D12 retain32 path. Mark1→0 is documented loader reviewed-reader equivalence, not byte-identical native semantics. Actual64budget-pair occupancy and combat behavior remain runtime gates. Three98baseline actual-positive-weight synthetic1200s casualty scenarios sustain final600/600 tolerance with180slifetimes; this does not guarantee arbitrary combat casualtyrates.20s/max4 supplies atmost0.2actors/s (~120s meanforeignlife needed for24foreign). No universalratio, perceptual/render, co-op or disappearance-fix acceptance.


##0.5.35 isolated candidate — gameplay remains unqualified

Solo normal Clone Wars D7–11 retains process-wide private-alias pending/known capacity debt across ordinary mission boundaries while resetting only the current-observation planning proxy. Raw descriptor/process capacity remains conservative; no old debt is forgiven by time, appearance or state change. Known kills and established health deaths retain their previous ownership rules. Unknown kills with no pending private requests no longer exhaust tombstones; true host/hotload/collision and finite-table blocks remain.

Two actual SDK base-copy refusals (Bots curated11/resourcebc242702fb46b7e7 component162; Squids curated8/resource20b9c7734daead65 component208) may use their exact original rows when an owned alias is unavailable. At most2 requests/faction and4/process reserve permanent separate uncertainty at double safety cost, even after callbacks. Existing components are preserved, not stripped or replaced. Other34 private types can replenish. Exhausted variants are explicitly excluded from future selection; only an unsent owned queue promise may be canceled. Missing heavy packages and other scoped readiness failures preserve/rotate queued promises.

A fresh bounded generation/HealthManager tri-state observation excludes confirmed corpses from ratio selection only. Known live plus explicit unknown forms a conservative possible-living selection count. Initialzero, missing/healthless, unreadable or stale-generation health remains unknown; raw descriptors and all process-debt safety counts are unchanged. Observation never retires ownership credit. Logs separate raw/live/dead/unknown/possible; raw historical ratio is not living-balance proof. Each observation shares a4096 hash-read budget; exhaustion stays unknown. Only validated player lifecycle2 respawn states get the existing<=20s retry; fresh living-player/health/anchor checks are still mandatory before constructors, and unknown/co-op/ownership/host failures retain configured backoff.

Global64/foreign32/ownedprimary6,45s grace,20s/max4 cadence and all resource/network/package/placement guards remain. Co-op, oldSDK, D1–6 andD12 retain32 paths; no co-op or broad ratio qualification. Private resource names intentionally retain the reviewed v34 namespace. Process debt and finite identity/tombstone bounds can still saturate. Mark1→0 reader-equivalence and unknown native64kind/source occupancy remain trial premises. Controlled mixed180s-lifetime simulations and two-mission tests do not establish arbitrary combat mortality, perceptual/render behavior, or live qualification. At most0.2actors/s supply requires roughly120s mean foreignlife for24foreign at98native. No canonical/runtime/publication acceptance is conveyed by this source package.


##0.5.36 isolated D12 observation candidate — runtime pending

Solo actual D12 with SDK17+ uses the existing pure tri-state health observation for faction selection, separately from the unchanged D7–11 owned-alias lane. Confirmed dead descriptors are excluded only from selection; raw global capacity and all process debt remain unchanged. Unknown/initial-zero/healthless/stale/unreadable/budget-exhausted entries remain possible. No new native APIs, ownership admission, co-op authority, caps or batch changes.

The base health observation is cached once per successful EM capture serial, invalidated on mission reset/new capture/invalid snapshot. Its observation timestamp is retained on cache hits; kills/health changes within a capture are reflected on the next capture, not claimed as fresh on each hit. Deferred queue/reservation/virtual counts are added fresh. CHAOS_D12_HEALTH_CACHE exposes serial/build/hit/read-budget/timestamps at most every15 mission seconds. The4096 shared hash-read budget bounds each build; generation and field reads retain their existing finite bounds. Actual AI, living ratio, performance, mission completion and extraction remain unqualified. D1–11/co-op/SDK16 retain baseline policy.


##0.5.37 isolated solo D12 physical-population candidate — runtime pending

Physical ground surge, virtual-to-physical promotion and ordinary ground waves now select from observed possible-living physical actors plus real queued/reserved arrivals, excluding simulated virtual regiment units. Virtual theater remains independent. This does not enlarge D12 ownership support or alter co-op/D1–11/SDK16 selection.

Solo SDK17+ actualD12 gains an explicit30s minimum new-ground-admission window from the first verified living/in-control fullavatarID. A changed fullID renews once; unknown/noalive blocks newground admission, repeated sameID does not renew. Larger configuredgrace is retained. Queue/pendingwave timers/commitments are held while protected; native/existing actors and air/orbital attacks remain unchanged. This is a gear-window design choice, not invulnerability.

All original call-time limits remain:560walking,546backgroundheadroom,256descriptor reserve,512director slots with32reserved, perframe2(or1during slowframes), queue256, surgequeue<128 and missionbudget25000. Original-row constructors can complete asynchronously after their queue entry is consumed; there is no request identity/complete outstanding-request census on this D12 path. Fresh raw snapshots and local call-time increments are guardrails, not a proof future delayed births cannot exceed a population forecast. No claim of freeze fix or guaranteed living ratio follows from this candidate.


## 0.5.38 isolated solo D12 owned-capacity candidate — runtime pending

Solo actual D12 with SDK17 reuses the private alias queue for supported curated variants, retaining pre-call request debt through delayed or missing births. Existing D12 walking560/faction420, descriptor reserve, Director reserve, batch24/promotion20 and per-frame2 limits are retained. Original foreign cargo is bounded to2 ships/faction/process with permanent conservative debt; the two unsupported component variants retain their existing finite original-row budget. Subsequent supported waves replenish through authoritative private births/kill or prior-positive terminal health. Mission boundaries, unrelated callbacks and elapsed time never forgive debt. Other clean-start scopes retain prior behavior; carried D12 debt restricts later requests rather than disappearing. Source tests and source peer are not actual D12 AI/runtime or freeze-fix qualification. See the candidate REVIEW.md for exact simulation results and limits.


## 0.5.39 isolated authoritative-host D12 physical denominator — runtime pending

Actual D12 co-op hosts now target physical additions using their existing raw validated descriptors and fresh physical queue/reservations, excluding strategic virtual battalions from that denominator. Strategic virtual selection still counts virtual strength. This does not enable solo-only private ownership or health observation in co-op, change native authority/wire data/caps, or qualify co-op living balance. Solo D12 ownership/accounting from0.5.38 is retained unchanged. Source regression and strict builds are not gameplay or freeze-fix acceptance.


## 0.5.40 isolated dead-only far-enemy recycler — runtime pending

The optional ordinary/emergency far-enemy recycler now preserves known-living
and unknown-health actors. Deletion requires a successful current full-generation
health read plus positive death evidence tied to the exact current24-byte
resource/entity/unit descriptor lifetime. Historical kill witnesses cannot bypass
missing, failed or exhausted health reads; healthy current HP/life wins. Initial
zero, stale generation and changed unit identities are preserved. Recycler
observation has a128-candidate/4096-hash-read bound and5s backpressure diagnostics.

Distance, age, authority, removal budgets, walking/descriptor admission limits,
ownership debt and all other Chaos39 behavior remain unchanged. Tracker pruning
may leave no ordinary candidate, and terminal engine flags may prevent emergency
reclamation. Retaining living/unknown stragglers can therefore keep pressure high
and defer new waves; this is not a guarantee of composition, memory headroom,
freeze prevention or universal disappearance repair. Other actor-specific friendly
culling, transport shotdown and visual-sortie lifecycles are unchanged. Runtime
and perceptual qualification remain pending; this package has no publication or
canonical integration implied by its successful offline checks.


## 0.5.41 isolated solo D12 ratio admission — runtime pending

Solo SDK17 actual D12 now clamps actual queue/cargo admissions to a current
health-observed ratio deficit. Unknown or unborn primary actors cannot license
foreign troops. Foreign targets use floor(known-living primary/8); existing
possible foreign actors and their pending commitments consume that quota.
Primary catchup subtracts its own pending commitments. Exact80/10/10 stops
additional mod growth; native director growth remains external. At0–7 known
primary actors no foreign quota is seeded. Missing health/generation contexts
refuse these admissions, while unknown health is never treated as a kill.

Surge/promotion random batch sizes and transport/overflow dispatch share the
actual-count clamp. Partial1–5 uses the ordinary owned ground queue; partially
promoted virtual regiments retain the remainder. Original cargo promises use
a conservative lifetime upperbound (<=12/faction), never cancelled by timeout
or unrelated births. This may double-count visible cargo and underfill foreign
shares: the mixed native400 simulation with12cargo debt per foreign faction
qualified493/600 samples versus600/600 without cargo debt. These are synthetic
service-level results, not sustained gameplay or exact-ratio qualification.

Hard raw walking/descriptor/package/authority caps, process ownership debt,
constructor budgets and dead-only recycler remain unchanged. D1–11, co-op and
old-SDK selection/admission behavior is unchanged40. This candidate alone does
not fix or qualify the user's co-op balance report, broad survivability, air
impacts, missing enemies, memory pressure or freeze causes. Runtime pending.


## 0.5.42 isolated authoritative-host D12 raw admission - runtime pending

Only the existing authoritative HOST actual D12 SDK16+ physical-admission scope
changes. Current raw recognized primary counts, own physical queue and current
reservations anchor quota and actual producer cardinality; virtual strength and
unborn primary do not license foreign additions. Raw counts may include dead or
unknown entities, so this is mechanical raw-basis correctness, not known-living
co-op ratio qualification. No host health census, private aliases, authority or
wire protocol is added. Solo41 health/owned admission remains unchanged.

Surge, promotion and transport/queue producers clamp actual requested counts.
Partial1-5 uses the existing queue; native transport10 is6cargo+4queue,24 is
two6cargo+12queue, and promotion2 preserves22virtual. Existing peer readiness,
capacity, walking/descriptor, lifetime and other admission gates remain. New
bounded HOST_RAW_TARGET/HOST_RAW_ADMISSION diagnostics use already-read values.
Late uncorrelated original cargo after reservation expiry remains unresolved;
there is no new permanent host debt or async-provenance fix. Raw dead/unknown
primary may inflate quota. No strict80/10/10, co-op gameplay, living balance,
freeze, survival or disappearance-fix guarantee follows.

The independent source peer covers64516 affected synthetic checks and strict
SDK compilation. Full official42 package/build results require their own fresh
explicit exit receipt and artifact peer. Source/package checks are not runtime
acceptance; no publication or canonical integration is authorized here.

## Unqualified combined candidate 0.5.44

Explicit autonomous payloads use a fresh real nonplayer actor, current engine generation, authority, complete player lineage and native zero-credit peer. No local-avatar fallback or live NPC tag rewrite is used. Real player call-ins and native AI shots retain their existing paths. Missing or unsafe sources skip the automatic payload with bounded diagnostics; visual cadence is retained, so throughput must be runtime-qualified. Dying-hull effects precede existing removal, without a dead-owner bypass. Kill attribution and the separate TRAITOR/desertion state must be tested independently.

This candidate also rechecks D12 ratio at queue dispatch, retains the native unarmed Voteless row where appropriate, limits high-intensity Clones HMP construction to native factories at D11+, and separates removal trace budget. These bounded source improvements do not promise strict live ratios, co-op qualification, or mission completion.
