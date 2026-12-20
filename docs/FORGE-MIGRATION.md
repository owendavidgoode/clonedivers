# Setting Up and Updating Clonedivers — Forge

**Clonedivers 2.5.4** (Windows) and **Clonedivers Forge 2.5.4** (Linux x86-64, with native
controller `0.5.0` `HellForge.Launcher.ClonediversBridge`) target official **HellForge
`0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. Choose **Regular**, **Clones**,
or **Empire** in Clonedivers; launch official online Helldivers 2 directly through Steam
(Steam can stay updated on the latest live build while HellForge runs its isolated `25480438`
game copy). Account progression imports one-way (**HD2 → Forge**) only, or you can start
immediately on HellForge `0.5`'s built-in `live-like` starter profile (**Play Now, Sync Later**)
and sync your owned HD2 Warbonds whenever you want.

See the [Windows notes](releases/v2.5.4.md), [Linux notes](releases/linux-v2.5.4.md), and [project status](STATUS.md). Single-PC Windows Direct3D 12 and 48 kHz WASAPI D12 gameplay, `5 + 4` (`9`-pick) Drop Prep loadouts, `F6` Dedicated Melee Slot, articulating Lambda Shuttle wings, AT-ST aim convergence and audio, Empire `r70` Armory overhaul, and ship return are verified across Clones `r52` and Empire `r70`; multi-PC co-op and native Linux/Proton gameplay remain open for human verification.

## Windows

Close Helldivers 2 and the official HellForge manager before updating. Existing Clonedivers
installations update in one click from the launcher banner (**Update & Launch** / **Check
updates**), keeping a verified previous `Clonedivers.exe` for rollback and preserving all
settings, profiles, and Steam files.

For a new installation, run `Clonedivers.exe`, pick your mode (**Regular**, **Clones**, or
**Empire**) and **Texture Quality** (`Full (Ultra)`, `High (Streamed)`, `1024px (Medium)`,
`512px (Low / Deck)`, or `256px + Decimated Meshes (Ultra-Potato)`), and follow the in-window
**4-Step Setup Wizard**:
1. **Step 1 · Preflight Check**: confirms Steam is signed in and at least **70 GB (`70 GiB`)** is free on your chosen local folder outside OneDrive and Steam (for example `D:\HellForge`).
2. **Step 2 · Forge & Game Copy**: downloads and verifies the official HellForge installer and copies build `25480438` from Steam if present or downloads it via the in-app **Steam Mobile QR** flow (with **Official setup (fallback)** available). Steam sign-in and Windows UAC prompts remain player actions.
3. **Step 3 · Automated Steam Account Sync (or Play Now, Sync Later)**: automatically validates your Steam proxy, launches Helldivers 2 via Steam, polls for the sealed HD2 → Forge capture, cleanly closes HD2, and imports your real Warbonds, unlocks, and XP locally (or choose **Play Now, Sync Later** to start immediately on HellForge `0.5`'s built-in `live-like` starter profile and sync your Warbonds later from Home or Settings). *(Never share account captures, seal keys, profiles, or import receipts.)*
4. **Step 4 · Pack Download & Ready**: previews exact download size (skipping redundant modals when files are already cached) and downloads/verifies the `build25480438-r28` gameplay preset (`19` archives, ~`8.47 MB`, Squad Match Code `r28-2a95`) and your selected Star Wars pack (`Clonedivers 2026.12.20-r52` or `EmpireDivers 2026.12.20-r70`) with resumable `.partial` byte progress (`1 MiB` pooled streaming I/O), automatic completed-backup disk reclamation, and multi-volume space checks.

An existing HellForge `0.4.0-beta` or `0.3.0-beta` installation offers **Upgrade HellForge**, snapshotting
profile/settings and preserving your enabled mod list (`importDone: true`) across the supported `--unpack` upgrade with automatic
rollback on known failures.

## Linux

Install the complete `.deb` (`Clonedivers-linux-x64.deb`) or extract the entire portable
archive (`Clonedivers-linux-x64.tar.gz`, keeping its `forge/` folder adjacent). Close any
running launcher before upgrading.

Press **Set up / update Forge** in `2.5.4`. Clonedivers offers installation of missing
Ubuntu/Debian networking tools (`pasta` from `passt` and `python3`, required on Ubuntu
24.04+ / Debian 13+ or equivalent for the network namespace and Valve relay whitelist),
downloads and verifies the official native Linux HellForge installer, and connects to your
selected dedicated Proton prefix once game/ownership setup finishes. Existing custom
installations can be chosen with **Locate** and are never silently replaced.

## First Forge Setup

**Set up selected mode** installs the pinned **`build25480438-r28`** catalog (`8` required
gameplay/author archives + `11` optional SDK-16/20 defaults enabled once on fresh setup, zero
`hf-mod.com` URLs; ~`8.47 MB`, `22` load-order entries, Squad Match Code `r28-2a95`) alongside HellForge's `3` bundled baseline mods and your chosen Star Wars
pack (`23` active mods in Clones/Empire, `22` in Regular). Both **Clones (`2026.12.20-r52`)**
and **Empire (`2026.12.20-r70`)** provide all **5 texture tiers**, **3 Enemy Skins** (`All CIS
Droids`, `Mixed Bots + CIS Droids` default, `Native Automatons`), and **3-way Covenant + Squids**
(`Mixed Covenant + Squids` default, `All Covenant`, `Native Squids`), plus **Delta Squad** (ON by default) in
Clones, **Galactic War** campaign selection (`HellForge War` default, `All Planets Open`, `Live Mirror`, `Custom`), and host-driven
**Theater Scale (`L12 ULTRAKILL · Stormtrooper` in Empire / `L12 ULTRAKILL · Clone Wars` in Clones default, adding a genuine `Difficulty 12` slot after `Hell Forge` `11` while keeping `D1–11` intact with `Total War` Chaos & `Constant` Heavy SEAF on by default, vs `Standard (D1–11)`)** under Customize -> Advanced. Regular installs
only the gameplay preset without Star Wars appearance packs.

Setup applies load order, loader/menu options, Guard Dogs AI/safety `ON` with `Sentry Safety`, `SEAF Safety`, `Targeting Laser`, and `Targeting Marker`
`OFF`, and `clonedivers-host-options.json` defaults. It automatically disables conflicting
alternatives and retired mods (`Smarter SEAF 1.0.4`, `chef.smarter-seaf`, standalone `Mod Options Menu`, and
`local.clonedivers-mine-boundary`, which engine `0.1.58` provides natively), and sets automatic
host mod sharing `OFF` so every squad member runs their own verified setup.

### Upgrading to 2.5.4

Run **Set up selected mode** once after updating. From `2.5.3`, setup replaces eight archives, keeps your optional opt-outs and updates the selected pack to Clones `2026.12.20-r52` or Empire `2026.12.20-r70`. All five texture tiers include the updated Empire visuals, Lambda Shuttle wing animations, and audio mix. Other tiers and the other faction can be updated when you select them.

Before joining a squad, compare the Squad Match Code. The default `build25480438-r28` preset shows **`r28-2a95`**. Everyone needs the same enabled gameplay mods and versions. Restart the game after changing Doubled Stratagems.

- **D11 and D12 `5 + 4` loadouts and `F6` melee slot.** Pick up to nine unique stratagems in Drop Prep (`5` on row 1, `4` on row 2 above the centered booster slot) with a vertical `Ctrl` HUD in mission. Click the melee badge below `Ready Up` or press **`F6`** (`I`/`K` to browse, `F6` to equip) so `SPACE` never conflicts with Readying Up.
- **Empire `r70` Armory, Lambda Shuttle wings and AT-ST walker.** Rebuilds the Imperial Stormtrooper roster, adds Biker Scout, KX-Series Security Droid + K-2SO, 501st Phase II & Purge Clone helmets, Jumptrooper, Royal Guard, forward-only Star Destroyers, and the `EMPIREDIVERS` title screen; unfolds Lambda Shuttle wings downward in flight and folds them upward on landing; converges AT-ST weapon aim with the reticle, grounds planted feet, tips wrecks cleanly, labels all variants **AT-ST**, and restores classic AT-ST walker SFX.
- **Sustained frontline density, audio and startup stability.** Keeps D11/D12 enemy and allied reinforcement waves active on sparse patrol maps, fixes diagonal sortie beacon lines, reduces Covenant vocal chatter by 70%, adds Imperial helmet-radio comms filtering, and fixes cold-boot `bink2w64.dll` crashes on short intro videos. The [release notes](releases/v2.5.4.md) list all eight updated mod versions.

### Upgrading from 2.4.0, 2.5.0, 2.5.1, 2.5.2, or 2.5.3

Follow the [2.5.4 setup steps](#upgrading-to-254). Setup also retires standalone Smarter SEAF, offers Doubled Stratagems once if you haven't been offered it before, and keeps prior opt-outs. Unmanaged local files are parked when you switch to Regular.

#### Earlier release changes

- **Diegetic Drops, Monotonic `D10 < D11 < D12` Scaling & `13` Updated Native Companions (`build25480438-r26`)**: Routes off-faction Bot and Squid spawns through diegetic CIS dropships and Covenant warp ships when sky clearance permits, holds waves across difficulty outages, and verifies mounted passenger hooks in `Chaos Invasions 0.5.99`; updates `Heavy SEAF Presence 1.2.0-clonedivers.41`, `Doubled Stratagems 0.1.5`, `Faster Corpse Cleanup 1.0.6-clonedivers.20`, `Empire TIE Switch 0.4.9`, `Clean Exit 0.3.3`, `Empire AT-ST Writer 0.2.12`, `LEGO Compact Leaf Writer 0.2.13`, `Empire LEGO Yoda 0.3.3`, `Camera Pullback 0.1.12`, `AT-TE Cockpit HUD 0.1.12`, `Dedicated Melee Slot 1.5.2-clonedivers.17`, and `Star Wars Localization 0.2.22`.
- **Empire `r68` & Clones `r50` Texture, Material & Voice Routing Repairs**: Repairs Officer torso BC5 normal gutters, five TIE Fighter/Bomber BC7 normal XY maps, and Ultra-Potato `128x256` mip pyramids in Empire `r68` (`patch_1063`..`1066`), and fixes Acclamator bridge and Lucrehulk hangar/flash material slot bindings plus Clone/Commando Wwise voice routing in Clones `r50`.
- **Linux Zero-Click Steam Account Sync, Bridge Framing, Redaction & Multi-DPI Hardening (`2.5.2`)**: Brings automated Steam HD2 → Forge account sync to Linux alongside hardened Windows capture recovery, frame-boundary strict UTF-8 `ForgeBridge` transport framing, ANSI/UTF-16 outbound credential redaction and D3D12/DRED crash triage, reversible `Regular` mode local-mod parking, and multi-DPI layout refinements.
- **Automated Steam Account Sync, Instant Mode Switching & Launcher Polish (`2.5.1`)**: Automates Windows HD2 → Forge account capture end-to-end (`HellForge.Cli` proxy + `steam://rungameid/553850` + automatic HD2 close & Warbond import without opening `HellForge.Launcher.exe`), warm-switches cached Clones/Empire/Regular packs in under `2` seconds by retaining inactive packs disabled in HellForge, skips redundant `0 B` download confirmation modals, and keeps setup size estimates accurate.
- **Clones `r49` & Empire `r67` DX12 Shader, Ultra-Potato Armor & Bounds Repairs**: Updates compiled DX12 occlusion proxy shaders to build `25480438` (`0x0120`) across all 5 tiers (eliminating `#FF00FF` proxy volumes on Venators and CIS units), repairs `FS-23`/`SA-32` Ultra-Potato (`potato256`) chest culling/draw spans and Jumptrooper geometry in Empire `r67`, corrects walker/CIS bounds and LOD transitions in Clones `r49`, and trims `14` Empire voice onsets (`patch_1061`).
- **Gameplay & Localization Hardening (`build25480438-r25`)**: Reserves mixed-mission objective stratagem slots `12..15` in `Doubled Stratagems 0.1.4` (`BUILD_CAP = 12`, preventing `D11`/`D12` mixed-mission loadout overflow), verifies streamed `r66`/`r67` TIE textures in `Empire TIE Switch 0.4.6`, localizes `STRATAGEM INBOUND` air banners in `Chaos Invasions 0.5.93` while preserving host preload authority, eliminates remaining SEAF/Super Earth subtitle leaks in `Star Wars Localization 0.2.20`, supports `potato256` Stormtrooper Salute hashes with retry back-off in `Empire LEGO Yoda 0.3.2`, and hardens `Heavy SEAF Presence 1.2.0-clonedivers.39` Tank Hunter targeting across transient memory read failures.

- **EmpireDivers `2026.12.20-r66` Visuals & 3D Arsenal**: Upgrades `2,509` textures to BC7 across 5 resident/streamed tiers (lowering High Streamed resident GPU archives to `3.28 GiB` and Ultra-Potato to `1.68 GiB`), adds 5 rigged Imperial 3D blasters (`E-11 Patrol`, `DLT-19 Sentinel`, `E-11D Eclipse`, `SX-21 Breach`, `SE-14r Officer`), and adds the 3D `DS-1` Death Star station with spoken Imperial bridge voiceover.
- **Star Wars Voice Expansion, FRV Repulsor Audio & LEGO Megaphone (`Empire r66` & `Clones r48`)**: Adds `3,469` Empire Star Wars voice/exertion replacements and fills `409` Republic Commando + `776` Standard Clone lines (eliminating silent placeholders), restores one Republic *Acclamator* per formation across all 5 Clones tiers, and adds FRV repulsorlift hover loops plus the `P-19` LEGO megaphone gem-stud blaster.
- **Doubled Stratagems & Native Heavy SEAF Steering (`build25480438-r24`)**: Adds default-on `Doubled Stratagems` (`D11`/`D12` mission bonus stratagems + two-column open HUD with left-margin closed cooldown banners; disable in HellForge Mods to opt out), folds native SEAF safety/armor steering and Stealth, Riot Control, and Tank Hunter squads into `Heavy SEAF Presence` (retiring standalone `Smarter SEAF 1.0.4`), enables reciprocal living Stormtrooper salute cues in `Empire LEGO Yoda`, and expands `Star Wars Localization` English descriptions (`DC-15LE`, `M-102..104` FRVs, Empire station cues).
- **Steam EAC Update Isolation & Downgrade Note**: Live Steam updates (such as Easy Anti-Cheat build `27243501`) remain completely isolated from your separate HellForge `25480438` game copy. If you later downgrade your launcher back to `2.4.0`, newly installed/upgraded optional mods such as `Doubled Stratagems` and `Empire LEGO Yoda 0.3.x` remain enabled in HellForge — disable or remove `Doubled Stratagems` on HellForge's Mods page if joining a `2.4.0` (`r23-b02a`) squad.

## Steam Cleanup and Recovery

Updating Clonedivers to Forge does not modify your live Steam `Helldivers 2\data` folder. If you
previously enabled mods in a 1.x Steam-era Clonedivers installation, run `Clonedivers.exe --steam`
once and switch to **Regular (Vanilla)** (or verify integrity in Steam) before treating your Steam
install as clean. Hidden `--steam` and `--classic` flags remain recovery tools only.

Pending Forge upgrades, interrupted gameplay installs, and interrupted appearance exports each
provide dedicated **Verify & Repair** / recovery actions and automatically reclaim orphaned
temporary `exports/` directories on low-disk failures. For multiplayer verification steps, see
[the squad acceptance checklist](https://github.com/owendavidgoode/clonedivers/blob/main/docs/HELLFORGE-SQUAD-ACCEPTANCE.md).
