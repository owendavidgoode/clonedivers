- Skybox capital ships erupt in 3-stage orbital takedown sequences when outposts fall or operations extract.
- Subtle Tactical Star Wars Radio & Holocomm adds sparse Clone Command / Imperial Fleet chimes with 2s reload.
- FRV speeders get faction-distinct Republic BARC Speeder and Imperial 74-Z Speeder Bike repulsor audio.
- Post-op Discord After-Action Report cards summarize Battle Director, mission tallies, and frame pacing.
- AT-TE and AT-ST walker cockpits play a subtle systems-online comm chirp on mount with instant opt-out.

## Updating on Linux

Close the launcher and game. Install `Clonedivers-linux-x64.deb` or extract all of `Clonedivers-linux-x64.tar.gz`. Keep `forge/` beside `clonedivers` so the launcher and `HellForge.Launcher.ClonediversBridge` update together. Use the separate Forge installation and its dedicated Proton prefix.

Use **Set up mode** or **Update & Launch** to prepare the selected mode. Compare Squad Match Codes before joining (default **`r33-3197`**), or click **Match Host** on the Home **SQUAD ONLINE** strip when Squad Lobby presence is enabled in Settings. Setup respects optional mods you turned off or removed. Required companions still follow the selected mode. Restart the game after toggling Doubled Stratagems.

Version `2.8.0` adds 3-stage **Skybox Capital-Ship Set-Pieces & Objective Takedowns**, subtle **Tactical Star Wars Radio & Holocomm** callouts (default on, live 2-second toggle in Customize, silent in Regular mode), faction-distinct **Republic BARC Speeder** and **Imperial 74-Z Aratech Speeder Bike** FRV repulsor audio, and **Post-Op Discord After-Action Report Cards** (both via **Copy After-Action** in Settings & Diagnostics and faction-colored Discord webhook embeds).

Linux checks required mod order before launch and keeps the saved war choice. Setup no longer counts a Steam file as reusable based on size alone. `clonedivers --forge report` saves a support ZIP offline. Live status requires `--allow-maintenance`.

## In missions

Chaos Invasions `0.5.107` and Clones `2026.12.26-r55` / Empire `2026.12.26-r74` skybox fleets (`cis_fleet.lua` `0.5.0`) trigger zero-entity-cost 3-stage orbital capital-ship takedowns when enemy outposts fall, Campaign Arc escalates, or extraction completes—replicating to co-op joiners while keeping at least two surviving enemy capital ships in orbit. Subtle `-23 dBFS` band-passed Republic Clone Command / Imperial Fleet transceiver chimes (`>= 45s` global / `>= 120s` category cooldowns) pair with a compact translucent upper-right holocomm caption and hot-reload `tacticalRadioComms` within two seconds on host, solo, and joiner.

Titanfall Walker HUD `0.2.1` adds a subtle `-24 dBFS` cockpit systems-online comm chirp on AT-TE and AT-ST walker mount (`>= 90s` cooldown, honoring `tacticalRadioComms` within two seconds) alongside the Kuat Drive Yards AT-ST targeting visor and Rothana AT-TE visor. Clones `patch_49` upgrades FRV propulsion/start/stop audio to a Republic BARC Speeder twin-coil magnetic hover thrum, while Empire `patch_1053` upgrades FRV audio to an Imperial 74-Z Aratech Speeder Bike Endor repulsor-vane whine.

Clean Exit `0.3.9` records lock-free 16-slot co-op flight-recorder diagnostic breadcrumbs on ship-join freezes (`#49`/`#52`) and post-host-departure drops (`#50`/`#51`/`#53`), surfacing privacy-scrubbed `trig=...` tags in post-op After-Action Reports.

## Release details

Windows, Linux and the Linux controller use `2.8.0`. Both platforms target the separate game build `25480438` with HellForge `0.5.0-beta`, engine `0.1.58` and SDK `20`.

The default `build25480438-r33` catalog has **19 downloads** (8 required and 11 optional defaults), **9,026,706 bytes** and 22 load-order entries before the appearance pack. The appearance packs are Clones `2026.12.26-r55` and Empire `2026.12.26-r74`.

The launcher gets 13 ZIPs (2,078,843 bytes) from `forge-mods-2026-12-26-r33` and four from earlier Clonedivers releases. Smarter Guard Dogs & Sentries 5.2.0 and Bingus Shared Loader v20 download directly from their authors.

Eight archives changed since 2.5.4 (r28), including two updated since 2.7.0 (r32).

| Mod | Version |
| --- | --- |
| Clean Exit | `0.3.9` |
| Titanfall Walker HUD | `0.2.1` |
| Empire AT-ST Writer | `0.2.14` |
| Empire Camera Pullback | `0.1.16` |
| Star Wars Localization | `0.2.26` |
| Chaos Invasions | `0.5.107` |
| Faster Corpse Cleanup | `1.0.6-clonedivers.22` |
| Heavy SEAF Presence | `1.2.0-clonedivers.48` |

**Gameplay verification was limited to single-PC Windows Direct3D 12.** Multi-PC co-op and native Linux/Proton gameplay were not run. We haven't confirmed a fix for the [freeze when joining another player's ship](https://github.com/owendavidgoode/clonedivers/issues/49).
