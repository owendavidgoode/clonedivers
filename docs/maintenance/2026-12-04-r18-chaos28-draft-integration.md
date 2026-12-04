# Draft r18 Chaos .28 integration

Root authorized reversible source integration while fresh .08 runtime QA proceeds. **DRAFT; runtimePending=true; not publication or gameplay acceptance.** No production feed, tag, upload, commit or installed QA candidate was changed. No managed suites run; root owns the one final combined run after appearance integration.

Exact receipt: `C:/Users/goode/Clonedivers-QA/dec04-r18-chaos28-draft-integration-receipt.json`. Reversible original r18 catalog copy: `dec04-r18-chaos28-catalogue-before.json` in the same QA root.

The unpublished embedded `forge-gameplay-build25480438-r18.json` now pins immutable Chaos0.5.28 ZIP150,682bytes, SHA256 `a103eca54f64ffad58bc36a0e26061b71e7860ef0efb71a1e028fe5fbee56cf9`, ContentHash `bb768bcebd591338a3b215137887dd1a9588435f5eeaff3babf9577100a204c5`. ZIP size/SHA verified directly; existing `D:/HellForge/app/cli/HellForge.Cli.exe mod-hash --mod ZIP` independently computed that ContentHash, exit0. Its `verified:false` registry field is not represented as a signature or public-catalog attestation.

Catalog aggregate becomes **8,848,443bytes**, squad fingerprint **r18-6154**. Fingerprint follows exact `SquadFingerprint.cs` sorted ID/version canonicalization and SHA256 prefix; the same calculation first reproduced the oldr18-1cb2. Catalog SHA256 `a1b48e4fd842fa91393dda1fa79fad36a67ea2a0770c75f56c5183311f0f1004`. All18other current r18 artifacts,19artifact count and22load-order entries remain identical. Comparison against r17 still gives15complete unchanged artifact rows. Heavy1.2.0-clonedivers.10, HUD0.1.2 and camera0.1.7 are preserved.

Updated exact gameplay expectations in GameplayInstallTests, HellForgeTests, Milestone1CoreTests, TurnkeySetupTests and LinuxForgePlayerTests, plus the Chaos entry in `docs/forge-preset-build25480438.json`. A bounded text check found no old .25 pin/fingerprint/aggregate expectations in the managed fixtures. Existing source/catalog guard remains intact; no migration rules or runtime policy was relaxed.

Assets retained appearance catalog/test ownership. By explicit file coordination, this agent also applied exactly their requested appearance literals in the two shared files: HellForgeTests manifest SHA `e2d66c891cfe76da281d5878b24d6ec636cd8e711fcaa74f7a13dea8bb46be7f`; LinuxForgePlayerTests droids-enabled total5,393,703,512. Native-bot total remained unchanged. Both shared files were then released back for assets' targeted matrix; AppearanceCatalogTests was not edited by this agent.

Final managed/source checks and actual normal-D11 population initialization/census/gameplay acceptance remain pending. `.28`'s target ratio is constrained by normal caps as documented in `2026-12-04-normal-composition-feasibility.md`; draft metadata does not imply a passed ratio gate.
