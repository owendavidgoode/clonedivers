Heavy SEAF Presence 1.2.0-clonedivers.48

Clonedivers and EmpireDivers **v2.5.5** for build **25480438**, HellForge 0.5.0-beta, engine 0.1.58 and SDK 20. Modifier **1401** is what makes Pelicans bring SEAF squads into a mission. Effect **1400** is the galactic-map name. HellForge's backend serves an empty galactic-effect catalog, so the mission never learns what 1401 does. This mod gives the game that catalog at startup, adds both ids to every planet when the war status is parsed, and writes them again if the game rebuilds the planet table.

On a mission, SEAF arrive with the game's own Heavy SEAF Presence patrols and when you call for reinforcements. Automatic waves are off by default; with **CONSTANT DROPS** on, a wave is called in once the player is on the ground and another every 120 seconds after that, one squad per wave by default. The host preset sets the wave ceiling.

## Defaults

`options.ini` ships these defaults. Both in-game menus show them under **Allied Squad Presence**.

| Key | Default | MODS page row |
| --- | --- | --- |
| `constant` | 0 | CONSTANT DROPS |
| `support_squads` | 0 | CUSTOM SQUADS IN WAVES |
| `tank_hunters` | 0 | TANK HUNTERS TARGET HEAVIES |
| `smarter_seaf` | 1 | SMARTER ALLIES |
| `interval_seconds` | 120 (10 to 900) | SECONDS BETWEEN WAVES |
| `squads_per_wave` | 1 (1 to 6) | SQUADS PER WAVE |

On a host or solo game the Clonedivers launcher's host options (`mods/clonedivers-host-options.json`) override `options.ini`; between those and an edit on the MODS page, the newer one wins. A new value applies to the next wave; a change to `options.ini` needs a new session.

## Automatic waves

Clone Wars and the D12 Empire preset use two six-seat shuttles every 24 seconds after a seven-second landing grace. The host reads `seafWaveCeiling` from `mods/clonedivers-host-options.json`, defaults to 78 and clamps to 48 through 96. The ordinary and D11 launcher profiles retain 24 and 36. When **SMARTER ALLIES** is active, Heavy limits new flights to its 64 steering slots. Each flight must leave at most 510 walking AI and at least 256 free entity slots after counting passengers and incoming shuttles.

When the field is within six troops of the effective flight ceiling, the host can retire one distant soldier per director service. Every living player must be more than 220 m away and terrain or other cover must block both sightlines for at least 25 seconds of observations. Unknown players, missing physics queries and breaks in sampling cancel eligibility. The count falls only after removal. The separate emergency overflow guard still uses the configured ceiling.

After all 165 native terrain probes miss, a second pass checks up to 32 points at 45 to 115 m from the host. It projects onto the ground, repeats native placement and checks the centre and four edges for level footing. The same clearance rules and flight checks apply. Manual beacon placement stays local to the beacon.

The log reports `HEAVY_SEAF_RETIRE` for each straggler and `outer` on sampled `SEAF_SITE` lines for second-pass probes.

## Native patrol template

The native patrol template cap stays at the game's default (about 18 SEAF) unless the launcher's host options raise it. Each step adds one squad of six:

| Step | SEAF on the field at once |
| --- | --- |
| 0 | about 18 (default) |
| 1 | 24 |
| 2 | 30 |
| 3 | 36 |
| 4 | 42 |
| 5 | 48 |

5 is the highest step. The cap is written into the game's SEAF template only when exactly one copy of that template is found and it holds the expected numbers. The game's own numbers (12/18 per drop, admission 10/18) are put back on the ship and when the host role is lost. If a template write is refused the mod stops managing the cap for the session and puts the game's numbers back first. The session log says what was applied.

## Call-in and constant drops

The supply stratagem uses the active visual pack in `hellforge-mods.json`. Empire shows **Imperial Squad Reinforcement**. Clones and Commandos show **Republic Clone Squad**. Regular, missing or ambiguous pack orders keep **SEAF Reinforcement**.

Enter `LRLRUD` and throw the beacon to request one squad. Host and solo calls can receive two additional squads if capacity and landing space allow. Joining players get the native request only. The cooldown is 90 seconds. **CONSTANT DROPS** adds timed waves without changing the call-in or native patrols.

All six rows appear when a menu loads. **Universal Mod Menu** (the MODS page inside giblett's megapack v42) is a code mod, and this mod registers with its C API. The native **Vanilla Plus Megapack** replaced that menu with its own Mod Options Menu, which only Lua addons can register into: this mod ships a small Lua addon (`data/9ba626afa44a3aa3.patch_900`) that adds the same six rows there and passes values back and forth through `HeavySeafMenu.values` beside the game's logs. With neither menu, `options.ini` is the only place.

## Shuttle fire and landing safety

Republic LAAT/i and Imperial Lambda chin guns fire short green bursts at identified ground enemies near the landing zone. `patch_900` adds the Republic effect to the stock LAS-12 SAI package. Clone Trooper blasters stay blue and Empire keeps its E-Web loadout from `patch_1050`. All peers register the Imperial bolt first and the Republic bolt second. If registration fails for the active pack, its shuttle guns stay silent and log the failure. Standalone games use the stock LAS-12 SAI.

The host checks the full flight path, including the area behind the target, before firing. A blocked lane, missing damage protection or an unverified emitter keeps the guns silent. Pelican-1 keeps its native chin gun at extraction. Friendly damage protection still applies.

Director waves and custom squad deliveries enter from varying bearings, 330–390 m out and 58–72 m above the cleared pad. Native modifier 1401 controls its own spawn. Once airborne, both troop shuttle types face their travel direction on approach and climb-out, turn toward replacement pads and hold steady over the ramp. Extraction and vehicle cargo craft keep their own flight plans.

Only real damage can start a shootdown. The shuttle pitches down from 45° to 78° as it spins toward impact. The host calculates flight time from the terrain at the projected impact point, using the landing pad or host ground height if the terrain query fails. The host resolves passengers before removing the hull. Empire Camera Pullback 0.1.14 reads elapsed seconds, duration and spin in radians through `hellforge_hsp_query_crashing_shuttle` while the host has a verified crash.

The director and custom squad queue require 28 m of horizontal clearance from living Helldivers, deployed equipment, vehicles, known objective markers and civilians. A lone SEAF soldier needs 12 m and three or more need 24 m. The host checks arriving troop shuttles again during descent, including native patrols. A blocked shuttle requests another ground point and holds above the landing zone if the search fails.

SEAF gunners check for shield bubbles and manned emplacements. Recognized friendly support hits against players and their equipment are suppressed. In Clone Wars and Total War, the host also cancels player hits against friendly SEAF before they can cause a kill. Player versus player rules and the game's penalty counters stay unchanged.

In Clone Wars and Total War, only the session host applies the shield buffs. FX-12 durability rises from 4,000 to 12,000 and SH-32 durability from 150 to 300. Recharge rates double and the delays after a break fall to 12 and 8 seconds respectively. The mod skips fields another mod has changed and releases its own edits on preset change, host loss or mission exit.

## Custom squads

Tagged host missions add Stealth, Riot Control and Tank Hunter squads alongside the ordinary patrol. JohnnyGrease's SEAF Squad Stratagems 0.1.7 supplied the compositions and equipment routines, and the permission for bundling them requires that mod to be enabled. The Clonedivers preset therefore requires SEAF Squad Stratagems (`local.mod-9fd7880666f6`) and enables it alongside Heavy SEAF.

Heavy handles Patrol, Stealth, Riot Control and Tank Hunter beacons thrown by the host or a solo player. Queued, arriving and living custom troops share 18 places. Heavy checks the field again before sending a shuttle. If the game confirms that no shuttle was created, Heavy immediately frees its six places and cancels its flight reservation. If the game returns a shuttle ID that Heavy cannot verify, the six places stay reserved. A refused beacon can still use its cooldown. Check the log for `SUPPORT_SQUAD_REFUSED` or `SQUAD_CALL_REFUSED`.

**CUSTOM SQUADS IN WAVES** selects bundled deliveries when ready (`support_squads=1`). With this off, ordinary drops still draw from the expanded roster.

## Smarter Allies

The host or solo game runs native perception steering by default (`smarter_seaf=1`). Standalone Smarter SEAF, including the Lua version, must stay disabled: two steering loops must not run on the same soldiers. The integrated policy follows chef.smarter-seaf 1.1.0. It checks friendly lines of fire (every Helldiver in the squad, sentries, other SEAF and civilians), armor and nearby pings. Host presets enable Tank Hunter targeting when support squads are enabled. An explicit menu choice persists for the session, even after a preset reload. Without host options, the INI default is off.

## Enable

The mod is on unless `mods/hellforge-mods.json` lists `local.heavy-seaf-presence` under `disabled`. HellForge compiles the C++ sources when staging a session.

Do not run this beside **SEAF Squad Pool**; the roster integration is bundled here and both would act on the same roster.

**Helldivers: Supreme Command** (`edhd2.second-galactic-war`) can be run alongside. It writes the same modifier 1401 onto the planets it is invading and takes it out again only when it was the one that added it, so it finds this mod's stamp already in place and leaves it alone; this mod re-writes anything a table rebuild removes.

## What the log should say

`mod-local.heavy-seaf-presence.log` in the session logs:

- `effect catalog: gave the game the Heavy SEAF Presence definition` when the empty catalog is replaced
- `planet table: N copy(ies)` when the galaxy table is found
- `modifier 1401 written into M planet record(s)` the first time planets are updated
- `SEAF Squad Pool ready` and `POOL: roster 1 -> 4 entries` once per mission (the roster now carries patrol, stealth, riot and tank)
- `POOL_PACKAGES: 22 weapon packages resident` before the first custom squad can be equipped
- `SQUAD_EQUIPPED: SEAF … Squad; shuttle N; six passengers` for each custom squad the game drops
- `SEAF_PROTECTION` reports damage and pellet hooks, active forgiveness, scene readiness and intercepted hits. The in-mission line should show `hit_hook=1 pre=1 pellet_hook=1`.
- `SEAF_SHIELD` reports each applied field and its readback. Look for `readback=1`.
- `SEAF_LAAT_ENROLL` reports the first observed stage, horizontal range and height above the pad in metres. An `entry_xy` of -1 means the initial pose or pad was unavailable.
- `SEAF_LAAT_HOLD` records a climb request. `SEAF_LAAT_DIVERT` shows old and new landing coordinates. `SEAF_LAAT_CAS` identifies the first shot per shuttle. `SEAF_LAAT_ARRIVAL` includes the bolt count.
- STEER reports the entity capacity and steering activity. STEER_WAIT indicates missing or unverified ownership.
- `STEER_PLAYERS: N soldier(s) steered but no Helldiver was found` at most once a mission; expected while every Helldiver is dead, a fault if it appears with players on the ground
- `SEAF field holds N living troops; the next wave waits for casualties` when the wave timer is paused at the effective ceiling, and `SEAF field down to N living troops; waves resume` when it lifts
- `SEAF call-in: squad N took M ms (sent|no landing site|…)` only when a call-in held the game thread for 200 ms or more
- `MODS page rows 6 of 6 ready (Universal Mod Menu …)` when Universal Mod Menu serves the rows, or `Universal Mod Menu not found. The Lua bridge shows the rows when a menu serves ModOptionsMenu …` once when the bridge is the path
- `rows added to the MODS page (Allied Squad Presence).` in `HeavySeafMenu.log`, from the Lua addon, when the native megapack's Mod Options Menu takes the rows
- `SEAF cap configured …` or `SEAF native template gated …` only while the cap differs from the game's own, `SEAF cap restored to native defaults 12/18, admission 10/18` when it is put back, and `SEAF cap given up: native defaults … put back` if a template write was refused

If the table is not found, nothing is written.

## Changes in 1.2.0-clonedivers.48

- Added sub-2-second throttled `mtime` + file-size hot-reload of `mods/clonedivers-host-options.json` on host/solo (on ship and mid-mission) while remaining a strict no-op on `HF_SESSION_JOINER`.
- Added Dynamic Galactic Battle Director modes (`directorMode`: `"standard"`, `"campaign-arc"`, `"adaptive-frontline"`, `"behind-enemy-lines"`):
  - `"standard"`: Existing deterministic wave intervals and D12 Clone Wars ceilings unchanged.
  - `"campaign-arc"`: 3-phase allied LAAT/Lambda escalation (*Recon/Beachhead* -> *Counter-Attack Surge* push -> *Extraction Siege Climax* relief) plus cross-mission Operation Momentum (`[-3, +3]`).
  - `"adaptive-frontline"`: Scales allied SEAF wave ceiling and drop cadence dynamically from live frame-time EMA and squad clustering/splitting.
  - `"behind-enemy-lines"`: Suppresses routine automatic and modifier-1401 SEAF garrison dropships while preserving beacon-only tactical commando support.

## Changes in 1.2.0-clonedivers.47

- All four bundled beacons respect the custom troop limit and release their reservation if no shuttle is created.
- All three reinforcement descriptions explain who can receive two extra squads and when.
- Walking AI counts include all 36 private Chaos enemy variants. Shuttle targeting is unchanged.
- Flight admission counts all six new passengers and reserves space for incoming hulls.
- Smarter Allies uses the same 64-soldier limit for new flights and distant-soldier retirement.
- Failed roster and delivery registrations leave their update callbacks inactive.
- Heavy refuses unsupported game builds before starting any subsystem.
- Offline builds verify Zig 0.17.0 and its installation path and stage fresh SDK headers.
