- Setup, sync, pack apply, update, and launch health now report automatically when report sharing is enabled.
- Clean Exit guards against three crashes and fixes a gradual drop in frame rate.
- Windows setup checks the selected drive and prepares a fresh profile folder before account sync.
- Cleanup keeps backups and paused downloads. You can recover interrupted mod imports more safely.
- Chaos waits for the full squad in co-op. Linux remembers your Galactic War choice.

## Updating on Linux

Close the launcher and game. Install `Clonedivers-linux-x64.deb` or extract all of `Clonedivers-linux-x64.tar.gz`. Keep `forge/` beside `clonedivers` so the launcher and `HellForge.Launcher.ClonediversBridge` update together. Use the separate Forge installation and its dedicated Proton prefix.

Use **Set up mode** or **Update & Launch** to prepare the selected mode. Compare Squad Match Codes before joining. The default is **`r31-85d9`**. Setup respects optional mods you turned off or removed. Required companions still follow the selected mode. Restart the game after toggling Doubled Stratagems.

Version `2.6.1` expands automatic squad diagnostics beyond post-session crash triage to cover Linux Forge bootstrap, namespace bridge connection, account sync, pack apply, mode switch, verification/repair, self-update, blocked launch preflight, and unhandled UI errors, all scrubbed of paths, hostnames, IPs, Steam IDs, and credentials and controlled by the **Share session & crash reports** toggle in Settings.

Linux checks required mod order before launch and keeps the saved war choice. Setup no longer counts a Steam file as reusable based on size alone. If you cancel after a mode switch has finished, the launcher shows the applied mode and leaves account sync pending. `clonedivers --forge report` saves a support ZIP offline. Live status requires `--allow-maintenance`.

Recovery checks saved files and the interrupted import before rolling back a mod. It keeps the backup if it can't identify the replacement. On Windows, fresh setup budgets 70 GiB on the selected drive, credits eligible files when resuming and creates the missing profile folder before the one-way Steam account sync.

## In missions

Clean Exit 0.3.8 guards against a broken bone link when a walker is destroyed, a linked effect using a bone outside the model, and cloth running out of handles. It caches memory checks per thread to fix the frame-rate drain during long sessions.

Chaos Invasions waits for a complete squad roster. Joining players repeat their ready signal so a missed message needn't stall the squad. Heavy SEAF limits each beacon to the **first squad for joining players**. Hosts and solo players can get **up to two more squads** if there's room. With Smarter Allies on, Heavy SEAF stops admitting new troops at **64**. It leaves troops already on the field in place.

Faster Corpse Cleanup pauses during squad wipes and transitions and protects visible wrecks. The walker updates improve AT-ST footing and AT-TE aim while zoomed. Empire r72 updates armor, Star Destroyers, Lambda shuttle wings, Armory labels and combat audio. Clones r54 updates Venator lighting, Republic displays, clone helmets, AAT wrecks and weapon audio.

## Release details

Windows, Linux and the Linux controller use `2.6.1`. Both platforms target the separate game build `25480438` with HellForge `0.5.0-beta`, engine `0.1.58` and SDK `20`.

The default `build25480438-r31` catalog has **19 downloads** (8 required and 11 optional defaults), **8,974,025 bytes** and 22 load-order entries before the appearance pack. The appearance packs are Clones `2026.12.20-r54` and Empire `2026.12.20-r72`.

The launcher gets 13 ZIPs (2,026,162 bytes) from `forge-mods-2026-12-24-r31` and four from earlier Clonedivers releases. Smarter Guard Dogs & Sentries 5.2.0 and Bingus Shared Loader v20 download directly from their authors.

Seven archives changed since 2.5.4 (r28).

| Mod | Version |
| --- | --- |
| Clean Exit | `0.3.8` |
| Empire AT-ST Writer | `0.2.14` |
| Empire Camera Pullback | `0.1.16` |
| Star Wars Localization | `0.2.26` |
| Chaos Invasions | `0.5.105` |
| Faster Corpse Cleanup | `1.0.6-clonedivers.22` |
| Heavy SEAF Presence | `1.2.0-clonedivers.47` |

**Gameplay verification was limited to single-PC Windows Direct3D 12.** Multi-PC co-op and native Linux/Proton gameplay were not run. We haven't confirmed a fix for the [freeze when joining another player's ship](https://github.com/owendavidgoode/clonedivers/issues/49).
