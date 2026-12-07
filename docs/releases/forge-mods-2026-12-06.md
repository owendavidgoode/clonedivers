# Forge gameplay updates — December 6, 2026 (`build25480438-r19`)

Shared gameplay catalog `build25480438-r19` (`19` artifacts, `22` load-order entries, `8,930,069` bytes, Squad Match Code `r19-772e`) applies to both Clonedivers and EmpireDivers and preserves existing optional-mod choices.

- **Chaos Invasions `0.5.50`** (`chaos-invasions-0.5.50.zip`, `217,738` B, SHA-256 `2c8768921b87a4b32a996d478f0c449065ed155a4e8da9d5e922136615214a4c`):
  - Spawns real native Red/Blue stratagem balls and sky beams for Chaos airstrikes/orbitals and intercepts only Chaos-owned beacons so player stratagems, reinforcements, and SEAF calls pass through untouched.
  - Fixes the D12 unlock race during `LoadEntities`, strips autonomous SEAF/AT-TE/air/orbital kills from player kill credit and Traitor checks, and guards `StampIndexInsert` / destructible map limits.
  - Calibrates D12 density with floor-backed foreign quotas, adds recurring D12 dropships (`60s` decaying cargo window), enables shootable CIS HMP Gunships in Clones D11/D12, and extends the fighter climb-out spline (`175 m/s` Vulture, paced air windows).
- **Heavy SEAF Presence Everywhere `1.2.0-clonedivers.15`** (`Clonedivers-Heavy-SEAF-1.2.0-clonedivers.15.zip`, `151,841` B, SHA-256 `66fbe013b0a99c902d34d4b1a1b5ed033c68d29a76463f5747adc10b28c60e05`):
  - Splits LAAT AA outcomes into approach shootdowns (`18%`), post-unload takeoff shootdowns (`24%`), and survivors (`58%`) with seated-ramp passenger protection so pad-unload crashes stop killing disembarking squads.
  - Keeps autonomous LAAT and SEAF kills uncredited and sets a `4s` recoilless cooldown.
- **Star Wars Per-Attack Air Wing `0.4.1`** (`empire-tie-switch-0.4.1.zip`, `34,021` B, SHA-256 `a5e4460050c7fbdda2f33aa95672923a744c74eb86b436b20ec470ca4d547aeb`):
  - Updates the `101`-part Clones `patch_40` closure hashes across all 5 tiers for the `r28` close-range fighter LOD fix (`135`-part Empire `r56` closure unchanged).
- **Faster Corpse Cleanup `1.0.6-clonedivers.8`** (`faster-corpse-cleanup-1.0.6-clonedivers.8.zip`, `88,318` B, SHA-256 `f58c870dc20270a261c20e9f7adb134d56e9756e1efbc69373335d3d78004951`):
  - Always enforces fail-closed pre-removal living-actor health verification (`current <= 0 && life >= 2`), independent of diagnostic log caps.

Offline qualification passed all 14 Tier 1 build/test/asset gates and all 8 Tier 2 Monte Carlo bands (900 compiled `0.5.50` missions). Earlier live runs verified D12 unlock, kill-credit protection, D12 density, dropships, and CIS HMP Gunships; the final `0.5.50` beacon-hook fix, `Heavy 15` takeoff shootdowns, multi-player co-op, and native Linux gameplay remain up for live testing.
