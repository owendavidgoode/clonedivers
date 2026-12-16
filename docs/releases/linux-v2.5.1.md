# Clonedivers Forge Linux 2.5.1 — prerelease

Install the complete x86-64 Debian package (`Clonedivers-linux-x64.deb`) or extract the full portable archive (`Clonedivers-linux-x64.tar.gz`, keeping its `forge/` directory beside `clonedivers`). Replace both the launcher (`2.5.1`) and `HellForge.Launcher.ClonediversBridge` (`0.5.0`) together so both use gameplay catalog `build25480438-r25` (Squad Match Code **`r25-3420`**), Clones **`2026.12.20-r49`**, and Empire **`2026.12.20-r67`**.

## Highlights

- **Turnkey `2.5.0` / `2.4.0` → `2.5.1` Preset Upgrade & Warm Mode Switching**: Running **Set up selected mode** upgrades enabled `r24`/`r23` companions to `build25480438-r25` while preserving prior optional opt-outs (including `Doubled Stratagems` disabled under `2.5.0`), and retains inactive Star Wars packs disabled in HellForge via `HellForge.Launcher.ClonediversBridge` (`--keep-inactive-packs`) for fast warm mode switching.
- **Clones `r49` & Empire `r67` Shader, Ultra-Potato Armor & Bounds Repairs**: Ships build `25480438` (`0x0120`) DX12 occlusion proxy shader repairs across all 5 tiers, `FS-23`/`SA-32` Ultra-Potato (`potato256`) chest culling/draw-span and Jumptrooper geometry fixes, walker/CIS bounds and LOD fixes, and `14` Empire voice onset trims.
- **Shared `r25-3420` Gameplay & Localization Updates**: Includes `Doubled Stratagems 0.1.4` (`16`-slot mixed-mission objective headroom on `D11`/`D12`), `Empire TIE Switch 0.4.6` (streamed `r66`/`r67` TIE verification), `Chaos Invasions 0.5.93` (localized air banners with host preload authority), `Star Wars Localization 0.2.20`, `Empire LEGO Yoda 0.3.2` (`potato256` salute hashes), and `Heavy SEAF Presence 1.2.0-clonedivers.39`.

See [Clonedivers 2.5.1 release notes](v2.5.1.md), the [upgrade guide](../FORGE-MIGRATION.md#upgrading-from-240-or-250), and [project status](../STATUS.md) for shared gameplay changes, downgrade notes, and open limits. The legacy Steam edition remains separate. Native Linux and Proton gameplay still require live human verification.
