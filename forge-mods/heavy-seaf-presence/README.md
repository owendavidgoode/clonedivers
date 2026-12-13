Heavy SEAF Presence 1.2.0-clonedivers.35 (SDK20 candidate)

Diagnostic site reporting continues to log turns taking at least 16,667 microseconds after the initial 64-sample routine cap, preserving cheap-turn suppression and the coarse 50 ms fallback.

An automatic companion shuttle can check nearby ground sooner after six slow, empty probes. It still checks every eligible site if needed. A raised site may take two extra probes. Troop cleanup stops on a change of mission or ownership, including a second callback during the first removal.

When the lead shuttle finds the center blocked and its first check takes a full frame, it can check the previous leader's successful nearby base next. It calculates the site from the current approach and checks the ground again.

A missing seat reading during departure no longer counts as an empty shuttle. After the four-second grace period above the ramp, the shuttle keeps taking normal damage while it waits for confirmation before any scripted loss.

Automatic wide waves can try nearby ground sooner after a series of slow, empty landing checks. All 165 possible landing points still get their normal checks. A combat shuttle now checks its remaining passengers again after each release. If a follower spent a frame checking an empty raised point and found clear ground next door, the next matching pair can try that neighbor first. A raised center may wait one extra check.

A lead shuttle in an automatic wide Clone Wars wave can spend several frames checking heights at the same empty spot. If the first check takes at least 33.334 ms and finds no surface, the survey tries one nearby site before the other heights. All 165 candidates and the usual clearance and service checks remain available. A raised center may take one extra probe.

A refused manual follow-up can retry the same landing. Only an accepted custom flight commits the site in its mission. A manual beacon arriving during that decision still sees the occupied slot.

A slow automatic shuttle search can stall the game when adjacent sites are all blocked. In wide Clone Wars waves, when a follow-up spends at least 50 ms finding no site at its center, the first ring now checks opposite directions in pairs. All 165 candidates remain available. The bounds on player clearance and the regular recheck still apply. A single terrain query can still take longer than a frame.

Automatic shuttles now require a landing point at least six metres from the host at the time of the search. This helps keep the hull clear of the camera. The check uses the actual landing point even when a squad searches off to one side. It can delay a wave in a crowded area. Manual calls keep their existing clearance rules.

After an unsuccessful terrain check that takes at least 16.667 ms, the first automatic Clone Wars shuttle skips the next optional search frame. Regular service, manual calls, reserved checks and the final opportunity keep priority. The director still tests the same locations in order. This spreads costly checks over more frames and can delay arrival on difficult terrain. A single check can still exceed the frame budget.

An accepted manual flight keeps its population reservation if the call expires during dispatch. The next caller keeps both requested slots. A change of mission still clears the outgoing flight.

If a regular turn finds a landing site for the first automatic Clone Wars shuttle with a single check lasting at least 16.667 ms, the next wave for the same host and character leaves that position to its regular turn. This avoids a duplicate check if the position works again. Position zero already starts on a regular turn. The search order stays the same and the director checks current terrain. A changed result can delay later checks until the next eligible service. Manual calls and later shuttles keep their existing scheduling.

On later automatic Clone Wars shuttles, a missed terrain check lasting at least 16.667 ms pauses optional checks until a regular check takes less than 2 ms. The search tries the remaining horizontal locations at ground level before revisiting the other heights. This spreads the search across blocked terrain and can delay a site found only at a different height. The full list of 165 positions remains available. First shuttles, manual calls and ordinary waves keep their existing order. An individual engine query may still take longer than a frame.

A transport stops repeating warmup requests once the package is resident. Pending packages still get checked. Mission changes retire unfinished warmups and effect requests. Confirmed effect packages are reused within the mission.

Mission exit retires combat transports even when the next mission starts before the next update. After ground impact a transport stays still while passenger reads are retried. Duplicate seats are handled once per actor. A change of mission, transport identity, authority or extraction role stops the old cleanup.

Shuttle landing searches now yield after a miss takes the current search
turn to 2 ms. A single terrain query can still exceed this time. Cheap
searches can finish in one turn. A pending search can advance between
director turns, but only a regular turn can send a shuttle. The director
checks a provisional site again against the current host and admission
conditions. At most one repeat query is allowed per search. Each turn uses
the current position and keeps no terrain result or engine object.
A changed host, mission or request cannot inherit a saved search.

A returning host now discards delayed squad notifications from the previous
mission. The inbox keeps the newest 512 entries in order and drains without
allocating on the game thread. Large departures compact the census in one pass.
The spawn log prints its limit notice once per mission. Wave limits, timing
and troop counts are unchanged.

The landing-site diagnostic reports one aggregate per shuttle service. Slow operations are still timed end to end. A `SEAF_SITE` record includes candidate tests, rejections by reason, the search time including point preparation between probes, the total and longest time in individual probes, and time spent on the final request. The final request may include synchronous callbacks. All times use microseconds. An invalid clock cannot establish that a call was fast. Healthy reporting is limited to the first 64 active measurements in a mission. Subsequent searches lasting at least 50 ms still report their cost. Preserve slow records and compare elapsed times with frame data. No extra probes or per-candidate output are generated.

An accepted Heavy SEAF call takes priority over automatic waves for each admitted follow-up. Duplicate notifications do not replenish the wave. A mission change, loss of authority or expiry of the 90-second call window discards unissued work. Existing occupancy and landing checks still apply. Player revival remains independent.

Transport reservations now check the spawn timestamp and resource before a repeat binding or a release. Delayed spawn notifications retain any ambiguity from the original batch. Enrollment diagnostics report the observed source and binding state. The wave settings and supported transport types are unchanged.

Host loss and mission exit clear queued wave work, landing state, pending culls and both emitter caches on the first observed frame. Ship call-ins cannot queue work for the next mission. Restore retries keep their independent ownership checks.

HellForge port for build **25480438**. Modifier **1401** is what makes Pelicans bring SEAF squads into a mission. Effect **1400** is the galactic-map name. HellForge's backend serves an empty galactic-effect catalog, so the mission never learns what 1401 does. This mod gives the game that catalog at startup, adds both ids to every planet when the war status is parsed, and writes them again if the game rebuilds the planet table.

On a mission, a wave of SEAF squads is called in once the player is on the ground, and another every 90 seconds after that: two squads per wave by default. Waves pause while 24 SEAF are alive, so the field cannot pile up past what the game carries. A fresh mission after the new session is what picks this up.

## Squad cap

The battlefield cap stays at the game's default (about 18 SEAF) until you change `EXTRA_SQUADS` at the top of `src/heavy_seaf_presence.cpp` and start a new session.

| Value | SEAF on the field at once |
| --- | --- |
| 0 | about 18 (default) |
| 1 | 24 |
| 2 | 30 |
| 3 | 36 |
| 4 | 42 |
| 5 | 48 |

5 is the highest step. The cap is written into the game's SEAF template once, and only when exactly one copy of that template is found. The session log says whether it was applied. Set it before the session starts.

## Call-in instead of constant drops

SEAF Reinforcement is a supply stratagem, code `LRLRUD`. One throw starts a Heavy SEAF Presence wave at the beacon: three squads, on a 90 second cooldown. Constant drops stay on, so the timer still sends waves as well, until **CONSTANT DROPS** is turned off on the MODS page. Off means a wave shows up only when that stratagem is called. Without the MODS page, `constant=0` in `options.ini` in this folder does the same thing.

The timer's two numbers are on the MODS page as sliders, and in `options.ini`: `interval_seconds` (10 to 900, default 90) and `squads_per_wave` (1 to 3, default 2). A new value applies to the next wave; `options.ini` needs a new session. Waves stop being added while 24 SEAF are alive and resume after casualties; the game's own drops are unaffected.

All five rows appear when a menu loads. **Universal Mod Menu** (the MODS page inside giblett's megapack v42) is a code mod, and this mod registers with its C API. The native **Vanilla Plus Megapack** replaced that menu with its own Mod Options Menu, which only Lua addons can register into: this mod ships a small Lua addon (`data/9ba626afa44a3aa3.patch_900`) that adds the same five rows there and passes values back and forth through `HeavySeafMenu.values` beside the game's logs. With neither menu, `options.ini` is the only place.

## Custom squads

**SEAF Squad Stratagems must be installed and enabled** (on every co-op player's machine, using the same package): its author allows these compositions only while that mod is present. With it loaded, the mission's SEAF squad roster gets the game's own patrol entry plus the **Stealth**, **Riot Control** and **Tank Hunter** compositions appended. The game's own SEAF drop (this mod's waves, SEAF Reinforcement, or any other SEAF call-in) draws from that roster, so those squads arrive by ordinary Pelican, and this mod equips each six-person squad as it lands. Without the source mod, the log says `POOL: SEAF Squad Stratagems is not loaded` and the roster keeps the game's own composition.

Throwing one of its four squad stratagems brings that squad down at its own beacon; this mod dispatches them because that mod's delivery code cannot run on this game build.

On the MODS page, **SEAF SQUAD STRATAGEMS IN WAVES** switches waves back to this mod's own delivery path (the 1.0 behavior; it also requires the source mod's four call-ins to be detected). The option defaults off. Without the MODS page, set `support_squads=1` in `options.ini` to turn it on. Its four-squad cap of 18 living troops applies only to that path.

## Tank Hunter targeting (not active yet)

**TANK HUNTER SQUADS GO FOR HEAVIES** is off by default on this build. The steering code cannot find the squad's AI record, so the switch currently changes nothing: Tank Hunter troops target like any other SEAF squad and the log prints `HUNTER_NO_AI` for them while it is on. Keep it off (`tank_hunters=0` in `options.ini`) until that is fixed; the code stays in the mod for the follow-up.

Squad compositions and delivery/equipment routines are bundled from SEAF Squad Stratagems 0.1.7, with permission from its author, JohnnyGrease. Install and enable the original SEAF Squad Stratagems mod: the custom squads are only added while it is loaded, and its four squad stratagems then work through this mod. [Original mod page](https://hf-mod.com/Mods/Details/59).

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
- `POOL: SEAF Squad Stratagems is not loaded` instead, and no pool lines, when the source mod is missing or disabled
- `POOL_PACKAGES: 22 weapon packages resident` before the first custom squad can be equipped
- `SQUAD_EQUIPPED: SEAF … Squad; shuttle N; six passengers` for each custom squad the game drops
- `HUNTER_NO_AI: soldier N has no AI record yet` only if the Tank Hunter switch is turned on; it is off by default
- `SEAF field holds N living troops; the next wave waits for casualties` when the wave timer is paused at the 24-SEAF ceiling, and `SEAF field down to N living troops; waves resume` when it lifts
- `SEAF call-in: squad N took M ms (sent|no landing site|…)` only when a call-in held the game thread for 200 ms or more
- `MODS page rows 5 of 5 ready (Universal Mod Menu …)` when Universal Mod Menu serves the rows, or `Universal Mod Menu not found. The Lua bridge shows the rows when a menu serves ModOptionsMenu …` once when the bridge is the path
- `rows added to the MODS page (Heavy SEAF Presence Everywhere).` in `HeavySeafMenu.log`, from the Lua addon, when the native megapack's Mod Options Menu takes the rows
- a squad line only when `EXTRA_SQUADS` is not 0

If the table is not found, nothing is written.

1.2.0-clonedivers.10 uses catalogued core crash effects39/153/81 without probing unsupported explosion130. The December .9 short run recorded its predictable130 refusal; survivor and extraction behavior is unchanged.

## Unqualified combined candidate 1.2.0-clonedivers.12

Explicit autonomous payloads use a fresh real nonplayer actor, current engine generation, authority, complete player lineage and native zero-credit peer. No local-avatar fallback or live NPC tag rewrite is used. Real player call-ins and native AI shots retain their existing paths. Missing or unsafe sources skip the automatic payload with bounded diagnostics; visual cadence is retained, so throughput must be runtime-qualified. Dying-hull effects precede existing removal, without a dead-owner bypass. Kill attribution and the separate TRAITOR/desertion state must be tested independently.
