<p align="center"><img src="docs/banner.png" width="720" alt="Clonedivers"></p>

# Clonedivers — Forge

Choose **Regular**, **Clones** or **Empire** in a separate HellForge installation.
Play the official online Helldivers 2 game directly through Steam.

[Windows launcher](https://github.com/owendavidgoode/clonedivers/releases/latest/download/Clonedivers.exe) · [Ubuntu/Debian x86-64 package](https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.3.5/Clonedivers-linux-x64.deb) · [Linux portable](https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.3.5/Clonedivers-linux-x64.tar.gz)

Current qualification and open limits: [project status](docs/STATUS.md). Source/package checks and single-PC Windows runs do not establish multi-PC co-op reliability, native Linux/Proton gameplay, or every reported engine issue.

## Quick Start for Friends (Windows)

1. **Download and run `Clonedivers.exe`** — because the launcher is self-published, Windows Defender SmartScreen may show **"Windows protected your PC"**. Click **More info** -> **Run anyway**.
2. **Keep Helldivers 2 installed and updated in Steam** — Clonedivers uses your Steam ownership and HD2 install for Forge's game copy; account sync can be completed later. Official online HD2 stays untouched in Steam.
3. **Allow ~70 GB free space** on a local folder outside OneDrive and Steam (for example `D:\HellForge`).
4. **Pick your mode & visuals first**: choose **Regular**, **Clones**, or **Empire**, plus **Texture Quality** (`Full (Ultra)`, `High (Streamed)`, `1024px (Medium)`, `512px (Low / Deck)`, or `256px + Decimated Meshes (Ultra-Potato)` — cutting mission Dedicated VRAM by `-51.8%` in historical benchmarks and pack disk up to `-66%`). New installs default to **Full Star Wars Mix** (`Mixed Bots + CIS` and `Mixed Covenant + Squids`); enemy skins and Delta Squad are under **Customize -> Advanced**.
5. **Follow the 4-step Setup Wizard**:
   - **Step 1 · Preflight Check**: confirms Steam is signed in and 70 GB is free.
   - **Step 2 · Forge & Game Copy**: sign in with the **Steam Mobile App QR scanner**, or click **Official setup (fallback)** if you don't have the phone app. Windows will ask for administrator (UAC) approval two or three times.
   - **Step 3 · Guided Steam Account Sync (or Play Now, Sync Later)**: import your owned HD2 Warbonds, unlocks and progression one-way, or start on HellForge 0.5's built-in `live-like` starter profile and sync later. Leave *Apply import* and *auto-apply* off — Clonedivers imports the sealed capture automatically when HD2 and HellForge close. *(Never share your account capture files with anyone else.)*
   - **Step 4 · Pack Download & Ready**: downloads the gameplay preset and selected Star Wars pack with byte progress, then returns to **Ready to launch**.
6. **First launch firewall prompt**: click **Allow access** if Windows asks for network approval on your first launch.

## Update or Install

The [2.4.0 candidate](docs/releases/v2.4.0.md) upgrades Clones (`2026.12.13-r47`) and Empire (`2026.12.13-r65`) audio, fleet and visuals, updates 13 gameplay and presentation companions (`build25480438-r23`), and sets default Squad Match Code `r23-b02a`. The public links below still refer to the published 2.3.5 release until 2.4.0 feeds are activated.

This release pairs **Windows 2.3.5** with **Linux Forge 2.3.5** on **HellForge `0.5.0-beta`**, **Clonedivers `2026.12.06-r29`**, **EmpireDivers `2026.12.06-r58`**, and **`build25480438-r21`** (`19` verified archives, ~`8.95 MB`, `22` load-order entries, Squad Match Code `r21-baf2`). See [Windows 2.3.5 notes](docs/releases/v2.3.5.md), [Linux 2.3.5 notes](docs/releases/linux-v2.3.5.md), and [project status](docs/STATUS.md) for the exact rollout state and remaining limits. Update Windows through the launcher; on Linux install the complete `.deb` or extract the full portable archive.

New players press **Set up Clonedivers** on Windows or **Set up / update Forge**
on Linux. Windows checks for at least **70 GB** (`70 GiB`) free on the Forge
drive before installing or upgrading the verified Forge application, copies build
`25480438` from Steam or downloads it via Steam Guard QR approval, offers one-way
Steam account sync or **Play Now, Sync Later**, and installs the gameplay preset and selected appearance.
Linux downloads and opens the official native installer and offers Ubuntu/Debian tool
installation (`passt` / `pasta` required). Steam sign-in and system approval remain
player actions. Existing Windows Forge `0.3.0-beta` / `0.4.0-beta` installations offer **Update
HellForge** to `0.5.0-beta` with protected-state checks and verified application rollback.

Read [the migration and first-setup guide](docs/FORGE-MIGRATION.md). The launcher
update preserves settings and account data and keeps a verified previous Windows
executable for rollback. It does not edit live Steam game files or close a running
game. **Set up selected mode** obtains **19 gameplay downloads** automatically in
the `build25480438-r21` catalog: **9 required** gameplay/author archives and
**10 optional** defaults, totaling ~**`8.95 MB`** before appearance assets
(Squad Match Code `r21-baf2`). These include **Chaos Invasions `0.5.52`**,
**Star Wars Per-Attack Air Wing `0.4.3`**, **Heavy SEAF `1.2.0-clonedivers.15`**,
required **Faster Corpse Cleanup `1.0.6-clonedivers.9`**, **VPM Compat
`0.2.1-clonedivers.2`**, **AT-TE Cockpit HUD `0.1.2`**, and **Camera Pullback
`0.1.7`**, alongside the preserved author dependencies and
client companions. It verifies their archives and content, imports them
through Forge, applies preset order/options and then prepares the appearance.

The official bundled mods plus those **19** downloads (enabled optional defaults from
older catalogs are upgraded automatically while optionals a player disabled or removed
stay that way) and **1** selected appearance pack form the complete Clones or Empire
setup. `build25480438-r21` uses **zero `hf-mod.com` URLs**: project-owned and permissive
mirrors and owner-permitted MP-hardened SEAF packages come from pinned GitHub Releases,
while `Bingus Shared Loader v20`, `Smarter SEAF 1.0.4`, and `Smarter Guard Dogs &
Sentries 5.2.0` download directly from their authors' GitHub Releases (`All rights
reserved` Th3chef archives are never mirrored). See
[sources and permission scope](docs/SEAF-COMPATIBILITY-PERMISSION.md). Setup turns
automatic host mod sharing OFF and guides your own HD2 account import.

Every player needs their own Steam-owned HD2, official separate **HellForge
0.5.0-beta / engine 0.1.58 / SDK 20 / game 25480438**, and permitted matching mods.
Keep supported isolation and sandbox enabled. Linux requires a dedicated Proton
prefix and the official namespace setup (`pasta` from `passt` on Ubuntu 24.04+ /
Debian 13+ or equivalent). Complete Linux packages include the native UI (`2.3.5`)
and controller (`0.5.0`); no separate .NET install is needed. ARM64, Steam Deck, and
Flatpak/Snap Forge are not qualified.

## Modes, Account, and Gameplay

Regular, Clones and Empire are Forge appearance choices. In **2.3.5** / **2.3.5**,
both **Clones (`2026.12.06-r29`)** and **Empire (`2026.12.06-r58`)** ship the full
**5-tier texture matrix** (`Full (Ultra)`, `High (Streamed)`, `1024px (Medium)`,
`512px (Low / Deck)`, and `256px + Decimated Meshes (Ultra-Potato)` — cutting mission
Dedicated VRAM by `-51.8%` in historical benchmarks and pack disk up to `-66%`), **3 Enemy Skins** (`All CIS Droids`,
`Mixed Bots + CIS Droids` default, `Native Automatons`), and **3-way Covenant + Squids**
(`Mixed Covenant + Squids` default, `All Covenant`, `Native Squids`), plus **Delta Squad** (ON by default)
in Clones. The Encrypted Death Trooper Voice option was removed in 2.3.0.
See [v2.3.5 release notes](docs/releases/v2.3.5.md), [linux-v2.3.5 notes](docs/releases/linux-v2.3.5.md),
and [JohnsonMode notes](docs/JOHNSONMODE.md). Every mode supports
the player's own verified **one-way HD2 → Forge account import**, or the existing
**Play Now, Sync Later** starter profile. Forge progression
saves locally and does not count back in official HD2. Never share captures, profiles,
receipts or keys or replay stale captures to test persistence.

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
