- Compacted Clones r56 and Empire r75 packs cut cold downloads by 3.9 GB with sub-megabyte 2.8.0 delta upgrades.
- Four-stream downloads and verified same-drive hardlink staging speed up pack installs and cut local disk use.
- Offline Squad Loadout Codes sync mode, mods, theater, enemy roster, and Battle Director in one paste.
- Customize adds live 2s Tactical Radio volume, Walker Cockpit visor options, and Melee Sidearm selection.
- Co-op ship-join, host-migration, and teardown fixes pair with Clean Exit 0.3.10 and frame-pacing tips.

## Updating on Linux

Close the launcher and game. Install `Clonedivers-linux-x64.deb` or extract all of `Clonedivers-linux-x64.tar.gz`. Keep `forge/` beside `clonedivers` so the launcher and `HellForge.Launcher.ClonediversBridge` update together. Use the separate Forge installation and its dedicated Proton prefix.

Use **Set up mode** or **Update & Launch** to prepare the selected mode. Compare Squad Match Codes before joining (default **`r34-865b`**), click **Match Host** on the Home **SQUAD ONLINE** strip when Squad Lobby presence is enabled in Settings, or paste a CRC-16-verified `cd29:...` **Squad Loadout Code** offline. Setup respects optional mods you turned off or removed. Required companions still follow the selected mode. Restart the game after toggling Doubled Stratagems.

Version `2.9.0` ships compacted **Clones `2026.12.27-r56`** (`-885.8 MB` cold download) and **Empire `2026.12.27-r75`** (`-3.03 GB` cold download) appearance packs with sub-megabyte `CDELTA1` delta upgrades from `2.8.0` (`226.6 KB` Clones / `345.8 KB` Empire), **4-stream parallel downloads** with digest-verified same-volume POSIX **hardlink staging**, offline **`cd29:...` Squad Loadout Codes** (and full theater + enemy-roster sync in **Match Host**), live 2-second **Tactical Radio Volume** (`25`–`150%`, plus instant mute toggle), **Walker Cockpit** (`15`–`100%` visor opacity, `1P Canopy` / `3P Tactical` view, and custom toggle key), and **Melee Sidearm** selection in Customize, plus proactive frame-pacing step-down recommendations after stutter or VRAM-spillover sessions.

Linux checks required mod order before launch and keeps the saved war choice. Setup no longer counts a Steam file as reusable based on size alone. `clonedivers --forge report` saves a support ZIP offline. Live status requires `--allow-maintenance`.

## In missions

Clean Exit `0.3.10` expands worker-thread wake eligibility across ship-join and render-wait transitions (`#49`/`#52`), separates dedicated shutdown wakes from active render waits, guards 1-tick missing-host transitions during host migration (`#50`/`#51`/`#53`), and emits compact D1 flight-recorder drop tags.

Chaos Invasions `0.5.108` reconciles joiner upstream-host (`host_peer`) changes and `HOST -> SOLO` transitions while preserving skybox takedown sequences and cooldowns, settles ship D12 polling (`5.0 s`) and `PREPARE_SHIP` package releases (`1.5 s` delay, `4 / 250 ms` slices), and hot-reloads `tacticalRadioVolumePct` (`25`–`150%`, clamped `<= -14 dBFS`) within two seconds across immutable WAV ring buffers. Heavy SEAF `1.2.0-clonedivers.49` skips non-host ship warmup, pauses background `VirtualQuery` sweeps during `PREPARE_SHIP` and once resolved, bounds unverified shuttle ownership with `25 s` gone-reclamation, and releases shuttle seats and refcounted packages cleanly on unload. Titanfall Walker HUD `0.2.2` hot-reloads `walkerHudOpacityPct` (`15`–`100%`), `walkerStartFirstPerson` (`1P Canopy` / `3P Tactical`, both on fresh board and live while mounted), `walkerToggleVk`, and `tacticalRadioVolumePct` within two seconds on AT-TE and AT-ST walkers.

## Release details

Windows, Linux and the Linux controller use `2.9.0`. Both platforms target the separate game build `25480438` with HellForge `0.5.0-beta`, engine `0.1.58` and SDK `20`.

The default `build25480438-r34` catalog has **19 downloads** (8 required and 11 optional defaults), **9,038,319 bytes** and 22 load-order entries before the appearance pack. The appearance packs are Clones `2026.12.27-r56` and Empire `2026.12.27-r75`.

The launcher gets 13 ZIPs (2,090,456 bytes) from `forge-mods-2026-12-27-r34` and four from earlier Clonedivers releases. Smarter Guard Dogs & Sentries 5.2.0 and Bingus Shared Loader v20 download directly from their authors.

Eight archives changed since 2.5.4 (r28), including four updated since 2.8.0 (r33).

| Mod | Version |
| --- | --- |
| Clean Exit | `0.3.10` |
| Titanfall Walker HUD | `0.2.2` |
| Empire AT-ST Writer | `0.2.14` |
| Empire Camera Pullback | `0.1.16` |
| Star Wars Localization | `0.2.26` |
| Chaos Invasions | `0.5.108` |
| Faster Corpse Cleanup | `1.0.6-clonedivers.22` |
| Heavy SEAF Presence | `1.2.0-clonedivers.49` |

**Gameplay verification was limited to single-PC Windows Direct3D 12.** Multi-PC co-op and native Linux/Proton gameplay were not run. We haven't confirmed a live multi-PC fix for the [freeze when joining another player's ship](https://github.com/owendavidgoode/clonedivers/issues/49).
