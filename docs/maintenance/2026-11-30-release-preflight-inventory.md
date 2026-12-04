# Release preflight inventory — 2026-11-30

## Later source checkpoint — 21:42 UTC

Runs55–60 are closed and restored. G36 v2 visibility and sampled B22 firing/reload
are established narrowly; compact LEGO contact remains failed. Runs59/60 add
partial walker geometry/Patriot boarding evidence, not full G30 acceptance.
The later no-history shared/host source sweep passed2,923 Windows checks with
exactly the same three unreleased-pin mismatches, plus290 Linux checks hosted on
Windows. A final direct NoSession crash-upload guard followed that broad sweep;
all12 focused fake-HTTP checks passed. Exact provenance is in
`C:/Users/goode/Clonedivers-QA/no-session-broad-review/regression-receipt.json`.
Previous caption review publishes below do not contain this newest source.
The older18:02 results remain historical, not the newest whole-source evidence.

This is a read-only readiness review of the current dirty source and saved checks. No tests were rerun, no candidate was promoted, and no release pins, installation or feed changed. It does not replace the detailed gameplay/asset ledger. Run55 is restored and failed world grip qualification; run56 is being prepared as a comparison, not assumed accepted.

## Source changes and exact evidence boundaries

The current Git diff contains launcher recovery/diagnostic/accessibility/integration changes, canonical cache routing, Linux update-cache handling, workflow changes, asset manifests and mod source. There are also untracked tests, source builders, QA tools and maintenance notes. A tracked-only diff is not the complete change set; do not commit or publish this mixed worktree wholesale. Preserve the separate harness checkout.

The broad run at 18:02 UTC predates canonical cache routing and later shared UI copy fixes. Saved results are **2,911 Windows passes plus three expected unreleased pin mismatches**, **257 Linux-project checks hosted on Windows**, and **331 bridge checks**. Receipt: `C:/Users/goode/Clonedivers-QA/launcher-regression-20261130-final/regression-receipt.json`, with Windows/Linux/bridge log hashes. The initial Linux failure was the test locator under a C artifacts directory; its corrected run passed. Do not call this a full pass of today's later source or actual Linux runtime.

All eight source pins in `launcher-review-20261130-cache/review-receipt.json` still match current files: cache resolver, client, account, installer, disk manager, runtime-profile backup resolver, Linux project and bridge project. Their later focused tests remain applicable:

| Scope | Saved result | Evidence |
| --- | --- | --- |
| Canonical cache/config/link guards | 27 PASS | `launcher-review-20261130-cache/cache-tests.log` |
| Clones/Empire/Regular rollback, Steam UDP and companion choices | 26 PASS | `launcher-review-20261130-cache/mode-tests.log` |
| Account lease/concurrency | 18 PASS | `launcher-review-20261130-cache/account-tests.log` |
| Disk totals and cleanup/transaction preservation | 7 PASS | `launcher-review-20261130-cache/disk-tests.json` and log |
| Bridge resolver parity and guards | 10 independent controls PASS | `C:/Users/goode/Clonedivers-QA/cache-location-peer-review.json` |
| Linux architecture/channel/TTL cache | 12 original +33 edge assertions PASS | `C:/Users/goode/linux-update-cache-edges.log`; no production change for edge cases |
| Detailed/launcher crash classifier | 74 diagnostic assertions PASS | `2026-11-30-crash-updater-peer-review.md` and linked receipt |
| Update rollback preflight/successful swap | 6 fixtures PASS | Same crash/updater peer review |
| Retained gameplay ZIP/install integrity | 16 focused assertions PASS | Gate audit's gameplay-integrity review and saved logs |
| Nightly embedded-resource selection | 5 offline tests PASS | Gate audit's nightly-link fix and `tools/test_nightly_manifest_inputs.py` |
| Shared UI memory guidance + disabled captions | Windows publish and 34-render pass | `C:/Users/goode/Clonedivers-QA/launcher-caption-verification.json` |

All `launcher-review-...` directories above are under `C:/Users/goode/Clonedivers-QA`. The newest Windows caption review EXE SHA is `2b816f8136a696e737860d85615758e16a77d4e228b7e2823ad7d075f3fe5093`. Its render receipt records unchanged preferences and 0-byte stderr. A later Linux refresh in `launcher-review-20261130-linux-captions/review-receipt.json` now includes shared `ForgeShellWindow` memory-hint and caption changes: linux-x64 self-contained single-file ForgeEdition publish passed with warnings as errors, using SDK10.0.403. Four before/after source pins remained stable. No executable was run and no unchanged suite was repeated. The bridge does not contain those UI changes. Earlier artifacts remain preserved; no package was published.

## Additional source review without a speculative fix

Reviewed canonical cache resolution through the five callers and the newly throwing refusal paths in disk analysis/cleanup. Invalid, overlapping, UNC/device or linked destinations remain rejected before cache operations. The home size estimator catches refusal and shows that size will be checked on apply; background stale cleanup catches errors and returns zero. Explicit cleanup continues to refuse an unsafe configuration rather than silently choosing another cache. Existing focused controls cover missing linked leaves and preferences ancestors, unrelated per-install defaults, malformed preferences and real canonical-path resolution.

Reviewed durable mode recovery's ownership boundary: mode companion enabled bits may be restored because the mode transaction owns them, while companion identity/version/options and unrelated optional choices remain compared. Nullable old Steam UDP snapshots intentionally avoid inventing a preference. Existing fixtures reproduce unapplied acknowledgements and unrelated-choice/version conflicts. No new concrete uncovered defect was established, so no additional source change or duplicate suite was justified.

## Blockers beyond individual asset visuals

1. **The three pin failures remain intentional and release-blocking.** The broad log names (a) Chaos source versus staged r8 metadata, (b) embedded localization0.2.1 versus current source0.2.3, and (c) embedded Chaos0.5.2 versus current source0.5.19. These are not new runtime regressions. Do not change pins solely to make tests green. Promote only the final qualified packages and update every corresponding version, hash, size, URL, catalogue and preset together.
2. **Gameplay lifecycle and sustained coverage remain incomplete.** Run52 D1 succeeded, D12 failed, and no successful D11 completion is established. A bounded full-feature D12 run and rearm test do not close long/repeated-mission performance, actual objective/extraction/debrief or all requested faction behavior. Keep failed and interrupted evidence intact. Doubled D11/D12 stratagem counts are explicitly deferred.
3. **Real launcher composition is unqualified.** L01/L03/L06/L11 still require representative Apply/Update & Launch/cancel, interrupted download/resume/low-space recovery, optional-package preservation, actual repair/verify, and old-to-new update/recovery on the final build. Source fixtures and preview renders do not substitute. Older installed launchers cannot interpret the new canonical-cache map; actual resolver readback passed, but the old launcher was not replaced or qualified.
4. **Linux and co-op need real targets.** The saved local inventory found WSL not installed and no configured Linux/Wine execution target. Cross-compilation and Windows-hosted fixtures do not prove Linux heap/GTT, launcher chain, package metadata, installation or gameplay. Use an available external supported target or separately authorized provisioning. The canceled WFP/UAC prompt remains canceled; no peer setup or network-mode changes are authorized by this inventory.
5. **Integration configuration and operation remain separate gates.** Discord requires an explicit app ID (shipping default empty), actual tray/presence and dashboard/worker delivery remain unproven, and high-DPI OS transitions/keyboard interaction are not established by static render scaling. Scheduled link-check execution and conditional signing service availability are not proved by source presence. No paid service enrollment is implied.
6. **Historical open notes still require disposition.** G40 withdrawal-banner transition, G01 ownership across final mode/restart cycles, G42 all25 VPM functions, subtitle/localization foreign-key coverage and the remaining audio/asset matrix are not closed by this launcher audit. See the detailed gate ledger and current run receipts; do not use outdated preparation-only wording to erase later failures.

## Final coordinated preflight after qualification

Use one frozen qualified artifact inventory with source/package hashes and exact accepted runtime evidence. Reconcile Windows2.3.0, Forge Linux0.12.0 (legacy project branch0.5.0), bridge0.5.0, workflow version assertions/channel metadata, release names and feed eligibility intentionally; these are distinct component version schemes, not automatically required to match. Decide the release version consistently before publishing, without changing today's pins as a test workaround.

Build final Windows/Linux/bridge packages from that source, preserving credits/licenses/companion contents and signing decisions. Verify Windows SHA256SUMS covers both EXE and ZIP (source fix present), Linux tar/deb/channel marker checksums and executable permissions, and feed architecture/channel selection. The CI workflow contains Ubuntu22.04/24.04/26.04 package smoke jobs; merely reading it is not evidence those jobs ran on current artifacts. Nightly selection now derives embedded manifests, but HTTP/link results must be current at release time.

Once final package metadata changes, run the release-consistency checks and affected source checks against the exact final composition. All three intentional pin mismatches must then be resolved by qualified artifacts. Verify uploaded byte lengths/hashes before changing update feeds, then ordinary published install/launch and rollback as required by the original full-QA goal. Nothing in this inventory authorizes skipping the remaining runtime gates or reports deployment as done.
