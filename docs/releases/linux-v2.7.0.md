- Home shows active squadmates with a one-click Match Host button to align mode, mods, and Battle Director.
- Battle Director adds Standard, Campaign Arc, Adaptive Frontline, and Behind Enemy Lines with 2s reload.
- Empire AT-ST walkers get a Kuat Drive Yards targeting visor, calibrated canopy view, and skybox fleet.
- Clean Exit 0.3.9 records lock-free co-op flight-recorder breadcrumbs for ship-join freezes and drops.
- Self-updates verify ECDSA P-256 signatures and appearance packs support compressed binary delta patches.

## Updating on Linux

Close the launcher and game. Install `Clonedivers-linux-x64.deb` or extract all of `Clonedivers-linux-x64.tar.gz`. Keep `forge/` beside `clonedivers` so the launcher and `HellForge.Launcher.ClonediversBridge` update together. Use the separate Forge installation and its dedicated Proton prefix.

Use **Set up mode** or **Update & Launch** to prepare the selected mode. Compare Squad Match Codes before joining (default **`r32-946c`**), or click **Match Host** on the Home **SQUAD ONLINE** strip when Squad Lobby presence is enabled in Settings. Setup respects optional mods you turned off or removed. Required companions still follow the selected mode. Restart the game after toggling Doubled Stratagems.

Version `2.7.0` adds live squad lobby presence, one-click **Match Host** mode, optional-mod, and Battle Director alignment, Customize controls for the **Dynamic Galactic Battle Director** (*Standard*, *Campaign Arc*, *Adaptive Frontline*, *Behind Enemy Lines*) and **LEGO Star Wars Arcade**, fail-closed **ECDSA P-256** channel signature verification, and **`CDELTA1`** local-cache binary delta patching for appearance pack updates.

Linux checks required mod order before launch and keeps the saved war choice. Setup no longer counts a Steam file as reusable based on size alone. `clonedivers --forge report` saves a support ZIP offline. Live status requires `--allow-maintenance`.

## In missions

Chaos Invasions `0.5.106` and Heavy SEAF `1.2.0-clonedivers.48` adopt host `clonedivers-host-options.json` changes live within two seconds on ship or mid-mission without altering co-op mod hashes (and stay dormant on joining clients). *Campaign Arc* runs three-phase battle escalation with cross-mission operation momentum; *Adaptive Frontline* self-balances outer virtual firefights, spawn rings, and SEAF wave ceilings to frame time and squad spread; *Behind Enemy Lines* suppresses routine SEAF dropships for commando infiltration.

Titanfall Walker HUD `0.2.0` enables `106`-node `2.28x` AT-ST walkers by default with a Kuat Drive Yards tactical optics visor, bipedal stance schematic, and calibrated `F7` canopy view while preserving the Rothana 6-leg visor on `198`-node Republic AT-TE walkers. Empire skyboxes add a Galactic Civil War orbital battle fleet with live capital-hull orbital salvo origins.

Clean Exit `0.3.9` adds a lock-free 16-slot co-op flight-recorder ring buffer emitting privacy-safe `flight_recorder:` diagnostic breadcrumbs on ship-join freezes (`#49`/`#52`) and post-host-departure drops (`#50`/`#51`/`#53`) alongside `VirtualQuery` span cache filters.

## Release details

Windows, Linux and the Linux controller use `2.7.0`. Both platforms target the separate game build `25480438` with HellForge `0.5.0-beta`, engine `0.1.58` and SDK `20`.

The default `build25480438-r32` catalog has **19 downloads** (8 required and 11 optional defaults), **9,002,717 bytes** and 22 load-order entries before the appearance pack. The appearance packs are Clones `2026.12.20-r54` and Empire `2026.12.20-r72`.

The launcher gets 13 ZIPs (2,054,854 bytes) from `forge-mods-2026-12-25-r32` and four from earlier Clonedivers releases. Smarter Guard Dogs & Sentries 5.2.0 and Bingus Shared Loader v20 download directly from their authors.

Eight archives changed since 2.5.4 (r28), including four updated since 2.6.1 (r31).

| Mod | Version |
| --- | --- |
| Clean Exit | `0.3.9` |
| Titanfall Walker HUD | `0.2.0` |
| Empire AT-ST Writer | `0.2.14` |
| Empire Camera Pullback | `0.1.16` |
| Star Wars Localization | `0.2.26` |
| Chaos Invasions | `0.5.106` |
| Faster Corpse Cleanup | `1.0.6-clonedivers.22` |
| Heavy SEAF Presence | `1.2.0-clonedivers.48` |

**Gameplay verification was limited to single-PC Windows Direct3D 12.** Multi-PC co-op and native Linux/Proton gameplay were not run. We haven't confirmed a fix for the [freeze when joining another player's ship](https://github.com/owendavidgoode/clonedivers/issues/49).
