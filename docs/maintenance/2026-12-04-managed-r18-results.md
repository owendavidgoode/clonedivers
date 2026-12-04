# Managed r18 regression results

Executed after root reported game stopped and 141/141 installation files restored at 07:01:28Z. No game, asset or harness operations performed.

All commands used `D:/ClaudeWork/empire-forge/tie-prerequisites-astra/dotnet-10.0.403/dotnet.exe`, configuration Release, and **process-local `DOTNET_ROLL_FORWARD=Major`**. Available .NET/WindowsDesktop runtime is 10.0.14, not the target net8 runtime. These are Windows-hosted managed fixture results, not production net8 or native Linux gameplay qualification.

| Check | Final result | Exit |
|---|---|---:|
| `Clonedivers.Tests -- --crash-diagnostics-only` | 82 pass, 0 fail | 0 |
| Full `Clonedivers.Tests` | 3,013 pass, 1 expected integration-pin failure | 1 |
| Full `Clonedivers.Linux.Tests -p:ForgeEdition=true` | All 290 pass | 0 |
| Full `Clonedivers.ForgeBridge.Tests` | All 331 pass | 0 |

The single final Windows failure is the source/catalog guard: r18 embeds accepted HUD **0.1.1**, while the working source manifest is newer candidate **0.1.2**. The guard correctly rejects that mismatch. No production assertion was weakened. After .2 is accepted and its actual immutable ZIP/hash/ContentHash pins are integrated, recheck the exact source/catalog assertion and relevant changed behavior.

Initial full runs stopped on two stale test fixtures: Windows `HellForgeTests.Run` seeded HUD 0.1.0 despite r18 requiring .1; Linux `ForgePolishTests` still expected Forge version 0.12.0. Only those explicit fixtures were corrected to .1 / 0.12.1, then full suites reran to completion. The initial failures and rechecks remain saved separately.

Logs under `C:/Users/goode/Clonedivers-QA/dec04-functional-01/`:

- `r18-crash-diagnostics.log`
- `r18-windows-full.log`, `r18-windows-full-recheck.log`
- `r18-linux-full.log`, `r18-linux-full-recheck.log`
- `r18-bridge-full.log`

The current issue-49 fixture preserves abnormal game exit 1 despite clean sandbox exit 0, retains freeze evidence without inventing a memory cause, and leaves a recovered stall plus clean exit classified clean. Existing quit-signature/native-crash priority, rollback, installer and mode-boundary checks ran in the full suite.

The version-pin assertion is in `Milestone2Tests.TestR8CatalogDraftAndSources`, called by the full runner. `--gameplay-integrity-only` does **not** run that assertion; it must not be reported as covering source/catalog pin agreement. No public feed or release changes were made.
