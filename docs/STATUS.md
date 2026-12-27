# Clonedivers Release and Project Status

## December 27, 2026 — Windows 2.9.0 and Linux 2.9.0 published (`build25480438-r34`, `r34-dc5a`)

Windows `2.9.0` ([v2.9.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.9.0), [notes](releases/v2.9.0.md)) and Linux Forge `2.9.0` prerelease ([linux-v2.9.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.9.0), [notes](releases/linux-v2.9.0.md)) are live from commit `cbae78f708de9e04122b7a4332e3787c3f8d3b67` on shared gameplay catalog `build25480438-r34` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `9,038,348` B, default Squad Match Code **`r34-dc5a`**, [forge-mods-2026-12-27-r34](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-27-r34)) with compacted **Clonedivers `2026.12.27-r56`** ([pack-2026.12.27-r56-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.27-r56-files), `364` delta shards + `371` `CDELTA1` patches, `22,384,607,060` B) and **EmpireDivers `2026.12.27-r75`** ([pack-2026.12.27-r75-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.27-r75-files), `415` delta shards + `460` `CDELTA1` patches, `29,545,533,676` B) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, source-readiness, and legacy Linux workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/52143688370), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/52143691045), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/52143693893)), all `19/19` `r34` gameplay URLs (`0` `hf-mod.com` URLs), all `1,610/1,610` `r56`/`r75` shards and `CDELTA1` binary deltas (`51,930,140,736` B), and all `7/7` public app assets (`278,571,260` B; `Clonedivers.exe` `76,999,150` B, SHA-256 `337650b180bc8b914575e260dcb30610aa29f1a349a58f0e22f5b73207a392a9`; `Clonedivers-windows-2.9.0.zip` `71,577,041` B, SHA-256 `89f0aed513844cf527d89ff4ccdfb8e7eceb2623fbcfe624f89de6601b8c84da`; `SHA256SUMS` Windows `180` B, SHA-256 `1f6baa64096d3f471b3e9a2b99ec152f2b2eb91dc48f51af09c540806afc8857`; `Clonedivers-linux-x64.deb` `61,863,202` B, SHA-256 `31facd5e138c1f77487cfbb8e8342bb384c7039185b7dd57295c4bdd136754e7`; `Clonedivers-linux-x64.tar.gz` `68,130,779` B, SHA-256 `261060926352caddd24089abdcc2d644dfdcf3f4d01b69dc8e608d9e7d85b4e2`; ECDSA-signed `clonedivers-forge-channel.json` `624` B, SHA-256 `46c3351a4cadb8f77f5613941980b0e7b50e8e2432e399ec22e7619285147ae4`; `SHA256SUMS` Linux `284` B, SHA-256 `6e6c02c71b8492156ce3fb1f3eeaac02cf4d5abe8ecdbc700951b693ae4a45b9`) passed full-stream anonymous HTTPS SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to ECDSA P-256 signed `2.9.0` with all non-app bytes unchanged.

- **Pack Compaction (`-3.92 GB` cold savings), 4-Stream Downloads & Hardlink Staging (`2.9.0`)**: Re-compacts Clones `2026.12.27-r56` (`full` cold download `12,580,649,316 -> 11,694,860,798` B, `-885,788,518` B; `r55 -> r56` `CDELTA1` upgrade `226,604` B) and Empire `2026.12.27-r75` (`full` cold download `21,928,776,980 -> 18,896,631,543` B, `-3,032,145,437` B; `r74 -> r75` `CDELTA1` upgrade `345,795` B) for **`-3,917,933,955` B (`-3.918 GB`)** combined cold-install savings, paired with 4-stream parallel HTTP downloads and SHA-256-verified same-volume NTFS/POSIX hardlink staging (`CreateHardLinkW` / `link(2)`).
- **Offline `cd29:` Squad Loadout Codes, Expanded Customize Controls & Co-op Join/Migration Hardening (`build25480438-r34`)**: Adds CRC-16-verified `cd29:...` Squad Loadout Codes (`SquadFingerprint.EncodeSquadLoadoutCode`), deploys D1 migration `0006_presence_theater_enemy.sql` and Worker `c74cee3e-b8bb-453d-aa74-cc6ab7009bf1` on `clonedivers-telemetry.goodecraft.com` extending **Match Host** across theater and enemy-roster skins, adds live 2-second Tactical Radio Volume (`25`–`150%`, plus `tacticalRadioComms` mute toggle), Walker Cockpit controls (`walkerHudOpacityPct` `15`–`100%`, `walkerStartFirstPerson`, `walkerToggleVk`), and Melee Sidearm selection in Customize, surfaces proactive frame-pacing step-down recommendations (`PerformanceTierAdvisor.EvaluateSessionPacing` + `SessionMemoryTracker.GetPressureSummary`), and updates `clean-exit 0.3.10` (`60,525` B, 4-state ship-join/render-wait worker wakes + dedicated shutdown wake separation + 1-tick migration guard + compact D1 drop tags), `titanfall-walker-hud 0.2.2` (live mounted & fresh-board `1P`/`3P`, opacity, toggle VK, and 4-slot immutable WAV boot chimes), `chaos-invasions 0.5.108` (joiner upstream-host `host_peer` migration & `HOST -> SOLO` reconciliation, `5.0 s` ship D12 poll settle, `1.5 s` `PREPARE_SHIP` release settle, and 4-slot immutable WAV radio volume scaling), and `heavy-seaf-presence 1.2.0-clonedivers.49` (`235,627` B, host-only ship warmup without `population()`, `PREPARE_SHIP` `VirtualQuery` pause, `25 s` shuttle reclamation, and unload package/seat release).
- **Verification**: Passed all four `.NET 8` Release test suites (`Clonedivers.Tests`, `Clonedivers.Linux.Tests` Steam & Forge, `Clonedivers.ForgeBridge.Tests`, and `test-forge-companion.ps1`), telemetry Worker tests, `158/158` QA harness tests, DPI UI renders (`100%`/`150%`/`200%`), multi-round `gpt-6.3-astra` `# SHIP` sign-off, isolated `desktop-gui` verification, and live Windows Direct3D 12 Difficulty 12 soak qualification (`v290-final-01`, `played through`) across **EmpireDivers `r75`** (`c0444813833f40b099b71d8163a9026a`, `540.43s` credited combat, `0` failures, `0` anomalies) and **Clonedivers `r56`** (`ac1a070a79ec4bd8a9a7a999bb9bcab2`, `540.17s` credited combat, `0` failures, `0` anomalies) with `1,427/1,427` QA baseline mod files and `135/135` base game files restored. Multi-PC human co-op, native Linux/Proton gameplay, and confirmation of Issue `#49` ship-join freeze remain open for live human verification.

## December 26, 2026 — Windows 2.8.0 and Linux 2.8.0 published (`build25480438-r33`, `r33-ab25`)

Windows `2.8.0` ([v2.8.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.8.0), [notes](releases/v2.8.0.md)) and Linux Forge `2.8.0` prerelease ([linux-v2.8.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.8.0), [notes](releases/linux-v2.8.0.md)) are live from commit `385bb248a25087eada529e720c85851ab4de78f8` on shared gameplay catalog `build25480438-r33` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `9,027,198` B, default Squad Match Code **`r33-ab25`**, [forge-mods-2026-12-26-r33](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-26-r33)) with **Clonedivers `2026.12.26-r55`** ([pack-2026.12.26-r55-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.26-r55-files), `6` `patch_35`/`patch_49` shards + `6` `CDELTA1` binary delta patches, `31,855,160` B) and **EmpireDivers `2026.12.26-r74`** ([pack-2026.12.26-r74-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.26-r74-files), `6` `patch_1074`/`patch_1053` shards + `11` `CDELTA1` binary delta patches, `42,668,897` B) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, source-readiness, and legacy Linux workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/52008460198), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/52008462500), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/52008464918)), all `19/19` `r33` gameplay URLs (`0` `hf-mod.com` URLs), all `29/29` new `r55`/`r74` shards and `CDELTA1` binary deltas (`74,524,057` B), and all `7/7` public app assets (`277,870,777` B; `Clonedivers.exe` `76,872,174` B, SHA-256 `f2381d63e705d14818e3af5c4aa8fec34eae6f783ebbdf030851f07d35cb9220`; `Clonedivers-windows-2.8.0.zip` `71,448,601` B, SHA-256 `632ee0d6a78cb6c5cf41e317a899b47a6f5b3ce751c0f121983b1211230d149f`; `SHA256SUMS` Windows `180` B, SHA-256 `c8b4b94790f20fa01a7dc5ac2277a443dd51084d23c51cdbb673d4d62d27a3e6`; `Clonedivers-linux-x64.deb` `61,655,260` B, SHA-256 `ba8ecb477122ef93b7a794e19d6cdda6a82d37fcb4c9da6b6d0562ccb79a2ba8`; `Clonedivers-linux-x64.tar.gz` `67,893,654` B, SHA-256 `acdbaf7ad0e9439e3d25ccd30b612eb39fe50c0a12ba0900e258dd281f0ca7bb`; ECDSA-signed `clonedivers-forge-channel.json` `624` B, SHA-256 `4a7cf27d94359e037ed059dbe802da10541e38c8bc6db07ce93804d778b87212`; `SHA256SUMS` Linux `284` B, SHA-256 `05bca630ef367566ad9bb980787965ab6072142a220cba6e08e1b593993f88de`) passed full-stream anonymous HTTPS SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to ECDSA P-256 signed `2.8.0` with all non-app bytes unchanged.

- **Skybox Capital-Ship Takedowns & Subtle Tactical Star Wars Radio (`2.8.0`, `build25480438-r33`)**: Upgrades `cis_fleet.lua` to `v0.5.0` across Clones `r55` (`patch_35`) and Empire `r74` (`patch_1074`) and `chaos-invasions` to `0.5.107` (`353,078` B, SHA-256 `d7146f8f496a7874c53f57dcd99d41e2d84443ed1c94a960667a816cd1bd6bbd`), triggering a zero-`EntityManager`-cost 3-stage `10.5s` orbital capital-ship destruction sequence (focused allied broadsides, magazine chain + 3D roll/pitch list + live enemy salvo-origin withdrawal, amidships core flash + `9.1s` delayed surface shockwave rumble) on major objective clears, extraction climax, and sustained frontline counter-offensives with `ChaosAirNoticePacket` `kind = 11` + `ChaosSharedState` cumulative co-op replication and host-migration mission-age preservation; and adds a non-intrusive client-side Tactical Star Wars Radio & upper-right holocomm toast (`tacticalRadioComms`, default `true`, live `<= 2.0s` opt-out without resetting active Chaos session overrides, silent in Regular mode, `>= 45s` global / `>= 120s` category cooldowns, `-23 dBFS` `SND_NOSTOP` transceiver chimes) plus a `-24 dBFS` walker boot chime (`>= 90s` cooldown) in `titanfall-walker-hud 0.2.1` (`53,681` B, SHA-256 `97be8559e936380af841b05f161a0536301a2e505b3bf545b297bbe970ab4e15`).
- **Faction-Distinct FRV Speeder Audio (`C04b`) & Post-Op Discord After-Action Report Cards**: Differentiates `9ba626afa44a3aa3.patch_49` (Clones `r55`) into a **Republic BARC Speeder** twin-coil magnetic hover thrum and `9ba626afa44a3aa3.patch_1053` (Empire `r74`) into an **Imperial 74-Z Aratech Speeder Bike** Endor repulsor-vane whine across all 16 WEMs (`12` `PROPULSION` + `2` `START` + `2` `STOP`); and deploys D1 migration `0005_after_action_reports.sql` and Worker `1924d0e3-9e57-4f06-82a5-3a5968481e2c` on `clonedivers-telemetry.goodecraft.com` alongside **Copy After-Action** in Settings & Diagnostics and privacy-scrubbed Star Wars After-Action Report Discord webhook embeds (`directorMode`, `missionsStarted`, `missionsCompleted`, session-verified `squadSize`, sanitized `flightRecorderTag`).
- **Verification**: Passed all four `.NET 8` Release test suites (`Clonedivers.Tests`, `Clonedivers.Linux.Tests` Steam & Forge, `Clonedivers.ForgeBridge.Tests`, and `10/10` `test-forge-companion.ps1`), `20/20` telemetry Worker tests, `749/749` Forge Lab checks, `156/156` QA harness tests, `653,308` `chaos-invasions` + `1,807` `titanfall-walker-hud` native C11 checks, `51/51` DPI UI renders, 4-round `gpt-6.3-astra` `# SHIP` sign-off, isolated `desktop-gui` verification, and live Windows Direct3D 12 Difficulty 12 soak qualification (`v280-final-01`, `played through`) across **EmpireDivers `r74`** (`807587b65ae145279077f55ecf29ea55`, `541.17s` credited combat across `2` missions, late/early FPS `1.111`, live `nebulon` & `cr90` orbital takedowns, `0` failures, `0` anomalies) and **Clonedivers `r55`** (`caafa647b31a46f99bf2cf942c048bdc`, `540.91s` credited combat, late/early FPS `1.118`, live `providence` orbital takedowns, `0` failures, `0` anomalies). Multi-PC human co-op, native Linux/Proton gameplay, and confirmation of Issue `#49` ship-join freeze remain open for live human verification.

## December 26, 2026 — Windows 2.7.0 and Linux 2.7.0 published (`build25480438-r32`, `r32-946c`)

Windows `2.7.0` ([v2.7.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.7.0), [notes](releases/v2.7.0.md)) and Linux Forge `2.7.0` prerelease ([linux-v2.7.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.7.0), [notes](releases/linux-v2.7.0.md)) are live from commit `5ffb683565d5a8d28fff1d971d3d3d7ef704ad3d` on shared gameplay catalog `build25480438-r32` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `9,003,032` B, default Squad Match Code **`r32-946c`**, [forge-mods-2026-12-25-r32](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-25-r32)) with **Clonedivers `2026.12.20-r54`** ([pack-2026.12.20-r54-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r54-files)) and **EmpireDivers `2026.12.25-r73`** ([pack-2026.12.25-r73-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.25-r73-files), `9` GCW skybox fleet shards + `9` `CDELTA1` binary delta patches) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, source-readiness, and legacy Linux workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/51895547481), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/51895549954), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/51895552248)), all `19/19` `r32` gameplay URLs (`0` `hf-mod.com` URLs), all `1,630/1,630` embedded appearance pack URLs across `37` release tags, and all `7/7` public app assets (`277,842,715` B; `Clonedivers.exe` `76,868,078` B, SHA-256 `d2f822226acad9d27acebd1ae87113b430296a3dc8805de008f0dedffdef3140`; `Clonedivers-windows-2.7.0.zip` `71,445,769` B, SHA-256 `c4104746e8b23013a4b5a9de479d0e1226bb58e99c36b2d34a6e092bb42ca8cf`; `SHA256SUMS` Windows `180` B, SHA-256 `a2d207d7a9f2f200f443a3b385f95ad1fa777a81dc81349e3619b9ac2722d1c1`; `Clonedivers-linux-x64.deb` `61,641,674` B, SHA-256 `5a5b7f255bda365416d325132b5a95d530cff547c52c9b918cb2ab01165ecbda`; `Clonedivers-linux-x64.tar.gz` `67,886,106` B, SHA-256 `9fb93a554345fdff882475368000a1bab47b2cf12a0739e09b276d779bea3fcf`; ECDSA-signed `clonedivers-forge-channel.json` `624` B, SHA-256 `c6395dbe5f4aea85a4a746e9ebb2a0c40e869734d553c68f336497039769421d`; `SHA256SUMS` Linux `284` B, SHA-256 `46377c9ab7011ea261107232a9ef926c29324d1ae11035f76e318d8349b24b08`) passed full-stream anonymous HTTPS SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to ECDSA P-256 signed `2.7.0` with all non-app bytes unchanged.

- **Squad Lobby (`SQUAD ONLINE`), Match Host, Discord Rich Presence & Dynamic Battle Director (`2.7.0`, `build25480438-r32`)**: Deploys D1 migration `0004_squad_presence.sql` and Worker `995cbb95-c96d-4216-8093-f71ac8ac124d` (`POST /presence`, `GET /squad/lobby`) on `clonedivers-telemetry.goodecraft.com`, powering the opt-in Home **SQUAD ONLINE** strip and one-click **Match Host** synchronization across mode, 11-bit optional mod mask, and Battle Director preset; enriches Discord Rich Presence with Battle Director mode, LEGO Arcade badge, Squad Match Code `r32-946c`, and `[online, 4]` party size; and adds live `<= 2.0s` host hot-reloading (`standard`, `campaign-arc`, `adaptive-frontline`, `behind-enemy-lines`, dormant on `HF_SESSION_JOINER`) in `chaos-invasions 0.5.106` (`340,782` B) and `heavy-seaf-presence 1.2.0-clonedivers.48` (`230,382` B).
- **Empire `2026.12.25-r73` GCW Skybox Fleet, AT-ST Visor, LEGO Arcade, `CDELTA1` Deltas & ECDSA P-256 Signing**: Adds 9 procedural Galactic Civil War skybox `UNIT`s across all 5 texture tiers in `9ba626afa44a3aa3.patch_1074` (`cis_fleet.lua` v0.4.0, 41 orbit / 45 surface pooled ships at zero `EntityManager` slot cost with live capital-ship orbital salvo origins) plus ~95%-smaller `CDELTA1` sub-archive binary delta patches from `r72`; enables `106`-node `2.28x` Imperial AT-ST walkers by default with a Kuat Drive Yards tactical visor and calibrated `F7` canopy view in `titanfall-walker-hud 0.2.0` (`67,854` B); wires opt-in on-demand download/verification of `clonedivers.lego-arcade-stud-blaster 0.2.0` (`26,970` B); adds a lock-free 16-slot co-op flight-recorder ring buffer (`#49`–`#53`) and post-`RENDER_CLOSE_RETURN` atomic clean exit bypass in `clean-exit 0.3.9` (`59,582` B); and enforces native `.NET 8` ECDSA P-256 self-update signature verification on Windows and Linux.
- **Verification**: Passed all four `.NET 8` Release test suites (`24,460+` Windows checks + Linux Steam/Forge + Bridge), `748/748` Forge Lab checks, `51/51` DPI UI renders, 5-round `gpt-6.3-astra` `# SHIP` sign-off, isolated `desktop-gui` verification, and live Windows Direct3D 12 Difficulty 12 soak qualification (`v270-final-05`, `played through`) across **EmpireDivers `r73`** (`d54b80b7cf2f46a3ba4433433b09d594`, `541.30s` credited combat across `3` missions, late/early FPS `1.237`, `0` failures, `0` anomalies) and **Clonedivers `r54`** (`18e9514c20e64896be73bbead6662f02`, `540.91s` credited combat, late/early FPS `0.933`, `0` failures, `0` anomalies). Multi-PC human co-op, native Linux/Proton gameplay, and confirmation of Issue `#49` ship-join freeze remain open for live human verification.

## December 25, 2026 — Windows 2.6.1 and Linux 2.6.1 published (`build25480438-r31`, `r31-85d9`)

Windows `2.6.1` ([v2.6.1](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.6.1), [notes](releases/v2.6.1.md)) and Linux Forge `2.6.1` prerelease ([linux-v2.6.1](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.6.1), [notes](releases/linux-v2.6.1.md)) are live from commit `abf28cae5700ac6cd37c9c795097cc75af6b7efd` on unchanged shared gameplay catalog `build25480438-r31` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `8,974,025` B, default Squad Match Code **`r31-85d9`**, [forge-mods-2026-12-24-r31](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-24-r31)) with **Clonedivers `2026.12.20-r54`** ([pack-2026.12.20-r54-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r54-files)) and **EmpireDivers `2026.12.20-r72`** ([pack-2026.12.20-r72-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r72-files)) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, source-readiness, and legacy Linux workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/51822212083), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/51822214828), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/51822217888)), all `7/7` public app assets (`277,650,533` B; `Clonedivers.exe` `76,831,214` B, SHA-256 `2e915dc658ef6f49214ac76ec2a5d8ed1bb6b886cc35f74b6efd577d2c396d97`; `Clonedivers-windows-2.6.1.zip` `71,408,624` B, SHA-256 `9b06aa8d1d4b21886b0a6fb037b499297925cdaa384eceddc12a31b26293c400`; `SHA256SUMS` Windows `180` B, SHA-256 `3874dc17600a92f1b1e0c94ef14a668e28aebeb742f583ec09bc20ef27a0e1ee`; `Clonedivers-linux-x64.deb` `61,583,900` B, SHA-256 `1e9dbaa918f660f8d859187f9668d323fb7cacedb2302a83497e262f8757b2e1`; `Clonedivers-linux-x64.tar.gz` `67,825,958` B, SHA-256 `787b2e7edea58a9e2d5b8281ff0b70cac4fbb3e2d0dd9c5c435a11a70f063067`; `clonedivers-forge-channel.json` `373` B, SHA-256 `5c2cb7dfeb4a49a3da62da0da182c5af8fe4950e3c6a75507d3251344b92cb5d`; `SHA256SUMS` Linux `284` B, SHA-256 `9f3790c3510baf233c2190088683654ab326ed093d708272bf77f785e31328fb`) passed full-stream anonymous HTTPS SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.6.1` with all non-app bytes unchanged.

- **Launcher setup, sync, update & launch telemetry (`2.6.1`)**: Adds `POST /launcher` and D1 migration `0003_launcher_events.sql` on `clonedivers-telemetry.goodecraft.com` (Worker version `3c6d731f-2dab-429f-98b3-e1339114736e`) with **Launcher & Setup Health** dashboard reporting, quiet `ok`/`recovered` ingestion, `failed`/`blocked` Discord alerts sharing the atomic 120/hour `DISCORD_BUDGET`, 90-day retention pruning, and Windows + Linux launcher hooks (`setup_install`, `setup_account`, `setup_pack`, `pack_apply`, `mode_switch`, `account_sync`, `verify_repair`, `self_update`, `forge_upgrade`, `launch`, `bridge_connect`, `cache_clean`, `ui_exception`) controlled by the `ShareSessionReports` setting with client and Worker path, host, IP, Steam ID, PEM, and credential masking. Passed all four `.NET 8` Release suites, `17/17` Worker tests, `944` Python Forge Lab / QA checks, `51/51` packaged-binary DPI renders (`static checks only` + off-screen UI render on Windows while desktop game lock remained undisturbed; Ubuntu `22.04`/`24.04`/`26.04` `xvfb` GUI startup in CI), live `/launcher` -> remote D1 sanitized readback, and independent `gpt-6.3-astra` `# SHIP` sign-off.

## December 25, 2026 — Windows 2.6.0 and Linux 2.6.0 published (`build25480438-r31`, `r31-85d9`)

Windows `2.6.0` ([v2.6.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.6.0), [notes](releases/v2.6.0.md)) and Linux Forge `2.6.0` prerelease ([linux-v2.6.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.6.0), [notes](releases/linux-v2.6.0.md)) are live from commit `5ffbea3ed5e0133ecf28c6445a36dc7407f73ba5` on shared gameplay catalog `build25480438-r31` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `8,974,025` B, default Squad Match Code **`r31-85d9`**, [forge-mods-2026-12-24-r31](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-24-r31)) with **Clonedivers `2026.12.20-r54`** ([pack-2026.12.20-r54-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r54-files), `41` delta shards, `1,353,776,228` B) and **EmpireDivers `2026.12.20-r72`** ([pack-2026.12.20-r72-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r72-files), `82` delta shards, `6,492,833,341` B) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, legacy Linux, and source-readiness workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/51731386276), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/51731389983), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/51731393596)), all `19/19` `r31` gameplay URLs (`0` `hf-mod.com` URLs, `2` direct author downloads), all `1,630/1,630` embedded appearance pack URLs across `36` release tags, all `136/136` `r31`/`r54`/`r72` backing assets (`13` `r31` mod archives totaling `2,026,162` B plus `123` `r54`/`r72` pack shards), and all `7/7` public app assets (`277,611,365` B; `Clonedivers.exe` `76,823,022` B, SHA-256 `a0933f233fbec4fb73b594dee24b2e4a3557f15f6179d93ddc919a28612b36ab`; `Clonedivers-windows-2.6.0.zip` `71,400,388` B, SHA-256 `434436ae9f44cba507856376c6d75dea003f334c04aeeecb8a49a9b62f4979c4`; `SHA256SUMS` Windows `180` B, SHA-256 `1ca319d313af5c7930ecb377b4d708e799466a90895cea42c81b62bb49d624ca`; `Clonedivers-linux-x64.deb` `61,569,870` B, SHA-256 `660e98add5c6b3b5dd81e59b90adcf01b2cdb704369f2d53bfae1ced9a4b7acb`; `Clonedivers-linux-x64.tar.gz` `67,817,248` B, SHA-256 `2b36f459c96043433831b1a61e4287b316c5df301366a7559f55a6bccd39a7f0`; `clonedivers-forge-channel.json` `373` B, SHA-256 `e80a79a47a24a7ca20d33d363ec026a4e7d3b43b5071f993f22a3115a2b1c475`; `SHA256SUMS` Linux `284` B, SHA-256 `1d6c5fb6c1ae9063f2242551b8e4c3f6a893dce05649acc84d9126fcc44db33d`) passed full-stream anonymous HTTPS SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.6.0` with all non-app bytes unchanged.

- **Crash & frame-rate stability, co-op readiness, and SEAF steering caps (`build25480438-r31`, `r31-85d9`)**: Expands Stingray cloth handle pools, guards SceneGraph, PoseOutput, and cloth handles with thread-cached `VirtualQuery` spans, and wakes renderer teardown waits in `clean-exit 0.3.8` (`49,271` B); blocks foreign ground reinforcements until the co-op roster reconciles and repeats joining-client readiness signals in `chaos-invasions 0.5.105` (`335,869` B, SHA-256 `9d23c43d1cb007da031910c113c40df6da2bf2af89c177ec539c372ab1aed2ae`); caps beacon reinforcements by squad role, releases seats on confirmed zero-ID shuttle failures, and aligns admission and distant-soldier retirement to the `64`-troop Smarter Allies ceiling in `Clonedivers-Heavy-SEAF 1.2.0-clonedivers.47` (`224,950` B, SHA-256 `9de3c64c462ea315efa52b6e0254f838c941bf6d3b465453b7d72f6462d8ce49`); pauses corpse cleanup across squad wipes and transitions in `faster-corpse-cleanup 1.0.6-clonedivers.22` (`108,003` B); softens AT-ST stomp amplitude and 3D wreck collapse in `empire-atst-writer 0.2.14` (`82,064` B); improves AT-TE zoomed aim and render-thread CPU watchdog tracking in `empire-camera-pullback 0.1.16` (`59,823` B); and updates Empire `r72` Armory, enemy, outpost, and ship prefix localization in `starwars-localization 0.2.26` (`507,395` B).
- **Turnkey setup, journaled recovery, digest-verified cleanup & report-sharing controls (`2.6.0`)**: Credits installer-written and recognized game-copy bytes toward the `70 GiB` Windows setup budget (`2 GiB` floor) with separate cache space checks, prepares missing fresh `profiles\default` folders after revalidating root and CLI status on Step 3, keeps unacknowledged `mod-add` imports unconfirmed so player opt-outs and foreign installs survive recovery, verifies SHA-256 digests and generated manifests before reclaiming old appearance exports, preserves Galactic War choices and required load-order checks on Linux (`--forge report` offline support ZIPs), and adds a Settings toggle for automatic session/crash report sharing with pre-clipping upload identifier masking.
- **Empire `2026.12.20-r72`, Clones `2026.12.20-r54` & verification**: Passed `24,047` `Clonedivers.Tests`, `566` `Clonedivers.ForgeBridge.Tests`, `5,734` `Clonedivers.Linux.Tests` (Steam + Forge), `747/747` Forge Lab checks (including `108,000` compiled `D10`–`D12` population episodes), `653,239` `chaos-invasions` native checks, `58,850` `heavy-seaf-presence` native checks, two-round independent cross-model reviews, isolated `desktop-gui` verification, and live Windows Direct3D 12 Difficulty 12 soak gates on the CI-built `Clonedivers.exe` across both **EmpireDivers `r72`** (`04370be4532c49e6866040603e966a54`, `540.56s` credited combat, late/early FPS `1.369`, `0` failures, `0` anomalies) and **Clonedivers `r54`** (`3e3d88830ed94c73ba10276b8c29a750`, `540.78s` credited combat across `2` missions, late/early FPS `1.006`, `0` failures, `0` anomalies). Multi-PC human co-op, native Linux/Proton gameplay, and confirmation of Issue `#49` ship-join freeze remain open for live human verification.

## December 20, 2026 — Windows 2.5.4 and Linux 2.5.4 published (`build25480438-r28`, `r28-7233`)

Windows `2.5.4` ([v2.5.4](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.5.4), [notes](releases/v2.5.4.md)) and Linux Forge `2.5.4` prerelease ([linux-v2.5.4](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.5.4), [notes](releases/linux-v2.5.4.md)) are live from commit `52ff7d028ebc5646cf18d77dc3489f08c3a801ce` on shared gameplay catalog `build25480438-r28` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `8,471,995` B, default Squad Match Code **`r28-7233`**, [forge-mods-2026-12-19-r28](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-19-r28)) with **Clonedivers `2026.12.20-r52`** ([pack-2026.12.20-r52-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r52-files), `3` delta shards, `154,741,687` B) and **EmpireDivers `2026.12.20-r70`** ([pack-2026.12.20-r70-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r70-files), `52` delta shards, `2,378,780,518` B) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, legacy Linux, and source-readiness workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/50578776822), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/50578776915), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/50578780879)), all `19/19` `r28` gameplay URLs (`0` `hf-mod.com` URLs), all `68/68` `r28`/`r52`/`r70` delta backing assets, and all `7/7` public app assets (`277,498,855` B; `Clonedivers.exe` `76,794,350` B, SHA-256 `b7f04007559855c8ede4a782894956edfa1a93f3a878528b953153b8a2fcf08c`; `Clonedivers-windows-2.5.4.zip` `71,377,651` B, SHA-256 `b36fdc4f35d5d66ef1829d44c3cabb25cf02ddbfebb2ab818e5532e983d5649f`; `SHA256SUMS` Windows `180` B, SHA-256 `50a58113f8c3b33a102247dd13c8268ff3de73babc38f8b16216cc5932dca81a`; `Clonedivers-linux-x64.deb` `61,549,252` B, SHA-256 `f97933cad88bdd566c00045c7c8cbf89e325255a10e8be48c2cb36347ea54f62`; `Clonedivers-linux-x64.tar.gz` `67,776,765` B, SHA-256 `fb0e178d24e64fdfef8fd523f24759e4fadc4efcce84d4d0df4d5ac8f8a11bb7`; `clonedivers-forge-channel.json` `373` B, SHA-256 `b0961e1b7fbfbe6af451589fe8d5177b073594a19a30eb49820f30415de75aae`; `SHA256SUMS` Linux `284` B, SHA-256 `0992f2f55019085c6269139e4f09d390812a9daf066aec12defcd95c86035774`) passed full-stream anonymous HTTPS SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.5.4` with all non-app bytes unchanged.

- **Empire `2026.12.20-r70` Armory, fleet, title & Lambda Shuttle wing overhaul**: Rebuilds deformed Stormtrooper kits into an original-trilogy Imperial roster with full dark ribbed neck seals, **Imperial Biker Scout**, **KX-Series Security Droid** + leveled **K-2SO** head, **501st Phase II** and **Purge** Clone helmets, **Jumptroopers**, draped **Royal Guard**, forward-only Star Destroyers with clean hull LODs, and the **`EMPIREDIVERS`** title screen (`patch_1075`) across contiguous slots `1000..1075`; pairs with `empire-camera-pullback 0.1.13` (`44,529` B) and `patch_1038` to unfold personnel Lambda Shuttle wings downward (`123°`) in flight and fold them upward (`0°`) on landing.
- **AT-ST aim convergence, `5 + 4` Drop Prep (`9` unique picks), `F6` melee picker & D12 density (`build25480438-r28`, `r28-7233`)**: Converges mounted AT-ST weapon bores onto the wall-clamped sight line, fits feet to uneven terrain, tips wrecks cleanly, and renames all walker titles to **`AT-ST`** across `empire-atst-writer 0.2.13` (`71,493` B) and `starwars-localization 0.2.24` (`68,463` B); expands D11/D12 Drop Prep to `5 + 4` (`9` unique stratagems) with a vertical `Ctrl` HUD in `doubled-stratagems 0.2.1` (`43,542` B) and anchors the **`F6`** Dedicated Melee Slot picker below `Ready Up` (`Entrenchment Tool` included) in `dedicated-melee-slot 1.5.2-clonedivers.18` (`102,661` B); raises D12 allied reinforcement wave capacity (`seafWaveCeiling = 78`) with out-of-sight straggler retirement and canyon landing fallback in `Clonedivers-Heavy-SEAF 1.2.0-clonedivers.43` (`214,110` B), enforces D11/D12 active walking-enemy density floors and straight vertical sortie beacon lines in `chaos-invasions 0.5.101` (`332,251` B), and guards short `.bik` movie allocations against cold-boot `bink2w64.dll` crashes in `clean-exit 0.3.5` (`26,522` B).
- **Empire `r70` and Clones `r52` audio & verification**: Restores classic AT-ST stride and chin-blaster SFX on isolated media IDs, ports missing Star Wars blaster/impact/UI cues to Empire, cuts Covenant vocal chatter by 70% (`-4 dB`), diversifies creature roar pools, and applies an Imperial helmet-radio filter to Stormtrooper comms. Passed all `.NET 8` Release test suites, `341,613` `doubled-stratagems` checks (`185` pins), `90,168` `empire-atst-writer` checks, `48,016` `heavy-seaf-presence` checks, `360/360` Wwise audibility and slot-contiguity checks (`0` issues), two-pass independent cross-model review (`0` remaining blockers), and live Windows Direct3D 12 + 48 kHz WASAPI D12 qualification across both Empire `r70` (`v254-qual-empire-20261219-215425`) and Clones `r52` (`v254-qual-clones-20261219-213915`) with `1,427/1,427` QA baseline files restored. Multi-PC human co-op and native Linux/Proton gameplay remain open for live human verification.
## December 19, 2026 — Windows 2.5.3 and Linux 2.5.3 published (`build25480438-r27`, `r27-a1bd`)

Windows `2.5.3` ([v2.5.3](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.5.3), [notes](releases/v2.5.3.md)) and Linux Forge `2.5.3` prerelease ([linux-v2.5.3](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.5.3), [notes](releases/linux-v2.5.3.md)) are live from commit `b341de93dbbe07829bb24ae891ec779fb00dc9fb` on shared gameplay catalog `build25480438-r27` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `8,407,619` B, default Squad Match Code **`r27-a1bd`**, [forge-mods-2026-12-18-r27](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-18-r27)) with **Clonedivers `2026.12.20-r51`** ([pack-2026.12.20-r51-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r51-files), `2` delta shards, `345,979,728` B) and **EmpireDivers `2026.12.20-r69`** ([pack-2026.12.20-r69-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r69-files), `1` delta shard, `45,459,312` B) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, legacy Linux, and source-readiness workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/50463346299), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/50463346298), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/50463350435)), all `19/19` `r27` gameplay URLs (`0` `hf-mod.com` URLs), all `16/16` `r27`/`r51`/`r69` delta backing assets, and all `7/7` public app assets (`277,484,237` B; `Clonedivers.exe` `76,790,254` B, SHA-256 `969e88f7ce939bfc161ed4bf2aaaa15e8de7b59659d6ba9159450f03ce3d9346`; `Clonedivers-windows-2.5.3.zip` `71,371,719` B, SHA-256 `1bd1cb60d0457d33bc9d443fd6de7e7fb0d255226c704aa764a4142ffdd9aee2`; `SHA256SUMS` Windows `180` B, SHA-256 `81f5c84e6540e86a7955070e11e10fb03df4d707d5a8cb7d8050b9ac529ee0b9`; `Clonedivers-linux-x64.deb` `61,553,958` B, SHA-256 `3d23ba58c128365000eeaf956b410c882ec6e0f487cc8fac3456a22ec95c9e1a`; `Clonedivers-linux-x64.tar.gz` `67,767,469` B, SHA-256 `96db159da73b0c50c323ab7948a4368969253c72a3eccd47496e23d3fc85127b`; `clonedivers-forge-channel.json` `373` B, SHA-256 `a3e2ed5a29dec6ef59905482f7023ad9c0cbfbb47b2388d96d9292418d84269f`; `SHA256SUMS` Linux `284` B, SHA-256 `a85790c9d437b75bce759f2e8d19889b3b8d16bdc97bcd346158f985e5dbeccf`) passed full-stream anonymous HTTPS SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.5.3` with all non-app bytes unchanged.

- **Mission-end stability, `2 x 4` Drop Prep picks, vertical `Ctrl` HUD & theater combat repairs (`build25480438-r27`, `r27-a1bd`)**: Resolves squad-wipe and extraction teardown deadlocks plus `38 GiB` commit retention across `clean-exit 0.3.4` (`23,521` B), `chaos-invasions 0.5.100` (`327,508` B), and `faster-corpse-cleanup 1.0.6-clonedivers.21` (`107,977` B); replaces automatic D11/D12 bonus slots with two selectable four-slot rows above `READY UP` and a single-column vertical in-mission `STRATAGEMS` HUD in `doubled-stratagems 0.2.0` (`38,961` B); connects Venator and Star Destroyer skybox salvos to live orbital ground explosions while suppressing synthetic warning beeps, reserving opening-minute spawns for the planet's primary faction, enabling resident solo D11/D12 flying swarmer cohorts, and reaping offscreen stalled units in `chaos-invasions 0.5.100`; and adds Republic blue / Empire green shuttle approach chin-gun fire, `28 m` player/equipment landing clearance, scripted shootdown removal, friendly-fire suppression (preserving Extraction Pelican-1 turret fire), and `12,000` HP FX-12 / `300` HP SH-32 shield durability in `Clonedivers-Heavy-SEAF 1.2.0-clonedivers.42` (`210,224` B).
- **Clonedivers `2026.12.20-r51`, EmpireDivers `2026.12.20-r69` & `starwars-localization 0.2.23` (`67,429` B)**: Completes male Clone voice coverage across all four player voice slots and Republic Troopers in Clones `r51`, routes Imperial player and squad combat dialogue to attested Imperial takes in Empire `r69`, adds `803` Republic and `799` Imperial timed subtitle overrides (`0` `Lady Liberty` / `SEAF` / `Super Earth` leaks), replaces `70%` (`222/317`) of verbal CIS droid chatter slots with quiet mechanical servo cues, replaces the repeating Charger squeal death cue across all eight aliases, and maps `HEAVY REPEATER` (`DC-15LE`) blaster fire onto the `MG-206` HMG and `E/MG-101` HMG Emplacement in both packs.
- **Verification & limits**: Passed `29,300` `.NET 8` Release assertions (`23,044` `Clonedivers.Tests`, `5,702` `Clonedivers.Linux.Tests`, `554` `Clonedivers.ForgeBridge.Tests`), `8.14M` `chaos-invasions` C11 checks + `588` population simulations, `134,255` `doubled-stratagems` checks + `171` binary pins, `42,846` `heavy-seaf-presence` checks, `209,186` `starwars-localization` checks, `360/360` Wwise selector checks across all six local `full`/`lighter` pack exports (`0` issues), two-pass independent cross-model `claude-opus-5-5` review (`0` remaining blockers), and live Windows Direct3D 12 + 48 kHz WASAPI D12 qualification across both Clones `r51` (`v253-qual-clones-20261219-015443`) and Empire `r69` (`v253-qual-empire-20261219-015443`) with `2 x 4` Drop Prep selection, vertical `Ctrl` HUD, live `mission.leave` ship return, clean game quit, and `1,427/1,427` QA baseline files restored. Multi-PC human co-op and native Linux/Proton gameplay remain open for live human verification.
## December 18, 2026 — Windows 2.5.2 and Linux 2.5.2 published (`build25480438-r26`, `r26-eba6`)

Windows `2.5.2` ([v2.5.2](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.5.2), [notes](releases/v2.5.2.md)) and Linux Forge `2.5.2` prerelease ([linux-v2.5.2](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.5.2), [notes](releases/linux-v2.5.2.md)) are live from commit `1c4fd17226502bed0efb184723365b7bba07e568` on shared gameplay catalog `build25480438-r26` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `8,328,489` B, default Squad Match Code **`r26-eba6`**, [forge-mods-2026-12-17-r26](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-17-r26)) with **Clonedivers `2026.12.20-r50`** ([pack-2026.12.20-r50-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r50-files), `41` delta shards, `52,448,224` B) and **EmpireDivers `2026.12.20-r68`** ([pack-2026.12.20-r68-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r68-files), `30` delta shards, `123,465,511` B) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, legacy Linux, and source-readiness workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/50360498778), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/50360498633), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/50360461772)), all `19/19` `r26` gameplay URLs (`0` `hf-mod.com` URLs), `1,443/1,443` embedded appearance pack URLs across `30` release tags, all `84/84` delta backing assets (`177,294,361` B: `13` `r26` mod archives totaling `1,380,626` B plus `71` `r68`/`r50` pack shards), and all `7/7` public app assets (`277,473,964` B; `Clonedivers.exe` `76,790,254` B, SHA-256 `1327eba0a525a563bef81718e3bb3f40a57e5722a330f670872c2102a2d6715e`, unsigned matching `2.5.1`; `Clonedivers-windows-2.5.2.zip` `71,368,592` B, SHA-256 `4b756104ef8af0f8d30d37fa339ba04c568ec02e1f9c7e0fdff3e25408f5f9f2`; `SHA256SUMS` Windows `180` B, SHA-256 `7bc36137a233c87c5eb7d9d97ab733b496acf504958f2d7a109f83c654cb564c`; `Clonedivers-linux-x64.deb` `61,538,734` B, SHA-256 `002a4a2a8b4ecf75ff5894ec5fa9f0f4e915642445b305e6aa6bf1f83892eaef`; `Clonedivers-linux-x64.tar.gz` `67,775,547` B, SHA-256 `fff4a2d03f6dbd234b70e43ffeab48a9aa90b9c7d027d22a997e27055fe069e1`; `clonedivers-forge-channel.json` `373` B, SHA-256 `906bbf96b950ba2056e4aa003aab28482da719c07ac7cccfbbc2baf7093ffc95`; `SHA256SUMS` Linux `284` B, SHA-256 `57c285360a3a47069efe849b7420f96c83ce4184a705ad76816a158ff761bffa`) passed anonymous HTTPS verification, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.5.2` with all non-app bytes unchanged.

- **Diegetic Drops, Monotonic `D10 < D11 < D12` Theater Scaling & All `13` Native Mods Updated (`build25480438-r26`, `r26-eba6`)**: Routes off-faction Bot and Squid spawns through diegetic CIS dropships and Covenant warp ships when sky clearance permits, holds launcher waves across difficulty outages, requires passenger hook confirmation for mounted species, and enforces monotonic `D10 < D11 < D12` scaling in `chaos-invasions 0.5.99` (`312,184` B, SHA-256 `4cfcbb1b98938d7f763cae74b742adb1ce424476731bb21ba4b370690e72eb5b`), alongside `Clonedivers-Heavy-SEAF 1.2.0-clonedivers.41` (`197,492` B), `doubled-stratagems 0.1.5` (`25,389` B), `faster-corpse-cleanup 1.0.6-clonedivers.20` (`106,652` B), `empire-tie-switch 0.4.9` (`62,033` B), `clean-exit 0.3.3` (`21,156` B), `lego-compact-leaf-writer 0.2.13` (`300,128` B), `empire-lego-yoda 0.3.3` (`116,673` B), `empire-atst-writer 0.2.12` (`64,478` B), `empire-camera-pullback 0.1.12` (`41,111` B), `titanfall-walker-hud 0.1.12` (`33,750` B), `dedicated-melee-slot 1.5.2-clonedivers.17` (`65,963` B), and `starwars-localization 0.2.22` (`33,617` B).
- **EmpireDivers `2026.12.20-r68`, Clonedivers `2026.12.20-r50` & Launcher `2.5.2` Hardening**: Repairs Officer torso BC5 normal gutters, five TIE Fighter/Bomber BC7 normal XY maps, and Ultra-Potato `128x256` mip pyramids in Empire `r68` (`patch_1063`..`1066`), fixes Acclamator bridge and Lucrehulk hangar/flash material slot bindings plus Clone/Commando Wwise voice routing in Clones `r50` (`patch_35` and audio delta shards), brings automated zero-click Steam HD2 → Forge account sync to Linux alongside hardened Windows capture recovery, adds strict UTF-8 frame-boundary `ForgeBridge` transport framing, ANSI/ISO-2022/UTF-16 outbound credential redaction (`11,008/11,008` fuzz cases, `0` leaks), D3D12/DXGI/DRED crash triage (`5,817` unit assertions + `114,900` GPU regex checks), reversible `Regular` mode local-mod parking (`366/366` files), and multi-DPI layout refinements (`72` PNGs across `100%`/`150%`/`200%`).
- **Verification & limits**: Passed `29,020` `.NET 8` Release assertions (`22,764` `Clonedivers.Tests`, `554` `ForgeBridge.Tests`, `5,702` `Linux.Tests`), `15,051,022` continuous-process native lifecycle stress assertions (`601` mission boundaries, `120/120` strict `D10 < D11 < D12` triples, `0` leaked bytes), `998` Python unit tests, `360/360` selector witness checks, Ubuntu `22.04`/`24.04`/`26.04` `.deb`/portable upgrades and `xvfb` GUI smoke in CI, independent `gpt-6.3-astra` (`high`) adversarial reviews across every wave (`0` blockers, `0` cuts), and two live Windows Direct3D 12 + 48 kHz WASAPI D12 qualification sessions (`5032f6bc276342cc9186092c2b3d8f5a` Empire `r68` and `93b0955bf65448ba97a3cb178abc45c9` Clones `r50`; `19/19` `r26-eba6` loaded mod hashes, natural game exit `0`, `0` WASAPI discontinuities, `1,427/1,427` baseline files restored). Multi-PC human co-op and native Linux/Proton gameplay remain open for live human verification.

## December 16, 2026 — Windows 2.5.1 and Linux 2.5.1 published (`build25480438-r25`, `r25-4e1d`)

Windows `2.5.1` ([v2.5.1](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.5.1), [notes](releases/v2.5.1.md)) and Linux Forge `2.5.1` prerelease ([linux-v2.5.1](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.5.1), [notes](releases/linux-v2.5.1.md)) are live from commit `d635d0efd5805701a37c039748cee2fe44b5ba7f` ([PR #55](https://github.com/owendavidgoode/clonedivers/pull/55)) on shared gameplay catalog `build25480438-r25` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `8,306,886` B, default Squad Match Code **`r25-4e1d`**, [forge-mods-2026-12-16-r25](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-16-r25)) with **Clonedivers `2026.12.20-r49`** ([pack-2026.12.20-r49-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r49-files), `10` delta shards) and **EmpireDivers `2026.12.20-r67`** ([pack-2026.12.20-r67-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r67-files), `17` delta shards; `23` unique blobs across both packs) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, legacy Linux, and source-readiness workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/49843051560), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/49843051823), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/49841144675)), all `19/19` `r25` gameplay URLs (`0` `hf-mod.com` URLs), `1,374/1,374` embedded appearance pack URLs across `28` release tags, all `33/33` delta backing assets (`6` `r25` mod archives: `doubled-stratagems-0.1.4.zip` `24,880` B, SHA-256 `dd4c512c9ff45527f3a15f1509b85147ebb8e3fb5b03c04f4c1607432b4d26a4`; `empire-tie-switch-0.4.6.zip` `48,734` B, SHA-256 `627b87203618364eb1c4df7464a06938ed55ce5c498bed354d28eeb8d3720f62`; `starwars-localization-0.2.20.zip` `32,497` B, SHA-256 `18ffd09180d333ea1f710b055de007fe3a4855e588ce635410d68983ace62bfd`; `chaos-invasions-0.5.93.zip` `305,905` B, SHA-256 `25edfc9bb5d88efdf18d64fa71bd30727fbea7011bcf744285d2555d9f89707a`; `Clonedivers-Heavy-SEAF-1.2.0-clonedivers.39.zip` `196,200` B, SHA-256 `f44ac9df56ac207f16138c12dbca163939ecd32507b245b48e9569e976bbfeb5`; `empire-lego-yoda-0.3.2.zip` `116,126` B, SHA-256 `137b210099170b3cfa19f7e4cbccca25868170aa7f0aa2fe004f76dc0b22a60d`, plus `27` `r67`/`r49` pack shards), and all `7/7` public app assets (`276,700,236` B; `Clonedivers.exe` `76,626,414` B, SHA-256 `0f9bf9df087504d878126c723f9b4fe3d7cde4ce1d006ca31f1248d2a6a17ccb`; `Clonedivers-windows-2.5.1.zip` `71,226,570` B, SHA-256 `abc0e880dfe72b219531025ef72a9ea66c2e5d8846931d96ab3bb351f3325293`; `SHA256SUMS` Windows `180` B, SHA-256 `8b3b4028cfe422b235140317e9c6fe9725e93350d8a79cfa24e95d15442ec351`; `Clonedivers-linux-x64.deb` `61,346,250` B, SHA-256 `fd144d5b14ed991f77623620d5ef9ea4069662374aa4951022d033ed248f196d`; `Clonedivers-linux-x64.tar.gz` `67,500,165` B, SHA-256 `85945a48d89ddce367e1722c2c3800fb95977390fba7512ad8880bfb859a6455`; `clonedivers-forge-channel.json` `373` B, SHA-256 `ea7d0fd0aac9bf0790121a290e4b15c95446e29884f7d7472ed4dee0cce43fed`; `SHA256SUMS` Linux `284` B, SHA-256 `999b6d73a27f45e82da99e0827e10958bce6627813bfd781ccd0d0f7b583db89`) passed full-stream anonymous HTTPS SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.5.1` with all non-app bytes unchanged.

- **Launcher `2.5.1` UX Overhaul & `< 2s` Warm Mode Switching**: Automates Windows HD2 → Forge account capture end-to-end (`HellForge.Cli` proxy + `steam://rungameid/553850` + automatic HD2 close and Warbond import without opening `HellForge.Launcher.exe` or clicking manual checkboxes, with open file locks across proxy elevation), retains inactive Star Wars packs installed-disabled in HellForge so warm Clones ↔ Empire ↔ Regular switches complete in `1,637 ms` (`< 2s`), skips redundant `0 B` download confirmation modals when cached, and enforces setup download consent until size estimates finish.
- **Clonedivers `2026.12.20-r49`, EmpireDivers `2026.12.20-r67` & Gameplay `build25480438-r25` (`r25-4e1d`)**: Replaces stale `0x011f` DX12 root occlusion proxy shaders with build `25480438` (`0x0120`) payloads across all 5 tiers (`patch_52` / `patch_1062`, eliminating `#FF00FF` proxy volumes on orbital/skybox Venators and CIS units), repairs `FS-23`/`SA-32` Ultra-Potato (`potato256`) chest culling/draw spans and Jumptrooper geometry in Empire `r67` (`patch_1058`..`1060`), corrects walker/CIS bounds and LOD transitions in Clones `r49` (`patch_34`, `patch_51`), trims `14` Empire voice onsets (`patch_1061`), reserves mixed-mission objective slots `12..15` in `doubled-stratagems 0.1.4` (`BUILD_CAP = 12`), qualifies streamed `r66`/`r67` TIE textures in `empire-tie-switch 0.4.6`, localizes `STRATAGEM INBOUND` air banners in `chaos-invasions 0.5.93` while preserving host preload authority, updates selected SEAF and Super Earth dialogue subtitles in `starwars-localization 0.2.20`, adds `potato256` salute hashes and `1 s` retry back-off in `empire-lego-yoda 0.3.2`, and hardens `heavy-seaf-presence 1.2.0-clonedivers.39` Tank Hunter targeting across transient memory read failures.
- **Verification & limits**: Passed all `.NET 8` `-warnaserror` Release builds, `Clonedivers.Tests` (including real stock `0.5.0-beta` 191-file `VerifyProxy`), `Clonedivers.ForgeBridge.Tests`, `Clonedivers.Linux.Tests` (`319/319`), real-CLI `qa-gameplay-installer.ps1`, `51` `100%`/`150%`/`200%` DPI renders, `743/743` (`707 + 36`) `forge-lab` unit tests, `517`-archive / `23,464`-unit 5-tier `visual_asset_audit` (`0` issues), `497,927` `chaos_test`, `33,740` `heavy_seaf_test`, `434` `steer_test`, `100` `squad_pool_test`, `12,416` `doubled_test` (`+ 34` `game.dll` pins), `64,242` `swloc_test`, `14,909` `tie_test` (`+ 7/7` stage scans), `yoda_test` across all 5 Empire/Clones `lighter` & `potato256` stages, independent `claude-mythos-5-2` (`high`) review (`APPROVE` on `a06494f`), and five live solo Windows Direct3D + PID-isolated 48 kHz WASAPI sessions (`E4-A`, `E4-B`, `E5-A`, `E5-B` + prior `E1`–`E3`; `0` crashes, `0` `#FF00FF` proxy pixels across all 7 `E5` screenshots, `1,427/1,427` QA baseline SHA-256 hashes restored). Multi-PC human co-op and native Linux/Proton gameplay remain open for live human verification.

## December 16, 2026 — Windows 2.5.0 and Linux 2.5.0 published (`build25480438-r24`, `r24-57bd`)

Windows `2.5.0` ([v2.5.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.5.0), [notes](releases/v2.5.0.md)) and Linux Forge `2.5.0` prerelease ([linux-v2.5.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.5.0), [notes](releases/linux-v2.5.0.md)) are live from commit `54173cd8513231bd164d1a55453c6cf4778ed543` ([PR #54](https://github.com/owendavidgoode/clonedivers/pull/54)) on shared gameplay catalog `build25480438-r24` (`19` downloads: `8` required + `11` optional defaults, `22` load-order entries, `8,290,195` B, default Squad Match Code **`r24-57bd`**, [forge-mods-2026-12-16](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-16)) with **Clonedivers `2026.12.20-r48`** ([pack-2026.12.20-r48-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r48-files), `12` new delta blobs) and **EmpireDivers `2026.12.20-r66`** ([pack-2026.12.20-r66-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.20-r66-files), `561` new BC7/3D/audio blobs / `34.436 GB`) on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. GitHub Actions packaging, legacy Linux, and source-readiness workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/49775986070), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/49776874397), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/49776870234)), all `19/19` `r24` gameplay URLs (`0` `hf-mod.com` URLs), `1,344/1,344` embedded appearance pack URLs across `26` release tags, all `4/4` new `r24` mod archives (`doubled-stratagems-0.1.3.zip` `23,137` B, SHA-256 `19dc9736513d45e054971f3c1964b90f8dbaa63668ceca7bef737653a935fd4a`; `empire-lego-yoda-0.3.1.zip` `115,008` B, SHA-256 `189a12e1f0e8ac31ec142d8dcaad71a0ec34b03dd50cdf1a4acb4ad96641f895`; `starwars-localization-0.2.19.zip` `30,808` B, SHA-256 `709fbcbdd8b92a6982c4c3e358d126667a5c99d04c6cc461df7256bc9c0b3f79`; `Clonedivers-Heavy-SEAF-1.2.0-clonedivers.38.zip` `195,629` B, SHA-256 `308ab9496f36eb3649c27e8c9802edf70a98e61e65aedfa1175d55579aca759c`), and all `7/7` public app assets (`276,667,199` B; `Clonedivers.exe` `76,618,222` B, SHA-256 `92e6807c6d5152f74e1db73a11478c4fddd9cde713897efc1a81890526a41922`; `Clonedivers-windows-2.5.0.zip` `71,216,889` B, SHA-256 `335511f6093d1f21b9fc6950fe9b56e70c5b3c5e596e2e5e4823e4067d1b4cd3`; `SHA256SUMS` Windows `180` B, SHA-256 `5f00bc849a2d1e5ab449a5cf4efa43c681c5f98fc4823540a98cb2e9bf60da81`; `Clonedivers-linux-x64.deb` `61,343,028` B, SHA-256 `c5e77a49b2755b308a339ee9e7d2caf928e351de6a867ca973ca4933705e2297`; `Clonedivers-linux-x64.tar.gz` `67,488,223` B, SHA-256 `a4454f3d9c76a6a7ebfdcf2ca776810c5ce06a650fe16d05f6e3f983cbcc6de8`; `clonedivers-forge-channel.json` `373` B, SHA-256 `4b10f6f5cffecb0183dd29f5d56bcdc964b1eca01bb7363fa10f765298861d27`; `SHA256SUMS` Linux `284` B, SHA-256 `1fec678423fdecb5bcc8bbbef25cb39c1a08aea78721fc614d95875f727be5ab`) passed anonymous SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.5.0` with all non-app bytes unchanged.

- **Gameplay `build25480438-r24` (`r24-57bd`) & Launcher `2.5.0`**: Promotes default-on `doubled-stratagems 0.1.3` (`X01`, deterministic 4 bonus mission stratagems on `D11`/`D12` with stock two-column open stratagem HUD and left-margin closed cooldown banners; dormant on `D1`–`D10`), folds native SEAF safety/heavy-armor steering and Stealth, Riot Control, and Tank Hunter squads into `heavy-seaf-presence 1.2.0-clonedivers.38` (retiring standalone `Smarter SEAF 1.0.4` automatically on upgrade), activates reciprocal living Stormtrooper salute playback in `empire-lego-yoda 0.3.1`, expands `starwars-localization 0.2.19` (`21` missing English descriptions filled, `DC-15LE Heavy Repeater`, `24` `"(Replaces X)"` suffixes stripped, Imperial station VO cues), and isolates HellForge's pinned `25480438` copy cleanly from live Steam Easy Anti-Cheat updates (`27243501`) with clear separate-copy diagnostics on Windows and Linux.
- **EmpireDivers `2026.12.20-r66` & Clonedivers `2026.12.20-r48`**: Upgrades `684` Empire surface maps and BC1->BC7 diffuse/Lambda shuttle pyramids across all 5 resident/streamed tiers (`patch_1000..1051`, cutting resident GPU memory across every streamed tier vs `r65`), adds 5 rigged `unit_safe` Imperial 3D blasters (`E-11 Patrol`, `DLT-19 Sentinel`, `E-11D Eclipse`, `SX-21 Breach`, `SE-14r Officer` in `patch_1052`), adds the `49,728`-triangle 3D `DS-1` Death Star orbital station (`patch_1054`, unit `ad933a8d2fe8134e` and 4 DX12 shaders of type `eac0b497876adedf`) and 5 Imperial bridge Wwise audio streams (`patch_1055`), integrates `4,654` Star Wars voice replacements (`3,469` Empire `patch_1057` lines + `409` Republic Commando & `776` Standard Clone `patch_48` lines closing all `688` silent placeholders at `-19.00 LUFS`, `0` codec mismatches), restores single deduplicated Republic *Acclamator* hulls per formation in Clones `r48` (`patch_35`, `W03b`), and ships FRV repulsorlift hover audio (`patch_1053` / `patch_49`, `C04b`) plus the `P-19` LEGO backwards-megaphone gem-stud blaster (`patch_1056` / `patch_50`, `C07b`). Production `2.5.0` keeps `lego-compact-leaf-writer` pinned on `0.2.12` after live A/B evaluation of experimental arm-crouch breakup.
- **Verification & limits**: Passed `5,124/5,124` `Clonedivers.Tests`, `434/434` `Clonedivers.ForgeBridge.Tests`, `317/317` `Clonedivers.Linux.Tests`, `707/707` `forge-lab` checks, `33,724/33,724` `heavy_seaf_test`, `4,721/4,721` `doubled_test`, `16,382/16,382` `starwars_localization_test`, `1,009/1,009` `yoda_test`, `15/15` `empire-forge`, both `cis-fleet` Lua suites, four independent `claude-mythos-5-2` (`high`) adversarial reviews plus final `gpt-6.3-astra` (`high`) pre-deploy sign-off (`PASS`), and nine solo Windows Direct3D + PID-isolated 48 kHz WASAPI sessions across `r24`, Clones `r48`, and Empire `r66` (`0` crashes, `0` dumps, `100%` code-`0` exits, `1,427/1,427` QA baseline SHA-256 hashes restored). Multi-PC human co-op and native Linux/Proton gameplay remain open for live human verification.

## December 15, 2026 — Windows 2.4.0 and Linux 2.4.0 published (`build25480438-r23`, `r23-b02a`)

Windows `2.4.0` ([v2.4.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.4.0), [notes](releases/v2.4.0.md)) and Linux Forge `2.4.0` prerelease ([linux-v2.4.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.4.0), [notes](releases/linux-v2.4.0.md)) are live from commit `db0482aecc6818ccc2919ada5950552f14b50b16` on shared gameplay catalog `build25480438-r23` (`19` artifacts, `22` load-order entries, `9,154,500` B, default Squad Match Code **`r23-b02a`**, [forge-mods-2026-12-12](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-12)) with **Clonedivers `2026.12.13-r47`** and **EmpireDivers `2026.12.13-r65`** on **HellForge `0.5.0-beta` / engine `0.1.58` / SDK `20` / game `25480438`**. All four GitHub Actions workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/49670077140), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/49670089339), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/49670085001), [Nightly link health check](https://github.com/owendavidgoode/clonedivers/actions/runs/49670093758)), all `19/19` `r23` gameplay URLs, `1,325/1,325` embedded appearance pack URLs across `27` release tags, and `7/7` public app assets (`276,667,698` B; `Clonedivers.exe` `76,618,222` B, SHA-256 `56cafcde373f4941a18e350d641f0c5d67f565a78350e05e58ef733723ccb909`; `Clonedivers-windows-2.4.0.zip` `71,216,744` B, SHA-256 `6fc9e389ca6b8d29d9a18a88f11f2d6d4aebbc49d8ac662f3b8d3a1ea1c578f4`; `Clonedivers-linux-x64.deb` `61,341,944` B, SHA-256 `ce085c2bcdb30e6350823ec69de593546229f2fd7764d443e07333149f67d2c0`; `Clonedivers-linux-x64.tar.gz` `67,489,951` B, SHA-256 `dee10fab3e858b6b3af6417be80cdefd6cdbaf23eac2c91af554b58f0c3c826d`; `clonedivers-forge-channel.json` `373` B, SHA-256 `6aa2315cf82545fa937f06e2afb22fc47dafd75f69a5a1bc3ac3b7f3ec0154df`) passed anonymous SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.4.0` with all non-app bytes unchanged. All `13` updated project-maintained mod archives (`chaos-invasions 0.5.92`, `heavy-seaf-presence 1.2.0-clonedivers.35`, `faster-corpse-cleanup 1.0.6-clonedivers.18`, `empire-tie-switch 0.4.5`, `empire-atst-writer 0.2.11`, `empire-camera-pullback 0.1.11`, `titanfall-walker-hud 0.1.11`, `lego-compact-leaf-writer 0.2.12`, `empire-lego-yoda 0.2.8`, `dedicated-melee-slot 1.5.2-clonedivers.15`, `starwars-localization 0.2.17`, `vpm-compat 0.2.1-clonedivers.5`, `clean-exit 0.3.2`) and `cis-fleet 0.3.10` (`Clones r47`) passed deterministic duplicate offline builds, `704/704` `forge-lab` checks, `9,000/9,000` paired population simulations, `299/299` isolated-desktop `100%`/`150%`/`200%` DPI UI checks, `28/28` `2.3.5` upgrade/fault/rollback/reopen phases, independent `claude-opus-4-6` code reviews (`PASS`), and thirteen solo Windows Direct3D sessions (`38` missions, `0` crashes, `13/13` code-`0` exits, including `emp65lit02` retiring `386` despawned same-mission `owned_alias` units via `DestroyEntity` with `CHAOS_OWNED_ALIAS_BOUNDARY` `known = 0,0,0` across all four mission boundaries and `0` Squid capacity denials). Multi-PC human co-op and native Linux/Proton runtime remain open for live human verification.

## December 9, 2026 — Windows 2.3.5 and Linux 2.3.5 published (unified versioning, gameplay r21)

Windows `2.3.5` ([v2.3.5](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.3.5), [notes](releases/v2.3.5.md)) and Linux Forge `2.3.5` prerelease ([linux-v2.3.5](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v2.3.5), [notes](releases/linux-v2.3.5.md), unified with Windows versioning from `0.12.3`) are live from commit `1e409f4225e304957a9e45c23834244186b98af6` on shared gameplay `build25480438-r21` (`19` artifacts, `22` load-order entries, `8,953,819` B, Squad Match Code `r21-baf2`, [forge-mods-2026-12-08](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-08)). Appearance packs (`Clonedivers 2026.12.06-r29`, `EmpireDivers 2026.12.06-r58`) and the other `17` gameplay artifacts are unchanged from `r20`. All three GitHub Actions workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/48448467890), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/48448467759), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/48449174170)), both `r21` mod archives (`chaos-invasions-0.5.52.zip` `234,137` B, `empire-tie-switch-0.4.3.zip` `36,631` B) and all `7/7` public app assets (`276,455,251` B; `Clonedivers.exe` `76,573,166` B, SHA-256 `8b68db695e59ff82ba507e01552c98103b3a05e1c827386d39857c4673d65ddf`; `Clonedivers-windows-2.3.5.zip` `71,173,974` B, SHA-256 `d15d00db94409cea7c656b304e86b81f4a9a8b2a7f50f62ad3f339878f05a7b6`; `Clonedivers-linux-x64.deb` `61,278,198` B, SHA-256 `c7f7ec607e63bed09c4377bef74108f35138149284340d465f90d8d2da2a029b`; `Clonedivers-linux-x64.tar.gz` `67,429,076` B, SHA-256 `a9b0fd667f15e8ddfa28d58ad66b1a3898643bea244b59ecbf99380a1c7ad647`) passed anonymous SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.3.5` with all non-app bytes unchanged.

- **Crash-fix hotfix (`build25480438-r21`):**
  - **Chaos Invasions `0.5.52`:** Addresses both Dec 7 co-op D12 P0 crashes — adds a Build `25480438` 64-entry enemy archetype cache guard (`[game.dll+0x33264D0]`, with in-flight delayed-spawn tracking and headroom across theater, staggered-roster, transport, and gunship/AT-TE spawn paths) plus a per-mission co-op latch (`g_coop_seen_in_mission`) for the post-disconnect host crash (`game.dll+0x9017eb`), and adds a wound-decal GPU pool eviction guard (`game.dll+0x7A2A20`) for the joiner crash (`game.dll+0x7a2dca`, Issue `#52`).
  - **Star Wars Per-Attack Air Wing `0.4.3`:** Synchronizes sortie/beacon state with `SRWLOCK`, removes worker-thread engine reads from `hf_on_spawn`, defers `hf->set_status` to the game thread (`Tick`), and hardens `RefcountedPackageSystem` `eagle_base` residency and stale-beacon cleanup across multi-mission transitions.
- **Launcher & CI hardening:** Normalizes bundled `skyeshade.vanilla-plus` (`""` vs `"0.2.0"`) in `SquadFingerprint` so catalog and runtime Squad Match Codes (`r21-baf2`) match across Windows, Linux, and ForgeBridge; upgrades enabled `r20` (and earlier) defaults while preserving opt-outs; and adds `tools/verify_embedded_pack_urls.py` to `.github/workflows/nightly-link-check.yml` (verified locally across all `1,319/1,319` embedded `r29`/`r58` pack entries and `19` release tags with `0` failures). Note: `forge-mods-2026-12-08` must be published before pushing the PR so `forge-readiness.yml` (`qa-gameplay-installer.ps1`) does not 404 on the two gitignored mod ZIPs.
- **What remains open:**
  - Live multi-PC human co-op and native Linux/Proton playtesting to confirm both Dec 7 crashes (`game.dll+0x9017eb` host post-disconnect and `game.dll+0x7a2dca` Issue `#52` joiner) are resolved in real co-op sessions.
  - **Open P1 — `clean-exit 0.2.1` (Issues `#50` / `#51`):** Esc-menu Quit Game after becoming solo host post-co-op still faults at `helldivers2.exe+0x626296` ~553 ms after `Lobby closed` before `DestroyWindow`, bypassing `clean-exit`'s current quit gate.
  - **Open P1 — Ship-join / main-thread freeze (Issues `#49` / `#52` Crash 2):** Main-thread freeze at `helldivers2.exe+0x624d99` (~3 s after joining a friend's ship on Linux/Proton with healthy memory; same `x+0x62697f` stack also seen in Windows session `b800cd44`) exiting code `1`; not addressed in `r21`.
  - Live in-game throw of Empire `r58`'s crimson FX-12 shield dome (`patch_1049`) and multi-biome verification of green laser repairs (`patch_1048`).

## December 7, 2026 — Windows 2.3.4 and Linux 0.12.3 published

Windows `2.3.4` ([v2.3.4](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.3.4), [notes](releases/v2.3.4.md)) and Linux Forge `0.12.3` prerelease ([linux-v0.12.3](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.12.3), [notes](releases/linux-v0.12.3.md)) are live from commit `e530525506eb762d0126ea935a4d8ca7ee1af4e5`. Both modes move to shared gameplay `build25480438-r20` (`19` artifacts, `22` load-order entries, `8,942,163` B, Squad Match Code `r20-86de`, [forge-mods-2026-12-07](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-07)), Clonedivers `2026.12.06-r29` (`133` new blobs / `2,648,193,360` B, `550` entries reused from `r28`, [pack-2026.12.06-r29-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.06-r29-files)), and EmpireDivers `2026.12.06-r58` (`94` new blobs / `824,961,984` B, `695` catalog entries, [pack-2026.12.06-r58-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.06-r58-files)). All three GitHub Actions workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/47822873787), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/47822873830), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/47823235842)), all `4/4` new `r20` archives (`19/19` HTTP 200), `133/133` `r29` blobs, `94/94` `r58` blobs, and `7/7` public app assets (`276,464,607` B; `Clonedivers.exe` `76,577,262` B, SHA-256 `f04ffb7195fdc368eb2fdd95125a997992374907c535d0eeec2dcda61b9f1371`; `Clonedivers-windows-2.3.4.zip` `71,178,241` B, SHA-256 `5113e8cbd984def097ee7f160b004b5e4bd3e220c87b9577b887ef9517c31781`; `Clonedivers-linux-x64.deb` `61,277,878` B, SHA-256 `40ac28672a6d4a5f60b995173503ac628e02d505cf9ac0e16cfcdb6717828484`; `Clonedivers-linux-x64.tar.gz` `67,430,388` B, SHA-256 `a80fb7d40701a5d475e58509e9d5e07780a445c53efe404e83ffa2fa59bff4c0`) passed anonymous SHA-256 readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.3.4` with all non-app bytes unchanged.

- **Build & managed qualification:** All three .NET 8.0.428 Release builds (`Clonedivers`, `Clonedivers.ForgeBridge`, `Clonedivers.Linux`) passed with `TreatWarningsAsErrors=true`, zero warnings and zero errors. All three full unsandboxed test runners passed with zero failures: Windows `Clonedivers.Tests` (`3,573/3,573`), `Clonedivers.ForgeBridge.Tests` (`331/331`), and `Clonedivers.Linux.Tests` (`291/291`).
- **Native & asset verification:** Independent Gemini 4 Carbon reviews signed off `SAFE-TO-SHIP` across all seven deliverables: `chaos-invasions 0.5.51` (`22/22` offline test suites, `21/21` Build `25480438` pins byte-verified), `faster-corpse-cleanup 1.0.6-clonedivers.9` (`399/399` + `77/77`), `vpm-compat 0.2.1-clonedivers.2` (`64/64` + `9/9` + `127/127`), `clean-exit 0.2.1` (retained unchanged after Issue `#50/#51` audit), `empire-tie-switch 0.4.2` (`8,246/8,246` + 5-tier Empire/Clones scans), Clones `2026.12.06-r29` (`58` Wwise banks rebased to `25480438`, `133` new blobs / `0` preflight issues), and Empire `2026.12.06-r58` (`19` Wwise banks rebased to `25480438`, `16/16` `hd2-bank-rebase.py` tests, green laser shader repair `patch_1048`, crimson Imperial FX-12 shield dome `patch_1049`, `94` new blobs / `0` preflight issues; global E-Web recolor omitted because its projectile particle hash is shared with TIE Fighter and Star Destroyer green orbitals).
- **Single-PC Windows Direct3D live verification (`D:\HellForge`, `0` crashes, 100% SHA-restored):**
  - **Clonedivers `r29 + r20`** (D12 Terminid, sessions `c75fad082b214ccd8583e9b1c9a0b69a` & `b78ced433db24a478346683c4dc069b8`, `exitCode=0`): `13/13` real `StratagemBall` (`0x16F397CA5F51F271ULL`) sky-beam beacons spawned, stuck, and intercepted 1:1 (`0` failures); `14/14` real Bug Breaches opened and closed; `4/4` CIS dropships spawned (`cargo_patched=1`); `50/25/25` D12 balance (`known=21,30,60`, `10` Squid / `7` Bot / `7` Bug species live); Faster Corpse Cleanup `.9` removed `157/157` (`delay=0.00s`, `turbo=1`); `vpm-compat .2` disabled Match Your Colors (`start refused`); `empire-tie-switch 0.4.2` resident.
  - **EmpireDivers `r58 + r20`** (D12 Automaton, sessions `e715376de40440fb9dc6a10bc9be3ae4` & `b2a1b1b22f5c4950a1446b032d265b64`, `exitCode=0`): `8/8` `StratagemBall` sky-beam beacons spawned and stuck with `5.5s` visible linger (`6/6` matured intercepted once each); `50/25/25` D12 balance (`known=69,30,26`); both Squid Warp Ships and Bot CIS Dropships spawned (`5` total, `cargo_patched=1`); `11/11` real Bug Breaches opened and closed; Faster Corpse Cleanup `.9` removed `139/139` (`delay=0.00s`, `turbo=1`); `vpm-compat .2` disabled Match Your Colors; `empire-tie-switch 0.4.2` qualified `parts=135 pack=empire`; green laser bolts verified in green-tinted atmosphere without blue shift.
- **Open limits before wider qualification:** Multi-PC human co-op, native Linux/Proton gameplay, perceived-audio listening, and a live throw of Empire's crimson FX-12 shield dome (`patch_1049`, statically/texture/preflight/Carbon-verified and loaded cleanly in Empire `r58`, but not synthetically thrown by the harness) remain outside single-PC Windows Direct3D automation.

## December 6, 2026 — Windows 2.3.3 and Linux 0.12.2 published

Windows `2.3.3` ([v2.3.3](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.3.3), [notes](releases/v2.3.3.md)) and Linux Forge `0.12.2` prerelease ([linux-v0.12.2](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.12.2), [notes](releases/linux-v0.12.2.md)) are live from commit `f76e3422d7421dd8035fc9d5c94a660ff85b06d6`. Both modes move to shared gameplay `build25480438-r19` (`19` artifacts, `22` load-order entries, `8,930,069` B, Squad Match Code `r19-772e`, [forge-mods-2026-12-06](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-12-06)) and Clonedivers `2026.12.06-r28` (`165` new main blobs / `2,891,364,368` B across all 5 tiers, `518/683` `r27` entries reused, [pack-2026.12.06-r28-files](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.12.06-r28-files)). EmpireDivers stays on `2026.12.04-r56`. All three GitHub Actions workflows passed ([Forge launcher packages](https://github.com/owendavidgoode/clonedivers/actions/runs/47736565958), [Legacy Steam launcher checks](https://github.com/owendavidgoode/clonedivers/actions/runs/47736565874), [Forge source readiness](https://github.com/owendavidgoode/clonedivers/actions/runs/47736592433)), all 19/19 `r19` gameplay archives, 165/165 `r28` blobs, and 7/7 public app assets (`276,467,530` B; `Clonedivers.exe` `76,573,166` B, SHA-256 `c29a98eb991a91eee31904e57199203cd86b30424b1f082e4f7e013c27b6cca4`) passed anonymous readback, and the three public app feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`) now point to `2.3.3` with all non-app bytes unchanged.

- **Gameplay `r19`:** Chaos Invasions `0.5.50` (real native Red/Blue Chaos stratagem beacons with pass-through for player/reinforcement/SEAF beacons, D12 `LoadEntities` unlock sync fix, autonomous/SEAF kill-credit & Traitor guard, map-capacity guard, Monte Carlo-tuned D12 quotas, recurring dropships, shootable CIS HMP Gunships, extended fighter climb-out spline), Heavy SEAF `1.2.0-clonedivers.15` (3-cohort approach/takeoff/survivor LAAT split with ramp-unload passenger protection and uncredited kills), Star Wars Per-Attack Air Wing `0.4.1` (5-tier Clones `r28` `patch_40` pins), and Faster Corpse Cleanup `1.0.6-clonedivers.8` (always-on fail-closed pre-removal terminal health check).
- **Clones `r28`:** Opaque AT-TE hull (`patch_16`), Acclamator-free `cis_fleet.lua` `0.3.3` (`patch_35`), fighter close-range LOD `vmax 1.0 -> 100.0` (`patch_40`), 102-bank Wwise `HIRC uInMemoryMediaSize` repair (`0 / 223,370` mismatches across 5 tiers), and tight 200 ms DC-15A heavy cannon HMG audio (`patch_27`).
- **Verification & limits:** Offline qualification passed `14/14` Tier 1 gates (`0` warnings across Windows/Linux/Bridge Release builds, all 6 `.NET 8` test suites, native C11/C++17/LuaJIT/delivery suites, and 5-tier asset/HIRC/texture/geometry/180-combo checks) and `8/8` Tier 2 Monte Carlo bands (900 compiled `0.5.50` missions). Earlier live runs verified FX-12 audio, kill-credit protection, opaque AT-TE, bridge/FTL transitions, D12 unlock, D12 density, dropships, and CIS HMP Gunships. Live co-op testing is next for the final `0.5.50` beacon-hook fix, `Heavy 15` takeoff shootdowns, Preset-9 HMG combat audio, multi-player co-op, and Ethan's native Linux run. Flier trial `1103` stays excluded; Windows packages remain unsigned.

## December 5, 2026 — Windows2.3.2 and Linux0.12.1 published

Windows `2.3.2` / Linux Forge `0.12.1` now have canonical Chaos `0.5.42` and
`build25480438-r18` (`19` artifacts, `22` load-order entries, `8,901,257` B,
Squad Match Code `r18-82d1`). Managed checks passed `3295` Windows / `290` Linux /
`331` bridge checks. All11 package/legacy/readiness CI jobs passed; nineteen public
gameplay archives and six public app files matched their exact hashes. Windows2.3.2
is the stable latest release; Linux0.12.1 remains a prerelease. The three app feeds
select2.3.2 while preserving all non-app content. These checks do not establish
full-mission, sustained living-balance, current co-op or perceived-audio qualification.
See [current qualification and open limits](maintenance/2026-12-04-release-qualification-current.md)
and the [current Forge setup guide](FORGE-MIGRATION.md).

The dated release records below are preserved as historical evidence.

## December 3, 2026 (`v2.3.1` live: Windows HellForge upgrade routing hotfix)

[Windows 2.3.1](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.3.1) fixes the reported 0.4 → 0.5 upgrade loop: Home incorrectly entered fresh-install setup before upgrading, and the wizard discarded the existing root because the older engine/SDK differed from 0.5. Supported 0.3/0.4 installations now upgrade in place; interrupted-upgrade recovery takes priority. The underlying updater's runtime validation, rollback, and running-game guards remain intact. Affected players should update Clonedivers, return to Home, and select **Upgrade HellForge**; no Forge-folder deletion or reinstallation is needed.

[PR #48](https://github.com/owendavidgoode/clonedivers/pull/48) passed all 11 CI checks. The full local Windows suite passed, and controller regressions reproduce the old routing failure and pass with the fix. Production packages come from `53c96e834dbff560212034ea34a01702a44bca99`, [run 47262986466](https://github.com/owendavidgoode/clonedivers/actions/runs/47262986466), with platform package checks passing. Release files were SHA-256 and size verified before updating all three public feeds. Linux remains at `0.12.0`; r17 gameplay and r26/r55 appearance assets are unchanged.

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| Clonedivers.exe | 76573166 | `c389c85fa3abba4554a2df0ff8305d85ca4801c1082a3b7c19022ac86d5fc461` |
| Clonedivers-windows-2.3.1.zip | 71171815 | `bc7e3ca8a789f1e3a6ff2cf5180155991e4169dda85911d5b0599e3962e02d4e` |

## December 3, 2026 (`v2.3.0` / `linux-v0.12.0` live; HellForge `0.5.0-beta`, Clone Wars Difficulty 12 overhaul, `build25480438-r17`, Clonedivers `r26`, EmpireDivers `r55`)

Live feeds and `releases/latest` now serve [Windows v2.3.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.3.0), with [Linux Forge 0.12.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.12.0) available as complete packages. [PR #47](https://github.com/owendavidgoode/clonedivers/pull/47) passed all 16 reported checks, including real HellForge 0.5 clean install, rollback, restart recovery, no-op, and repair. Production artifacts come from `main` commit `c68c81b5e3ebe4609e06853fe1aea517f717562e`, [package run 47257410066](https://github.com/owendavidgoode/clonedivers/actions/runs/47257410066), with Ubuntu 22.04/24.04/26.04 package upgrades and GUI smoke checks passing. All 298 newly hosted mod/pack assets and all seven launcher-release files were verified against local SHA-256 and byte lengths before the feed flip.

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| Clonedivers.exe | 76573166 | `ffe0b5029760cf215cbf91717adbdbe363d8b079c1b20149d941fa2446e14d64` |
| Clonedivers-windows-2.3.0.zip | 71172451 | `1614179ed282f9c1f1638fb8869aa08f79f1848f1ec3979b2fe60158e9b2763d` |
| Clonedivers-linux-x64.deb | 61276110 | `385c89603883ca05ecdc99c7b6c6684f6e54624469cfe5c6c16c271acbf50027` |
| Clonedivers-linux-x64.tar.gz | 67422615 | `0db0967dbe2ba28179c56ad7af11d51a2c0e33a800ac4a854ae28c2f7fd310a6` |

**Windows `2.3.0`** ([v2.3.0](releases/v2.3.0.md)) and **Linux Forge `0.12.0`** ([linux-v0.12.0](releases/linux-v0.12.0.md)) target HellForge `0.5.0-beta` (engine `0.1.58`, SDK `20`, game `25480438`) with **`build25480438-r17`** (`19` archives, `8,840,002` B, Squad Match Code `r17-7bf2`, [`forge-mods-2026-11-28`](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-11-28)), **Clonedivers `2026.11.28-r26`** ([`pack-2026.11.28-r26-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.28-r26-files)) and **EmpireDivers `2026.11.28-r55`** ([`pack-2026.11.28-r55-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.28-r55-files)). Clonedivers `r26` includes the approved `clones-full-v8` additions (Acclamator and Lucrehulk skybox ships with turbolaser broadsides, `cis_fleet.lua` `0.3.1`, CIS HMP Gunship closure in Mixed Bots + CIS Droids, and the rebased FX-12 Shield Generator Relay bank) across all 5 texture tiers. Live play covered the Full tier; the other tiers are covered by the 180-combination pack validator. The LEGO stud blaster reskin and FRV hover audio are not in `r55` and remain open. Live evidence is summarized in the [v2.3 handoff](2026-12-03-v23-clonewars-g36-handoff.md).

## November 28, 2026: unreleased v2.3 recovery

The [live-feedback repair record](maintenance/2026-11-28-live-feedback.md) tracks
the staged D12 identity fix, recovered Venator arrival intro, corrected weapon
preview bounds, and disabled false greeting trigger. FRV hover audio, bridge
enemy ships, AT-ST muzzle/debris, the LEGO stud blaster, memory-failure diagnosis,
and actual full-mission automation remain open. These follow-up repairs are not
yet installed or accepted in live gameplay.

The HF 0.5 / SDK 20 development candidate now separates walking-AI pressure from
map props and guards the native 512-slot director roster against exhaustion.
See the [recovery and live-test record](maintenance/2026-11-28-spawn-pressure.md)
for package pins, Carbon harness evidence, and observed startup-intro playback.
The owned-Warbond account snapshot has since been refreshed and verified;
[direct official account sync](maintenance/2026-11-28-account-sync.md) is now
integrated into the Windows launcher. Public releases below remain unchanged.

## November 27, 2026 (`v2.2.2` / `linux-v0.11.2` live; `LEVEL 12: STORMTROOPER` on EmpireDivers, all launcher goodies enabled by default, and `build25480438-r15`)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.2.2`** ([v2.2.2](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.2.2), `Clonedivers.exe` `76,540,398` B, SHA-256 `77f6465438af22ca0d820b7cf132a0056bcb197527aeee23fde178a2ac9420ed`, `Clonedivers-windows-2.2.2.zip` `71,138,640` B, SHA-256 `c5e2a4189019a35b5c8c73192e098b5b77f06c4c8fe7ebac0d1660e77058b46b`) alongside **Linux Forge `0.11.2`** ([linux-v0.11.2](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.11.2), `.deb` `61,221,568` B, SHA-256 `46e9ae48ff71bcd12448cb20509b3db57335ad78f74b1c1538f89a96a6981415`, `.tar.gz` `67,364,946` B, SHA-256 `4d73df153fcc07268cbc533d4a3b850df6a57e32e06c490dee33d31c62d6f1ab`), backed by **EmpireDivers `2026.11.27-r54`**, **Clonedivers `2026.11.27-r25`**, and **`build25480438-r15`** (`18` archives, `8,568,853` B, `0` `hf-mod.com` URLs, Squad Match Code `r15-a05a`, [`forge-mods-2026-11-27`](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-11-27)):

- **`LEVEL 12: STORMTROOPER` on EmpireDivers (`chaos-invasions 0.5.1`, `build25480438-r15`):** `chaos-invasions 0.5.1` (`82,166` B, SHA-256 `5cc71e43a04cde1b5ab1a56a5532b15372a6872ded80a4e0f3d3ac8775931d18`, ContentHash `3d2fc0f17d881f2077f54b670d6d752c0fb2995b5666435b7163a9b44e3852b8`) auto-detects the active overhaul pack from `<mods>\hellforge-mods.json` (with `clonedivers-host-options.json` `"activeMode"` fallback) so Galactic War Difficulty 12 displays **`LEVEL 12: STORMTROOPER`** in EmpireDivers and **`LEVEL 12: CLONE WARS`** in Clonedivers/Regular (`8,099` C11 + `52` LuaJIT + `18` delivery checks), matched across `ForgeShellWindow`, `ForgeTacticalCopy`, and `DiscordReportFormatter`.
- **All Star Wars & Host Goodies Enabled by Default (`HostTheaterDefaultVersion = 3`):** Defaults `DeathTrooperVoice = true`, `HostChaosIntensity = "total-war"`, `HostHeavySeaf = "constant"`, `HostFasterCorpseCleanup = true`, `HostTheaterPreset = "clone-wars"`, `DeltaSquad = true`, `EnemySkin = "mixed-droids"`, `SquidSkin = "mixed-covenant"`, and all `9` optional companion/gameplay mods ON for fresh installs and migrates pre-`v2.2.2` configs once while preserving explicit `v2.2.2+` saves and keeping `"total-war"` / `"constant"` active on `D1–11` when `"clone-wars"` is armed.

## November 27, 2026 (`v2.2.1` / `linux-v0.11.1` superseded by `v2.2.2` / `linux-v0.11.2`; genuine Difficulty 12 slot enabled by default, AT-ST visibility & Parade Stormtrooper culling fixes `r54`/`r25`, `build25480438-r14`, and automatic low-space backup/export reclamation)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.2.1`** ([v2.2.1](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.2.1), `Clonedivers.exe` `76,536,302` B, SHA-256 `a5b317dee12b8f68765485ede82be5876bcb3258c35cb18eda40cf03f1a7a5a1`, `Clonedivers-windows-2.2.1.zip` `71,134,020` B, SHA-256 `6865822b3314d6e001efaddf7724d0859294ffea447a23bc982044d82825e020`) alongside **Linux Forge `0.11.1`** ([linux-v0.11.1](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.11.1), `.deb` `61,217,114` B, SHA-256 `f8b1bb0aeaaa72f2b1568104b7882c95e6ad880ea54399ae63030ba224b1ea20`, `.tar.gz` `67,361,360` B, SHA-256 `51aeab204305b7190d179173585b957fbf1f94f9b562cf393c5a52ab446cb7ac`), backed by **EmpireDivers `2026.11.27-r54`** (`SHA-256 73b729e3b2b73b2b4387ab11c618c74f0277c6f8af27488086a4e8a3965ee2f0`, [`pack-2026.11.27-r54-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.27-r54-files) `40` culling-fixed delta blobs / `283,075,280` B), **Clonedivers `2026.11.27-r25`** (`SHA-256 23bebcdc0f4ce150bdac54ddf00c9145f0f848c82ab00664d1d7e284d3d1ce28`, [`pack-2026.11.27-r25-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.27-r25-files) `2` culling-fixed delta blobs / `16,381,040` B), and **`build25480438-r14`** (`18` archives, `8,567,133` B, `0` `hf-mod.com` URLs, Squad Match Code `r14-4470`, [`forge-mods-2026-11-27`](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-11-27)):

- **Default Clone Wars + Genuine 12th Difficulty Slot (`12: LEVEL 12: CLONE WARS`, `chaos-invasions 0.5.0`):** Extends HellForge's moved `15`-row `0x330`-stride `g_difficultyTable` in place with a genuine 12th carousel slot (`row11 + 0x330`) while keeping `11: HELL FORGE` intact, registers and keeps unlock item `0xCD12C10E` (`copyOf` Super Helldive `0xA0AE653A`) synced in `registered-items.json` across `StratagemsInstalled` rewrites so profiles with Super Helldive (`10`) automatically unlock `12` and raise online cap `48726272 -> 12`, transactionally verifies and rolls back partial prerequisite writes before publishing all `14` `kDifficultyBounds` and `148` objective / `24` operation / `107` mission max-difficulty caps (`11 -> 12`), allocates dedicated `ExtraWidget` index `11` + `12`-entry band/distance tables, routes `Difficulty 12` Galactic War operations into collision-free Region 6 slots (`90..98`) on `<= 6`-region worlds and level-2 city/megafactory slots (`30 + 10r + 1`) on `7`–`8`-region worlds, defaults `HostTheaterPreset` to `"clone-wars"` (`HostTheaterDefaultVersion = 2` one-time migration preserving explicit `v2.2.1+` `"standard"` saves), gates `942.0 m` (`2.79 km²`) + `2,000–3,000` Clone Wars units + `24 s` SEAF drops (`heavy-seaf-presence 1.2.0-clonedivers.7`, preserving continuous SEAF waves on `D1..11` when `"level12-ultrakill"` is forced) + `0.15 s`/`0.0 s` turbo corpse cleanup (`faster-corpse-cleanup 1.0.6-clonedivers.3`) on live active difficulty `>= 12`, and removes `lod_selection_multiplier = "0.6"` from `UltrakillRuntimeProfile` (migrating legacy `v2.2.0` `0.6` configs once from SHA-256-verified `originals/` backups while preserving subsequent player edits) so close-up armor/helmet LODs stay full detail.
- **AT-ST Visibility & Parade Stormtrooper Frustum Culling Fixes (`EmpireDivers r54`, `Clonedivers r25`, `empire-atst-writer 0.2.5`):** Remaps out-of-bounds `LOD[0]` `cull_node 157 -> 83` and visible `MeshObject[4..7]` `mp+48` `cull_node 154..157 -> 80..83` (`< 106` S2c nodes) across all `4` AT-ST walkers (`EXO-45/49/51/55` in `patch_1038`) alongside `< 50 ms` Mega-City burst spawn admission, `524,288` scan ceiling, and sticky SSE `mxcsr & ~0x3Fu` masking in `empire-atst-writer 0.2.5`; repairs Stingray `@48` `LODGroup Footer` (`double_z` world-space AABB on elevated `cull_node`) and `@100` `MeshObject` bounds across `836` Empire `UNIT`s (including `bc20d0b4efff128c` `B-22 Model Citizen` / `Imperial Parade Stormtrooper`) and `74` Clones `UNIT`s across all `5` texture tiers (`10/10` `verify_candidate.py` `VERIFIER_EXIT=0`, `180/180` C# combinations).
- **Automatic Low-Space Backup & Export Reclamation (`ForgeDiskManager`, `PackArtifactEngine`, `HellForgeClient`):** Reclaims completed `"State": "applied"`/`"restored"` pack & `gameplay-*` backups and unneeded staging exports automatically during preflight and post-apply on `< 32 GiB` drives (`14.83 GiB -> 41.05 GiB` verified live on `D:\`) while strictly protecting active and retired `.json.retired-*` `"pending"`/`"outcome-unknown"`/`"recovery-needed"` recovery state (plus unattested `gameplay-*` folders) and failing closed on corrupt transaction JSON. See [v2.2.1](releases/v2.2.1.md) and [linux-v0.11.1](releases/linux-v0.11.1.md).

## November 26, 2026 (`v2.2.0` / `linux-v0.11.0` superseded by `v2.2.1` / `linux-v0.11.1`; EmpireDivers `r53` & Clonedivers `r24` `80/20` `mixed-droids`, `build25480438-r13` zero-syscall SDK-16 refactor, Level 12 ULTRAKILL `2.79 km²` / `3,095`-unit Clone Wars theater & `PackArtifactEngine`)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.2.0`** ([v2.2.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.2.0), `Clonedivers.exe` `76,536,302` B, SHA-256 `d23ca8ed881dc1876a1cf17b6808297917ffe9daa9da221107531ad4799ce7c2`, `Clonedivers-windows-2.2.0.zip` `71,133,515` B, SHA-256 `ea345412a77098f450658d7fca8ce80d80a3b9e1af23ad21e7453587dc7b50e9`) alongside **Linux Forge `0.11.0`** ([linux-v0.11.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.11.0), `.deb` `61,221,424` B, SHA-256 `406882766a353a6dcc5e7f8ad1cee9a236a8d05ea512650e17d2eb6674128c05`, `.tar.gz` `67,366,696` B, SHA-256 `47e8ac568d6e740c2721eb8b9d2c1818119fe58e1baa9ebc224debc0e6997a49`), backed by **EmpireDivers `2026.11.26-r53`** (`SHA-256 85e714f9ff130160d84cb1aeecf5afd768219e4f42297788906dd3a588a340b6`), **Clonedivers `2026.11.26-r24`** (`SHA-256 7ef5e5750e6e42d9fd6b4cb2910f2b7de9631ad2be60cdb0e2e6b7d314f8baca`, sharing `52` `cis-mixed-v25` delta blobs / `5,084,990,224` B on [`pack-2026.11.26-r24-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.26-r24-files)), and **`build25480438-r13`** (`18` archives, `8,542,113` B, `0` `hf-mod.com` URLs, Squad Match Code `r13-f5a7`, [`forge-mods-2026-11-26`](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-11-26)):

- **`80% CIS Droids / 20% Native Automatons` `mixed-droids` Overhaul (`EmpireDivers r53` & `Clonedivers r24`, `cis-mixed-v25`):** Updates `Mixed Bots + CIS Droids` across all `5` performance tiers (`full`, `lighter`, `reduced1024`, `reduced512`, `potato256`) from ~50/50 (`165` keys) to **`80% CIS Droids / 20% Native Automatons`** (`58/72 = 80.6%` CIS `UNIT`s, `57/71 = 80.3%` enemy classes, `602` resources across 4 tail shards): promotes all **B2 Super Battle Droid Devastators** + **CIS Heavy Shields**, **Dwarf Spider Droid Hulks** (`<= 64`-bone compacted), **IG-100 MagnaGuards**, **MTT Spawners**, and **Sheathipede/Hardcell Fabricators** alongside **B1 Battle Droids**, **Brown STAPs**, **War Striders**, **Brown AAT Tanks & Turrets**, and **HMP Dropships** while keeping **Chainsaw Berserkers**, **Automaton Gunships**, **Factory Striders**, and **Mortar/Bunker/Iron-Fleet heavies** as the `20%` Native Automatons; privatizes all `6` shared `MATERIAL`s (`0` cross-faction overlaps, `10/10` `verify_candidate.py` `VERIFIER_EXIT=0`, `180/180` C# combinations) while reusing 100% of `r52`/`r23` non-mixed blobs (`135`-part `empire-tie-switch 0.3.2` closure byte-exact unchanged).

- **Zero-Syscall SDK-16 Performance Refactor (`build25480438-r13`, `8` Rebuilt Runtime Mods):** Eliminates `810,000/sec` `ReadProcessMemory` syscalls and MXCSR stalls on non-walker draws via a pre-resolved 64-slot seqlock `MeshObject` filter + shared-lock `AtstSlotCache` (`empire-atst-writer 0.2.4`), replaces global 5-second render-remove probe storms with O(1) scoped per-handle retirement (`lego-compact-leaf-writer 0.2.3`), replaces 2,048-slot linear `EntityManager` scans with `6`-syscall bulk snapshots + cached `PAGE_READWRITE` writes (`chaos-invasions 0.4.0`, `faster-corpse-cleanup 1.0.6-clonedivers.2` `2,048`-wreck BSS snapshot, `heavy-seaf-presence 1.2.0-clonedivers.6` mission-paused background scanner), adds O(1) hash-indexed Life lookup (`empire-lego-yoda 0.2.2`), removes mission-time `CreateFileW` disk probes (`empire-tie-switch 0.3.2`), and disarms `SpawnReqDetour` syscalls when unset (`dedicated-melee-slot 1.5.2-clonedivers.3`).
- **Experimental Level 12 ULTRAKILL · Clone Wars Theater (`2,000–3,000` Units Across `2.79 km²`):** Mutates `HfDifficultySettings` row 11 on Solo/Host (`LEVEL 12: CLONE WARS` / `12` HUD hook, role-synced on host/joiner transitions), expands the `2x` mission playable radius from `389 m` (`0.48 km²`) to **`942.0 m` (`2.79 km²`, `5.86x` Super Helldive area)**, uncaps Havok `kPhysicsPools` at boot (`8,192` ragdolls, `262,144` ragdoll actors/motions, `524,288` bodies) and Wwise (`512` voices), activates a `0.0s` `16/frame` Emergency Turbo Corpse Reaper, enforces a fail-closed `< 1,024` `GwNav::Bot` / `1,180`-free-slot `EntityManager` governor + active Director reinforcement valve (preventing the `helldivers2.exe+0x801b03` `1,024`-bot pool exhaustion wall), and pairs `~800–1,040` real `EntityManager`/`GwNav` combat AI with `~2,050` outer Virtual Regiment troopers (`185–225` Republic & CIS/enemy battalions exchanging non-explosive `LAS12_SAI` / `LAS58_TALON` sky-arc laser salvos and promoting into real AI within `185 m`) alongside reversible per-install SHA-256-backed `settings.ini` + `user_settings.config` crowd profiles and symmetric Windows/Linux Lua SEAF scan suppression (`UltrakillRuntimeProfile`).
- **Launcher Deep-Module I/O Refactor (`PackArtifactEngine`, `PinnedPackCatalog`, `HellForgeCommands`):** Consolidates streaming I/O onto `1 MiB` `ArrayPool<byte>` buffers (zero LOH churn), merges copy + SHA-256 into single-pass `CopyAndHashAsync`, adds bounded-parallel `VerifyPackFilesAsync` + a 2-second racy-clean metadata hash cache, caches embedded Star Wars manifests immutably across option switches, and adds `BeginBatch()` CLI status leases + root validation caching.
- **Locked-Seed `PresentMon 2.5.1` Benchmarks, `3,095`-Unit Clone Wars & `r53` `80/20` Live Direct3D Proof (`D:\HellForge`, `7` Clean Final Runs, `0` Crashes/Dumps, `13/13` + `41/41` Files Byte-Exact Restored):** Counterbalanced `A1 -> B1 -> B2 -> A2` Difficulty-10 runs (`Planet 157`, `seed = 3460871878`, `region_tags = [1]`) improved **Avg FPS `+10.6%`** (`99.29` `[100.08, 98.50]` -> **`109.82` `[109.13, 110.50]`**), **Median FPS `+10.7%`** (`101.88` -> **`112.79`**), **`p99` Frame Time `-30.4%`** (`20.38 ms` `[20.75, 20.01]` -> **`14.18 ms` `[15.05, 13.31]`** / `+44.2%` `p99` FPS), **1% Low FPS `+10.8%`** (`41.27` -> **`45.71`**), and **CPU Busy `-9.6%`** (`9.78` -> **`8.84 ms`**); two fresh Level 12 Clone Wars runs (`UK1`, `UK2`, `seed = 1738225598`) sustained **`2,827–3,095` active theater units** (`3,094` & `3,095` peaks; `min_em_free = 1,015` & `1,005`) across `56,426–63,172` Stingray world units at **`59.17` Median FPS** (`[54.82, 63.51]`), **`57.34` Avg FPS** (`[53.06, 61.62]`), and **`27.96` 1% Low FPS** (`[27.45, 28.47]`); and live Difficulty-10 `EmpireDivers 2026.11.26-r53` (`80/20` `mixed-droids`, `seed = 1685575659`) verified CIS B2 Super Battle Droids, DSD1 Dwarf Spider Hulks, and HMP Dropships coexisting cleanly with Native Chainsaw Berserkers at **`108.99` Median FPS** (`105.12` Avg FPS, `clean-quit` `code=0`, `0` dumps). Multi-PC human co-op and native Linux Proton gameplay remain outside single-PC Windows Direct3D scope. See [v2.2.0](releases/v2.2.0.md) and [linux-v0.11.0](releases/linux-v0.11.0.md).

## November 26, 2026 (`v2.1.5` / `linux-v0.10.5` superseded locally by `v2.2.0` / `linux-v0.11.0`; `build25480438-r12` 5-tier `empire-tie-switch 0.3.1`, diagnostics/verifier polish & UIA smoke)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` currently serve **Windows `2.1.4`** ([v2.1.4](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.1.4)) and **Linux Forge `0.10.4`** ([linux-v0.10.4](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.10.4)) while **Windows `2.1.5`** ([v2.1.5](releases/v2.1.5.md)), **Linux Forge `0.10.5`** ([linux-v0.10.5](releases/linux-v0.10.5.md)), and **`build25480438-r12`** (`18` archives, `8,521,273` B, `0` `hf-mod.com` URLs, Squad Match Code `r12-2de0`) are staged and verified locally awaiting release approval:

- **5-Tier Empire TIE Fighter & TIE Bomber Per-Attack Switching (`clonedivers.empire-tie-switch 0.3.1`, `forge-mods-2026-11-26`):** Expands the `135`-part lockstep SHA-256 runtime closure gate (`TIE_TIER_COUNT = 5`) across all **`5` `EmpireDivers 2026.11.25-r52` texture profiles** (`full`, `lighter`, `reduced1024`, `reduced512`, `potato256`), resolving `0.3.0`'s safe fail-closed `off` on `1024px (Medium)` and `256px + Decimated Meshes (Ultra-Potato)` (`25,450` B, SHA-256 `dd800b743546a5e6804eb8eb7a3416594c38f204a8f161e3cbda3699e4cbb952`, ContentHash `a2102818ff5a6eae5da6e2089ad849557da312638c9e18480150dd72cde98952`; **`14,915` C11 checks** + **`5/5` `135`-part tier scans**). Existing `r11` installs automatically upgrade enabled `empire-tie-switch 0.3.0 -> 0.3.1` while preserving opted-out/removed optionals.
- **Launcher Diagnostics, Verifier & UIAutomation Hardening:** Replaces stale hardcoded `"14/14"` (`WindowsForgeHost`) and `"17/17"` (`PreviewForgeHost`) Gameplay Preset health strings with dynamic `18/18 (r12-2de0)`, replaces stale `"r8"` / `"r11"` preset strings in `ForgeVerifier`, `LinuxForgeHost`, and `LinuxForgePlayer` with `SquadFingerprint.ExtractCatalogPrefix()` (`"r12"`), and adds `ActionCardBorder` `ControlAutomationPeer` + `IInvokeProvider` support in `ForgeShellWindow` with full isolated end-to-end UIAutomation smoke coverage (`tools/uia-wizard-smoke.ps1` Pass A/B/C: `ALL UIA SINGLE-WIZARD SMOKE CHECKS PASSED.`).
- **Live Direct3D Multi-Tier `r12` Verification (`D:\HellForge`, `3` fresh `helldivers2.exe` runs on `Planet 157`, `0` crashes/dumps, byte-exact `hellforge-mods.json` restore `D5BA20C2F08B`):** Verified `qualified staged closure parts=135; waiting for Eagle package residency (v0.3.1)` (`0` `off:` lines), `Eagle package=2c26bc4c6592fa14` resident, and all `8/8` `assigned delivery=...` (`strafe`/`110mm` -> TIE Fighter `f62538008a0edc18`, `airstrike`/`500kg`/`smoke`/`cluster`/`gas`/`napalm` -> TIE Bomber `81787742b65c43f4`) live across **`potato256`** (`7.94 GiB` mission Dedicated VRAM, `-49.8%` vs `Full`, `0.24 GiB` Shared GPU, `exitCode=0`), **`reduced1024`** (`9.53 GiB` mission Dedicated VRAM, `-39.7%` vs `Full`, `0.25 GiB` Shared GPU, `3` live SEAF beacon callbacks, `exitCode=0`), and **`full`** (`PresentMon 2.5.1` **`92.12` median FPS**, `44.0` FPS 1% low, `15.82 GiB` mission Dedicated VRAM, live `WM_CLOSE` clean exit in `4.80 s`). Interactive unlocked-desktop `Ctrl+WASD` Eagle beacon throws (`SendInput` blocked behind Windows lock screen `fg_before=0x0` overnight), multi-PC human co-op, and native Linux Proton gameplay remain open outside locked single-PC Windows runs. See [v2.1.5](releases/v2.1.5.md) and [linux-v0.10.5](releases/linux-v0.10.5.md).

## November 25, 2026 (`v2.1.4` / `linux-v0.10.4` live; EmpireDivers `r52`, Clonedivers `r23`, `build25480438-r11` front-Armory overhaul, SEAF-free VO/text & clean Esc exit)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.1.4`** ([v2.1.4](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.1.4), `Clonedivers.exe` `76,511,726` B, SHA-256 `88070bd3c22e012114c934775e16adbfbf6c57368bbfc5135d95c97891575e1a`, `Clonedivers-windows-2.1.4.zip` `71,110,253` B, SHA-256 `c8fbde7cab60822dabb375abfbd331ae7c14b267d429fc1264b1c390cc49ab15`) alongside **Linux Forge `0.10.4`** ([linux-v0.10.4](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.10.4), `.deb` `61,183,784` B, SHA-256 `81f4dc1c5e27bf79786f8425645f63ba5f7f96894066b0abbb74259311fc2df2`, `.tar.gz` `67,329,984` B, SHA-256 `70c924efbd663087512e7e5ecd7587d98b5006874bae7ebd5f94f07969a226aa`), backed by **EmpireDivers `2026.11.25-r52`** (`SHA-256 878347bbdc3a9ea5493d28c04523f81244b983659b3cc1423e5231dd0b5a2006`, [`pack-2026.11.25-r52-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.25-r52-files) `185` delta blobs / `6,525,989,345` B), **Clonedivers `2026.11.25-r23`** (`SHA-256 7c63e43f7e43e71889f2b01098b924586a2845daca1a3e9e6b9aa77fd3beafd5`, [`pack-2026.11.25-r23-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.25-r23-files) `108` delta blobs / `3,265,037,891` B, reusing `852` published blobs), and **`build25480438-r11`** (`18` archives, `8,518,467` B, `0` `hf-mod.com` URLs, [`forge-mods-2026-11-25`](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-11-25)):

- **EmpireDivers `r52` & Clonedivers `r23` Front-Armory & SEAF-Free Overhaul (`v24`):** Repairs front-facing (`yaw=176`) helmet, armor, UV, MRA, and skinning defects across `447` Empire `UNIT`s (`RE-1861` ISB Kepi+Visor, `A-9`/`A-35`/`TG-122` clean `4K` Katarn UVs, `TG-8`/`FS-23` Crimson Dagger + arm, `GS-11` AT-AT, `EX-16` Arc-Shield, `FS-37` Fire Trooper, `DP-53`, `CE-67`, `B-27` K-2SO, `CM-09` Compact LEGO) and `85` Clone/Commando `UNIT`s (`B-01` 501st Phase II, `3897706997` `Delta-38` Boss Katarn, `CM-09` Sev/212th, `CW-4`, `DS-10`, `FS-05`, `RS-89`, `cha_seaf` 501st NPC) across all `5` tiers; replaces `591` Whisper-verified VO streams (`0` SEAF/CEEF/SIEF audio leaks across `437` banks / `8,362`–`8,684` native stream wrappers) and scrubs all `20,306` US English strings across all `14` `TEXT` tables (`0` SEAF leaks).
- **Code Mods & Launcher Triage (`build25480438-r11`):** `clean-exit 0.2.1` (`8,401` B, `SHA-256 f74153f38726cd440368daf1574c11d2ad4616518a47cf9fb23001d34dd792df`, `ContentHash 0eadc6cc748a4b7d1ef87fbf704fb0bf1c62fd0fdbfe146a09cf161ec3c9b8f4`) tracks actual `HWND` destruction (`!IsWindow`, ignoring `SW_HIDE`/minimized windows) + loop-stopped top-level `WM_CLOSE` hooks (disarmed if gameplay ticks continue) + an `inplayFaultPending` latch cleared only on normal `Tick()` so In-Game Esc menu **"Quit Game"**, accepted `WM_CLOSE`, and committed `+0x626296` faults exit cleanly with `0` (`16/16` C11 modes); `starwars-localization 0.1.1` (`10,577` B, `SHA-256 b0ff55d0464ee6fa3b72693bd04b0bc28384773af04d21740e4e1f5a5ee9ddba`, `ContentHash 1590c83d7907fbc033d62e3a896d2dda2bddc2c935d3e6acd7715d9bf0dc3362`) diffs all `14` US `TEXT` tables beneath `forge-credits` while globally protecting `Forge Credits` and `WARBOND LOCKED` (`56/56` C11 + real-archive checks); `CrashTriage` + `HellForgeClient` treat `0xB7520003` (`HellForgeStopExitCode`) without crash artifacts as clean and share `*console*.txt` fallback scanning (`FindEngineLogCandidates`); and `r10 -> r11` auto-upgrades enabled `0.2.0`/`0.1.0` optionals.
- **Full QA Verification:** `3/3` `.NET 8` `-warnaserror` Release builds + all 3 test suites (`Clonedivers.Tests`, `Clonedivers.Linux.Tests` `230/230`, `Clonedivers.ForgeBridge.Tests` `319/319`), `forge-lab` `unittest discover`, `12/12` `verify_candidate.py` scenarios (`VERIFIER_EXIT=0` in `asset-registry-v24.json`), `293` `v24` delta blobs SHA-256 verified, all `9` SDK-16 C11/Lua suites, and **`10` fresh Direct3D `helldivers2.exe` processes on `D:\HellForge` (`0` crashes/dumps)**: dual `EXO-49`/`EXO-45` `9.04 m` AT-ST walkers (`walkers=2`, `88,268` substitutions, `leaf_fail=0`), Republic AT-TE + 501st SEAF + Lambda/LAAT/i landings, Mission 1 -> Leave -> Mission 2 `chaos-invasions 0.3.5` `rearms=3` + completed foreign waves across all 3 factions, mid-mission & Ship `WM_CLOSE` clean exits (`exitCode=0`, `stuckQuitting=null`), `potato256` (`7.83 GiB` vs `16.23 GiB` mission Dedicated VRAM, `-51.8%`; `empire-tie-switch 0.3.0` documented as safely fail-closed `off` on `1024px`/`256px`), and a `6`-process `A-B-C-C-B-A` Difficulty-10 `PresentMon 2.5.1` benchmark (`Regular r11` `82.38` FPS `[79.53, 85.23]`, `Clones r23` `72.63` FPS `[77.14, 68.13]`, `Empire r52` `66.32` FPS `[70.46, 62.19]`). Multi-PC human co-op, native Linux Proton gameplay, and manual Eagle TIE keybind throws remain outside single-PC Windows Direct3D scope. See [v2.1.4](releases/v2.1.4.md) and [linux-v0.10.4](releases/linux-v0.10.4.md).

## November 24, 2026 (`v2.1.3` / `linux-v0.10.3` superseded by `v2.1.4` / `linux-v0.10.4`; EmpireDivers `r51`, Clonedivers `r22`, `build25480438-r10` co-op stability, frame-time & polish)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.1.3`** ([v2.1.3](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.1.3), `Clonedivers.exe` `76,511,726` B, SHA-256 `6c5b7ca489b4909ee532440b7e7b92a5637dd4bc2b7b590c35dc81301beccdd3`, `Clonedivers-windows-2.1.3.zip` `71,109,491` B, SHA-256 `a5e9a40763a8ab076acd4f674e82bd83af9836cf0ae0267d59b54bca83a3b14a`) alongside **Linux Forge `0.10.3`** ([linux-v0.10.3](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.10.3), `.deb` `61,181,086` B, SHA-256 `6a8932d59abc38dcf130f48e9178b39b5d581544db6f09443b74074f8ec45db8`, `.tar.gz` `67,327,679` B, SHA-256 `312c38af9c6d54ddad48864b8c22cc5c2d72058dfc7c74caf61018e95df3410c`), backed by **EmpireDivers `2026.11.23-r51`** (`SHA-256 3192106589a6b914a8fd1f8528f0eba9d0131928323c73756ee4654f520a766a`, [`pack-2026.11.23-r51-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.23-r51-files) `195` delta blobs), **Clonedivers `2026.11.23-r22`** (`SHA-256 57423fb7ebe786ede8984a0aa055564e2eee42800ab62d9c00c9cf263d1ad833`, [`pack-2026.11.23-r22-files`](https://github.com/owendavidgoode/clonedivers/releases/tag/pack-2026.11.23-r22-files) `224` delta blobs), and **`build25480438-r10`** (`18` archives, `8,516,435` B, `0` `hf-mod.com` URLs, [`forge-mods-2026-11-23`](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-11-23)):

- **Co-op Crashes & Chaos Invasions (`#37` + Session `280cad4e`):** `chaos-invasions 0.3.5` routes co-op (`player_count > 1`) foreign Automaton waves through ground surges (`SpawnUnit` RPCs) to eliminate unreplicated host `cargo_faction` joiner crashes at `game.dll+0x684a70`, distinguishes inconclusive `PackageStateExe` reads (`-1`) from confirmed unloaded packages (`0`), and resets Chaos-owned `ref_count == 1` slots in-place when `PackageStateExe == 0` so Mission 2+ re-arms foreign preloads cleanly; `ef3a4136b21592cb.unit` Extraction Lambda has deduplicated `MeshGeometry` `mkeys` (`16 -> 15` unique keys, `palette 75 -> 11`), `17` `> 64`-bone `UNIT`s across Empire (`6`), Clones (`5`), and `cis-all` (`6`) are compacted `<= 64`, and `empire_port.py:unit_safe()` fails closed on duplicate `mkeys`, invalid skin indices, empty skin remap tables, and `palette > 64`; `empire-camera-pullback 0.1.4` adds a Proton fallback hook on `helldivers2.exe+0x1c6900` when `MinHook` returns `MH_ERROR_MEMORY_ALLOC (9)`.
- **Launcher, Linux Bridge & Low-Space Recovery (`#37`):** Upfront multi-volume capacity checks (`EnsureExportAndInstallCapacityAsync` / `EnsureHostExportAndInstallCapacityAsync`) preserving `plan.Local` sources during cleanup + automatic orphan reclaim (`ReclaimFailedInstallExport`) preventing `12 GiB` `exports\` leaks; `.bak`/`.lock`/`launcher.json` exclusion from `AccountFingerprint` + capture-matched local receipt preservation across transient Wine/shim errors (`HasLocalImportReceipt`); OS-wide duplicate `HellForge.Launcher` check; unified hex `gameExitCode` (`0xC0000005`) + `crash-*.dmp` + `engine-logs` (`Access violation` / `Crash report` / `[Crash]`) detection (`CrashTriage`, `HellForgeClient`); and `r9 -> r10` automatic upgrade of enabled `0.2.1`/`0.2.0`/`0.2.2`/`0.1.3`/`0.3.4` code mods.
- **AT-ST, Compact LEGO, Assets & Voices (`r51` / `r22`):** `empire-atst-writer 0.2.3` (`4`-byte Stingray topology at `uhdr+0x98` + carrier-link `type=2` / post-unlink `type=0, parent=26` root node `0` admission, throttled incremental `UnitManager` slice scanning eliminating `54 ms` full-table scan spikes, subnormal guards); `lego-compact-leaf-writer 0.2.2` + `empire-lego-yoda 0.2.1` (`79` Compact LEGO garments including all `12` converted Empire stilt LEGO variants such as `CM-09` `LEGO Bikini Stormtrooper`, `30` Yoda visuals, subnormal guards & pre-resolved LOD `mesh` pointers); K-2SO glowing Rogue One photoreceptor eyes; restored `FS-23`/`SA-32`/`TR-62` left forearms; `60` analytical Sutherland-Hodgman clipped Empire helmet rims & `91` satin-plastoid MRAs; upgraded `stormtrooper_helmet_comm` (`2,248` SEAF VO + `3,140` Player VO, `51.37%` studio Stormtroopers in `Mission_SEAF_VO`) + `orbital_comm`; restored `32` `TINY_MESH_AABB` + `6` zero-scaled `@52` + `DS-10` + `6` unmodded Clone helmets; and decoupled `100% unit_safe` `clones-cis-skybox-v23` (`5` CIS *Providence* Dreadnoughts & Vulture Droids) + `clones-vista-lasers-v23` (crimson CIS red vs Republic blue broadsides).
- **Verification:** `3,240` `.NET` assertions passed (`0` failures, `3/3` `-warnaserror` Release builds), `82/82` `forge-lab` Python verifier tests, `1,070+` C11/Lua checks (`314` C11 + `52` Lua + `16` delivery on `chaos-invasions 0.3.5`, `9` C suites + D11 stress bench on `empire-atst-writer 0.2.3`), `12/12` `verify_candidate.py` scenarios (`VERIFIER_EXIT=0` in `asset-registry-v23.json`), and `6` clean awake live Direct3D `D:\HellForge` runs (`exit=0`, `clean=true`, `0` crashes/dumps): active dual `EXO-49`/`EXO-45` `9.04 m` AT-ST walkers (`walkers=2`, `55,648` substitutions, `leaf_fail=0`, `ret=2`), `Immediate Extraction` Lambda (`ef3a4136b21592cb`) & Republic LAAT/i landings (`0` crashes), Republic AT-TE + SEAF Clone Squad, Star Destroyer green `Orbital Laser`, Empire & Clone Compact LEGO Yoda death screams (`result=started`) + `reinforce` (`4.5M+` corrected LEGO frames `failed=0`), Mission 1 -> Leave -> Ship -> Mission 2 `CHAOS_PRELOAD_REARM` + completed foreign waves in both Empire and Clones, and `potato256` (`8.45 GiB` mission Dedicated GPU VRAM vs `16.77 GiB` Full, `-49.6%`, `walkers=1 subs=17,672`, `failed=0`); attended 2-player co-op and Linux Proton gameplay remain verified by unit/static suites + Ubuntu `22.04`/`24.04`/`26.04` CI package QA. See [v2.1.3](releases/v2.1.3.md) and [linux-v0.10.3](releases/linux-v0.10.3.md).

## November 22, 2026 (`v2.1.2` / `linux-v0.10.2` superseded by `v2.1.3` / `linux-v0.10.3`; EmpireDivers `r50` overhaul, `starwars-localization 0.1.0`, `chaos-invasions 0.3.4`)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.1.2`** ([v2.1.2](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.1.2), `Clonedivers.exe` `76,507,630` B, SHA-256 `1ed477ddfb43783028a658ada4cc5c2957745867409e3ec588306946036f73e7`) alongside **Linux Forge `0.10.2`** ([linux-v0.10.2](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.10.2), `.deb` `61,172,056` B, `.tar.gz` `67,312,101` B), backed by **`pack-2026.11.22-r50-files`** (`209` delta blobs, `444` reused live blobs) and **`forge-mods-2026-11-22`** (`chaos-invasions 0.3.4`, `starwars-localization 0.1.0`), updating `build25480438-r9` (`18` archives, `8,505,056` B, `0` `hf-mod.com` URLs):

- **EmpireDivers `2026.11.22-r50` Overhaul:**
  - **`empire-armors-v22` (`261` `UNIT`s, `12` `MAT`s, `52` `TEX`s):** Un-stretched all `74` JFO helmets, trimmed & normalized `4` oversized BF2/EAW helmets (`RE-1861`, `RS-40`, `IE-12`, `RE-2310`), replaced all `7` stray Republic Clone helmets with Imperial helmets, restored all `10` missing upper-arm configs (`IE-3`, `PH-9`, `AF-50`, `FS-05`), rebuilt `RE-2310` on native crimson UVs (zero black belly holes or spikes), flipped all `10` inside-out mirrored armor pieces, fixed all `11` avatar-rest bind mismatches (`DS-191`, `K-2SO` head, `AD-11`, `O-2`), stripped `K-2SO` hip spikes, expanded all `@48` LOD footers (`0.000 m`), normalized `98` wearable `100×` inverse-bind scales, and restored Democracy Officer `B-01` Stormtrooper shoulders/upper arms + satin plastoid MRA/AO.
  - **`empire-vehicles-v22`:** Replaces 2006 EAW AT-ST with AAA `56,886`-tri *Jedi: Fallen Order* AT-ST + dual `2048×2048` PBR across all 4 Exosuits (`EXO-45/49/51/55`); closes `18f11a4e` SEAF Lambda belly & removes Pelican nose gear; cleans `ef3a4136` Extraction Lambda nose (`front_foot` stripped); replaces all `3` remaining Republic LAATs (`39a445af`, `c392cbb8`, `3f70e350`) with Imperial Lambdas.
  - **`empire-voices-v22` & `empire-sfx-v22`:** Replaces `484` Vader Admiral lines with British RP Grand Moff Tarkin; puts British Imperial cast on all 4 default Player Voice Slots + Crew/Pilots; switches Encrypted Death Trooper Voice to opt-in OFF by default (Slot 4 only); populates `2,680/2,680` SEAF Stormtrooper VO/exertion lines; rebuilds `110` Wwise banks (`5,151` WEMs, `0` codec mismatches) for SEAF E-11 blasters, `PEW-PEW Empire v3.2.3` + remaining vanilla weapons, and *Empire at War* Star Destroyer orbital turbolasers.
- **Runtime Code Mods (`build25480438-r9`):**
  - **`clonedivers.starwars-localization 0.1.0`** (`gameplay: false`, SDK 16): Runtime US `TEXT` diff bridge serving `622` Star Wars overrides beneath HellForge's `forge-credits` patch while preserving Forge Credits (`35/35` C11 checks; live `helldivers2.exe` verified `226` live overrides, `first live override id=0xa6bdcda3 -> "PULSE BLASTER RIFLE"`).
  - **`clonedivers.chaos-invasions 0.3.4`** (`297` C11 + `52` Lua + `16` delivery checks): Fixes D11 Mega City Bot-drop stalling; live D11 Mega City run unloaded `2/2` full `6/6` Bot transport waves cleanly in `7.1 s` each with `0` fallbacks and `0` crashes.
- **Verification:** Live Direct3D showcase (`exit=0`, `clean=true`, `0` crashes/dumps) visually confirmed `16/16` focus armors & helmets rendered complete (catching and fixing a Stingray `@52` `LocalTransform` zero-scale bug prior to release), closed-belly SEAF Lambda + crashed Lambda wreck in daylight, `6/6` official `verify_candidate.py` scenarios passed, `90/90` `r50` combinations validated, and all `.NET` suites (`Clonedivers.Tests`, `Clonedivers.Linux.Tests` `229/229`, `Clonedivers.ForgeBridge.Tests` `312/312`) passed. See [v2.1.2](releases/v2.1.2.md) and [linux-v0.10.2](releases/linux-v0.10.2.md).

## November 22, 2026 (`v2.1.1` / `linux-v0.10.1` superseded by `v2.1.2` / `linux-v0.10.2`; 6 awake live Direct3D runs verified + `empire-camera-pullback 0.1.3` fix)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.1.1`** ([v2.1.1](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.1.1), `Clonedivers.exe` `76,503,534` B, SHA-256 `c5467efd0b7fe1e73c1b8ca40fe89ba51652121399b97033c39f64b1d837254e`) alongside **Linux Forge `0.10.1`** ([linux-v0.10.1](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.10.1), `.deb` `61,165,776` B, `.tar.gz` `67,308,234` B), updating `build25480438-r8` (`17` archives, `8,494,544` B) to ship live-verified **`empire-camera-pullback 0.1.3`** (`forge-mods-2026-11-22`):

- **Live Direct3D Verification (6 full awake `helldivers2.exe` runs, all `exit=0`, `clean=true`, `0` crashes/dumps):**
  - **D11 Mega City (`Planet 114`, `region_tags=[3]`, `difficulty=11`):** Zero `PrepareMission` OOM crash (`chaos-invasions 0.3.3` spawned live Squid waves post-drop), zero death-cleared FPS bug (`PresentMon 2.5.1`: `35.79` median FPS before death vs `37.61` after death/reinforce), live `heavy-seaf-presence 1.2.0-clonedivers.5`, `faster-corpse-cleanup 1.0.6-clonedivers.1` (`163` removals), and `empire-lego-yoda 0.2.0` (`result=started`).
  - **Camera Pullback Live Fix (`empire-camera-pullback 0.1.3`):** Live D11 testing caught `0.1.2` staying in `cam_searching` after the Hellpod cutscene due to upstream avatar reads exhausting the shared `35 µs` slice budget. `0.1.3` probes `units[0..7]` first with a local `250 µs` discovery budget (`386/386` C unit tests), acquiring `cam_ref=0x00000001` immediately post-drop and applying `11,514` live Compact LEGO frames at `57 µs/frame` (`0` watchdog trips, clean death/respawn re-arm).
  - **Live Armor Sweeps (`204` Armors Photographed on Super Destroyer):** `105/105` `EmpireDivers r49` (+ `8` back views) and `99/99` `Clonedivers r21` visually inspected (`203/204` spotless; zero melted armors, `CW-4` chestplate restored, `CM-10` Fixer spike gone; one minor idle arm-flare on `DS-191 Scorpion` tracked for follow-up).
  - **Live `potato256` VRAM & FPS:** Peak Dedicated GPU VRAM dropped `-48.7%` (`16.75 -> 8.60 GiB`), Shared GPU spillover `-95.6%` (`5.62 -> 0.25 GiB`), Working Set RAM `-44.4%` (`15.49 -> 8.61 GiB`), at `119.9` median FPS (`11.15 ms` P99).
  - **Still Pending Unlocked Desktop Playtest:** In-mission stratagem throws (`EXO-45/49` AT-ST, Clones AT-TE, Extraction Lambda) were blocked by Windows lock screen (`SendInput` `fg_before=0x0`), so those remain verified by offline 3D renders + binary checks and await an unlocked desktop playtest alongside attended multiplayer and Linux Proton tests.
- **CI & Packaging:** PR #35 (`c5ae9ef`) passed `11/11` GitHub Actions checks, and `main` build ([run 45067141817](https://github.com/owendavidgoode/clonedivers/actions/runs/45067141817)) passed Windows + Linux + Ubuntu `22.04`/`24.04`/`26.04` GUI QA. See [v2.1.1](releases/v2.1.1.md) and [linux-v0.10.1](releases/linux-v0.10.1.md).

## November 22, 2026 (`v2.1.0` / `linux-v0.10.0` superseded by `v2.1.1` / `linux-v0.10.1`; 5-tier Star Wars packs `r49`/`r21`, `527` model/rig repairs, `r8` SDK-16 mods & launch UX)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.1.0`** ([v2.1.0](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.1.0), `Clonedivers.exe` `76,503,534` B, SHA-256 `5c025e8210e0c4d4bedd51007ad087c6c55c420682883de750329c71fe25802e`) alongside **Linux Forge `0.10.0`** ([linux-v0.10.0](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.10.0), `.deb` `61,165,574` B, `.tar.gz` `67,306,830` B), backed by **`pack-2026.11.22-r49-files`** (`397` new blobs), **`pack-2026.11.22-r21-files`** (`303` new blobs), and **`forge-mods-2026-11-22`** (`6` updated `r8` archives):

- **All 5 Live Playtest Bugs Resolved & 527 3D Model/Rig Repairs:**
  - **EmpireDivers `2026.11.22-r49` (`496` `UNIT`s fixed, `509/509` `unit_safe`):** Fixes `49` melted `fmt=29` torsos, `61` cross-limb/kama spike `UNIT`s, 2005 EAW placeholders, Vader/DS-191 defects, solid folded-wing HD Lambda extraction shuttle (`135.53°` wings + dark rear boarding bay), 8-bone `9.04 m` S2c AT-ST across `EXO-45/49/51/55` (below build `25480438`'s 64-bone GPU skinning limit), and Encrypted Death Trooper voice (slot 4).
  - **Clonedivers `2026.11.22-r21` (`31` `UNIT`s fixed, `40/40` `unit_safe`):** Compacts `10` `> 64`-bone units (all 4 AT-TEs `88 -> 3`, LAAT/i `146 -> 3`, SEAF Phase II `94 -> 50/52`, Evac/Tanker/TX-130), restores `CW-4` chestplate, and fixes Fixer `1.428 m` spike.
  - **5 Native Texture Tiers & 3-Way Covenant + Squids Mix:** `full`, `lighter`, `reduced1024`, `reduced512`, and `potato256` (`-80.3%` active GPU VRAM Empire / `-73.3%` Clones), plus `Mixed Covenant + Squids` default.
  - **`build25480438-r8` (`17` downloads, `8,494,004` B, `0` `hf-mod.com` URLs):** Ships O(1) `empire-camera-pullback 0.1.2` (`0.37 µs/frame`), D11 Mega City OOM-safe `chaos-invasions 0.3.3` (zero `PrepareMission` foreign preloads + paced post-drop preload), 4-player co-op `dedicated-melee-slot 1.5.2-clonedivers.2` (`patch_920`), `empire-atst-writer 0.2.2`, host-gated `faster-corpse-cleanup 1.0.6-clonedivers.1`, and `heavy-seaf-presence 1.2.0-clonedivers.5`.
  - **Launcher UX & Safety (PR #34, `83e29ee`):** Unmistakable **`Launching Helldivers 2 — please wait…`** staging UI + secondary **`Cancel Launch`** button across Windows, Linux, and `--classic`, plus automatic Star Wars overhaul-pack collision guard (`HellForgePack.IsStarWarsOverhaulMod`) and `r8-d05d` Squad Match Code.
- **Verification:** `3,221` `.NET` assertions passed (`0` failures, `7/7` Release `-warnaserror` builds), `1,064+` native C11/C++17/Lua code-mod tests passed, `180/180` C# pack selection combinations passed, `12/12` `verify_candidate.py` checks passed (`VERIFIER_EXIT=0`), independent cross-model review (`gemini-4-neon-high`) `APPROVED` (`0` open findings), `11/11` green GitHub Actions CI on PR #34 and `main @ 83e29ee` ([run 44999196686](https://github.com/owendavidgoode/clonedivers/actions/runs/44999196686)), and direct visual inspection of offline posed-skinning renders + Windows/Linux screenshots. Attended live Direct3D playtesting of final `r49`/`r21`/`r8` fixes remains pending. See [v2.1.0](releases/v2.1.0.md) and [linux-v0.10.0](releases/linux-v0.10.0.md).

## November 21, 2026 (`v2.0.3` / `linux-v0.9.3` superseded by `v2.1.0` / `linux-v0.10.0`; simplified Star Wars UX, auto GPU presets, QA fixes & ops)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.0.3`** ([v2.0.3](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.0.3), `Clonedivers.exe` `76,466,670` B, SHA-256 `2514ba2e7e5a8a6e2eaec15c02ca6a6a898aa94a37b983bcb8186144382c27c0`) alongside **Linux Forge `0.9.3`** ([linux-v0.9.3](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.9.3)):

- **Simplified Launcher UX & QA Fixes (PR #33, `3d04ab1`):** Defaults new installs to the full-variety Star Wars mix with granular options tucked under a collapsed **Advanced** drawer, adds 1-click Apply inside Customize, 1-click `UPDATE & LAUNCH`, `Resume Download` progress pill, 5-tier GPU/RAM auto-detector + VRAM/FPS auto-stepdown banner, `Verify & Repair`, Disk Usage breakdown + safe cache auto-cleaner, plain-English Crash Triage + Cloudflare `/session` & `/crash` Squad Readiness Worker, Host Gameplay Controls (`clonedivers-host-options.json`), Star Wars holoterminal polish + procedural UI sound effects + mute toggle, clickable short What's New, `TrayIcon` + minimize-to-tray, Discord Rich Presence IPC, subtle `r7-xxxx` Squad Match Code, Smart Self-Install from `Downloads`, Linux deterministic `PrepareAsync` progress, `Esc`/`Enter` modal hotkeys, embedded cross-platform `WindowIcon`, visible UI error toast, conditional Azure Trusted Signing CI hook, and nightly upstream-link health check.
- **Verification:** `2,377` automated tests passing (`1,846` Win + `213` Linux + `306` Bridge + `12` Worker), independent adversarial review `APPROVED` (`e596932`), `11/11` green CI on PR #33 and `main @ 3d04ab1` ([run 44979447304](https://github.com/owendavidgoode/clonedivers/actions/runs/44979447304)), and visual inspection of `34` rendered PNGs. See [v2.0.3](releases/v2.0.3.md) and [linux-0.9.3](releases/linux-0.9.3.md).

## November 21, 2026 (`v2.0.2` / `linux-v0.9.2` superseded by `v2.0.3` / `linux-v0.9.3`; unified Avalonia 11 launcher + `build25480438-r7` D11 FPS fix)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json` `"app"` blocks) and `releases/latest` now serve **Windows `2.0.2`** ([v2.0.2](https://github.com/owendavidgoode/clonedivers/releases/tag/v2.0.2), `Clonedivers.exe` `76,368,366` B, SHA-256 `a7150afd90cb6f76c3187b261c478dbc3d858b1688d3f24f1ca4f755d814042f`) alongside **Linux Forge `0.9.2`** ([linux-v0.9.2](https://github.com/owendavidgoode/clonedivers/releases/tag/linux-v0.9.2)):

- **Unified Avalonia 11 Launcher UI (PR #32):** Single-window dark Star Wars launcher shared by Windows and Linux (`--steam` and `--classic` fallbacks retained), reducing Home controls from 24 to 7, adding a slide-over Customize drawer with live pre-click download-size preview, a non-blocking update banner, an in-window 4-stage Guided Setup (multi-drive free-space picker, fixed non-jumping Steam QR card, live auto-advancing 5-step Account Sync tracker, and pre-download texture tier choice), and Settings/Diagnostics with Copy & Save Support Report.
- **Structured Progress Engine & Wave B Fixes:** Real file counts, bytes, MB/s, ETA, `Power.KeepAwake`, Windows taskbar progress (`ITaskbarList3`), and 100ms throttling across gameplay mod staging/install, pack planning/export/backup/import/verify, and Forge upgrades; post-recovery backup pruning (`HellForgeRecovery.cs`); Linux `play` CLI timeout raised 2 min -> 9 min (`OfficialCommands.cs`); Linux installer download progress; and strict Step 4 retry download-size consent matching.
- **D11 Leaf Writer FPS Fix (`build25480438-r7`, PR #31):** Ships `lego-compact-leaf-writer 0.2.1` and `empire-atst-writer 0.2.1` from [`forge-mods-2026-11-21`](https://github.com/owendavidgoode/clonedivers/releases/tag/forge-mods-2026-11-21) (`-34.25%` -> `+4.02%` across 12 live D11 runs + 15-min `S4` soak at `86.09 FPS`). Existing installs auto-upgrade enabled `0.1.0`/`0.2.0` writers.
- **Account Sync Fixes (PR #30, Issue #28):** Disables HellForge `autoApply` before sync, caches Linux Steam VDF users cleanly, suppresses background probes during active session SDK shims, and avoids duplicate HellForge manager windows.
- **Verification:** Independent Claude Opus 5.5 reviews (`APPROVED` on PR #31 `aba4496` and PR #32 `458c13a`), `11/11` green CI checks on PR #31 and PR #32 (Windows + Ubuntu `22.04`/`24.04`/`26.04` upgrade & GUI smoke), and visual inspection of 26 rendered PNGs (`100%` & `150%` DPI). See [v2.0.2](releases/v2.0.2.md) and [linux-0.9.2](releases/linux-0.9.2.md).

## November 20, 2026 (`v2.0.1` / `linux-v0.9.1` superseded by `v2.0.2` / `linux-v0.9.2`; `build25480438-r6` D11 1-FPS leaf-writer hotfix)

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`
`"app"` blocks) and `releases/latest` now serve **Windows `2.0.1`** (`v2.0.1`,
`Clonedivers.exe` `66,658,902` B, SHA-256 `c6b9b90f651325dbd5c4f33e2386382a3a32649fb15f87058c3fa505639ba659`)
alongside **Linux Forge `0.9.1`** (`linux-v0.9.1`), upgrading the gameplay catalog to
**`build25480438-r6`** (`14` downloads, `8,298,489` B) with both `0.2.0` leaf writers
from `forge-mods-2026-11-20`:

- **`clonedivers.lego-compact-leaf-writer` `0.2.0`** (`240,032` B, SHA-256 `e26ccf4100d01e51fd4afa2ae2dcd6264393b9aafaa2e1a0a37b3cc98dcf3393`, ContentHash `907f07bc93478bc56a5ad881382246af9d3907534e2fa5065a0e99e882e09c8b`):
  Replaces global `SRWLOCK` acquisition and `UnitManager` scanning in `512B80` with a
  64-byte-aligned lock-free seqlock fast filter (`__atomic_load_n` acquire loads, zero
  shared atomic writes on reject), moves garment discovery to 250 ms `WriterTick` with
  O(active) point reads and bounded 16,384-slot incremental slices, checks O(4) player
  roster avatars first in `coop_find_slot_ptr`, and gates per-invocation `.bin` capture
  behind `.arm` opt-in (eliminating log-budget `fatal reason=3` during heavy combat).
- **`clonedivers.empire-atst-writer` `0.2.0`** (`35,362` B, SHA-256 `6095726add3aafd351cc8c6269c42ebdb4ba9c691c56a9772bc1d5db63a9857c`, ContentHash `c908db59cdf6e3d6091b7403820bb22f6e14e4222be7244fc3527a4ee8d3f6aa`):
  Adds a 64-byte-aligned lock-free seqlock fast filter (zero locks and zero memory reads
  when 0 walkers are active), removes `at_registry_reconcile` from `512B80`, and scans a
  smooth 2,048-slot per-frame rolling slice with a 56-byte vtable/resource pre-check and
  per-slot fallback on bulk read failure.
- **Migration & verification:** Existing `2.0.0` / `0.9.0` (`r5`) installs auto-upgrade
  enabled `0.1.0` leaf writers to `0.2.0` while preserving explicit opt-outs. Verified by
  C unit suites (`46,456` LEGO checks including Test 17 D11 262,144-slot zero-lock/zero-scan
  guard + `16,087` leaf checks + `7/7` AT-ST tests), independent Claude Opus 5.5 review
  (`APPROVED`), and all `11/11` GitHub Actions CI jobs (PR #29). Live in-game D11
  frame-time capture remains to be confirmed in attended gameplay. See
  [v2.0.1](releases/v2.0.1.md) and [linux-0.9.1](releases/linux-0.9.1.md).

## November 19–20, 2026 (`v2.0.0` / `linux-v0.9.0` superseded by `v2.0.1` / `linux-v0.9.1`): Turnkey 4-Step Wizard, `r48` Empire, `r20` Clones & `build25480438-r5`

Live public feeds (`manifest.json`, `manifest-v3.json`, `manifest-v3-current.json`
`"app"` blocks) and `releases/latest` now serve **Windows `2.0.0`** (`v2.0.0`,
`Clonedivers.exe` `66,658,827` B, SHA-256 `ab84ca131701bb8c88f8590bc53c8b4de2b1e88ea540f46cc99b8995d7449b6b`)
alongside **Linux Forge `0.9.0`** (`linux-v0.9.0`), backed by verified `R1` asset
stores (`653/653` pack/manifest URLs and `14/14` gameplay URLs HTTP 200 with exact
size and SHA-256). Legacy root `"pack"` blocks remain untouched for backwards
compatibility with older launchers while `2.0.0` / `0.9.0` use their embedded `r48`
and `r20` catalogs. Attended `R2` multiplayer and Linux Proton tests remain in
progress. This release integrates the full v2.0 turnkey UX, post-`hf-mod.com`
**`build25480438-r5`** gameplay preset, **6 project-owned SDK-16 runtime mods**,
**18-combination EmpireDivers `2026.11.19-r48`**, and **36-combination Clonedivers
`2026.11.19-r20`**:

- **Turnkey Single Setup Wizard & UX (`F1`–`F16`):** Consolidates onboarding into a
  4-step modal wizard (`Step 1 Preflight` -> `Step 2 Forge & Game Copy` with in-app
  Steam Mobile QR + Official fallback -> `Step 3 Mandatory Steam Account Sync` with
  `hosts` capture-proxy detection -> `Step 4 Pack Download & Ready` with first-launch
  firewall notice), single-instance window activation (`F15`), fast-crash surfacing
  (`F6`), and unified **3 Enemy Skins** (`All CIS Droids`, `Mixed Bots + CIS Droids`,
  `Native Automatons`) × **3 Texture Tiers** (`Full`, `Lighter (Streamed)`,
  `Johnson Ultra-Potato (512px)` `reduced512`) × **Covenant** (`1670`) controls across
  Windows, Linux (`ForgeWindow`), and `HellForge.Launcher.ClonediversBridge`. See
  [v2.0.0](releases/v2.0.0.md) and [linux-0.9.0](releases/linux-0.9.0.md).
- **Gameplay catalog `build25480438-r5` (`14` downloads, `8,294,265` bytes, `0` `hf-mod.com` URLs):**
  - Eliminates `hf-mod.com` URLs on its `2026-11-19` public-download shutdown:
    mirrors permissive `0BSD`/`MIT` runtime mods (`cowboybingus.vanilla-plus-megapack`
    `0.2.1` `794,057` B fixing HF `0.4.0` startup crash and integrating `Mod Options
    Menu 1.2.1` + `Mod Bindings Menu 2.3`, `local.operation-reroller` `0.1.6`
    `1,792,536` B host-gated `HF_SESSION_JOINER` safe, and `local.hf-shared-dispatcher`
    `0.1.0` `105,845` B) plus owner-permitted MP-hardened SEAF packages
    (`local.heavy-seaf-presence` `1.2.0-clonedivers.4` `95,313` B and
    `local.mod-9fd7880666f6` `0.1.4-clonedivers.3` `330,828` B) on
    `forge-gameplay-build25480438-r5`, while pinning `Bingus Shared Loader v20`
    (`2,604,118` B), `Smarter SEAF 1.0.4` (`915,566` B, official `Th3chef/Smarter-SEAF`
    `v1.0.4` contingency), and `Smarter Guard Dogs & Sentries 5.2.0` (`1,267,063` B)
    directly to author GitHub Releases (`All rights reserved` never mirrored).
  - Ships **6 project-owned SDK-16 optional defaults** (`388,939` B, full source in
    `forge-mods/`): `clonedivers.clean-exit` `0.2.0` (`8,192` B),
    `clonedivers.lego-compact-leaf-writer` `0.1.0` (`237,169` B, `61` Empire + Clone
    garments, `35,631` `coop_writer_test` checks PASS), `clonedivers.empire-lego-yoda`
    `0.2.0` (`53,078` B, Empire + `12` Clone torsos, `227` `yoda_test` checks PASS),
    `clonedivers.empire-atst-writer` `0.1.0` (`34,001` B, S2c film-scale `EXO-45/49`
    leaf writer for up to 4 co-op walkers), `clonedivers.empire-tie-switch` `0.3.0`
    (`22,644` B, build `25480438` `RefcountedPackageSystem` `eagle_base` fallback +
    4-player sortie tracking + multi-tier closure gate, `8,421` C checks PASS, fail-closed on non-TIE packs),
    and `clonedivers.chaos-invasions` `0.3.0` (`33,855` B, `gameplay: true`,
    host-authoritative Dropships/Warp Ships/Breaches + preload barrier + host-migration
    continuity, `225` C + `52` LuaJIT checks PASS).
  - Excludes `clear-skies-0.5.4.zip` (bundled `.patch_0` not cleared for public
    redistribution), `faster-corpse-cleanup-1.0.6.zip` (missing `hf->session()` host
    gate on joiners), and `simple-armor-passive-picker-1.4.2.zip` (slot-0-only
    `read_cache()`). Upgrades enabled `r4` defaults automatically while preserving
    disabled/removed choices and disabling superseded `chef.smarter-seaf` and
    standalone `Mod Options Menu`.
- **EmpireDivers `2026.11.19-r48` (`patch_1000..1036` `111` files / `patch_1000..1032` `99` files across `18` combinations, SHA-256 `fea705bb80b4d76f328df2e5b37038665b03c074bcc938f8fb8cc8751e0cda73`) & Clonedivers `2026.11.19-r20` (`patch_0..37` `114` files / `patch_0..33` `102` files across `36` combinations, SHA-256 `8f6fbffe3392e37e5d07f44d4101740ae766ad4cb098e7c505562b5aee4a96be`):**
  - `r48` integrates `100%` build `25480438` Imperial wardrobe coverage (`135/135`
    armors, `158/158` helmets, `1,939/1,939` `UNIT`s, `0` empty body slots across
    all `270` Brawny+Lean armor configs and `158` helmets, `344` US text keys), S2c
    film-scale AT-ST (`106` nodes `<= 128`, `[8,1,1]` palettes `<= 64`, `9` native
    `PHYSICS` restored, `8` child weapons), E-Web UV repair, `18` green orbital
    turbolaser `PFX`s, Brawny+Lean K-2SO (`B-27`), LEGO mid-back prop tuck, `5,266/5,266`
    Imperial VO sound slots across `18` banks (`99.68%` Whisper `large-v3` ASR `>= 0.85`),
    co-op-safe `mixed-droids`, `reduced512` (`5,457,581,826` B / `2,911,650,998` B
    resident GPU vs `11,778,299,344` B / `9,981,221,504` B Full on `all-droids`), and
    `Covenant` (`patch_1032` mutual exclusion + shadow `m_shadow` repair). Visual QA
    pass fixed emissive visor RGB tinting, dark albedos/tangent-frame normals, `pt=1`
    clipping vs partial `r47` underlayers, Delta Commando skinning/normals/waist, BF2
    helmet orientation, Royal Guard pike/arm trim, AT-AT Driver/TIE Pilot spine
    alignment, Jumptrooper back-pack placement, Lord Vader (`UF-50`) helmet/torso/limbs,
    `O-44` Compact LEGO helmet, `TR-62`/`FS-23` helmet AABB culling, `CW-22`/`CW-36`
    legacy giant-LEGO removal, and `RS-20` leg coverage.
  - `r20` integrates `6` isolated Compact LEGO Clone kits (`54` 3P `UNIT`s + `94`
    hiders; helmet decal UV channel `uv1 -> uv0` and Phase I Shiny right-leg print
    alignment fixed and proved live across all `6/6` kits), LEGO mid-back prop tuck,
    Forge `25480438` `3,246`-key US text table (`18` Clone strings), `mixed-droids`,
    `reduced512` (`4,770,274,498` B vs `9,382,856,140` B Full on `commandos + all-droids`),
    and `Covenant`. Vault deduplication across all `54/54` verified scenarios produces
    `653` unique blobs (`50,167,273,994` B).
- **Verification level reached (`runtimeTested: false` until attended `R2` passes):** Official `verify_candidate.py` passed across all **`54/54`** `r48` & `r20` matrix combinations (`VERIFIER_EXIT=0`), `run-suites.ps1` (`0` failures, `0` warnings across `windows`, `bridge`, `linux-steam`, `linux-forge`, `forge-lab`), isolated `tools/uia-wizard-smoke.ps1` (`ALL UIA SINGLE-WIZARD SMOKE CHECKS PASSED`), and `mp_sim_test.py` (`65` 4-peer simulation checks PASS). Automated live `helldivers2.exe` verification passed Wave 3 (`10/10` runs) plus a 4-sweep visual audit (`0` crashes, dumps, or `writer` `failed` counts; `fatal=0` on final-catalog sweeps; `sweep1`/`sweep2` hit the diagnostic log-budget cap after cycling multiple LEGO kits with `math_fail=0`/`leaf_fail=0`): `20` Clonedivers `r20` kits (all `6/6` Compact LEGO Clone kits + `14` realistic Clone kits on the final `8f6fbffe...` catalog, plus `3` kits on `reduced512`), `48` EmpireDivers `r48` kits on pass-1 `Full` followed by `18` pass-2/legacy kits on the final `fea705bb...` `Full` catalog and `5` kits on final `reduced512`, unfolded E-Web, `Mixed Bots + CIS`, `Covenant 1670`, `chaos-invasions 0.3.0`, `Heavy SEAF`, `empire-tie-switch 0.3.0` (`135` runtime closure parts verified, `eagle_resident=true`, `8/8` deliveries on `Full` and `reduced512`), and live `empire-lego-yoda 0.2.0` firing, plus a 6-run `PresentMon 2.5.1` benchmark on a single high-VRAM test PC (`1280x720`) proving `Johnson Ultra-Potato 512px` cuts Peak Dedicated VRAM `-40.6%` (`18,154.53 -> 10,784.25 MiB`), Shared GPU spillover `-96.0%`, WorkingSet RAM `-44.5%`, and Boot-to-Ship `-27.7%` (background average FPS did not improve in this test). Attended live desktop `R2` checks (EXO-45/49 walker pod call-in, live Eagle TIE beacon throws, speaker voice mix, Empire Covenant (`patch_1032`) coexistence, Phase I Shiny and 212th Clone kits, weak-PC (low-VRAM) `512px` frame-time, 4-peer human co-op & host migration, clean-PC wizard run, and Linux Proton gameplay) remain required before feed promotion.

## November 16, 2026 (`v1.14.2` / `linux-v0.8.2` live; `R1` published, `R2` pending): 4-way Compact LEGO Empire r47 + `build25480438-r4`

Live public versions are **Windows 1.14.2** (`v1.14.2`) and **Linux Forge 0.8.2**
(`linux-v0.8.2`), backed by published `R1` prerelease asset stores
**`pack-2026.11.09-r47-files`** (`318` assets, `29,169,414,696` bytes) and
**`forge-mods-2026-11-15`** (`3` assets, `274,640` bytes) plus `34` reused
`pack-2026.11.08-r45-v4-files` assets (`455,980,288` bytes); attended `R2`
acceptance checks remain pending. **Windows 1.14.2** / **Linux Forge 0.8.2**
integrate the Wave 1 + `c90673f` launcher polish, all **4 Compact-LEGO-baked
`r47` Empire variants**, and **`build25480438-r4`** with all **4 project-owned
optional mods** (while `manifest*.json` `"pack"` blocks remain byte-for-byte unchanged):

- **Launcher polish (PR #25, `claude/polish-20261115` @ `c90673f`):** Integrates
  20 confirmed Wave 1 storage, Windows UI/Warbond, and Linux/bridge polish fixes
  alongside Wave A/B1 hardening (`70 GB` setup budget in `HellForgeSetup.cs` /
  `HellForgeGameSetup.cs`, resumable HTTP Range `.partial` appearance downloads,
  completed-backup reuse, atomic export receipts, resumable pruning, cross-target
  installer migration, sticky operation failures, deferred Warbond retry, read-only
  background polls, `pasta` guidance, and `c90673f` skipping a missing `<root>/mods`
  folder during fresh Linux `PlanAppearanceAsync`), plus headless `xvfb` Linux GUI
  smoke checks. All `11/11` GitHub Actions jobs pass (Windows and Ubuntu
  `22.04`/`24.04`/`26.04`) and Windows `run-suites.ps1` reports `0` failures. See
  [v1.14.2](releases/v1.14.2.md) and [linux-0.8.2](releases/linux-0.8.2.md).
- **`r47-shuttles` Full candidate and `W4` A/B gate (PASS):** Built offline at
  `D:\ClaudeWork\empire-forge\empire-forge-r47-shuttles` (`102` files,
  `8,738,709,413` bytes; `96` archive files = `8,738,707,008` bytes, `6,880`
  resources), overlaying the SEAF personnel Lambda `+0.200000 m` ground-clearance
  repair (`lambda-fix` `9ba626afa44a3aa3.patch_1030` + `.gpu_resources`,
  `+4,138,768` bytes) onto `empire-forge-r47` while retaining extraction Pelican
  `ef3a4136b21592cb` unchanged. Offline `verify_candidate.py` passes, and the Wave 2
  **`W4` `12+12` D11 Automaton A/B gate passed (`gate_pass=true, verdict=PASS`)**:
  Arm A (`r45-v4`) completed `12` cycles (`9` qualifying, `2,095.672s` / `97.02%`,
  `11/12` returns = `91.67%`, peak VRAM `30,020 MiB`) with `1` crash event
  (`helldivers2.exe+0x1e6b3e` in `block05 c1`, `0.477` per 1000s); Arm B
  (`r47-shuttles`) completed `14` cycles (`9` qualifying with `2` automatic top-ups,
  `1,875.498s` / `86.83%`, `14/12` returns = `116.67%`, peak VRAM `30,211 MiB`)
  with **`0` crash events (`0.000` per 1000s)**. Sub-Run 1A (`05-seaf-lambda-rear.png`)
  verified the SEAF Lambda `135°` upward wing fold cleanly in flight; landed visual
  ground clearance awaits attended `R2`. See
  [r47 Full notes](releases/pack-2026.11.09-r47-full.md).
- **4-variant Compact-LEGO-baked `r47 (+ lambda-fix)` Empire catalogs & UI (`1.14.2` / `0.8.2`):**
  All four Compact-LEGO-baked variants (`Full`, `nodroids`, `Lighter`,
  `nodroids-lighter`) passed `verify_candidate.py` (`VERIFIER_EXIT=0`, `0`
  findings): `Full + Droids` (`8,738,707,008` archive bytes, `62` `r47` + `34`
  reused `r45-v4`), `Full + Native` (`6,013,620,208` archive bytes, `64` `r47` +
  `32` `r45-v4`), `Lighter + Droids` (`8,961,480,892` archive bytes, `2,542,440,456`
  GPU vs `7,934,299,136` Full GPU), and `Lighter + Native` (`6,172,775,164`
  archive bytes). Embedded catalogs `hellforge-empire-r47.json` (`160` rows) and
  `hellforge-empire-r47-lighter.json` (`352` rows) plus 4-way UI routing (`SelectionKey`
  `r47/25480438/empire/{Texture}/{Droids}/False`) are integrated across Windows,
  Linux, and Bridge (`318` unique `pack-2026.11.09-r47-files` assets =
  `29,169,414,696` bytes + `34` reused `r45-v4` assets = `455,980,288` bytes).
- **Gameplay catalog `build25480438-r4` & 4 project-owned optional mods (`11` downloads, `8,063,255` bytes):**
  - `clonedivers.clean-exit` `0.2.0` (`8,192` bytes, `gameplay: false`, live on
    `forge-mods-2026-11-08`).
  - `clonedivers.lego-compact-leaf-writer` `0.0.9` (`199,207` bytes, SHA-256
    `34e683e503d525ea5d419bb3477cb0f44e9b9f6cb3eed3c0ae4daebbf55b3dfa`, content hash
    `71d0bbb0d550b6c312f7d660941c3b620821279c51be47d71d205eb67bedbee3`, `gameplay: false`,
    `coop: per-player`): passed `15,332` `coop_writer_test` checks, `9/9` C suites,
    `290`-pose parity (`max_arm_world_err = 5.55e-16`), and **Sub-Run 1E (`r47-lego-compact`
    + `0.0.9`)** cleanly (`clean=true, exit=0, dumps=[]`, `admissions=86, active_targets=28,
    corrected=90832, failed=0, fatal=0`).
  - `clonedivers.empire-lego-yoda` `0.1.2` (`45,907` bytes, SHA-256
    `3d41fe4b6c4f49c52df786a8f83e1e9a1ff501aa3c14edfe742126069aaf9b18`, content hash
    `2e78173e56b6cc752ac27d810a7a6e7b72352ebe24437edae3a49b7d580f78dc`, `gameplay: false`,
    `coop: per-player`): accepts both Compact LEGO and stilt (`r45`/`r47-shuttles`)
    `0xBB11C8041C14C747` torso hashes (`yoda_test.exe` `139` checks, `ScanVisuals == 4`
    on both packs; `0.1.1` passed Sub-Run 1A death routing; copyrighted audio excluded
    from git source).
  - `clonedivers.chaos-invasions` `0.2.0` (`29,526` bytes, SHA-256
    `42498666f228ea433d4ee63fc0447b7f2ec3033893f2012a9b1349106c7d4d41`, content hash
    `4c941838b63ce54291a7b8571f21e61817cce66e3548cd413705dfd9101d570b`, `gameplay: true`):
    playable cross-faction Chaos Mode (13-RVA 32-byte code pins, all-peer `<75%` curated
    foreign preloading, Host/Solo Automaton Dropship / Illuminate Warp Ship / Terminid
    Breach wave spawner, 250ms `BHV_PERCEPTION` mutual-hostility narrowing leaving
    `BHV_FACTIONS` intact); passed `195` C checks, `52` LuaJIT menu checks, and `15`
    delivery verification checks (`chaos-invasions-0.2.0.zip`). Live 3/4/5-way combat
    and co-op sync remain in `R2`.
  - All 4 optional mods are enabled by default on fresh `r4` setup and newly offered once
    on `r3` -> `r4` upgrades while preserving prior player opt-outs.
- **Non-shipping / held boundaries (`1.14.2` / `0.8.2`):**
  - `empire-tie-switch` `0.2.1` (`13,740` bytes, SHA-256 `a61ed213...`; `1,005` C
    checks + `135` closure parts) **passed Sub-Run 1D Part 1** co-loaded with
    `clean-exit` `0.2.0` on patched `tie-held-root` (`0` `+0x83dc` crashes,
    `Eagle package=2c26bc4c6592fa14 state=2`, `8/8 assigned delivery=`, `clean=true`).
    `upstream-pr-eagle-base.patch` is prepared for `>=0.4.1-beta`; stock `0.4.0-beta`
    cannot mount `eagle_base` directly, so TIE switching remains outside `build25480438-r4`.
  - `empire-lego-camera` `0.0.2` (Sub-Run 1A capture helper) and `chaos-probe` `0.1.0`
    (Sub-Run 3 `3x` D5 diagnostic) are lab-only and not shipped in `r4`.
  - **`at-st` Hulk rig** (`88` palettes / `198` nodes vs native `<=64` / `<=128` limit),
    **`empire-weapons`** (`E-11`/`DLT-19` lack `.unit` art), and **`mixed-appearances`**
    recipe remain shelved offline and do NOT ship in `1.14.2` / `0.8.2`.
- **Release preflight (Gate 3 and dry run):** Live catalog audit passed (`r19`
  `966/966`, `r45-v4` `96/96`, `build25480438-r3` `8/8`; `0` issues). Wave 2
  `publish-r1-assets.ps1` dry run verified `318` variant assets (`29,169,414,696`
  bytes) + `34/34` reused `r45-v4` assets (`455,980,288` bytes) + `lego-compact-leaf-writer`
  `0.0.9`; `forge-mods-2026-11-15` additionally ships `empire-lego-yoda-0.1.2.zip`
  (`45,907` bytes) and `chaos-invasions-0.2.0.zip` (`29,526` bytes) upon Wave 3 `R1`
  upload approval and `R2` attended acceptance.

## November 9–10, 2026: Clonedivers 1.14.1 and Linux Forge 0.8.1 published

Published **Windows 1.14.1** (`v1.14.1`: `Clonedivers.exe` `66,637,372` bytes,
SHA-256 `abf38712eec9ab83b26d7dca1d079a4a0cdcd967690ca08f9a0090169aff47f0`;
`Clonedivers-windows-1.14.1.zip` `61,269,000` bytes) and **Linux Forge 0.8.1**
(`linux-v0.8.1`: `Clonedivers-linux-x64.deb` `60,884,032` bytes;
`Clonedivers-linux-x64.tar.gz` `67,002,356` bytes) with bridge `0.4.0`,
activating `manifest*.json` app feeds at `2aa3806` (PR #22 `9d76400`, README
links updated in PR #23 `44abd2f`). Both UIs moved to one primary action per
state, kept Clones `r19` and published Empire `r45-v4` Full, preserved unavailable
saved Empire choices until explicit reset, and added retry/cache-busting fallback
on downloads. Draft PR #24 (`r47 Full`) was held pending live qualification. See
[v1.14.1](releases/v1.14.1.md), [linux-0.8.1](releases/linux-0.8.1.md), and
[release summary](RELEASE-LAUNCHER-ONLY-2026-11-09.md).

## November 8, 2026: Clonedivers 1.14.0, Linux 0.8.0, EmpireDivers r45-v4, and Clean Exit 0.2.0 published

Published **Windows 1.14.0** (`v1.14.0`), **Linux 0.8.0** (`linux-v0.8.0`),
**Clonedivers Clean Exit 0.2.0** (`forge-mods-2026-11-08`: `clean-exit-0.2.0.zip`
`8,192` bytes, SHA-256 `6835354fff8264c6f29c33dfac71a0b6e4c4da7a401920bb76e1b604d2435932`),
and **EmpireDivers Forge `2026.11.08-r45-v4`** (`pack-2026.11.08-r45-v4-files`: `96`
archive files / `8,435,474,224` bytes + `manifest.json` + `CREDITS.md`). Added
gameplay catalog `build25480438-r3` (`8` downloads: `7` required + optional Clean
Exit `0.2.0`), automatic owned premium Warbond opening on import, guided game
setup (`install-game` / `steam-download` QR), and the `r45-v4` inline cape repair
(3/3 live D11 Windows drops with clean quits). See [v1.14.0](releases/v1.14.0.md),
[linux-0.8.0](releases/linux-0.8.0.md), [r45-v4 notes](releases/pack-2026.11.08-r45-v4.md),
and [QA sweep](QA-SWEEP-2026-11-08.md).

## November 4–5, 2026: Forge migration (1.10.0–1.13.0, Linux 0.6.0–0.7.0) and HellForge 0.4.0-beta integration

Replaced the legacy Steam-only launcher flow (`--steam` retained for recovery) with
separate **HellForge `0.4.0-beta` / engine `0.1.47` / SDK `16` / game `25480438`**,
native Linux bridge `0.4.0` (`pasta` / `linux-netns` relay), retired standalone
mine-boundary `0.1.1` (integrated into engine `0.1.47`), and introduced pinned
gameplay catalogs `r1`/`r2` with written author permission for Heavy SEAF
`1.2.0-clonedivers.3` and SEAF Squad `0.1.4-clonedivers.2`. See
[v1.10.0](releases/v1.10.0.md), [0.4 integration record](FORGE-0.4-TURNKEY-2026-11-05.md),
and [migration guide](FORGE-MIGRATION.md).

## October 8 – November 1, 2026: Steam-era pack updates r22–r25

Published pack `2026.10.08-r22` (Fallen Order effort/injury cues and shared
Full/Lighter walker geometry), `2026.10.08-r23` (HD2Runtime LEGO Yoda death
scream prototype), `2026.10.09-r24` (Constitution audio MAIN padding and Star
Destroyer MAIN row-ordering repairs), and `2026.11.01-r25` (HD2 `7.2.2` / Steam
build `26251122` audio bank rebase restoring `246` native event IDs; root Steam
compatibility feeds `manifest*.json` remain at `2026.11.01-r25` for legacy `--steam`).
See [r22](releases/pack-2026.10.08-r22.md), [r23](releases/pack-2026.10.08-r23.md),
[r24](releases/pack-2026.10.09-r24.md), and [r25](releases/pack-2026.11.01-r25.md).

## October 8: cumulative Empire r21 published

Pack **2026.10.08-r21** reuses the published launcher **1.7.3** and promotes the
current reviewed combined Clonedivers, CommandoDivers and EmpireDivers pack.
All 1,794 logical rows retain their mode/profile/option conditions and order.
The cumulative Imperial armor, film-scale AT-ST, Lambda, Star Destroyer, Eagle,
weapon, audio and voice work is included, together with the final deep-QA repairs.
The two runtime helpers now have portable installation contexts; automatic walker
capture is disabled in the public pack. The baked walker remains independent of it.

Native regression checks, all 96 actual launcher selections, Full/Lighter source
hashes, 68 portable-helper fixtures and independent context rejection/path tests
pass. Publication uploaded **135 new files / 1,919,856,424 bytes**, verified all
**1,100 hosted asset identities**, and activated the coordinated feeds at commit
`4efd48c460f5d3c395721f4fd7d8c843f520850e`. Both GitHub API and raw readbacks match all three sealed feeds.
The downloaded 1.7.3 launcher and README Latest link are verified independently.

Star Destroyer rendering, mission physics/animation, Eagle dispatch and audio mix
still need gameplay acceptance. The 120 model-specific armor damage/cap routes and
separate missing native Constitution source remain open. The owner's private feed,
installed files and saved settings remain in place.

See [release notes](releases/pack-2026.10.08-r21.md),
[source credits](releases/pack-2026.10.08-r21-sources.md), and
[public verification](releases/pack-2026.10.08-r21-verification.json).

## October 5: Clonedivers 1.7.3 / combined r20 published

Launcher **1.7.3** and pack **2026.10.05-r20** retain the complete reviewed
combined Clonedivers/Commando/Empire content, including the user-confirmed
Phase I Shiny DP-8 helmet repair and experimental First Person v2.9.14.
Production validation verified 60 new hashes, all 96 requested launcher
selections, and the Full/Lighter source files. Existing mode/profile/option
conditions and game payloads remain exact.

Fresh installations receive missing FPV defaults with first person disabled;
existing choices and valid backup choices are preserved. The launcher verifies
the actual camera, options-menu and loader archives before preparing these
values. Native regression and the 44 focused FPV checks pass. First Person code
and archives are unchanged. Each game session still requires Engine camera
bridge On/APPLY then Off/APPLY while FPV is disabled before enabling it.

Publication completed through the sealed release workflow at feed commit
`89c983d5b02c7e91bd6b530668044942dd12be4f`. All hosted asset sizes/digests,
the downloaded launcher, all three API and public raw feeds, and the README
Latest download link are verified. The packaged 1.7.3 selector passes all 96
states; the original 1.6.3 reader accepts its compatibility feed and offers 1.7.3.
The complete Empire roster remains included. The owner's private development
feed and installed game files were left in place. Mission and AT-TE gameplay
acceptance remains open. See the [pack notes](releases/pack-2026.10.05-r20.md),
[launcher change](releases/launcher-1.7.3.md), and
[public verification](releases/pack-2026.10.05-r20-verification.json).

## September 27: Empire equipment parity r18 published

Pack **2026.09.27-r18** reuses launcher **1.7.1**. Empire now includes the complete
90-archive scope/ADS setup and 36 other shared equipment, audio and vehicle
bundles. No asset bytes or URLs change. Clonedivers and its Venator intro remain
identical; clone/Commando voices stay exclusive. Imperial models and battle intro
remain intact. [Scope and validation](releases/pack-2026.09.27-r18.md).
All three public feeds are verified at feed commit `ccc56cd`; the original 1.6.3
reader offers launcher 1.7.1. The live pack passes all 32 mode selections, source
hash checks and resource overlap checks. Gameplay remains unverified.
[Public verification](releases/pack-2026.09.27-r18-verification.json).

## September 27: launcher 1.7.1 / Empire intro r17 published

EmpireDivers receives the requested Helldivers vs Star Wars intro with matching
audio, a trimmed black tail and short silent logo replacements. Clonedivers keeps
the Venator intro exactly. Covenant and SAI E-11 sound/blue bolts are retained.
All 912 Bink frames decode offline using the installed game's decoder; 16 mode
combinations pass. The original 1.6.3 reader accepts the compatibility projection
and offers the launcher update. Native and publication workflow tests pass.
The new launcher polls for updates and preserves app metadata during profile-feed
fallback. Three feeds published together after hosted-asset verification (feed
commit `baad7aa`); the Latest executable and all six new intro assets have been
downloaded and hashed. Gameplay remains unverified.
[Release notes](releases/v1.7.1.md),
[public verification](releases/v1.7.1-verification.json).

## September 26: SAI sound and blaster bolts published in pack r16

Launcher **1.7.0** is unchanged. Pack **2026.09.26-r16** adds LAS-12 SAI E-11
firing sound and blue Battlefront-style blaster bolts to Clonedivers and
EmpireDivers, with either profile and Covenant setting. Gun model unchanged.
One new 2,266,656-byte asset; no existing resource collisions. All native tests,
16 SAI selection checks and Full/Lighter source hashes pass. Publication completed
through the sealed workflow (feed `7fb1c44`); the public asset was downloaded and
re-hashed, both feeds verified, and 1.7.0 remains Latest. Gameplay is unverified
under the owner's release authorization. Installed game files remain unchanged.
[Notes and credits](releases/pack-2026.09.26-r16.md),
[verification](releases/pack-2026.09.26-r16-verification.json).

## September 26: launcher 1.7.0 / pack r15 published

EmpireDivers is a third mode with Imperial armor, Star Destroyers, gray LAAT,
shared blasters, and repaired Patriot/Emancipator AT-STs. Covenant is independent
and off by default. Native installer round trips, 16 selection checks and model
decoding pass. The owner requested shipping 1.7 without gameplay acceptance;
runtime remains unverified. Published through the sealed workflow (feed commit
`35af359`; [verification](releases/v1.7.0-verification.json)). Hosted assets, both
live feeds, the downloaded executable and the Latest release target are verified.
Installed mods/settings remain unchanged while the game is running.
[Scope, credits, receipts and limitations](EMPIREDIVERS-AND-COVENANT.md).

## September 25: launcher 1.6.3 / pack r14 published (markers removed)

Published through the sealed workflow (feed commit `ff172af`; [verification](releases/v1.6.3-verification.json)).

The owner saw the Spider Droid markers in game, judged they didn't look right, and asked for
them to be removed. r14 is r13 without manifest `patch_318`: no new assets, nothing renumbered,
and the Spider Droid unit falls back to the CIS patch. They rendered in game, so the UV3 layout
change was accepted; there is no other gameplay evidence yet.

## September 24 (late night): launcher 1.6.2 / pack r13 published (voice gap fill)

Published through the sealed workflow (feed commit `0a973e3`; [verification](releases/v1.6.2-verification.json)).

318 silent or Battlefront-clone lines now play Republic Commando or Temuera Morrison recordings,
and voice 4 is labelled "Boss/Clone". Still silent per voice: about 105-121 lines, mostly numbers,
NATO letters, directions and distances, for which no clone recording exists. Built with
`tools/build-voice-fill.py`. [Details](AIM-MARKERS-AND-FIFTH-VOICE.md).

## September 24 (late night): launcher 1.6.1 + pack r12 published (opening logo trimmed)

Published through the sealed workflow (feed commit `b4a7c7c`; [verification](releases/v1.6.1-verification.json)).

The owner asked to publish r12 as **1.6.1**: the launcher is rebuilt with only its version bumped, and
[1.6.1 notes](releases/v1.6.1.md) cover r11 and r12. The earlier pack-only staging `dist/release-ready-r12` is unused.
r12 changes only the opening: Coastlake's end logo is removed. Video 0-75.0 s plus 1.0 s black
(the shot's own fade reaches black at 74.71 s; the logo starts at 75.42 s), 1,824 frames, four-slice
Bink 2; soundtrack 76.0 s with a 74.5-76.0 s fade. Built with `tools/build-pack-candidate.py
--version 2026.09.24-r12` (the generalised r11 tool; it reproduces the r11 manifest byte for byte).

## September 24 (night): pack r11 published (launcher unchanged)

Published through the sealed workflow (feed commit `27dc6d5`; [verification](releases/pack-2026.09.24-r11-verification.json)). Owner-authorized release without a prior in-game boot: pack 2026.09.24-r11 on launcher 1.6.0.
It replaces the opening with Coastlake's Venator fleet animation (four-slice Bink 2, 1080p/24,
82.1 s, plus a PCM English soundtrack; the only header differences from the shipped RC intro
patches are length fields). Boss gains 263 Temuera Morrison fill lines, and Spider Droid eye/vent
markers ship as manifest `patch_318` (option `droids`). Inputs: `tools/build-r11-candidate.py`
→ `dist/release-r11-inputs`; notes: [pack r11](releases/pack-2026.09.24-r11.md). In game still
pending: opening playback, Boss fill lines, markers, and the unexplained exit-time crash dump of
the 19:55 session (access violation in `helldivers2.exe`, written just after settings save).

## September 24 (evening): marker candidate installed locally; fifth voice blocked

Spider Droid eye/vent marker candidate v4 passes independent Filediver validation: 28/28
original primitives intact, markers skinned to `turret` (eye) and `boss` (vents). It is
installed locally as `9ba626afa44a3aa3.patch_304` for a gameplay test, with a receipt. It is not
in any feed. A fifth selectable voice cannot be added with asset patches: the game has exactly
four voice identities, defined in protected executable data. The owner kept Boss and asked
for Temuera Morrison clone lines to fill his gaps: 263 Temuera recordings now cover calls
that played Battlefront clone lines or silence. That is installed locally as additive
`patch_305`. Markers and Boss merge await one gameplay session; neither is published.
Details: [markers and fifth voice](AIM-MARKERS-AND-FIFTH-VOICE.md).

## September 24: 1.6.0 / r10 published

The combined roster, ADS repair, expanded voices/armor, droid toggle, JohnsonPotatoMode,
vehicle replacements, Guard Dog cleanup and optional performance sharing are published
in launcher 1.6.0 / pack 2026.09.24-r10. The owner explicitly approved including the
experimental Supply FRV mesh port and Watcher probe loop. Their gameplay checks remain
open. Camera experiments remain excluded; eye/vent markers are unfinished.

Startup passed on today's installed build 25480438 (7.1.1). All 65 rebased banks,
English text and the Watcher bank are byte-identical to the audited 7.1 sources.
All native tests, 16 option/profile combinations and the telemetry sampler passed.
Publication completed through the sealed release workflow. GitHub asset sizes and
SHA-256 digests, the downloaded launcher, latest-release target and both public feeds
were verified. This machine now uses release 1.6.0/r10 and the public feed; the desktop
shortcut no longer starts a preview server. Performance enrollment was preserved.
Older dated sections below are historical snapshots.

Details: [1.6.0 release notes](releases/v1.6.0.md).

## September 24: shutdown hang reproduced with manual Steam

Steam PID 21500 was started manually and measured outside any Windows job, with
an unrestricted token. HD2 PID 17592 and crash helper PID 11564 both exited with
code 0 and signaled handles, but Steam retains `Running=1`. No new 114 appears in
this session's launch records. Steam is left open; no game/pack settings changed.
This rules out automation job inheritance as a necessary condition for the exit
tracking hang, while leaving the separate error-114 hypothesis unresolved.
Evidence and interpretation: [GameGuard investigation](GAMEGUARD-INVESTIGATION.md).

## September 23: Steam stopped; GameGuard history reviewed

User's Steam Stop attempt stalled. Ended Steam PID 6412 at their request and
verified Steam and HD2 are absent. No automatic restart. Current settings retain
FOV 85 and 1,133 active pack files; camera loader/probe and rejected cutaway remain
absent. See [GameGuard investigation](GAMEGUARD-INVESTIGATION.md) for the evidence.

114 predates the camera work, persisted with FOV 55 and zero active mods, and
FOV 75 later worked. Today's strongest lead is Steam startup context/state:
manual Steam boot worked both vanilla and through Clonedivers. Current read-only
measurements show approved automation shells in a Windows job while Explorer and
the working launcher are outside jobs; the failed Steam job/token was not captured.
This is a hypothesis, not an established internal cause. A controlled manual /
automated / manual Steam comparison with fixed files is prepared but not run.

The latest Steam hang followed normal exit code 0 from both game and crash helper;
the historical browser-helper explanation does not account for this latest run.
No pack/public release/security changes were made during the review.

## Current local mode: Clonedivers launch confirmed; Steam exit tracking stuck

The launcher restored `2026.09.23-player-preview3` Full and recorded verification
at 21:35:53 on September 23. All 1,133 patches are active again, `mods_off` is empty,
and all six camera diagnostic/loader files remain absent. Steam PID 6412 was
manually started at 21:35:16 and has been left alone. The user confirms launching
through Clonedivers worked well, then HD2 closed and Steam remained stuck on Running.
Windows handle queries establish HD2 PID 6844 and crash-helper PID 13548 both exited
with code 0 and signaled process handles (`WaitForSingleObject(...,0)=0`). Steam
still reports `Running=1`. This is stale Steam tracking, not a live game/helper.
Asked the user to try Steam's Stop button before another client restart. Do not
repeat the mod restore or automatically restart Steam through agent tools.

## Working baseline: manual Steam startup succeeds

The user confirms HD2 launched successfully after opening Steam from Windows
Start and launching the game from the library, with all mod patches parked.
Preserve this manually started Steam session; do not restart Steam from agent
tools. This implicates launch context/state, but does not prove which inherited
process restriction or other condition caused 114. No further GameGuard repair
or compatibility relabeling is warranted on this evidence.

Next: once the user closes the successful game, restore Clonedivers through the
launcher and retest using the same manually started Steam session. The combined
pack and Lua camera probe have not yet passed this comparison. Keep the probe out.

## Startup isolation: all mods parked, GameGuard still fails

All 1,133 pack files are now reversibly parked in `mods_off`; zero active patch
files remain. The plain-game launch produced GameGuard 114 at September 23 21:24:07.
Following nProtect's folder-refresh instructions, preserved `bin/GameGuard` as
`bin/GameGuard.backup-20260923`; the game downloaded fresh files but again produced
114 at 21:26:32. No protection settings changed. Logs and receipts are local under
`dist/vanilla-startup-2026-09-23/`. Next test: user starts Steam manually from Windows
Start and launches HD2 directly, leaving the mods parked. Camera work is paused.

The separate launcher compatibility prompt compares installed game build 25327279
with pack `gameBuild=24826606`. The candidate records `gameBuildAudited=25327279`
but `runtimeTested=false`. The EXE and game DLL hashes are unchanged. Do not relabel
the pack gameplay-verified merely to hide the prompt. Reconcile build/audit/runtime
metadata when a working baseline and gameplay acceptance are available.

## Local launcher refreshed; Steam revalidation next

At the user's request, refreshed the local install to pack
`2026.09.23-player-preview3` and launcher `1.6.0-preview6`. All 1,133 Full-profile
pack files already matched; no asset replacement was needed. The desktop shortcut
was still opening public launcher 1.5.0. It now runs `tools/start-local-preview.ps1`,
which starts/verifies the loopback feed before opening the hash-verified preview
in `dist/local-current/`. Both initial feed startup and reuse were checked, including
the shortcut's Windows PowerShell host. Previous shortcut and install receipts
are preserved in `dist/local-refresh-2026-09-23/`.

User will revalidate Helldivers 2 in Steam next. No game launch requested during
this refresh. Camera probe/loader remain removed; original AT-TE meshes retained.
Public launcher/feed are unchanged. GameGuard 114 remains unresolved.

Steam's subsequent false "running" state was cleared by a graceful client restart
without launching HD2. No game process remained; Steam's per-app registry state
reported `Running=0`, `Installed=1`, `Updating=0`. Its console log also revealed the
earlier direct administrator attempt had redirected into a pending `ShowGameArgs`
prompt, so that attempt is not evidence of a further GameGuard failure. Ready for
the user's Steam revalidation.

## AT-TE runtime probe removed; baseline launch blocked

The camera issue also occurs at regular aspect ratios. A read-only Lua capability
probe and Bingus Shared Loader v16 were tested locally in additive patch slots
304/305 and have now been removed, with all six files verified absent. Existing
pack assets are unchanged. Build fingerprints and package
checksums match; seven offline LuaJIT probe cases passed. The latest launch hit
GameGuard 114 even after the user's reboot and produced no probe log. After
removing the diagnostic and gracefully restarting Steam, the original pack also
hit 114 at 20:53:52. A subsequent clean baseline reboot also hit 114 at 20:57:21.
Arrowhead's signed GameGuard uninstall/reinstall utilities completed with exit 0,
but the next baseline launch still hit 114 at 21:01:11. A one-time administrator
launch was approved and started (PID 20040), then exited; its user-visible outcome
is unconfirmed. No new Steam error entry or matching Windows crash event was found.
The user chose a local launcher refresh followed by Steam revalidation instead of
further launch retries. Camera/vehicle APIs remain unverified;
do not reinstall the probe yet. No permanent compatibility/security setting changes
and no team release. See
[camera investigation and exact diagnostic removal](AT-TE-CAMERA.md).

## AT-TE cutaway rejected / baseline restored

User gameplay feedback: no improvement inside the vehicle and excessive exterior
removal. The cutaway trial is rejected. Restore the prior local pack
`2026.09.23-player-preview3`; verification lives under
`dist/walker-cutaway-2026-09-23/rollback/`. Launcher `1.6.0-preview6` remains current,
including the hidden mod toggles in regular Helldivers. The cutaway is not a
release candidate; its earlier structural checks are not gameplay acceptance.
No cause has been established for the reported crash or occupied-view behavior.

## September 23 AT-TE cutaway trial

Local `1.6.0-preview6` hides mod option controls in regular Helldivers; returning
to Clonedivers restores the saved choices. Native tests and both mode previews
passed. An unavailable old texture preference falls back to Full when entering
a modded mode, avoiding a hidden-control dead end.

`2026.09.23-atte-cutaway1` is the new local visual experiment, opening the rear
central hull across all four AT-TE variants and visible detail levels. Only
mesh index lists/counts change; physics, rigging, shadows and unrelated assets
are unchanged. See [cutaway details and rollback](AT-TE-CAMERA.md).
The local install receipt and verification are under
`dist/walker-cutaway-2026-09-23/local-install/`; new feed port 8768.
Pilot visibility and gameplay validation remain pending. Public release unchanged.

## September 23 launcher cleanup

Local launcher `1.6.0-preview5` removes the Delta Squad and Walker weapons controls
from the combined roster and enforces both features during file selection, even
when older saved flags are false. Droid skins remains independent. One
**JohnsonPotatoMode™** On/Off control replaces Full/Lighter; it currently selects
the existing full-resolution streaming profile, not the old experimental 512px
candidate. Help text is shorter and retains the Brawny requirement.

Native tests, all 16 stale-flag/profile/droid combinations, release build, and
rendered launcher preview passed. Build/preview are under
`dist/launcher-cleanup-2026-09-23/`. No new game assets or public release.
See [AT-TE findings](AT-TE-CAMERA.md) for cutaway versus invisible-body limitations;
no camera/mesh experiment has been installed.

## September 23 automatic performance collection

The collector is deployed in Goode Works at
`https://clonedivers-telemetry.goodecraft.com/`, with a dedicated D1 database,
private R2 bucket, 90-day lifecycle/cleanup and separate owner/invitation secrets.
Production tests using the launcher client pass enrollment, compressed upload,
duplicate retry, private readback and revocation. A clearly labeled self-test
contains actual hardware and collector-process samples, not gameplay.
The local `1.6.0-preview4` launcher is enrolled as Owen; its first automatic report
arrived. It temporarily uses the workers.dev alias because the local DNS resolver
still caches the custom hostname's pre-creation NXDOMAIN. Public DNS and custom
domain TLS/health are verified. Owner credentials are DPAPI-encrypted in AppData,
outside the repository. See [collection status](AUTOMATIC-PERFORMANCE-REPORTS.md).
The Windows FPS-permission retry succeeded and group membership was verified.
A Windows sign-out/sign-in is still required to refresh the user token.
Live-game frame capture and weak-PC overhead checks remain open. Public launcher
1.5.0/r9 is unchanged; the collector deployment is live but no team update shipped.

## September 23 vehicles and local session logging

The newest local candidate is `dist/vehicle-update-2026-09-23/feed/manifest.json`
(`2026.09.23-player-preview3`). It adds the Falchion Bastion, an experimental TX-130
Supply FRV geometry port, and restored spider weapons under **Walker weapons**.
Eye/vent markers remain unresolved; no original-War-Strider fallback was applied.
All 16 selection checks pass. Launcher `1.6.0-preview2` adds bounded local session
observations and a Save report action; native and diagnostics tests pass.
See [details and limitations](VEHICLES-AND-CLIENT-LOGGING.md). Public 1.5.0/r9 is unchanged.
Installed locally and byte-verified: 1,133 Full files with Delta/droids/walker weapons
on. The loopback feed serves this newest candidate; rollback/install receipts are
in its parent directory's `local-install/` folder. Gameplay acceptance remains open.

## September 23 QA follow-up

ADS passed user testing. Cannon visibility remains unconfirmed. A follow-up local
candidate adds qualified Commando item names, expands the mixed clone roster from
7 to 15 equipment groups, and stages a probe-audio transfer from Guard Dog to one
Watcher loop. All 16 option/profile combinations and serialized resource checks
pass. Watcher playback/stop behavior and added armor visuals require gameplay QA.
See [follow-up details](PLAYER-QA-FOLLOWUP.md). Public 1.5.0/r9 is unchanged.
The follow-up is installed locally and all 1,124 Full-profile files are verified.
The loopback server now serves `dist/player-followup-2026-09-23/feed/`.
Rollback receipts are under that follow-up directory's `local-install/` folder.

## HD2 7.1: rebuilt candidate ready for gameplay acceptance

Local test installed September 23 at 21:21 UTC after user authorization. All 1,124
Full-profile files are byte-verified with Delta, droids and walker cannons enabled.
Steam launch requested; gameplay outcome is pending. Previous replaced files are
preserved in `mods_old`; settings, prior receipt, baseline manifest and install
journal are under `dist/player-update-2026-09-23/local-install/`. The loopback feed
on port 8767 serves `feed-7.1-final/`; local settings point there for test toggles.
Public 1.5.0/r9 is unchanged. Use the staged preview launcher during this test.

The [7.1 rebase](HD2-7.1-COMPATIBILITY.md) is complete in staging. Both voice presets
retain all 3,246 current English keys, restoring the 287 missing entries. The audio
rebuild refreshes 70 bank occurrences across 55 bundles, including three later
weapon-bank overrides, plus all four RC banks. Current routing/properties and
new-only embedded samples are retained; all 1,525 expanded RC streams are unchanged.
Serialized audio/provenance checks and all 16 selection combinations pass.

Use `dist/player-update-2026-09-23/feed-7.1-final/manifest.json` with the existing
`launcher/Clonedivers.exe` preview. Earlier `feed/`, `feed-7.1/` and partial audio
stages are superseded. This candidate is now installed locally, not published. In-game
ADS, armor, interrupted voices and sustained-fire checks remain required.

## September 23 combined player update — local test candidate

`dist/player-update-2026-09-23/feed-7.1-final/manifest.json` now combines the scope candidate,
shared clone/Commando armor roster, four independent Commando helmet targets,
expanded Delta voices, regular clone voice preset, droid switch and original
Factory Strider/MTT cannon visibility switch. Seven additional legion styles have
independent material/texture IDs on audited equipment groups. The armor source's
intended Body Expansion → Material Reset load order is restored.

Full and Lighter roster variants are built and verified without reducing texture
resolution. Native launcher tests and all 16 selection combinations pass; the final
launcher preview is visually checked. A self-contained local preview launcher is
under `dist/player-update-2026-09-23/launcher/`. No installed game files or public
release feeds changed. Gameplay acceptance is still required, particularly ADS,
material loading, four helmet choices, cannon alignment and weaker-PC memory.
War Strider weak-point geometry is not fixed by the cannon option.

The machine now has Steam build 25327279. Updated Filediver v0.7.53 equipment
definitions retain the four unique helmet targets (411 kit records vs 402 cached).
The current game archive catalog contains all 90 scope targets. Neither check
establishes runtime compatibility. See [the detailed candidate notes](PLAYER-CUSTOMIZATION-UPDATE.md).

## September 20–22 local follow-up

The [player customization update](PLAYER-CUSTOMIZATION-UPDATE.md) records the new
ADS report, optional droid skins, aiming-point request, clone variety and shared
Commando helmet mappings. Droid-toggle UI and a zero-new-asset candidate pass local
tests. The user clarified widespread missing/blurry ADS and enemy weapon/weak-point
visibility, and supports a mixed clone/commando equipment roster. Asset work and
gameplay validation remain pending.
The [local RC audio review](RC-AUDIO-REVIEW.md) processed all 3,988 distinct Delta
recordings with free local transcription, followed by an independent caption pass
for shipped and flagged clips. It records uncertainties and additional Boss candidates;
it has not changed voice slots, audio levels, or shipped mappings.
The [September 23 RC voice expansion](RC-VOICE-EXPANSION.md) is built in staging:
496 distinct recordings across 1,525 mapped entries, up from 322 across 1,488.
Source, actor, fallback and archive checks pass. In-game playback and Boss volume
balancing remain pending. No follow-up changes have been installed or published;
the release below remains live.

## September 13 release: launcher 1.5.0 / pack 2026.09.13-r9

This release adds independent Full/Lighter selection before installation, quieter
cached mode switches, offline cached metadata, explicit repair and diagnostics,
installation receipts, exact-target recovery and bounded resumable downloads.
Commandodivers help states the Brawny body-type requirement.

The r9 profile feed reuses the existing tested r8 assets in all four combinations
of Clonedivers/Commandodivers and Full/Lighter. Players keeping their selection
need only the launcher update. The format-2 compatibility feed retains pack r8
and advertises app 1.5.0; the new launcher reads the format-3 r9 feed. Both feeds
are published together after hosted assets and the public executable are verified.

The final release inputs are under `dist/release-final/`; its `staged-verified/release.json`
records publication completion and the feed commit. Earlier stages containing
additional RC streaming assets are superseded and must not be published.

## Historical Steam release notes

The remaining sections describe the September 2026 Steam release. Use the [Forge guide](FORGE-MIGRATION.md) and [Forge publishing sequence](PUBLISHING.md) for the separate HellForge installation.

### Validation and performance limits

- Native launcher suite passes; profile, diagnostics, release, builder and recovery
  fixtures pass. The new launcher preview was rendered and visually inspected.
- All four final mode/profile sets retain their existing asset names, sizes and
  hashes. The profile migration requires zero new game-asset uploads.
- The user confirmed normal visuals during the local shadows and distant-detail
  geometry trials. Their combat captures do not establish an FPS improvement.
  Original geometry was restored. See [trial results](PERFORMANCE-TRIAL.md).
- Additional RC texture streaming passed byte-for-byte payload and container
  checks, but a live startup/visual check was blocked by a stale GameGuard process.
  Windows elevation consent was canceled; no protection bypass or reboot was used.
- Additional RC streaming, reduced-resolution profiles and mesh experiments remain
  private. None is included in r9. Weak-PC performance remains unproven; this
  launcher release does not claim a gameplay FPS improvement.

### Existing game content

- Modes: **Helldivers**, **Clonedivers**, **Commandodivers**. Commando help starts
  with “Delta Squad is elite.” Scope removal is included in both modded modes.
- The full RC opening picture and dialogue were confirmed in game.
- Voices are selected manually: 1 Sev, 2 Fixer, 3 Scorch, 4 Boss. Armor does not
  automatically route audio. The named voice menu was confirmed visible.
- Original Delta body replacements remain; players unlock their chosen body.
  Four starter B-01 helmets map to the same character order. Use **Brawny** body
  type: the user confirmed this resolved the reported missing Commando bodies.
- Host FOV is 85, independent of pack modes, and was present during the local
  combat captures. Actual camera pullback remains unresolved and paused by choice.
- Four starter helmet appearances, hearing all four character voices from another
  player, and reinforcement/fallback behavior still need multiplayer acceptance.
  See [playtest](PLAYTEST.md). Hash checks do not establish multiplayer behavior.

### Build state and recovery

The complete deployment report includes all 34 RC-only files. Deployment and
variant receipts bind the recipe/report to exact hashes. The verified existing
Lighter source is `dist/pack-optimized-current`. Voice source hashes, dependency
versions and encoding settings are in [build inputs](../build-inputs/rc/README.md).

Use [the publishing workflow](PUBLISHING.md) for future releases. Never overwrite
or delete old content-addressed asset releases: current manifests reuse them.
The deeper [player investigation](PLAYER-UPDATE-INVESTIGATION.md) preserves the
architecture findings and experimental history.

To return to vanilla, close the game and choose **Helldivers**. To undo personal
FOV changes, edit only `vertical_fov` with the game closed; do not restore an entire
old settings file over newer preferences. Prior backups remain under
`dist/release-1.4.1/` and maintenance evidence under `dist/maintenance-review/`.
