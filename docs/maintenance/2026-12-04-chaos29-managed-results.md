# Chaos0.5.29 and fleet0.3.2 managed integration checks

## Actual .NET8 validation after .14 restoration

All three rebuilt suites passed on the production target runtime on this Windows host: **Windows3202, Linux290, Bridge331**, zero failures and exit0. The isolated official SDK8.0.428/runtime8.0.34 was SHA512-verified against Microsoft's release metadata; no system installation or global environment change occurred. Process-local roll-forward was `LatestPatch`, not `Major`. Saved logs and exact SHA256 values: `C:/Users/goode/Clonedivers-QA/dec04-net8-validation-01/results.json`. SDK provenance: `C:/Users/goode/Clonedivers-QA/toolchains/dotnet8-sdk-8.0.428/verified.json`. Execution14:54:43–14:55:41UTC followed .14's complete restoration and preceded .15 launch, because Windows UI fixtures can take focus.

This closes the earlier local target-runtime limitation for these managed checks. Native Linux gameplay, signed production packages, hosted-download verification and exact final-commit CI remain separate. The checked integration still selects .29/r18 and .032/r27; the later .30 population candidate is isolated and is not covered by this receipt. Earlier .NET10 results below remain preserved historical evidence.

Executed after run .08 exited and all135 installation rows were restored, before staging .09. These are Windows-hosted managed fixtures using the existing .NET10.0.403 executable with process-local `DOTNET_ROLL_FORWARD=Major`. Production targets .NET8; native Linux/gameplay qualification is not implied.

| Check | Final result | Saved log under C:/Users/goode/Clonedivers-QA |
|---|---|---|
| Full Windows launcher suite | PASS, exit0 | dec04-chaos29-windows-recheck.log |
| Full Linux Forge suite | 290 PASS, exit0 | dec04-chaos29-linux-recheck.log |
| Full bridge suite | 331 PASS, exit0 | dec04-chaos29-bridge-full.log |
| Targeted crash diagnostics | PASS, exit0 | dec04-diagnostics-noise-regression.log |

Initial failures remain saved as `dec04-chaos29-windows-full.log` and `dec04-chaos29-linux-full.log`.

The Windows failure exposed a production upgrade issue: `HellForgePreferences.SelectionKey` still emitted r26 for Clones even though r27 was embedded. It now emits r27 so an applied r26 selection with identical settings requires new preparation. The existing mode-switch test and a new persisted-r26 invalidation assertion pass. Independent asset selection verified that the expected129 files and8,714,035,246bytes were already correct; neither count nor byte assertion was relaxed.

The Linux fixture retained an obsolete reduced512 patch35 SHA. Its replacement `0ba313bff1dc48221f957a02aafac95e345aa5fc6b66c99a26bdf0edfea04eb6` was checked against both the actual built archive and the current r27 selected catalog row. The file count, selected size, option and intro-resource assertions remain intact.

Crash-report extraction now recognizes actual clock-freeze/thread lines rather than routine corpse-freeze counters. A regression with12 later corpse counters verifies the exact clock-freeze evidence remains visible. Classification still preserves abnormal game exit1 despite a clean sandbox exit, and does not invent a GPU-memory cause or turn a recovered stall/clean exit into a crash. This does not fix Ethan's underlying join freeze.

The source inputs for these runs are draft gameplay r18 with Chaos0.5.29 (fingerprint r18-d9a9), current fleet0.3.2 appearance r27, and unchanged Empire r55. Runtime acceptance, exact final source CI, hosted-download verification and publication remain separate gates. No releases or feeds were changed by these checks.

## Later normal-suite appearance coverage

After .13 restoration, review found that the183 appearance-catalog assertions were reachable only through `--appearance-catalog-only`. `Tests.cs` now invokes the same checks once in the normal Windows suite, retaining the targeted command. A rebuilt complete run passed **3202 checks, zero failures, exit0**, including all180 option/tier combinations. Saved log: `C:/Users/goode/Clonedivers-QA/dec04-windows-appearance-wiring-full.log`; receipt: `dec04-windows-appearance-wiring-result.json` in the same directory. This adds183 checks to the earlier3019 baseline without changing production code, catalog bytes, assertions or target runtime. The same local .NET10 Major roll-forward limitation applies.
