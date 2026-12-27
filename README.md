<p align="center"><img src="docs/banner.png" width="720" alt="Clonedivers"></p>

# Clonedivers — Forge

Choose **Regular**, **Clones** or **Empire** on a separate HellForge game copy. For official online Helldivers 2, launch the game directly through Steam.

**Clonedivers 2.9.0** pairs Windows and Linux Forge on game build `25480438`. Check [published versions](docs/STATUS.md) for rollout status. The links below point to the latest Windows launcher and the versioned Linux packages.

[Windows launcher](https://github.com/owendavidgoode/clonedivers/releases/latest/download/Clonedivers.exe) · [Ubuntu/Debian x86-64 package](https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.9.0/Clonedivers-linux-x64.deb) · [Linux portable](https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.9.0/Clonedivers-linux-x64.tar.gz)

[Windows 2.9.0 notes](docs/releases/v2.9.0.md) · [Linux 2.9.0 notes](docs/releases/linux-v2.9.0.md) · [Setup and upgrade guide](docs/FORGE-MIGRATION.md)

## Quick Start for Friends (Windows)

1. Keep your own Helldivers 2 installation in Steam. Close the game and HellForge Manager.
2. Run `Clonedivers.exe`, choose a mode and select **Start Guided Setup**. For an existing installation, choose **Use Existing Forge**.
3. Confirm the destination outside Steam and OneDrive, for example `D:\HellForge`. Fresh setup budgets **70 GiB** on the selected drive. Resuming gives credit for eligible files already there. The installer cache and appearance downloads have separate checks.
4. Complete Steam sign-in and Windows approval prompts yourself. Use **Open official HellForge setup** if you have trouble with the QR code.
5. Setup creates the missing profile folder before account sync. Import your own progress one way from HD2 to Forge, or choose **Play Now, Sync Later**. Finish installing your selected mods and appearance.

## Update or Install

Close the game before updating. Windows can update through the launcher. On Linux install the complete `.deb` or extract the entire portable archive, keeping `forge/` beside `clonedivers`. The Linux launcher and controller are both `2.9.0`. Use **Set up Forge** for a new installation or **Locate Existing** for an existing one. Use a dedicated Proton prefix and the official network namespace with `pasta` from `passt`.

Prepare the selected mode on **each PC**. Setup verifies SHA-256 and HellForge content hashes. Eight archives changed since 2.5.4. Disabled or removed optional defaults stay off, except for companions required by your selected mode. Automatic host mod sharing stays off. Compare your enabled gameplay mods and Squad Match Code before joining, use **Match Host** on the Home **SQUAD ONLINE** bar, or share an offline `cd29:...` **Squad Loadout Code**. The default is **`r34-dc5a`**.

| 2.9.0 release input | Pin |
| --- | --- |
| HellForge | `0.5.0-beta`, engine `0.1.58`, SDK `20`, game `25480438` |
| [Gameplay catalog](Clonedivers/Resources/forge-gameplay-build25480438-r34.json) | `build25480438-r34`, 19 downloads (8 required and 11 optional defaults), 9,038,348 bytes |
| [Load order and sources](docs/forge-preset-build25480438.json) | 22 entries before the appearance pack, including three bundled mods |
| Clones and Empire | `2026.12.27-r56` and `2026.12.27-r75` |

Clean Exit `0.3.10` guards against three crashes, expands worker-thread wake eligibility across ship-join and render-wait transitions while separating dedicated shutdown wakes, guards 1-tick host-migration transitions, fixes a gradual drop in frame rate, and records lock-free co-op flight-recorder breadcrumbs. Self-updates verify ECDSA P-256 signatures and appearance packs combine 4-stream parallel downloads, `CDELTA1` binary delta patching, and digest-verified same-drive hardlink staging. Cleanup keeps player backups and paused downloads. Recovery checks which files changed before restoring an interrupted mod import. Setup, sync, pack apply, update, and launch issues report automatically unless you turn off report sharing in Settings; live Squad Lobby presence stays off until you opt in.

Gameplay verification was limited to single-PC Windows Direct3D 12. Multi-PC co-op and native Linux/Proton gameplay were not run. See [sources and permission scope](docs/SEAF-COMPATIBILITY-PERMISSION.md) for distribution limits.

## Modes, Account, and Gameplay

**Regular** uses the Forge gameplay preset alone. **Clones** and **Empire** add a Star Wars appearance. Both offer five texture tiers, from Full to Ultra-Potato, and three choices each for bot and squid skins. Clones also offers Delta Squad. See [historical JohnsonMode notes](docs/JOHNSONMODE.md).

Chaos Invasions `0.5.108` and Heavy SEAF `1.2.0-clonedivers.49` adopt Dynamic Galactic Battle Director presets (*Standard*, *Campaign Arc*, *Adaptive Frontline*, *Behind Enemy Lines*) and Tactical Star Wars Radio & Holocomm settings (including live `25`–`150%` radio volume) within two seconds, wait for the full co-op roster, and reconcile joiner upstream-host migrations and `PREPARE_SHIP` unloads cleanly. Heavy SEAF admits up to 64 troops with Smarter Allies on. Joining players get the first beacon squad only. Hosts and solo players can get up to two more if there's room. Restart the game after changing Doubled Stratagems.

Progress earned in Forge stays local. Keep account captures, profiles, receipts and keys private.

<details>
<summary>Earlier gameplay and test records</summary>

## Historical scale-up baseline

The earlier scale-up baseline combines D11, MP-hardened Heavy SEAF `1.2.0-clonedivers.5` + Squad
Stratagems `0.1.4-clonedivers.3`, Smarter SEAF `1.0.4`, Smarter Guard Dogs & Sentries
`5.2.0`, host-gated Operation Reroller `0.1.6` & Faster Corpse Cleanup `1.0.6-clonedivers.1`,
Shared Callback Manager `0.1.0`, and Vanilla Plus Megapack `0.2.1`. [Coverage, dependencies
and author sources](docs/FORGE-MOD-COVERAGE.md) distinguish installed, optional,
conflicting and gated candidates. The download contains **no third-party mod
archives**; setup obtains the complete pinned preset automatically, including
the permission-cleared Heavy/Squad repairs. Missing dependencies block launch
rather than silently changing the experience. Each peer runs setup to obtain
matching artifacts; automatic host sharing stays OFF.

## Historical test status — v2.1.5

These records describe earlier versions, not current release qualification. Use [docs/STATUS.md](docs/STATUS.md) for current evidence and limits.

For **v2.1.5 (`2.1.5` / `0.10.5`)**, static and offline verification passed across all
six `.NET 8` Release `-warnaserror` builds and three test suites (`Clonedivers.Tests`,
`Clonedivers.Linux.Tests` `230/230`, `Clonedivers.ForgeBridge.Tests` `319/319`),
isolated Windows UIAutomation wizard smoke (`tools/uia-wizard-smoke.ps1` Pass A/B/C),
`34/34` `100%`/`150%` DPI Avalonia renders, `tools/forge-lab` (`unittest discover` OK),
all `12/12` `verify_candidate.py` pack scenarios (`VERIFIER_EXIT=0` across `437`
soundbanks, `8,362`–`8,684` native stream wrappers, `0` duplicate keys/codec
mismatches/missing dependencies, and `100%` `unit_safe` `<= 64`-bone rigs), SHA-256
verification of all `293` `v24` delta blobs (`9,791,027,236` B), and all `9` SDK-16
C11/Lua code-mod suites (`empire-tie-switch 0.3.1` **`14,915` C11 checks** + **`5/5`
`135`-part tier scans** across `full`/`lighter`/`reduced1024`/`reduced512`/`potato256`,
`clean-exit 0.2.1` `16/16` modes, `starwars-localization 0.1.1` `56/56` checks across
`14` US `TEXT` tables / `20,306` strings at `0` SEAF leaks, `empire-atst-writer 0.2.3`
`ATST_TIER0_SUMMARY: ALL_PASS` + `180 Mcalls/s` 16T stress, `lego-compact-leaf-writer
0.2.2`, `empire-camera-pullback 0.1.4`, `chaos-invasions 0.3.5`, `empire-lego-yoda
0.2.1`, and `dedicated-melee-slot 1.5.2-clonedivers.2` `97` C11 + `34` Lua checks).

Played-through Windows Direct3D verification on `D:\HellForge` passed across **13 fresh
`helldivers2.exe` processes** (`10` in `v2.1.4` + `3` multi-tier `r12` runs in `v2.1.5`,
`0` crashes, `0` `.dmp` files):
- **5-tier `empire-tie-switch 0.3.1` & multi-mission Empire `r52` / Clones `r23` gameplay:**
  Verified `qualified staged closure parts=135` (`v0.3.1`, `0` `off:` lines), resident
  `Eagle package=2c26bc4c6592fa14`, and all `8/8` `assigned delivery=...` (`strafe`/`110mm`
  -> TIE Fighter `f62538008a0edc18`, `airstrike`/`500kg`/`smoke`/`cluster`/`gas`/`napalm`
  -> TIE Bomber `81787742b65c43f4`) live across **`potato256`**, **`reduced1024`**, and
  **`full`**; front-lit `yaw=176` Armory captures (`12` Empire + `10` Clones + `4`
  `commandos` Delta Squad kits); live SEAF-free Imperial & GAR subtitles and Armory names
  (`starwars-localization 0.1.1`: `1,187` Clone / `1,156` Empire active overrides, `0`
  SEAF leaks, `Forge Credits` intact); simultaneous `EXO-49` + `EXO-45` `9.04 m` AT-ST
  walkers (`walkers=2`, `88,268` substitutions, `leaf_fail=0`, `ret=2`); Republic AT-TE +
  501st SEAF Clone Squad + Extraction Lambda & LAAT/i landings (`rc=0`); Compact LEGO
  (`1.28M+` Empire and `223k+` Clone frames, `failed=0`) + local Yoda death screams;
  Mission 1 -> Leave -> Mission 2 `chaos-invasions 0.3.5` `rearms=3` + completed foreign
  waves across all 3 factions; and live `clean-exit 0.2.1` `WM_CLOSE` clean exits (`4.80 s`
  to `5.16 s` mid-mission, `3.78 s` on Ship, `exitCode=0`).
- **Low-VRAM tiers & 6-process Difficulty-10 `PresentMon 2.5.1` ABBA benchmark
  (`1280x720`, `Planet 157`, active walker + SEAF + Chaos, `2` fresh processes per arm):**
  - `Regular`: **`82.38` FPS** D10 mission median (`[79.53, 85.23]`, spread `5.70`),
    `36.99` FPS 1% low, `27.41 ms` `p99`, **`4.29 GiB`** mission Dedicated VRAM (`0`
    Star Wars localization hooks).
  - `Clones r23 Full`: **`72.63` FPS** D10 mission median (`[77.14, 68.13]`, spread
    `9.01`), `35.45` FPS 1% low, `28.25 ms` `p99`, **`16.20 GiB`** mission Dedicated VRAM.
  - `Empire r52 Full`: **`66.32` FPS** D10 mission median (`[70.46, 62.19]`, spread
    `8.27`), `33.93` FPS 1% low, `29.63 ms` `p99`, **`16.23 GiB`** mission Dedicated VRAM
    (`92.12` FPS median / `15.82 GiB` on D1 `r12` run).
  - `Empire r52 reduced1024`: **`9.53 GiB`** mission Dedicated VRAM (`-39.7%` vs `Full`),
    **`0.25 GiB`** Shared GPU (`-95.5%`), with `empire-tie-switch 0.3.1` armed (`8/8`
    deliveries).
  - `Empire r52 potato256`: **`7.83`–`7.94 GiB`** mission Dedicated VRAM (`-49.8%` to
    `-51.8%` vs `Full`), **`0.24`–`0.30 GiB`** Shared GPU (`-94.7%` to `-95.6%`),
    **`8.00`–`8.45 GiB`** Working Set, with active `9.04 m` AT-ST (`subs=17,740`,
    `leaf_fail=0`) and `empire-tie-switch 0.3.1` armed (`8/8` deliveries).

See [Forge setup and status](docs/FORGE.md) and [STATUS.md](docs/STATUS.md). Separate-PC
human co-op sessions ([squad checklist](docs/HELLFORGE-SQUAD-ACCEPTANCE.md)), native
Linux Proton gameplay (CI verifies Ubuntu `22.04`/`24.04`/`26.04` `.deb`/portable upgrades
and `xvfb` GUI startup), manual player keybind throws for Eagle TIE sorties, and
low-VRAM physical GPU testing remain open outside single-PC Windows Direct3D runs.

</details>

## Steam Cleanup and Recovery

Updating the launcher does not remove previously enabled Clonedivers mods from
Steam. Follow the one-time cleanup section in the migration guide before treating
Steam as vanilla. Retained old launchers and explicit `--steam` mode are recovery
tools. The default application is Forge. [Legacy Linux notes](docs/LEGACY-LINUX.md)
are retained for recovery, not the current installation path.

## Development and License

Build with .NET 8. Fetch the pinned PresentMon input using `tools/fetch-presentmon.ps1`
for Windows, then run `Clonedivers.Tests`. Forge is the Linux build default;
`-p:ForgeEdition=false` is only for legacy recovery tests. The Forge package
workflow builds complete assets and checks them on Ubuntu 22.04/24.04/26.04. It
never packages accounts, game files or restricted gameplay mods.

[MIT](LICENSE) for the launcher and original mine-boundary source. Community mods
belong to their credited authors. The official HellForge installer retains its
own upstream licensing. PresentMon and native
runtime licenses accompany their distributions. Fan utility, not affiliated with
Arrowhead/Sony or Lucasfilm.
