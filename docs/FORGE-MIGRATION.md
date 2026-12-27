# Clonedivers 2.9.0 setup and upgrade guide

Clonedivers runs **Regular**, **Clones** and **Empire** on a separate HellForge game copy. Use Steam directly for official online Helldivers 2. You need your own Steam copy of the game. The Steam installation can stay up to date while Forge uses build `25480438`.

[Windows notes](https://github.com/owendavidgoode/clonedivers/blob/main/docs/releases/v2.9.0.md) · [Linux notes](https://github.com/owendavidgoode/clonedivers/blob/main/docs/releases/linux-v2.9.0.md) · [Published versions](https://github.com/owendavidgoode/clonedivers/blob/main/docs/STATUS.md)

<a id="upgrading-from-235"></a>
<a id="upgrading-from-240"></a>
<a id="upgrading-from-240-or-250"></a>
<a id="upgrading-from-240-250-or-251"></a>
<a id="upgrading-to-253"></a>
<a id="upgrading-to-254"></a>
<a id="upgrading-to-255"></a>
<a id="upgrading-to-260"></a>
<a id="upgrading-to-261"></a>
<a id="upgrading-to-270"></a>
<a id="upgrading-to-280"></a>

## Upgrading to 2.9.0

1. Close the game and HellForge Manager. On Windows, use the launcher update or replace `Clonedivers.exe`. On Linux, close the launcher and replace the full package as described below.
2. Prepare the selected mode on each PC. On Windows, look for **Set Up & Launch** or **Apply & Launch**. On Linux, use **Set up mode** or **Update & Launch**. Actions labeled Launch start the game when setup finishes. Eight of the 19 archives changed since 2.5.4. Setup updates enabled defaults and respects optional mods you disabled or removed. Mods required by the selected mode still need to be present and enabled.
3. Compare Squad Match Codes before joining, click **Match Host** on the Home **SQUAD ONLINE** bar, or paste a `cd29:...` **Squad Loadout Code** offline. The default is **`r34-865b`**. Use the same enabled gameplay mods across the squad. Restart the game after changing Doubled Stratagems. Each player runs setup independently. Automatic host mod sharing stays off.

If you tried an earlier local build, run setup even if the installed versions look familiar. Setup checks the actual mod contents. Keep your backups until you have verified the result.

## Windows

Choose a local folder outside Steam and OneDrive, such as `D:\HellForge`. Choose your mode and texture quality, then select **Start Guided Setup**.

1. **Check the drive.** A fresh install budgets 70 GiB (shown as 70 GB) on the selected drive. A resumed game copy counts eligible installed files toward that budget. A retained installer can count on the same drive. Installation and copying still require at least 2 GiB free. A ready game copy doesn't require another 70 GiB. The cache and appearance packs have separate space checks.
2. **Install Forge and the game copy.** Confirm the destination shown by setup. The launcher checks the official installer and uses a matching game copy when available. Complete any Windows approval and Steam sign-in or Steam Guard prompts yourself. Use **Open official HellForge setup** if the QR flow is unavailable.
3. **Choose account sync or Play Now, Sync Later.** Fresh setup creates the missing default profile folder before sync and leaves existing profiles alone. Sync imports your own Helldivers 2 progress into Forge one way. Forge progress stays local. Keep account captures, receipts, keys and profiles private.
4. **Prepare the selected mode.** Setup verifies the downloads, imports the mods, applies the order and options, and prepares the selected appearance. Wait for the launcher to report that it's ready.

If setup offers a HellForge upgrade from `0.3.0-beta` or `0.4.0-beta`, use its upgrade action. Finish any pending recovery before launching.

## Linux

Install the complete x86-64 `Clonedivers-linux-x64.deb` or extract all of `Clonedivers-linux-x64.tar.gz`. Keep `forge/` beside `clonedivers`. Both the launcher and `HellForge.Launcher.ClonediversBridge` should be `2.9.0`.

Use **Locate Existing** for an existing installation or **Set up Forge** for a new one. Complete the official native installer and use a dedicated Proton prefix. The network namespace needs `pasta` from `passt`. Approve any required system packages and Steam sign-in yourself.

Linux keeps your Galactic War choice and checks required mod order before launch. If a mode switch finished before you cancelled, check the displayed mode and finish account sync separately. For an offline support ZIP, run `clonedivers --forge report`. Live status uses `clonedivers --forge --allow-maintenance status` and can change local Forge state.

## First Forge setup

Both platforms use HellForge `0.5.0-beta`, engine `0.1.58` and SDK `20`. The `build25480438-r34` preset has 19 ZIPs (8 required and 11 optional defaults) totaling **9,038,319 bytes**, before appearance downloads. Three bundled mods bring the load order to 22 entries. Setup gets 13 archives from the r34 release and four from earlier Clonedivers releases. Smarter Guard Dogs & Sentries and Bingus Shared Loader come directly from their authors. The launcher verifies each archive's SHA-256 and HellForge content hash.

**Regular** uses the gameplay preset without a Star Wars appearance. **Clones** uses `2026.12.27-r56` and **Empire** uses `2026.12.27-r75`. Both offer five texture tiers, from Full to Ultra-Potato, and choices for enemy skins. Clones also offers Delta Squad.

Clean Exit `0.3.10` guards against three crashes, expands worker-thread wake eligibility across ship-join and render-wait transitions while separating dedicated shutdown wakes, guards 1-tick host-migration transitions, fixes a gradual slowdown, and records lock-free co-op flight-recorder breadcrumbs. Titanfall Walker HUD `0.2.2` adds live 2-second Walker Cockpit visor opacity (`15`–`100%`), `1P Canopy` / `3P Tactical` view, custom toggle key, and volume-scaled systems-online comm chirp on walker mount. Chaos Invasions `0.5.108` and Heavy SEAF `1.2.0-clonedivers.49` adopt Dynamic Battle Director presets, Tactical Star Wars Radio & Holocomm volume (`25`–`150%`) and toggle settings, and skybox capital-ship takedown triggers live within two seconds while reconciling joiner upstream-host migrations and `PREPARE_SHIP` package releases. Heavy SEAF admits up to 64 troops with Smarter Allies on. Joining players get the first beacon squad only. Hosts and solo players can get up to two more if space and capacity allow. Setup retires standalone Smarter SEAF. Use the launcher catalog for current versions if a README inside a mod ZIP describes an earlier build.

Settings has separate toggles for automatic launcher, session and crash reports and opt-in Squad Lobby presence. Review any support ZIP before sharing it.

Gameplay verification was limited to single-PC Windows Direct3D 12. Multi-PC co-op and native Linux/Proton gameplay were not run. We haven't confirmed a fix for the [freeze when joining another player's ship](https://github.com/owendavidgoode/clonedivers/issues/49).

The bundled Forge 0.4 integration notes and Empire r47 credits are historical references. Use this guide and the 2.9.0 release notes for the current setup and pack versions.

## Steam cleanup and recovery

Routine cleanup keeps player backups and paused downloads. If a mod import stops, close the game and choose **Recover Gameplay Preset** or **Recover Appearance** on Windows, or **Recover setup** on Linux. Recovery checks the saved copy and the installed files before rolling back. If it can't confirm what changed, leave the backup and recovery record in place for troubleshooting.

Forge setup leaves your Steam game files alone. If you used the old 1.x Steam edition, use its recovery mode (`Clonedivers.exe --steam`) to switch to **Regular (Vanilla)** and check your Steam installation before playing online. Steam file verification can restore original files but may leave extra files behind.

[Squad checklist](https://github.com/owendavidgoode/clonedivers/blob/main/docs/HELLFORGE-SQUAD-ACCEPTANCE.md) · [Sources and permission scope](https://github.com/owendavidgoode/clonedivers/blob/main/docs/SEAF-COMPATIBILITY-PERMISSION.md)
