# Clonedivers Forge for Linux

The **2.7.0** Linux prerelease pairs with Windows `2.7.0` and native controller `HellForge.Launcher.ClonediversBridge` `2.7.0`. Check [published versions](STATUS.md) before downloading.

[Debian package](https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.7.0/Clonedivers-linux-x64.deb) · [Portable archive](https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.7.0/Clonedivers-linux-x64.tar.gz) · [Linux release notes](releases/linux-v2.7.0.md)

Install the complete x86-64 package or extract the whole archive, keeping `forge/` beside `clonedivers`. Close the launcher before upgrading. Choose **Set up Forge** for a new installation or **Locate Existing** to connect to a dedicated Proton prefix.

The launcher verifies the official HellForge `0.5.0-beta` installer. Complete system approval, Steam ownership and game-copy setup yourself. The official network namespace requires `pasta` from `passt`. A distribution such as Ubuntu 22.04 may be able to install the launcher while still missing this gameplay prerequisite.

Use game build `25480438`, engine `0.1.58` and SDK `20`. Run setup for your selected mode on every PC. Catalog `build25480438-r32` has 19 downloads (8 required and 11 optional defaults), 9,002,774 bytes and 22 load-order entries before Clones `2026.12.20-r54` or Empire `2026.12.20-r72`. Automatic host sharing stays off. The default Squad Match Code is **`r32-946c`**.

Account import is one-way. Use **Play Now, Sync Later** or import your own fresh capture. Linux checks the mod order and keeps the saved Galactic War selection. For an offline support ZIP, run `clonedivers --forge report`. Live diagnostics require explicit `--allow-maintenance` because connecting can change local state.

The native controller calls the installed native CLI/backend directly. It does
not overlay old Wine bridge scripts or fabricate namespace/account state. The
official session runner performs isolation, relay, sandbox and ownership checks
before running the game. No game, account or third-party mod archives are bundled.

See [migration and recovery](FORGE-MIGRATION.md) and the
[historical 0.4 integration evidence](FORGE-0.4-TURNKEY-2026-11-05.md).
Gameplay verification was limited to single-PC Windows Direct3D 12.
Multi-PC co-op and native Linux/Proton gameplay were not run.

Run `clonedivers --gui` for Regular/Clones/Empire and `clonedivers --help` for
read-only terminal diagnostics. Use Steam for official online HD2. Explicit
`--steam` opens [legacy recovery mode](LEGACY-LINUX.md). ARM64, Deck and
Flatpak/Snap Forge are not qualified.
