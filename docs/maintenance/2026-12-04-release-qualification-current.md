# Current release qualification

This is the current checkpoint; the dated full QA ledger and earlier plan paragraphs retain historical evidence. User authorization covers both modes, autonomous self-play, source integration and eventual publication. No new publication has occurred at this checkpoint.

Source branch `codex/dec03-playtest` is at `243fa32b98e0566735cfdc11b2536027a334098b`. Canonical gameplay r18 now pins Chaos0.5.31 (154,444 bytes, SHA256 `558c938bf26fbad8f5970891b4912bf6dfec51c5b797b55dc642c452c73f2457`, ContentHash `0fc7253f638d80572fbd38fc25dfcfd8f2f9dba458ab8e102ddf498afb723fb6`). Catalog SHA256 is `ca971422e99d0057abd490372eadf1d4e3fd7a9ed6ceb18584d3df37bf1feca5`; aggregate8,852,205 bytes, squad fingerprint `r18-fe06`. Other18 artifact rows are unchanged. Corrected Clones r27 and Empire r56 remain integrated.

The source integration copied the exact tested diagnostic source and ZIP. Root verified zero overlap with all65 active run21 source pins, checked every pin before and after integration, and left the installed isolated runtime unchanged. Receipt: `CQA/candidates/chaos31/canonical-source-integration.json`, SHA256 `cd1c53600b7d4e9820eaeb780d71fd9bc3eb5260407ee0950de669547a501f30`. Earlier instructions to wait for run21 closure assumed an overlap that the actual file inventory disproved.

## Verification

- Genuine .NET8 validation04 passed Windows3,294, Linux290 and bridge331 checks, zero failures, at19:19:07Z. Logs and exact hashes: `CQA/dec04-net8-validation-04/results.json`. All UI fixtures ran after the game closed.
- Canonical delivery verification passed30 checks against the unchanged tested .31 ZIP. Existing isolated strict build/native51,370/Lua1,339 checks remain applicable to the byte-identical code; they were not rerun.
- Checkout proof `CQA/dec04-chaos31-checkout-03/results.json` reproduces the exact r18 catalog and package README. Initial proofs01/02 exposed mixed line endings and a cached index blob; explicit `-text`, index renormalization and CR-at-EOL whitespace recognition preserve the reviewed bytes. Earlier failures remain saved.
- Package CI47399686190 passed all five jobs on earlier source `7fce5be`. Verified Windows/Linux artifacts contain exact then-current catalogs; Windows is unsigned because signing configuration was absent. These are checkpoint artifacts and do not qualify final source243fa32. See `2026-12-04-package-ci-checkpoint.md`.

## Current gameplay evidence

| Check | Actual result | Limit |
| --- | --- | --- |
| Clones run19 | D1 primary objective,27m52.7s continuous census,23 completed unload callbacks | Seven deaths; no extraction; sparse populations do not establish mature80/10/10 |
| Empire run20 | Actual AT-ST boarding,9.343m movement, combined J+K firing;660.262s census | Natural failure10:52, no objective/extraction; no FX12 deployment |
| .31 diagnostics in20 | Eight births, seven health-based untracks, one generation mismatch at reset; no own removal requests/fault/freeze | Qualifies bounded diagnostics, not a disappearance fix or ground-queue runtime coverage |
| Clones run21 | Native Bot sector and literalD12 label observed; slot/registration/cap succeeded | Closed before planet operation board; sector unlock label does not prove actual D12 operation absence |
| FX12 bank correction |53 stale embedded source-size fields corrected,121 changed bytes per MAIN across ten tiers | Media/events/gains unchanged; perceived silence and controlled impact audio remain open |

Run20 restored10/10 targets, receiptSHA `41c1e747f281dea83cb3dd850b373c4ee8afa8855593d1fc3639d79743816c0d`. Run21 restored135/135, receiptSHA `4be93fc4ee7f1013bee1d2fd3feb86fa5ee379ece27459d76d789a2d6313def6`,19:17:19.243159Z; both exited0. No game or input owner remains active at this checkpoint.

Run21's D12 label is being treated as UI evidence only. Prior actualD12 evidence reached a selectable planet operation board, while21 stopped at sector-level Select Campaign. Registration files match. Next ordinary check must select the campaign, inspect actual operation/record metadata and require genuine literal12/race3. No unlock editing, forced fixture or D11 relabeling is needed or authorized by that check. Details: `CQA/dec04-clones31-bots-d12-full-21/d12-lock-audit/REVIEW.md`.

## Next work

Run22 is a single quiet corrected-F2 relay test,600-second mission budget, optional Chaos/Heavy disabled, fresh FX12 loadout with personal shield43 excluded. Existing120-second output loopback will precede relay deployment. Separate baseline, active-dome/visible interception and ending witnesses from waveform analysis; numeric matching does not establish human hearing. It is unsealed pending reviewed finalizer execution against actual21 restoration.

Run23 is prepared separately for the corrected ordinary native Bot D12 operation check, with5400-second maximum/900 useful-activity target and unchanged four-slot/health/source/session guards. It awaits actual22 restoration. Neither future run has an accepted result.

After remaining actionable QA, reconcile release notes, push the final source identity, publish fresh immutable asset releases without overwriting older tags, verify hosted bytes, then run real-download readiness and final-source package CI before app/feed activation. Preserve all three legacy pack feed inventories while updating verified app metadata only. Native Linux gameplay is explicitly deferred by the user to shipping and Ethan's detailed feedback. Issue49 remains unchanged, with no new comments/raw logs on the latest check; its join-freeze cause remains unresolved. The Vulture1103 prototype stays excluded, and doubled D11/D12 stratagem counts remain explicitly deferred.
