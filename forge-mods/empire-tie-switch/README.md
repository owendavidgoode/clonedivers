# Star Wars Per-Attack Air Wing — Empire TIE & Republic Air Wing (v0.4.5)

After a mission change, the next aircraft package check now retries if the ownership table is temporarily unavailable. Renderer visibility alone cannot confirm ownership.

## Private E-Web visual

On build 25480438 the E/MG-101 has a dedicated visual row (83). With the optional Empire patch from `tools/empire-forge/build_eweb_visual.py`, the bridge verifies the model, loadout, two materials and both particles. It redirects one exact green effect reference to a private red copy. The package retains all original dependencies. No shared palette is changed. The bridge clears its edit if the staged files change between missions, ownership is lost, or the mod unloads. Clones and older Empire appearances retain their original references.

The asset and bridge checks are offline qualification. Check the log for the verified effect and compare E-Web and ship effects in a private session in daylight, darkness, clouds and storms before approval.

HellForge SDK 16 (compiled cleanly against SDK v20 with `-std=c11 -O2 -Wall -Wextra -Werror`), Helldivers 2 Steam build `25480438`.
Client-only (`gameplay: false`, `coop: per-player`) code driver supporting both **EmpireDivers** (`r57`/`r58`) and **Clonedivers** (`r28`/`r29`) across all 5 performance texture tiers (`full`, `lighter`, `reduced1024`, `reduced512`, `potato256`).

## What v0.4.2 Adds

Updates the four Empire aircraft UNIT part-0 pins for the r57/r58 close-range LOD repair. All five tier columns use the exact r57 pin receipt. The Clones r28/r29 `clone_eagle_assets.h` is unchanged byte for byte. No aircraft routing or residency behavior changes.

Validation: 8,246 strict C11 checks; `--scan` passes for the actual r57 lighter closure and all five complete Clones r28 folders. The other four Empire tiers have their exact aircraft pins updated, but complete `--scan` validation requires their missing texture companions. Synthetic tier-table/coherence tests are included in the C11 suite.

## Existing behavior

1. **Dual-Pack 5-Tier Closure Gate (`asset_gate.h`, `assets.h`, `clone_eagle_assets.h`):**
   - Automatically detects and SHA-256-verifies either the **EmpireDivers r66** 165-part (legacy 135-part) TIE Fighter / TIE Bomber closure (`TIE_PACK_EMPIRE`) or the **Clonedivers r48** 101-part Republic air wing closure (`TIE_PACK_CLONES`) across `[0]=full`, `[1]=lighter`, `[2]=reduced1024`, `[3]=reduced512`, and `[4]=potato256` (`TIE_ALL_TIERS_MASK = 0x1Fu`).
   - Enforces cross-part texture-tier coherence, non-ambiguous archive ownership, and runtime `AssetsUnchanged()` file-handle verification. Fails closed with zero crashes or partial edits if any staged archive payload differs by even 1 byte.
2. **Per-Attack Aircraft Routing (`empire_tie_switch.c`):**
   - **EmpireDivers (`TIE_PACK_EMPIRE`):**
     - `strafe`, `110mm` -> `TIE_FIGHTER` (`0xf62538008a0edc18`)
     - `airstrike`, `500kg`, `cluster`, `napalm`, `smoke`, `gas` -> `TIE_BOMBER` (`0x81787742b65c43f4`)
   - **Clonedivers (`TIE_PACK_CLONES`):**
     - `strafe`, `110mm` -> `CLONE_FIGHTER` (`0xfb909f602a347374`, ARC-170 Starfighter)
     - `airstrike`, `500kg`, `cluster` -> `CLONE_BOMBER` (`0x21f2f1745df2d0b9`, BTL-B Y-Wing Bomber)
     - `smoke`, `gas`, `napalm` -> `CLONE_GUNSHIP` (`0xfe2802e03035e982`, LAAT/i Republic Gunship)
3. **Direct `eagle_base` (`0x2C26BC4C6592FA14`) Residency Fallback (`package_pin.h`):**
   - Calls `hf->load_package(mod, 0x2C26BC4C6592FA14ull)` first.
   - When `kRefPackages` omits `0x2C26BC4C6592FA14` and returns `0`, verifies all four build `25480438` 32-byte code pins (`game.dll` `0x12FE350` `RefcountedPackageRequest`, `0x12FE680` `ArePackagesIdle`; `helldivers2.exe` `0x321330` `has_loaded`, `0x60DA80` `find`), checks `< 75%` refmap headroom at `[game.dll + 0x347CEB0]`, acquires/holds `0x2C26BC4C6592FA14` on the game thread, and confirms residency in `helldivers2.exe` (`0x1A10208 -> +0x400 -> +0x208`).
4. **4-Player Concurrent Eagle Sortie Tracking (`TIE_MAX_SORTIES = 16`):**
   - Correlates `HF_ON_STRATAGEM` throwers against `PlayerManager` slots `0..3` with `HF_ON_SPAWN` delivery spawns, prunes expired sorties on TTL / mission exit, and clears bridge edits cleanly in `hellforge_mod_unload`.

## Offline Build & Verification

`build-offline.ps1` compiles `empire_tie_switch.dll` and `tie_test.exe` using the offline Zig toolchain and SDK v20 headers with `-std=c11 -O2 -Wall -Wextra -Werror` (touching zero live `HellForge` directories), runs the C11 regression suite, scans the prepared r57 lighter closure and all five Clones r28 tiers, and packages the deterministic `ModPackage.Create`-compatible `.zip`.

The assignment build root is `D:\ClaudeWork\swarm-packs\empire-r58-visuals\tie-build`. Run `prepare_tie.py` in the parent output directory first. It verifies all 135 r57 lighter closure parts against the pins and creates independent test archives. The ZIP is the source ModPackage; the separately compiled DLL is retained alongside this README.
