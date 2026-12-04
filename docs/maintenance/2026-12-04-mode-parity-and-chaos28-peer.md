# Mode parity and Chaos .28 bounded review

No gameplay inputs, installation/source edits or test/build reruns. Offline parity reads only archive directories and the two selected FX-12 resource payloads; exact containing archive hashes were checked against the manifests.

## Chaos .28 source review

Actual .28 native initialization change extends the existing preload native resolver to `ChaosNormalCloneWarsPopulation(diff)`, before the foreign-resident early return. It resolves already authored native roster rows; it does not build or request native packages through the foreign preloader. This addresses the concrete .27 normal-path readiness blocker.

New periodic normal census is host/landed/enabled/explicit-Clone-Wars gated, finite mission clock,15-second schedule. It refreshes the existing EM snapshot and calls existing deterministic selection/logging without spawning, consuming RNG, incrementing wave attempts or moving cooldown. Mission reset clears the cadence timer. Existing shared-state application does not rewind clock age, only applies cooldown remaining, so no new shared-age rewind dependency was found.

Reviewed new actual initialization fixtures starting native roster unloaded for all three native factions at D1/D7/D11. They call the real preloader, assert native loaded without native foreign preload ownership, and reproduce eight native/zero foreign selecting native. Census boundary15/29.999/30 seconds, joiner/disabled suppression, unchanged RNG/spawns/attempts/cooldown and mission reset are asserted. **No blocking defect found in this bounded .28 scope.** Test/build success remains air owner's receipt; this reviewer did not rerun it. Runtime qualification remains pending.

## Shared gameplay selection

Windows/Linux/Bridge use the same embedded gameplay r18 catalog for both modes. The four changed artifact rows have no mode discriminator: Chaos Invasions, Heavy SEAF, camera pullback and walker HUD. `HellForgePreset.RequiredCompanionsForMode` requires camera and HUD for both Empire and Clones/Commandos; Empire additionally requires its AT-ST writer. Heavy SEAF remains shared required gameplay. Chaos is shared optional gameplay and respects existing disabled/removed user choices; “same selected versions” does not mean forcibly re-enabling an opt-out.

At this review r18 still pins Chaos .25, Heavy1.2.0-clonedivers.10, camera .1.7 and HUD .1.2. Final source sealing must promote the accepted newer Chaos artifact consistently; catalog parity alone does not establish .28 is shipped or qualified. Empire appearance remains r55, Clones candidate r27. Clones-only fleet/material patches are not silently copied into Empire.

## Selected FX-12 resource equality

| Selected mode/tier | Main archive | Manifest/archive SHA256 |
|---|---|---|
|Clones r27 Full|`9ba626afa44a3aa3.patch_22` from `exports/clones-full-v8`|`fbc1bf6dd540c70e35077b191912c6d73fcf6f9e4be821d64462287ff59f64a2`|
|Empire r55 Lighter|`9ba626afa44a3aa3.patch_1022` from `exports/empire-r55-lighter-clean-view`|`dc75bdc8f60ed9ba400f37135d3a53e816183898fd892ed34cefe0443e80d59e`|

Resource `e8a04c9d4ec99f36`, bank type`535a7bd3e650d799`, is **byte-identical**:2,959,396bytes, SHA256`e7dd5a3f654173f9bfd65c815367def34cac038c3ef818003137082e7a1b1be6`. Its56-byte dependency type`af32095c82f2b070` is also identical, SHA256`7b794b6b011a3153b3161e016607b2cb779874c118c676fd620cacbe7eff8936`. Containing archives differ because these are different mode/tier bundles; that is not an audio-bank difference.

Machine-readable proof: `C:/Users/goode/Clonedivers-QA/exports/fx12-dec04-mode-parity-01.json`. These are exact currently audited Full/Lighter selections; other tiers have distinct containing archive hashes and were not re-read by this narrow resource audit. Earlier authored-waveform Windows Clones output acceptance remains applicable to that actual recording only. Identical bank/dependency bytes do **not** prove Empire event routing/output playback, perceived mix, Linux audio or co-op behavior. No new bank/material change is justified by this parity result.
