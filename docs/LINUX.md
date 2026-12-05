# Clonedivers Forge for Linux

This release checkpoint is **0.12.1** (`linux-v0.12.1`), paired with Windows
**2.3.2** (`v2.3.2`) and native controller **0.5.0**
(`HellForge.Launcher.ClonediversBridge`). [DEB download](https://github.com/owendavidgoode/clonedivers/releases/download/linux-v0.12.1/Clonedivers-linux-x64.deb) · [portable download](https://github.com/owendavidgoode/clonedivers/releases/download/linux-v0.12.1/Clonedivers-linux-x64.tar.gz).
See [release notes](releases/linux-v0.12.1.md) and [current qualification and open limits](maintenance/2026-12-04-release-qualification-current.md).
Native Linux gameplay remains the user's post-shipping feedback step; package checks do not qualify gameplay, audio or co-op.
Install the complete `.deb` or portable archive, including the adjacent `forge/`
native controller. Existing launchers show an update notice; install the package
or replace the complete portable folder. User configuration and accounts remain.

Press **Set up / update Forge** in `0.12.1`. The launcher downloads the pinned official
**HellForge 0.5.0-beta** native installer, verifies its SHA256, safely extracts it
and opens it. On Ubuntu/Debian it offers installation of the required networking
tools, including `pasta` from `passt`, through the normal system approval flow.
Ubuntu 22.04 repositories may lack `passt`: the launcher package can install,
but gameplay stays blocked until the official relay prerequisite is available.
Choose the dedicated Proton prefix in the official installer. Existing selected
roots take precedence; ambiguous installations require an explicit selection.

Finish the official game-copy/Steam ownership setup. The launcher reconnects and
continues the `19` verified `build25480438-r18` downloads (`9` required + `10` optional
defaults, `8,901,257` B, `22` load-order entries, Squad Match Code `r18-82d1`), preset
options/order, automatic host sharing OFF, and your selected five-tier appearance
(`Clonedivers 2026.12.04-r27` or `EmpireDivers 2026.12.04-r56`). The shared preset
includes Chaos `0.5.42`, Heavy SEAF `.10`, HUD `0.1.2`, camera `0.1.7`, and required
cleanup `.7-diagnostic`. Pack verification uses pooled `1 MiB` streaming. Account
import is one-way; use the existing **Play Now, Sync Later** option or import a
verified fresh capture through the official UI after capture cleanup completes.
Old captures cannot replace progression earned in a native Forge profile.

The native controller calls the installed native CLI/backend directly. It does
not overlay old Wine bridge scripts or fabricate namespace/account state. The
official session runner performs isolation, relay, sandbox and ownership checks
before running the game. No game, account or third-party mod archives are bundled.

See [migration and recovery](FORGE-MIGRATION.md) and the
[historical 0.4 integration evidence](FORGE-0.4-TURNKEY-2026-11-05.md). Native account capture,
Proton gameplay and Windows–Linux squad play require real-PC acceptance; source
and package checks do not qualify those paths.

Run `clonedivers --gui` for Regular/Clones/Empire and `clonedivers --help` for
read-only terminal diagnostics. Use Steam for official online HD2. Explicit
`--steam` opens [legacy recovery mode](LEGACY-LINUX.md). ARM64, Deck and
Flatpak/Snap Forge are not qualified.
