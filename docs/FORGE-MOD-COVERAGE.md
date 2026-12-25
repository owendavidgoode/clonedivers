# Clonedivers Forge Mod Coverage and Pinned Preset

## Clonedivers 2.6.0

Use the [r31 preset](https://github.com/owendavidgoode/clonedivers/blob/main/docs/forge-preset-build25480438.json) for the 19 downloads, three bundled mods, sources and load order. The default Squad Match Code is `r31-85d9`. See the [upgrade guide](https://github.com/owendavidgoode/clonedivers/blob/main/docs/FORGE-MIGRATION.md) for Clones r54, Empire r72 and the current verification limits.

## Historical r18 candidate

This earlier work targeted shared gameplay `build25480438-r18`, Windows
`2.3.2`, Linux Forge `0.12.1`, Clones `r27` and Empire `r56`. Chaos `0.5.42`
was integrated and passed native and managed checks. See the [December qualification record](maintenance/2026-12-04-release-qualification-current.md).
The observations below describe the earlier candidate.

Solo D12 admissions use known-living primary counts, actual requested quantities
and conservative promises for pending reinforcements. Authoritative co-op D12
uses raw recognized counts and current promises; dead/unknown entities and late
original cargo remain limitations. These changes preserve capacity and authority
guards. Virtual theater strength is separate from rendered or living enemies.
The optional far-enemy recycler now requires positive current death evidence;
cleanup7 diagnostics do not change cleanup's own removal decisions.

Windows observations establish bounded aircraft notices, cargo deliveries,
equipment and fleet behavior. The latest native D12 mission failed at 15:31;
high-difficulty completion, sustained mature 80/10/10 balance, current co-op
reliability and all individual aircraft impacts remain unqualified. FX12 bank
metadata is corrected and authored lifecycle output was recorded on Windows;
perceived audibility, controlled impacts and Linux audio remain open. Native
Linux gameplay follows shipping through Ethan's feedback. The unsupported
experimental flier remains excluded.

## Historical r13 inventory and claims

The following r13 snapshot is retained for provenance. Its old versions, slot
counts and qualification statements do not describe the current r18 candidate.

The `build25480438-r13` preset (`Clonedivers/Resources/forge-gameplay-build25480438-r13.json`,
integrated in Windows `2.2.0` / Linux Forge `0.11.0`) consists of three official bundled
HellForge mods, **9 required gameplay downloads** (`7,994,731` bytes / `~7.62 MiB`),
**9 optional SDK-16 defaults** (**8 client-only** `gameplay: false` + **1 host-authoritative
gameplay** `gameplay: true`, totaling `547,382` bytes), and one selected appearance pack
(`Clones 2026.11.25-r23` or `Empire 2026.11.25-r52`; Regular has none), for **22 active
mods** in Clones or Empire (`21` in Regular) when all defaults are enabled. The launcher
obtains all **18 downloads** (`8,542,113` bytes / `~8.15 MiB` total before appearance
assets) automatically on setup with archive SHA-256 verification, official `HellForge.Cli`
content-hash (`mod-hash`) checks, and atomic rollback on failure.

Because `hf-mod.com` ended public mod hosting on **19 November 2026**, `build25480438-r13`
contains **zero `hf-mod.com` URLs**:
- **4 permissive (`0BSD` / `MIT`) runtime mods** (`Vanilla Plus Megapack 0.2.1`,
  `Operation Reroller 0.1.6`, `Shared Callback Manager 0.1.0`, and SDK-16 host-gated
  `Faster Corpse Cleanup 1.0.6-clonedivers.2` + optional `Dedicated Melee Slot 1.5.2-clonedivers.3`)
  and **2 owner-permitted MP-hardened SEAF compatibility packages**
  (`Heavy SEAF Presence Everywhere 1.2.0-clonedivers.6`, `SEAF Squad Stratagems 0.1.4-clonedivers.3`)
  download from pinned GitHub Releases on `owendavidgoode/clonedivers`.
- **3 required data/loader archives** (`Bingus Shared Loader - v20`, `Smarter SEAF 1.0.4`,
  `Smarter Guard Dogs & Sentries 5.2.0`) download directly from their authors' official
  GitHub Releases (`All rights reserved` Th3chef archives are never mirrored or reuploaded).
- **8 project-owned SDK-16 mods** (`lego-compact-leaf-writer 0.2.3`, `empire-lego-yoda 0.2.2`,
  `empire-atst-writer 0.2.4`, `empire-tie-switch 0.3.2`, and `chaos-invasions 0.4.0` on
  `forge-mods-2026-11-26`; `clean-exit 0.2.1` and `starwars-localization 0.1.1` on
  `forge-mods-2026-11-25`; and `empire-camera-pullback 0.1.4` on `forge-mods-2026-11-23`)
  have full C11/C++20 source under `forge-mods/`.

See [SEAF compatibility permission](SEAF-COMPATIBILITY-PERMISSION.md) and
`Clonedivers/Resources/forge-gameplay-build25480438-r13.json` for exact sources, hashes,
versions, load order, and options.

All 9 optional defaults are enabled once on fresh `r13` setup. When upgrading from an earlier
catalog (`r4`–`r12`), enabled prior-catalog defaults upgrade automatically to their `r13`
versions (`lego-compact-leaf-writer 0.2.3`, `empire-lego-yoda 0.2.2`, `empire-atst-writer 0.2.4`,
`empire-tie-switch 0.3.2`, `dedicated-melee-slot 1.5.2-clonedivers.3`, `chaos-invasions 0.4.0`,
`clean-exit 0.2.1`, `starwars-localization 0.1.1`, `empire-camera-pullback 0.1.4`) while preserving any explicit player opt-outs or removals.
Superseded required IDs (`chef.smarter-seaf` `1.1.0`, standalone `Mod Options Menu v1.2.1`,
and `local.clonedivers-mine-boundary` `0.1.1`) are disabled automatically during setup.

## Gameplay and Client Mod Inventory (`build25480438-r13`)

| Candidate | Owner state and decision | Dependencies / acquisition / redistribution |
| --- | --- | --- |
| HellForge Editor 0.4.2, Hell Forge Difficulty 0.16.1, Vanilla Plus 0.2.0 | Enabled, initialized; bundled pinned baseline | Obtained through official HellForge `0.4.0-beta`; launcher package excludes engine and bundled mods. VP coexists cleanly with `Vanilla Plus Megapack 0.2.1` (which auto-defers overlapping modules when `skyeshade.vanilla-plus` is enabled). |
| Shared Callback Manager 0.1.0 (`local.hf-shared-dispatcher`) | Required in `r13` (`gameplay: true`) | Author `enochlophobianumerophobia`; permissive `MIT` mirror on `forge-gameplay-build25480438-r5` (`105,845` B, SHA-256 `543c4f205cde3d4bc7846277c43365f6bd956c62f492effb9b219ecf2e0b5529`, content hash `46adab6cef76bb338aac609ac70bce3b458a4ed010ee633f4a40c772c8127f60`). |
| Operation Reroller 0.1.6 (`local.operation-reroller`) | Required in `r13`; host-gated (`HF_SESSION_JOINER` blocked + demotion cleanup) | Author `enochlophobianumerophobia`; permissive `MIT` mirror on `forge-gameplay-build25480438-r5` (`1,792,536` B, SHA-256 `c085587ab32fe27970884dac03df1898496ecd0b633e201830a1c038616d9ebd`, content hash `71c1ea6214fb45c7f390d3d566103754f8d2b6224d84e5473945690a4d455842`). |
| Faster Corpse Cleanup 1.0.6-clonedivers.2 (`local.faster-corpse-cleanup`) | Required in `r13`; SDK-16 host-gated `HF_SESSION_JOINER`-safe build (`2,048`-wreck BSS snapshot fixing `>128` shutdown cliff, O(1) `4,096`-slot hash table, binary search `cc_targets`, 4-tier `0.0s` ULTRAKILL Emergency Turbo-Reaper @ `16/frame`) | Author `enochlophobianumerophobia`; permissive `MIT` SDK-16 build (`forge-mods/faster-corpse-cleanup`) on `forge-mods-2026-11-26` (`77,039` B, SHA-256 `aa3b3ad8779f64222427ba5387c796faa8c00f1d9e040bfec666fb90fab0544b`, content hash `568da059ce84d1e0b62a01ae275c3a970aa1a24ecd57e8ae123d209c0d3dee59`). Replaces unguarded upstream `1.0.6`. |
| Vanilla Plus Megapack 0.2.1 (`cowboybingus.vanilla-plus-megapack`) | Required in `r13`; fixes HF `0.4.0` startup crash; includes native Mod Options Menu 1.2.1 & Mod Bindings Menu 2.3 + 23 guarded QoL modules | Author `CowboyBingus`; permissive `0BSD` mirror on `forge-gameplay-build25480438-r5` (`794,057` B, SHA-256 `5fbbd10e5bca3fe7e1ac226dbb5a2501833eb4adc81c924d1d5dccace49322a8`, content hash `7c470455f012d80b77111ce3ba89fd7e9be3adaeed4d7ecfaf49222bf774ab8f`). Supersedes standalone Mod Options Menu v1.2.1 and Reinforcement Beacons Fixed 4.6.1. |
| Heavy SEAF Presence Everywhere 1.2.0-clonedivers.6 (`local.heavy-seaf-presence`) | Required in `r13`; MP-hardened host-gated build (`10`-arg `ActivateStratagemBeacon`, mission-paused background scanner, cached RW direct writes, `85%` 1-slot Clone Patrol + `15%` 10Hz-sliced Elite squads, `50–220 m` Clone Wars drop zones, fail-closed `1,180`-slot `< 1,024` `GwNav::Bot` headroom gate) | Author `NontoxicKappa`; compatibility archive permitted under owner's written-permission confirmation on `forge-mods-2026-11-26` (`107,679` B, SHA-256 `3ee53f156c4ee1ad6b94429e53df3eddc40fa710d5961089ffa334332e6106b2`, content hash `b8169d52be4692bfd51fecc6ff5442f15b34126997b59a3eb41a863cff259474`). |
| SEAF Squad Stratagems 0.1.4-clonedivers.3 (`local.mod-9fd7880666f6`) | Required in `r13`; MP-hardened (`host()` gates + host-loss state purge) | Author `JohnnyGrease`; compatibility archive permitted under owner's written-permission confirmation on `forge-gameplay-build25480438-r5` (`330,828` B, SHA-256 `22b4ceffb155c540ce1d0124fb74cf00f737432fb97ad643ff29b7908b14310d`, content hash `d14f424ec4cb0b4c4459fe2cdb2408fd1fcb7167b8c39337348a6c7ff1fb8bdb`). |
| Smarter SEAF 1.0.4 (`pack.f7c3abbe-902c-41a7-8183-057a6ab15768`) | Required in `r13`; post-`hf-mod.com` shutdown contingency replacing `chef.smarter-seaf` `1.1.0` | Direct author GitHub release `https://github.com/Th3chef/Smarter-SEAF/releases/tag/v1.0.4` (`915,566` B, SHA-256 `f393a03543642b5360c39dcfeb1c48ef34555126c9109a7ab06841d07feebb3a`, content hash `c7d181a91097a219b97e290d23b15280c84a4f8daedde9d4225ff826913f24f9`). All rights reserved — never mirrored. |
| Smarter Guard Dogs & Sentries 5.2.0 (`pack.6f1d2c8e-5a47-4b93-9e0a-3c7b1f4d8a21`) | Required in `r13`; `Targeting Marker` configured `OFF` | Direct author GitHub release `https://github.com/Th3chef/Smarter-Guard-Dogs-and-Sentries/releases/tag/v5.2.0` (`1,267,063` B, SHA-256 `2ca28c425cffdef1d3e2bc6e7db44ab693ed3670d07e23fe6f332d6274d82cb3`, content hash `a79918ad021806ce2653984002e5f163911a224c3b23225b623c0d338f4bf018`). All rights reserved — never mirrored. |
| Bingus Shared Loader - v20 (`pack.612eaf70-d682-43c7-9efd-16dcc695f977`) | Required in `r13`; LuaJIT dependency of Lua data mods | Direct author GitHub release (`2,604,118` B, SHA-256 `a42e43e7afe520d0ccd23fe25f9ac5d818c00419d9401de51e59553c87866742`, content hash `666a6247b6c9cd47c14fa2a13f9a80e021058fc085a1704049a5853f3c5c6954`). `0BSD` source plus upstream resource notices. |
| Clonedivers Clean Exit 0.2.1 (`clonedivers.clean-exit`) | Optional default (`gameplay: false`); suppresses `+0x626296` teardown faults AND detects In-Game Esc menu (`!IsWindow`) / loop-stopped `WM_CLOSE` quits via `WH_CALLWNDPROC` + `WH_GETMESSAGE` + `1500 ms` post-window-destruction watchdog (disarmed if gameplay ticks continue; `inplayFaultPending` preserves real crashes) | Project-owned SDK-16 C mod (`forge-mods/clean-exit`), targets `forge-mods-2026-11-25` (`8,401` B, SHA-256 `f74153f38726cd440368daf1574c11d2ad4616518a47cf9fb23001d34dd792df`, content hash `0eadc6cc748a4b7d1ef87fbf704fb0bf1c62fd0fdbfe146a09cf161ec3c9b8f4`). |
| LEGO Compact Leaf Writer 0.2.3 (`clonedivers.lego-compact-leaf-writer`) | Optional default (`gameplay: false`, `coop: per-player`); `79` Empire + Clone Compact LEGO garments, scoped per-handle `CoopRetireHandle` eliminating global 5s render probe storms on enemy deaths, fast-gated `RenderRemoveObserved`, `4,096`-slice `CoopScan` | Project-owned SDK-16 C mod (`forge-mods/lego-compact-leaf-writer`), targets `forge-mods-2026-11-26` (`262,122` B, SHA-256 `450cd9900baf936f1a8e9580ae235f2de13cb9746185f6aed1b0edaa0ad1dcc6`, content hash `c0a6c18f7ae5e282c67cb4448bf3a1ccd12f74706c62010feadd26525533e214`). |
| Empire LEGO Yoda Death 0.2.2 (`clonedivers.empire-lego-yoda`) | Optional default (`gameplay: false`, `coop: per-player`); cached Armor kit validation + O(1) hash-indexed `Life` lookup across `30` Empire + Clone Compact LEGO torso visuals with local-only death scream routing | Project-owned SDK-16 C mod (`forge-mods/empire-lego-yoda`; copyrighted audio excluded from git), targets `forge-mods-2026-11-26` (`54,747` B, SHA-256 `f97b33e109bffc9f9c9f77d48a83c7d2b094f30e543f1cf8a1f42b0e7cfbdd68`, content hash `25b9df01a07e94fc79cfb2b820f13f013ccb05a5399048db2fa31e893b37d5af`). |
| Empire AT-ST Film-Scale Leaf Writer 0.2.4 (`clonedivers.empire-atst-writer`) | Optional default (`gameplay: false`, `coop: per-player`); `9.04 m` JFO AT-ST leaf writer across `EXO-45/49/51/55` with pre-resolved 64-slot seqlock `MeshObject` hash filter eliminating `810k/s` `ReadProcessMemory` syscalls & `MXCSR` stalls on non-walker draws + shared-lock `AtstSlotCache` | Project-owned SDK-16 C mod (`forge-mods/empire-atst-writer`), targets `forge-mods-2026-11-26` (`39,723` B, SHA-256 `ad2780b7c4078536644375118a028ebe4bfcfe8e64f2828f29d61c270cc92c58`, content hash `301dc72b264f9f5c129f441415de74f98d1649b88e236c19a53cb7dd31f5964b`). |
| Empire per-attack TIE (lab candidate) 0.3.2 (`clonedivers.empire-tie-switch`) | Optional default (`gameplay: false`, `coop: per-player`); zero-`CreateFileW` mission-time asset guard once armed + 5-tier (`full`/`lighter`/`reduced1024`/`reduced512`/`potato256`) `135`-part lockstep SHA-256 closure gate + 4-player sortie tracking | Project-owned SDK-16 C mod (`forge-mods/empire-tie-switch`), targets `forge-mods-2026-11-26` (`25,501` B, SHA-256 `2269fb9c913f0f3da03fb4ab24be9e1af66599594f49a83d035f167cf53cbefd`, content hash `ef62a3fc3e65ce392ea55d14495eba57e1543b5db28940cac519bf3a4c5eb6df`). |
| Empire & Clone Camera Pullback 0.1.4 (`clonedivers.empire-camera-pullback`) | Optional default (`gameplay: false`, `coop: per-player`); O(1) local subject lookup, AT-TE & `2.28x` AT-ST dorsal-hull clearance, `79` Compact LEGO pins, Havok wall raycast clamping, Proton `+0x1c6900` fallback hook | Project-owned SDK-16 C mod (`forge-mods/empire-camera-pullback`), published on `forge-mods-2026-11-23` (`32,585` B, SHA-256 `b062c013f94adca066328fba4ace29a63668fea821d3587b6adac0594328847c`, content hash `9aee365522984f2cc19344b6be1cdc0ac2cccdac64a776cc9b079ac2d40d99eb`). |
| Star Wars Localization Bridge 0.1.1 (`clonedivers.starwars-localization`) | Optional default (`gameplay: false`, `coop: per-player`); runtime diff bridge across all `14` US English `TEXT` tables restoring Empire & Clone Armory/stratagem/SEAF-free radio VO strings beneath `forge-credits` while protecting `Forge Credits` and `WARBOND LOCKED` | Project-owned SDK-16 C mod (`forge-mods/starwars-localization`), targets `forge-mods-2026-11-25` (`10,577` B, SHA-256 `b0ff55d0464ee6fa3b72693bd04b0bc28384773af04d21740e4e1f5a5ee9ddba`, content hash `1590c83d7907fbc033d62e3a896d2dda2bddc2c935d3e6acd7715d9bf0dc3362`). |
| Dedicated Melee Slot 1.5.2-clonedivers.3 (`vibeslacker.dedicated-melee-slot`) | Optional default (`gameplay: false`, `coop: per-player`); zero-syscall `SpawnReqDetour` pre-filter & clean disarm when unset + single-thread game-tick sync + non-colliding `patch_920` Lua picker | Author `VibeSlacker`; permissive `MIT` SDK-16 build (`forge-mods/dedicated-melee-slot`) on `forge-mods-2026-11-26` (`53,692` B, SHA-256 `3735be44909bc6a6618a9dbb40ddcbb1a3a396b9660ffe7871b36e59c6f2909b`, content hash `380ab571b27b024ee73e2e3718540162f57c78fa8dcc0a5c5851a0b50982ab6c`). |
| Chaos Invasions 0.4.0 (`clonedivers.chaos-invasions`) | Optional default (`gameplay: true`); Level 12 ULTRAKILL `942.0 m` (`2.79 km²`) Clone Wars theater, Havok `8,192`-ragdoll & Wwise `512`-voice uncap, 6-syscall bulk perception hostility, fail-closed `EntityManager` `1,180`-slot / `< 1,024` `GwNav::Bot` governor + active Director valve, role-synced D12 difficulty row, multi-ring battalion spawner + `225` outer virtual laser regiments sustaining `2,000–3,000` theater units | Project-owned SDK-16 C mod (`forge-mods/chaos-invasions`), targets `forge-mods-2026-11-26` (`60,034` B, SHA-256 `16491e6383927965a7c13f314ae5c2842119eb20e36478d830924cc352d3aca3`, content hash `4843ab726823b18d615723341f0ec96bf92fee50a8677e73f929e5539fe4bba1`). |
| Clear Skies 0.5.4 & Simple Armor Passive Picker 1.4.2 | Excluded from public preset | `Clear Skies` bundles `ee6b1ba7e22d71ed.patch_0` not cleared for public redistribution; `Simple Armor Passive Picker` checks `locals == 1` / slot `0` only. |
| Mod Options Menu v1.2.1, Reinforcement Beacons Fixed 4.6.1, Native Smarter SEAF 1.1.0 (`chef.smarter-seaf`), D11 Mine Boundary Fix 0.1.1 (`local.clonedivers-mine-boundary`) | Retired / automatically disabled by setup | Integrated into `Vanilla Plus Megapack 0.2.1`, replaced by GitHub `Smarter SEAF 1.0.4`, or supplied natively by HellForge `engine 0.1.47`. |
| Scope Framing 0.3.5, Captain of the S.E.A.F. 4.5.1, Chaos Divers 1.1.0, Cyberstan Rising 1.0.6, Gameplay Reforged, Pick Your Bots/Bugs/Squids, Armored Overhaul, SEAF Companion, Supreme Command | Conflicting / incompatible — blocked before launch | Detected by `HellForgePreset.IsConflictingAlternative` (`SEAF Squad` conflict, `0.3.0`-only, hostile SEAF, friendly Automatons, single-player only, or vehicle/director collisions). |

## Appearance and Qualification Boundaries (`2.2.0` / `0.11.0`)

- **Clonedivers `2026.11.25-r23` & EmpireDivers `2026.11.25-r52` (`5` texture tiers × `3` enemy skins × `3` Covenant/Squid states):**
  - Both packs support `Full (Ultra)`, `High (Streamed)`, `1024px (Medium)`, `512px (Low / Deck)`, and `256px + Decimated Meshes (Ultra-Potato)` (`potato256`), `All CIS Droids` / `Mixed Bots + CIS Droids` / `Native Automatons`, and `Mixed Covenant + Squids` (default) / `All Covenant` / `Native Squids`, plus **Delta Squad** in Clones and opt-in **Encrypted Death Trooper Voice** (OFF by default) in Empire.
  - `r52` and `r23` eliminate remaining `"SEAF"` audio/subtitle leaks (`591` Whisper-verified VO streams + `14` US `TEXT` tables), repair front-Armory helmet/armor geometry and UVs (`447` Empire `UNIT`s including `RE-1861` ISB Kepi+Visor, Katarn `A-35`/`A-9`/`TG-122`, `JFO:Dagger`, `JFO:ATAT`, `EX-16`, `FS-37`, `DP-53`; `85` Clones `UNIT`s including `B-01` 501st Phase II, `Delta-38` Boss Katarn, `FS-05`, `cha_seaf` 501st NPC), and maintain `100%` `unit_safe()` validation (`palette <= 64`, unique `mkeys`).
- **Historical platform evidence:** Earlier r13 records describe single-PC Windows observations for gameplay, equipment, transitions and clean exit. They do not qualify the current candidate. Unit/simulation suites and Ubuntu `22.04`/`24.04`/`26.04` package checks provide build evidence; separate-PC co-op and native Linux gameplay require their own runtime evidence ([squad checklist](HELLFORGE-SQUAD-ACCEPTANCE.md)).
