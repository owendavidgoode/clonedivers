# r18 gameplay catalogue integration draft

Prepared `Clonedivers/Resources/forge-gameplay-build25480438-r18.json` from unchanged r17. Exactly four artifact rows change: Chaos0.5.25, Heavy1.2.0-clonedivers.10, Walker HUD0.1.2 and Camera0.1.7. All15 other complete artifact rows, all names/optionality and the22 ordered IDs remain unchanged. No appearance manifest changed. NontoxicKappa attribution and permission provenance remain recorded for Heavy SEAF.

All four actual ZIP sizes, SHA256 values and SDK native source-tree ContentHash values were independently recomputed directly from archive contents, not copied from nominal versions. Full pin receipt: `C:/Users/goode/Clonedivers-QA/dec04-r18-integration-pins.json`. Catalogue total:8,846,789 bytes; expected squad code **r18-1cb2**. Fingerprint calculation was cross-checked against the prior r17-7bf2 baseline before computing r18.

Planned artifact URL tag: `forge-mods-2026-12-04`. Read-only `git ls-remote --tags origin refs/tags/forge-mods-2026-12-04 refs/tags/forge-mods-2026-12-04^{}` returned no matches, exit0. No tag, release, upload, commit or deployment was created.

Windows/Linux/Bridge/test resource references, strict catalogue ID guard, preview label, required Heavy version and current test expectations now reference r18. Existing root changes selecting Windows2.3.2/Linux0.12.1 and package workflow versions were preserved; only exact gameplay-resource paths changed in those files. The preset document mirrors new hashes/versions/URLs; unchanged author source-page credits are retained.

Migration guards recognize retired Chaos.22–.24, camera.6 and HUD.0. Legacy applied r17 defaults count the previously offered HUD, preserving disabled/removed optional choices during r18 upgrade. Added C# regressions cover the fifteen-row/load-order preservation and r17 enabled-default upgrades without re-enabling opted-out HUD. Existing current-version seed fixtures were updated; historical migration fixtures remain historical.

Lightweight checks passed: JSON metadata, archive pins, four embedded resource paths, preserved root app versions, r17 baseline fingerprint, r18 fingerprint and `git diff --check`. **C# compilation/full Windows/Linux/Bridge suites remain deferred at root's instruction while the functional game run is active.** No managed build/package or runtime qualification is claimed here. Gameplay payload and sustained QA remain subject to the ongoing live acceptance work; catalogue descriptions explicitly retain that limitation.

HUD0.1.2 promoted after root accepted the actual Clones functional lifecycle in run20261204-010641: early sync, full3P HUD, clear blocked-canopy fallback, move/fire, F7 label recovery and disembark. Exact promotion receipt: C:/Users/goode/Clonedivers-QA/dec04-hud2-promotion.json. All18 other r18 rows and load order remain unchanged. Genuine first-person canopy and sustained/co-op qualification remain pending; no public release was performed.

After HUD.2 promotion, one final full Windows managed run passed (ALL TESTS PASSED, exit0), including the actual source/catalog guard. Log: C:/Users/goode/Clonedivers-QA/dec04-hud2-windows-final.log. Used installed .NET10 via Major roll-forward, not net8 runtime validation. Linux/Bridge were not repeated for this HUD pin-only integration.
