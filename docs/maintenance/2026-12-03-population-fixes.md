# December 3 population and disappearance fixes

## Findings

- The D12 surge deliberately preferred foreign enemies 70% of the time and reserved 72 walking slots for them. Regular waves selected native Bots/Squids only every third attempt, excluding native Bugs. These settings contradicted the requested 80% primary / 10% / 10% population.
- Each faction had only six curated infantry rows. No Hulk, tank, Factory Strider, Harvester, Charger, Titan or Impaler could be drawn by those ground spawners.
- Emergency reclamation at 660 walking AI could remove living enemies only 95 m away. Ordinary D12 reclamation also swept untracked native enemies past 260 m. This is a concrete possible source of disappearing enemies; perceptual reproduction still requires live QA.
- Corpse cleanup's removal path requires native lifecycle kind 2. No evidence justified changing that production code.

## Implemented

- D12 ground surge and regular-wave selection reconcile recognized native EntityManager enemies plus queued jobs and reserved arrivals toward 80/10/10. All three factions can be primary. Whole squads and native autonomous spawning make this a target rather than an exact instantaneous percentage. Unavailable/capped D12 waves are skipped instead of redirected to a different foreign faction.
- Virtual enemy battalions use the same 80/10/10 split; promotion into real enemies requires that faction to match the current ground-population deficit and fit the mission budget. Friendly virtual battalions retain their existing allocation.
- New ground rows come from the existing HellForge `mappings/director.json`, build 25480438, source `3212DAF70D5CDEADA83E7F38EE5F5CE7AC0BC84C8614810CAAA2D95E85BB7CF7`:
  - Bots: 24 Hulk Scorcher, 30 Annihilator Tank, 32 Barrager Tank, 33 Factory Strider, 54 War Strider, 56 Vox Engine.
  - Illuminate: 1 Harvester, 8 Fleshmob, 27 Veracitor, 28 Gatekeeper, 38 Crusher, 39 Wretch.
  - Bugs: 13 Charger, 14 Charger Behemoth, 17 Bile Titan, 28 Impaler, 30 Alpha Commander, 32 Spore Charger.
- New rows are D7+ eligible, with at most one added row in each six-unit ground batch. Passenger transports and immediate fallbacks remain infantry-only; added heavy units use the bounded ground queue.
- Foreign heavy rows without a nonempty package lookup are disabled with `CHAOS_HEAVY_UNAVAILABLE`. Their packages join the existing all-peer preload barrier. The maximum plan remains bounded: 4 base + 4 transport/gunship + 24 row packages = 32, below the unchanged 40-package cap.
- Heavy ground dispatch rechecks both declared package IDs for actual residency, including native optional heavy packages. Missing native dependencies skip the heavy job. Live QA must confirm each requested species is actually resident and spawns; identifying a row alone does not qualify it.
- Existing 560 walking-AI ceiling, 256 free-descriptor floor, frame spawn budget, constructor headroom and director valve remain. Surge now also honors remaining mission spawn budget.
- Emergency shedding preserves the entire 260 m combat ring. Ordinary reclamation targets only mod-tracked units aged at least 180 s beyond 500 m; the non-emergency sweep of native units was removed. Tracker-only stale pruning does not delete entities. Near-only pressure still closes the director and halts the spawn queue instead of removing nearby combatants.
- Every 15 seconds, `CHAOS_POPULATION_TARGET` records primary faction, all three sampled ground populations, queued jobs and walking-AI count; `CHAOS_POPULATION_SPECIES` records the twelve known roster rows per faction. Other native species remain included in the faction total but are not falsely attributed to a curated row.

## Saved checks and remaining acceptance

- Strict Zig C11 compilation uses installed `D:/HellForge/app/sdk` and `-Wall -Werror`.
- Added deterministic equilibrium tests reach exactly 800/100/100 after 100 ten-unit waves for each possible primary faction, plus foreign-overpopulation and unavailable-faction cases.
- Added ground selection tests cover all 18 new rows, one-heavy-per-six bound, low-difficulty exclusion and infantry-only transport draws.
- Reclamation fixtures prove 130 m enemies survive emergency pressure, 300 m enemies can still be reclaimed under emergency pressure, and ordinary 320 m combatants survive.
- Final combined Chaos fixture: **34,622 checks passed**, including the package-residency guard and virtual promotion changes. The cap-only fixture now uses explicit infantry jobs because optional heavy dependencies are deliberately absent from that synthetic scenario.
- Faster Corpse Cleanup: **73 checks, 0 failed**, including a new 30-second host-authoritative phase-1 entity test that produces zero removals. Saved result: `forge-mods/faster-corpse-cleanup/build/population-tests-dec03.log`.
- Final population/combined result: `forge-mods/chaos-invasions/build/population-tests-dec03.log`. Earlier failed air assertions were resolved before this final pass.
- No live game, staging, packaging, commit or deployment was performed by this agent. Root owns final combined build and live acceptance. Check both Clones and Empire, actual long-mission faction/species traces, network residency, near-enemy persistence, pressure-stop behavior, and native-primary Bugs before release.

## Final offline candidate packages (follow-up assignment)

After the initial population work, root requested air peer review and offline packaging. No new air blocker was found: host/mission gates, package ownership, 2-gunship cap, single active burst and descriptor reserve checks remain; SDK overlay initialization fails closed on older SDKs; survivor transports retain native protection and synthetic damage cannot consume the survivor HP budget. Real HealthManager damage remains effective. Persistent gas/napalm load and host-local co-op visuals/notifications still need live acceptance.

Build staging directories were verified as ordinary directories strictly inside each mod's `build/workspace/mods` directory before invoking existing build scripts. No installed game files, release pins or public manifests were changed.

- Chaos **0.5.23**: `forge-mods/chaos-invasions/dist/chaos-invasions-0.5.23.zip`, **146,956 bytes**.
  - SHA-256: `f4419779cd4c4456af893165980174e2b3c20e2cb9ae114bff8c7abccd20edbf`
  - ContentHash: `bdf78fa21914f0c73341f103026c953e9151634ce203e0c6109c03921e0382c7`
  - Strict native build; **34,622 C checks**, **1,339 LuaJIT menu checks**, **29 ZIP delivery checks** passed.
  - Receipt: `forge-mods/chaos-invasions/build/dec03-final-build.log`.
- Heavy SEAF **1.2.0-clonedivers.9**: `forge-mods/heavy-seaf-presence/dist/Clonedivers-Heavy-SEAF-1.2.0-clonedivers.9.zip`, **142,895 bytes**.
  - SHA-256: `5a37544e8ff8eca6c9c26886c6a24af138ced3660adf2940310acdd445f49b1c`
  - ContentHash: `8cf1fbbdfc7459df0f2ceefe2cb4d185fdc9787795f51c59734ecee86bb8d944`
  - Strict native build and **272 checks, 0 failed**.
  - Receipt: `forge-mods/heavy-seaf-presence/build/dec03-final-build.log`.

Both used `D:/HellForge/app/cli/HellForge.Cli.exe` and installed `D:/HellForge/app/sdk`, with `D:/HellForge/tools/zig`. These are offline candidates, not deployed or live-qualified releases.
