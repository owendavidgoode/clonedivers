# Carbon handoff — Clonedivers, 2026-12-01

## Carbon checkpoint — 2026-12-01 20:04 UTC: G36 adapter v2 repaired, ship startup & hip v2 proven, `SendInput` blocked in Antigravity sandbox (`WinError 5`), 14/14 restored, all repo test suites verified

1. **Codex rollout audit (`codex-session-inspector`):** Inspected root rollouts `01a2266a-9b34-7921-8f36-ba5633df9c5f` (`34,866` records, `0` parse errors) and `01a223c8-061d-7891-b5a0-7de9a25807b6` plus subagents Peirce (`01a22d2c-3666...`), Pauli (`01a22d2c-80c9...`), and Maxwell (`01a22d2c-b41e...`).
2. **G36 runtime adapter defects fixed, tested (`18/18` offline), and independently peer-reviewed (`0cd14253-8320-4f1f-9abd-900bd083f141`):**
   - Preserved `CQA/g36-runtime-adapter-candidate-01` untouched.
   - Fixed missing `'catalogue'` in `ARM_OUTPUT_KEYS` and missing `'previousArmStage'` / `'previousArmRestore'` in `ARM_B_PREVIOUS_KEYS`; bound canonical `manual_qa_step.py` (`6daa5d10...`) and `hd2h/session.py` (`12dcb67f...`) plus slot-`1049` pair overlays (`A-selected-pair` `c8860986...`, `B-native-pair` `0f6ed63a...`).
   - Added fail-closed log/trace existence checks and post-read trial/identity/600s-clock/deadline re-verification in `Context.check`.
   - Fixed NTFS `st_atime_ns` read-side stamp comparison (`file_stamp` comparing `(st_size, st_mtime_ns, st_ino, st_dev)`) in `verify_original_preferences` and `verify_review_image`.
   - Added post-return transition handling (`return-key`), dedicated `quit-confirm` (skipping post-exit screenshot), `observe` `inspect` readback, Armory `Z` tab key, distinct `{trial_path.stem}-run-report.json` filenames, and eliminated redundant triple `controls.call('inspect')` inside `ReviewGuard.check`.
   - Added `test_weapon_cli.py` + expanded `test_adapters.py` (`18/18` passing, `0` `.pyc` artifacts).
3. **Arm A live ship verification & Antigravity `SendInput` sandbox boundary:**
   - Staged `14` changed files via the shared view (`slot 1048`) + `A-selected-pair` (`slot 1049`), booted `helldivers2.exe` (`PID 254720`, run `20261201-134202-mods-hellforge`), verified all `7` Empire companions loaded (`clonedivers.lego-compact-leaf-writer` active) and all `3` exclusions absent (`chaos-invasions`, `heavy-seaf-presence`, `dedicated-melee-slot`), and captured settled ship observation `g36-A-selected-pair-observe-82fa709aec/observed.png` (`SHA 20043445c76aed24a1b01d1a7dc823588263ad77602bb90c0411a713ab25fa50`), where the opaque black megaphone body + red front stud of the LEGO Stud Blaster v2 (`P-19`) is visibly rendered on the Stormtrooper's right hip.
   - First physical key step (`g36-A-selected-pair-key-fdd88e7d0c/receipt.json`) failed closed before any mission with `PermissionError: [WinError 5] Access is denied.` because Antigravity's `run_command` runs on a private non-input Win32 `HDESK` where `NtUserSendInput` denies hardware input injection (`SendInput` requires `WinSta0\Default`).
   - Executed `stop_arm`: clean quit (`exit 0`, `gameExitedNaturally=true`, `agent_bye=true` — confirming `hd2h/session.py` `12dcb67f...` in live runtime), `14/14` staged files restored and SHA-verified, melee preferences untouched, `0` active game/runner processes (`Q/gate-audit-g36-arm-a-attempt03-cleanup.json`).
   - Turnkey frozen bundle ready for interactive desktop (`WinSta0\Default`): `CQA/g36-arm-a-final-05` (`PLAN_SHA f98556da3d26692faf22dd2f3e082e39443c976c769790aa4650196332f7eaa8`, peer review `CQA/g36-arm-a-final-05-independent-review.json`, operator guide `CQA/g36-arm-a-final-05/COMMANDS.md`).
4. **Full offline verification of Codex's uncommitted repo changes (run in this session):**
   - `Clonedivers.Tests`: `2,949 PASS`, `4 FAIL` (only the 4 expected intentional unreleased-version pin guards for `chaos-invasions 0.5.19`, `starwars-localization 0.2.3`, and `dedicated-melee-slot 1.5.2-clonedivers.6/.7` vs published `r8`/`r17`).
   - `Clonedivers.Linux.Tests`: `290/290 PASS`.
   - `chaos-invasions 0.5.19`: `30,179/30,179 PASS` (`chaos_test.c`) + `69/69 PASS` (`menu_test.py`). Note: `delivery.py verify` reports `ZIP source mismatch: chaos-invasions/README.md` because Codex updated 6 lines of D12 objective documentation in `README.md` after building `dist/chaos-invasions-0.5.19.zip` (`14911a27...`) to keep QA pins stable; repackage only when promoting the final release archive.
   - `starwars-localization 0.2.3`: `775/775 PASS` (`seaf_leaks=0`).
   - `dedicated-melee-slot`: `101/101 PASS` (C11), `34/34 PASS` (`melee_picker_test.py`), `16/16 PASS` (`test_picker_input_source.py` with `lupa`).
   - `cis-fleet`: `PASS` (`fleet_test.lua` on game `lua51.dll`).
   - `holistic-harness`: `226/226 PASS` (`34` optional-capture skipped, `0` failures, including `4/4` `test_agent.py` against `lua51.dll`).
   - `tools/forge-lab`: `236/236 PASS`.

---

User requested that Codex land the plane and hand work back to Carbon. Work stopped before G36 launch. This is a continuation checkpoint, not a completion or release acceptance. Nothing was deployed, committed, or promoted to release pins.

## Start here

1. Read this file, then the newest checkpoint in `2026-11-29-continuation-handoff.md` and the relevant rows of `2026-11-28-full-qa.md`. Do not reload the enormous old chat or repeat completed test suites merely to regain context.
2. Use `D:/ClaudeWork/clonedivers-dev`, which now resolves to `C:/Users/goode/Clonedivers-QA/project/clonedivers-dev`. The harness remains a separate worktree at `D:/ClaudeWork/clonedivers-lab/holistic-harness`, resolving beneath the same C: project root. Do not use the OneDrive checkout selected by the desktop project.
3. Read `CQA/g36-runtime-adapter-candidate-01/HANDOFF.md` if present, its README, and its saved test/review receipts. This is an **inert, unfinished adapter**, not a ready-to-run bundle. Its plan still has unbound evidence and `PLAN_SHA=None`. The new weapon CLI has no focused test/independent-review acceptance yet.
4. Finish and review that compact adapter, bind the already-created view/overlays and current source hashes, then run the matched G36 whole-pair diagnostic. Do not recreate the shared view or rehash its entire 15 GB baseline for an additional paper review.

Here `CQA` means `C:/Users/goode/Clonedivers-QA`; `Q` means `CQA/qa/v230-holistic`. All abbreviated paths below are relative to those named roots, not the working directory.

## Safe stopping state and dirty work

At **18:44:19 UTC**, there were no `helldivers2` processes and neither `Q/active-candidate.json` nor `Q/harness-home/state/active.json` existed. Run74 had already restored the installation and exact melee preferences. No new game or staging occurred after it.

- Idle receipt: `CQA/carbon-handoff-idle-check-20261201.json`, SHA256 `deacf7a0c75248d1b1058f20c5d168b9b8e02619c7fa178552c104355278a72a`.
- Worktree/status inventory: `CQA/carbon-handoff-worktrees-20261201.json`, SHA256 `66f88f9912f9e5a9cae2a31aa7c23522d0e522d067eae901fe96ba9b1c384485`. It preserves full status and worktree lists. The documentation edits made for this handoff naturally postdate that inventory.
- Main branch `dev`, HEAD `19096d19b3a7cfe2961ded0c76a08f95cff3947d`, 195 dirty/untracked status rows at inventory time. Common Git metadata still lives at `C:/Users/goode/OneDrive/Desktop/clonedivers/.git`; this does **not** mean the OneDrive working copy is the task workspace. Leave the metadata alone.
- Harness branch `codex/holistic-qa`, HEAD `7220ad9bc7e885777a958ab9dc19e57fd840e84f`, 31 dirty/untracked rows. Common Git metadata is `CQA/project/bingus-harness/.git`.
- Available space at that check: C: 44,960,239,616 bytes; D: 292,472,590,336 bytes. Recheck before staging; these figures are not a future capacity proof.

Preserve all dirty/untracked files, prepared artifacts, journals, original-byte backups, and the separate harness worktree. There is no active runtime needing emergency cleanup. Agents were told to finish only in-flight preparation writes/tests and stop.

## User decisions to carry forward

- Original scope remains reconciliation of historical notes, fixes, expanded Carbon/Bingus harness, full QA, then complete update/deployment. User authorized autonomous work and explicitly requested parallel agents. They explicitly rejected stopping to protect their usage budget. The latest stop is their deliberate transfer to Carbon.
- **Native Linux testing is now post-shipping on Ethan's machine, with detailed logs.** It remains unqualified; a Windows-hosted Linux build/test does not count as native acceptance. Do not block all Windows work waiting for a Linux host or silently call Linux passed.
- The user approved C-path network isolation maintenance and the third UAC attempt; it completed. No repeat UAC is needed for normal session startup. The separately canceled co-op WFP/UAC request remains unresolved and must not be reopened under the migration approval.
- User denied manually closing the game or Steam during the earlier unexpected exit. Existing evidence records shutdown events without attributing the sender; do not invent a culprit.
- Do not send messages/packages to Ethan or anyone else without explicit communication authorization. A local handoff was prepared, not sent.

## Latest gameplay: run74 passed narrowly, run73 remains partial

**Run74 city Hatchet** completed P19 baseline, Hatchet draw, W .3 movement/retention (~0.961 m endpoint displacement), sampled overhead attack/follow-through, settled ready pose, and swap back to P19. All ten tactical samples showed the same avatar 401 at 125/125 HP. Last phase was 84.164 seconds after landing `18:21:46.004810Z`.

Actual fixture: planet100, D1, operation50/record72, mission435/type105, seed1560485352, region tags `[3]`; city streets/highrises visibly present; title RESTORE AIR QUALITY. Ordinary slots `[118,13,8,23]`. B22 armor/helmet, body0, P19, melee candidate .7; Chaos and heavy SEAF excluded. This does not establish audio, damage/hits, mission completion, fine hand contact, every LOD, other wearers, or run73's missing outdoor phases.

Evidence:

- `Q/run74-root-outcome.json` SHA `9d39a939fab0eb8c6446f2869869410c19ed3aa91eacbbaba28f3700d321c686`.
- `Q/run74-hatchet-city-world-peer-review.json` SHA `082be932a25d4ee7550d1c425a564055c266a12299e82e510458f1fb3bbb0732`.
- Harness run `Q/harness-home/runs/20261201-121106-mods-hellforge`; Forge run `a88f55555c214fc79c77112dbae59c86`.
- Ordinary Return to Ship confirmed; the post-transition scene guard refused after sending the input, then a fresh observation proved ship. Do not repeat an already-sent return merely because the after-check crossed scenes.
- Ordinary Quit produced observed natural exit0 at `18:26:20.6922994Z`; no engine-log/network-census collection errors recorded in this run. Stop completed at18:26:32Z and restored all eight changed targets.
- `Q/gate-audit-run74-cleanup.json` SHA `3981d88969fc54785cc8487af47eb8280b94c0e878e3f4d51f7d619cdeb6614f` independently verifies cleanup.
- `Q/melee74-preferences-restored.json` SHA `ef5834fabcfa01fb37c96036db787a953ec683ef7a35cd7ad56899277b474dfb`; original `Q/melee74-original-preferences.json` SHA `db18815d4c5ee56170703724f7c1130d832a05e0cc71895c32fb97e87b972d39`.

**Run73 outdoor Hatchet** is P19 baseline plus Hatchet draw only. Movement refused with zero sent input when the actual saved tactical read reported `life:3`, `ready:false`, state4, avatar spawning. Later observations support respawn; the damage/death cause is unknown. No attack/movement/swap acceptance and no inferred Hatchet defect. Original bytes/preferences restored, independently reviewed. Its older harness classification remained `exit:{}`/`clean:false`; Forge recorded natural0 plus collection sharing violations. Preserve these historical limits.

- `Q/run73-root-outcome.json` SHA `077f6a1bd505bbab6568951f62e0e971735f8f40b52d4fb40e3b0fb235001423`.
- `Q/gate-audit-run73-cleanup.json` SHA `e21e1aea56bb224dfba9fbb46c8ae03bd1a64e836303947aa955dcf42c8cf1b0`.
- `CQA/run73-landing-refusal-saved-review.json` SHA `be259073eb6f4ef2b3dbd2284e258e3194e1d5965b8ab60e66901900671c5524`.

## Two reporting fixes integrated after run74 cleanup

These are canonical source changes, with preserved originals and **51 targeted tests passing** (6 manual-step tests,40 lifecycle tests,5 final-result tests including15 negative subcases). Do not rerun the suite without a changed input or unresolved failure.

1. Main `tools/forge-lab/manual_qa_step.py` now preserves the exact rejected tactical state, time/reserve and refusal reason in the receipt. Guard predicate, order and refusal remain intact; it does not add input/query attempts. New SHA `6daa5d10a5f6b5d2ba88b483691736983a7913a83b56f769748af0b82e946245`.
2. Harness `hd2h/session.py` validates a same-session final Forge result (runId/PID, aware valid completion, valid integer exit code and Boolean natural-exit field), records its provenance and fills only a missing Windows exit code. It never fabricates termination method or calls every natural0 session clean. New SHA `12dcb67f032c1379b0e89ae76d81ececba4ebdb87bfe8ae651939fadec515ed7`.

Canonical regression files are main `tools/forge-lab/test_rejected_tactical.py` and harness `tests/test_final_result.py`. Evidence/preimages/test logs/startup facts are under `CQA/qa-reporting-source-update-20261201/`.

- Completion SHA `df94160a85cd095c055668cbbc51a8d2a9c846f23da12502689013a49409b8ed`.
- Independent actual integration review `CQA/qa-reporting-source-update-independent-review.json` SHA `c09f5d877834bc289e94b70070209ac2d905ea4d329461805116b8dd851ba14e`.

The fixes have not yet been observed in a new gameplay session. **Frozen run73/74 tools pin the previous sources and are historical; do not rerun them against the new canonical sources or rewrite their old evidence.**

## G36: prepared artifacts are real; gameplay adapter remains unfinished

Purpose: reproduce and compare the failed compact LEGO hand contact using the same wearer and environment, changing the whole BONES/state-machine dependency pair. Historical run55 failed LEGO grip; run56 only established limited B22 visibility. This is a whole-pair diagnostic, not a BONES-only proof or safe production fix. Global sharing/semantic effects remain unqualified.

Both arms must use armor3819612061, helmet4016909011, body0, cape1180159923, primary2852344585, secondary/P19 3981773112. Both exclude Chaos, heavy SEAF and dedicated melee; keep the required compact-body companion. Same black/red v2 view/code/host/input/settings. The lighter isolation differs from historical55/56 and must be stated. Use ordinary equipment selection/preview and actual inspect proof; never substitute B22.

### Already created and reviewed

`CQA/g36-shared-view-20261201/` contains the real view:144 baseline hardlinks plus3 distinct tiny v2 copies, original manifest/export metadata preserved and runtime-tested false. Materialization exited0. It reads substantial baseline data during its own checks; **do not repeat that ~75 GB logical reading just for another reviewer**. A peer already checked file identities/sizes and exact tiny payload hashes without rehashing the baseline.

- `prepared.json` SHA `f996f722a87ffb6d8a8d7c5bc1d1cd0cc620fcceb77d815aeedd95f772c09184`.
- `complete.json` SHA `86fbd98b783a13fd4883565d632b5050036bb4c7d291f4b170cc66231d384324`.
- `plan.json` SHA `78dd45b82d03c61370a33dec9a4f806f1c54dd0e6f24ad2672a9698bc00ed26e`.
- Actual peer `CQA/g36-shared-view-actual-independent-review.json` SHA `e7f217b68d1fd8d5c43d668f0cbd26abe53e7f396c757787da4ef1e634a6acf8`.
- V2 occupies selected slot1048. Shared view remains local only; no installed staging occurred.

`CQA/g36-runtime-pair-overlays-20261201/` contains separately copied A-selected-pair and B-native-pair triplets, identical target filenames at slot1049, exact two-resource allowlists, empty preimages, and existing `asset_overlay.plan` validation. This is not a permanent reservation; each actual stage must recheck collision/preimage state.

- `complete.json` SHA `dc29da4d522719348e59aa5d51f63fe991c9eecefc6e445146d9be7fafa9d2ce`.
- A `overlay.json` SHA `c8860986ecfbf05eb91c30a000cffa0bc6d6183215842e2cb71af88d1a91a360`.
- B `overlay.json` SHA `0f6ed63a9fa5d695879dc41dc93e1ce35b238dea9f338e3f91dfa65b769968cb`.
- A main3276 bytes SHA `a698fa2f5222b7d5d61893ebfa9715a07713edd797ff4060791302b8d382514f`; B main3260 bytes SHA `baf879a490d32e5daa115a8f1e3a0b561d0f518094fe5692fef6aea7e7457eeb`. Both stream/GPU files are empty.
- Preparation adapter `CQA/prepare_g36_pair_overlays.py` SHA `92bfb6c82080fcab66b313c8aee1a76082c820d890b3473bef4d356af7deecc1`; its independent source peer is `CQA/g36-pair-overlay-adapter-independent-review.json`, SHA `dfd9903693b58c9c20386ef8c8f4baf19156ce344fec3cbb23c1761167c9a6f7`.
- Actual artifact peer passed: `CQA/g36-pair-overlay-actual-independent-review.json`, SHA `9324a54891ebd48fde92e1ac32485668a9107f1f51f59fe931bc6de9fbe14e18`. It verified six distinct exact copies (6,536 bytes total), allowlists, shared selection and absent installed1049 targets. Neither preparation script should be rerun into the existing exclusive output directories.

### Adapter state and next actions

`CQA/g36-runtime-adapter-candidate-01/` has common fixture/runtime, start-stop, ordinary UI, Ready, and weapon adapters. It is deliberately inert. `plan.json` still has missing final bindings and historical source hashes. Bind actual shared view/overlay completion, run74 stage/restore/preferences/cleanup, current network proof, new source qualification, actual helper pins and code artifacts in a **new frozen arm-A bundle** after review. Bind B separately after accepted A cleanup; do not rewrite A's plan.

The fixture agent addressed these root findings before stopping: require selected asset-pack presence in actual registry; reject surviving directory/symlink for absent target preimages and reverify restoration; allow narrowly scoped ordinary menu cleanup/ship observation after600-second observation expiry while retaining the gameplay limit; use supported `facts(qa.paths())` API. Eleven distinct focused adapter test methods passed across saved logs. `HANDOFF.md` and `source-preparation-stop-review.json` (SHA `9f8bb51ae8579c093ce193cdbd8e7796667aa082e90ebfbf28499e5ba429d4ff`) preserve the final stopped snapshot. These changes are local test-adapter preparation, not additional canonical product changes.

The independent final ordinary/Ready/control-flow review was **not completed**. Reviewer lead, not a confirmed defect: `Context.check` may need a final session/trial ownership recheck after slow inspect/isolation/image reads and before input. Assess that against the actual final source and post-focus callback; do not call the adapter independently accepted. The final API/loader corrections have author-focused test evidence but no completed final peer.

The assets agent's final new `g36_weapon_cli.py` is SHA `43f4aaab89bb3f4ead3160a008c1a83b719d7bd8337a4c9fbd538747b6c86894`,7574 bytes. **No focused tests or independent review were completed for this new CLI.** `g36_weapon_blocks.py` is an exact copied helper SHA `3bedc21d3404901a003451d04486b63b7e8423dff958c5ec29b94c83963f7a45`. CLI review must check current common APIs, original landed-avatar/full-health/exact-fixture boundaries, its conservative reported-target<=15m refusal, visual preconditions, release/finally handling and exact plan/helper bindings. Original inert-helper tests do not qualify this new entry point.

At actual execution, use one fresh allocation proof per arm with the exact same stage options passed to `q.stage`; existing q65fea/no-opb78f/overlayb365 and reviewed allocation helper handle unchanged assets without copying a new15GB baseline. No backup-reuse/deletion credit. Existing helper `CQA/g36-view-allocation-candidate/g36_allocation.py` SHA `c3b498e2a879c6a004b5cde1d58a93d2bd38b33c56ee75223e1687c6f861027d`.

Start only to ship; actual ordinary LEGO equipment/black-red preview review, then one current catalogue, selected fixture, reviewed noncentral landing and four actual slots. No fabricated fixture/readback. Same planet/difficulty/type/environment across arms where possible; disclose seed/terrain differences. First actual landing starts a nonreset600-second observation clock; each separately requested weapon block is <=30 seconds. Review each real screenshot before the next action: draw2 .12s plus .4s settle, aimK .6s, stop the arm on clearly empty/wrong hands. Only if visible and safe, fire .8s with sampled frame and reloadR .12s with intermediate/final settling. No repeated combat loop. Ordinary return/quit, owned stop and all-row restore, independent A cleanup before B. Failed/incomplete visual states stay failed/incomplete.

## Outstanding QA and release constraints

- Five actual D1 mission completions recorded. D11/D12 mission completion remains open; doubled stratagem counts explicitly deferred. D12run52 failed1/3 flags with6 deaths and no manual fire; do not count it as a completion.
- Chaos0.5.19 narrow stability evidence does not qualify release/full stack. ZIP SHA `14911a27a76acb448c1749bc97c9de4f78a3098906f26a7cabd86bea540895f0`. Older0.5.5's interrupted test remains unaccepted. Resolved loading limits and later reproduced network-state crash are distinct evidence.
- Melee .7 sampled matrix is7 pass /3 partial /2 unobserved: Machete outdoor62 pass/city63 draw-only; Lance outdoor64 pass/city65 draw+move only; Saber outdoor66/city67 pass; Baton outdoor71/city72 pass; Hatchet outdoor73 draw-only/city74 pass; Shovel both unobserved. Audio/damage/all-tier coverage remains separate. .7 ZIP SHA `f183384e577f21ae9835e2899df1bdd39d898b32f1cf18396c79a8cfc665e8bb`.
- G30 Patriot muzzle origin remains unproved; Emancipator60 was unboarded. Other vehicle terrain/fire, Rover damage, Lambda/K2 voices, LEGO death/cue, clouds/colors, full-stack/repeated-mission and launcher DPI/keyboard/tray checks remain in the full QA ledger.
- G40 withdrawal-banner commando abandon -> standard mission in the same process remains open; routine ship returns in73/74 do not exercise this case. See `2026-11-30-g40-ordinary-transition-plan.md` and withdrawal lifecycle notes. No new hooks or HUD reset implementation was justified.
- G35 FRV audio still needs actually driven vehicle phases and human listening. Existing short/mislabeled partial clip is not proof of absence. See `CQA/g35-frv-existing-tools-execution-reference.md`; do not claim assistant heard audio when no audio perception was available.
- Co-op remains separate and unqualified. Native Linux remains Ethan post-shipping. `CQA/ethan-native-linux-validation-handoff-v2.txt` SHA `d911bcfd1b997520fd1ab4a631273a27673ec5a4a0795f8144f7ae3c44607e72` gives current supported logging workflow; final release artifact/hash fields are intentionally unset. No package was sent. It distinguishes lightweight support ZIP from same-run raw logs/crash report; do not substitute an old Linux binary's hash.
- Saved broad Windows2923 and Windows-hosted Linux290 test results are historical, not current final-release acceptance. Prior support-collection17+12 and lifecycle checks are saved. Rebuild/retest appropriate final artifacts after outstanding fixes; do not repeatedly run broad suites during unchanged preparations. A SaveReport root-vs-resolved refactor is an inactive draft, not a proven product bug.

## Storage, network and stopped activities

Core3, nine dependency roots and asset-kit cache were migrated to C: and verified; D: aliases remain. Physical originals remain in `.core-retained-20261201-*` locations. Avoid moving live Git metadata or deleting backups merely to simplify drive layout. Canonical paths plus junctions intentionally preserve existing consumers. Current space is sufficient for the reviewed tiny/no-op G36 plan, subject to its fresh capacity check.

Accepted network review: `CQA/core-migration-network-isolation-independent-review.json`, SHA `5fd302cfd9bb67187c83ba9304ed9261b574d71db66e412f11430ffe66d46aa5`; user-approved third RunAs completed15:25:17Z. It covers three moved C: executables and24 filters; observed sessions permit required loopback HTTP and block external/other loopback. Preserve immutable proof; normal startup does not reinstall rules.

Two earlier generic `cyber_policy` interruptions are not evidence of malicious activity; exact trigger unknown. Do not speculate or bypass. Later generated duplicate-Copy02 cleanup was explicitly rejected with **`rejected: blocked by policy`**, unexecuted; receipt `CQA/core-migration-copy02-cleanup-policy-stop.json` SHA `3c25c2d67c382265c3495221404f27b102fc03393e0bbda6d35448b7faa1c5d3`. Old25GB D: archive deletion was also rejected and unexecuted. **These affected cleanup activities remain stopped; do not retry through a different tool or script.** Any new policy rejection should be preserved precisely and the affected activity stopped. User authorization does not turn a rejected action into an executed one.

No new native hooks, process-memory investigation, dump investigation, or computer-use fallback occurred in this handoff segment. Continue through owned source, standard saved logs, supported harness APIs and ordinary reviewed input. Preserve results and narrow acceptance criteria rather than treating every compiled candidate as qualified.
