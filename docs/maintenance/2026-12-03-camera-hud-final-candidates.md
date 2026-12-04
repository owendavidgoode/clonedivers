# Camera and HUD final candidate receipts

No live game, staging or deployment action was performed. These packages supersede the earlier December 3 candidate hashes for their same versions.

## Walker HUD 0.1.1

- Pending optics text now obeys configured HUD opacity and the boot/shutdown fade.
- HUD visibility hotkey polling occurs after chassis qualification and before camera discovery, so the early HUD can be hidden/unhidden while optics are pending. F7 view initialization and polling remain after camera qualification, preserving initial camera mode and safety behavior.
- Added actual pending-screen draw/alpha assertions, pending hide/unhide key-edge assertions, no-camera-write assertions and released-pending-F7 initial-mode regression.
- Build script accepts an explicit `-SdkRoot` and defaults to installed `D:/HellForge/app/sdk`.
- Final build: **125 checks, zero failed**, strict native compilation.
- Log: `C:/Users/goode/Clonedivers-QA/dec03-walker-hud-final-build.log`.
- Package: `forge-mods/titanfall-walker-hud/dist/titanfall-walker-hud-0.1.1.zip`, **28,860 bytes**.
- ZIP SHA256: `cb8abc0866389d4a19c2790b1ec4bebd76187f07ba993ae80a22a4e5d5124c31`.
- DLL SHA256: `3b1539d3f305ea92e7ccd6546e1bcfe693f4b1f0e253afde4fcf2ba642c86887`.
- ContentHash: `faf837a372e6a657637f88a0d1be6deaf29a396ff3a35fe64555a74a65076f5b`.

## Camera pullback 0.1.7

- Corrected current version header, ready log, fixture banner and README title/default descriptions. Historical version references remain historical. Updated test-file header after the build; that final edit is comment-only.
- Existing behavior remains standard walker pullback **4.80 m**, lift **2.40 m**; scaled AT-ST overrides unchanged.
- Final build: **493 checks, zero failed**, strict native compilation, bounded camera acquisition stress fixture.
- Log: `C:/Users/goode/Clonedivers-QA/dec03-camera-final-build.log`.
- Package: `forge-mods/empire-camera-pullback/dist/empire-camera-pullback-0.1.7.zip`, **37,032 bytes**.
- ZIP SHA256: `41ce2001e5adc7ee0d0763c17a628f900470ec27213dedb3c7e14c276820b988`.
- DLL SHA256: `bff619ff8b635e408a0fe54913a50bffa1c1e8242aab4bd23550c7217e2b159d`.
- ContentHash: `8f6420d9d054628c8c25880d61146b412a86fb1cf83d8d7963e0d0fadc962cc7`.

Both final builds used `-ZigRoot D:/HellForge/tools/zig -SdkRoot D:/HellForge/app/sdk`. Live HUD readability, cockpit clearance and long-run behavior still require the planned gameplay QA.
