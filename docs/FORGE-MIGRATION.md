# Setting Up and Updating Clonedivers — Forge

**Clonedivers 2.3.5** (Windows) and **Clonedivers Forge 0.12.4** (Linux x86-64, with native
controller `0.5.0` `HellForge.Launcher.ClonediversBridge`) target official **HellForge
`0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. Choose **Regular**, **Clones**,
or **Empire** in Clonedivers; launch official online Helldivers 2 directly through Steam.
Account progression imports one-way (**HD2 → Forge**) only, or you can start immediately on
HellForge `0.5`'s built-in `live-like` starter profile (**Play Now, Sync Later**) and sync
your owned HD2 Warbonds whenever you want.

Current evidence and open limits: [project status](STATUS.md), [Windows notes](releases/v2.3.5.md), and [Linux notes](releases/linux-v0.12.4.md). Historical test passes do not qualify every current gameplay path.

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
2. **Step 2 · Forge & Game Copy**: downloads and verifies the official HellForge installer and copies build `25480438` from Steam or downloads it via the in-app **Steam Mobile QR** flow (with **Official setup (fallback)** available). Steam sign-in and Windows UAC prompts remain player actions.
3. **Step 3 · Guided Steam Account Sync (or Play Now, Sync Later)**: guides your one-way HD2 → Forge account capture so your real Warbonds, unlocks, and XP copy locally (or choose **Play Now, Sync Later** to start immediately on HellForge `0.5`'s built-in `live-like` starter profile and sync your Warbonds later from Home or Settings). Leave *Apply import* and *auto-apply* off — Clonedivers imports the sealed capture automatically as soon as Helldivers 2 and HellForge close. *(Never share account captures, seal keys, profiles, or import receipts.)*
4. **Step 4 · Pack Download & Ready**: downloads and verifies the `build25480438-r21` gameplay preset (`19` archives, ~`8.95 MB`, Squad Match Code `r21-baf2`) and your selected Star Wars pack (`Clonedivers 2026.12.06-r29` or `EmpireDivers 2026.12.06-r58`) with resumable `.partial` byte progress (`1 MiB` pooled streaming I/O), automatic completed-backup disk reclamation, and multi-volume space checks.

An existing HellForge `0.4.0-beta` or `0.3.0-beta` installation offers **Upgrade HellForge**, snapshotting
profile/settings and preserving your enabled mod list (`importDone: true`) across the supported `--unpack` upgrade with automatic
rollback on known failures.

## Linux

Install the complete `.deb` (`Clonedivers-linux-x64.deb`) or extract the entire portable
archive (`Clonedivers-linux-x64.tar.gz`, keeping its `forge/` folder adjacent). Close any
running launcher before upgrading.

Press **Set up / update Forge** in `0.12.4`. Clonedivers offers installation of missing
Ubuntu/Debian networking tools (`pasta` from `passt` and `python3`, required on Ubuntu
24.04+ / Debian 13+ or equivalent for the network namespace and Valve relay whitelist),
downloads and verifies the official native Linux HellForge installer, and connects to your
selected dedicated Proton prefix once game/ownership setup finishes. Existing custom
installations can be chosen with **Locate** and are never silently replaced.

## First Forge Setup

**Set up selected mode** installs the pinned **`build25480438-r21`** catalog (`9` required
gameplay/author archives + `10` optional SDK-16/20 defaults enabled once on fresh setup, zero
`hf-mod.com` URLs; ~`8.95 MB`, `22` load-order entries, Squad Match Code `r21-baf2`) alongside HellForge's `3` bundled baseline mods and your chosen Star Wars
pack (`23` active mods in Clones/Empire, `22` in Regular). Both **Clones (`2026.12.06-r29`)**
and **Empire (`2026.12.06-r58`)** provide all **5 texture tiers**, **3 Enemy Skins** (`All CIS
Droids`, `Mixed Bots + CIS Droids` default, `Native Automatons`), and **3-way Covenant + Squids**
(`Mixed Covenant + Squids` default, `All Covenant`, `Native Squids`), plus **Delta Squad** (ON by default) in
Clones, **Galactic War** campaign selection (`HellForge War` default, `All Planets Open`, `Live Mirror`, `Custom`), and host-driven
**Theater Scale (`L12 ULTRAKILL · Stormtrooper` in Empire / `L12 ULTRAKILL · Clone Wars` in Clones default, adding a genuine `Difficulty 12` slot after `Hell Forge` `11` while keeping `D1–11` intact with `Total War` Chaos & `Constant` Heavy SEAF on by default, vs `Standard (D1–11)`)** under Customize -> Advanced. Regular installs
only the gameplay preset without Star Wars appearance packs.

Setup applies load order, loader/menu options, Guard Dogs AI/safety `ON` with `Sentry Safety`, `SEAF Safety`, `Targeting Laser`, and `Targeting Marker`
`OFF`, and `clonedivers-host-options.json` defaults. It automatically disables conflicting
alternatives and retired mods (`chef.smarter-seaf`, standalone `Mod Options Menu`, and
`local.clonedivers-mine-boundary`, which engine `0.1.58` provides natively), and sets automatic
host mod sharing `OFF` so every squad member runs their own verified setup.

Current companions include Chaos `0.5.52`, Air Wing `0.4.3`, Heavy SEAF `1.2.0-clonedivers.15`, HUD `0.1.2`, camera `0.1.7`, VPM Compat `0.2.1-clonedivers.2`, and required cleanup `1.0.6-clonedivers.9`. Chaos `0.5.52` adds host 64-entry enemy-cache and joiner wound-pool crash guards, while Air Wing `0.4.3` synchronizes sortie/beacon state across threads and mission transitions. Multi-PC human co-op, native Linux/Proton gameplay, and open quit/ship-join engine issues remain open for live playtest feedback.

## Steam Cleanup and Recovery

Updating Clonedivers to Forge does not modify your live Steam `Helldivers 2\data` folder. If you
previously enabled mods in a 1.x Steam-era Clonedivers installation, run `Clonedivers.exe --steam`
once and switch to **Regular (Vanilla)** (or verify integrity in Steam) before treating your Steam
install as clean. Hidden `--steam` and `--classic` flags remain recovery tools only.

Pending Forge upgrades, interrupted gameplay installs, and interrupted appearance exports each
provide dedicated **Verify & Repair** / recovery actions and automatically reclaim orphaned
temporary `exports/` directories on low-disk failures. For multiplayer verification steps, see
[the squad acceptance checklist](https://github.com/owendavidgoode/clonedivers/blob/main/docs/HELLFORGE-SQUAD-ACCEPTANCE.md).
