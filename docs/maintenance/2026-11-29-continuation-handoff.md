# Clonedivers continuation handoff — November 29

Start the Carbon takeover with [2026-12-01-carbon-handoff.md](2026-12-01-carbon-handoff.md). It records the final stopped adapter state, fresh idle/worktree receipts, accepted evidence and exact remaining steps; historical checkpoints below remain preserved.

## Current checkpoint - 2026-12-01: stopped for Carbon handoff after run74

Run74 passed only the sampled city Hatchet sequence: draw, short movement,
swing/follow-through, settled ready pose and return to P19. All 10 recorded tactical
samples showed 125 HP; this is not continuous safety, hit/damage, audio, fine grip,
all-LOD or mission-completion acceptance. Outdoor Hatchet run73 remains draw-only;
Machete/Lance city gaps and both Shovel terrain cases remain open.

Ordinary ship-menu Quit was observed. Forge recorded natural exit 0; eight original
installation files and both exact preference states were independently verified.
Historical harness `exit={}` / `clean:false` remains unchanged, so do not turn this
into a blanket clean classification. Cleanup: Q/gate-audit-run74-cleanup.json,
SHA3981d88969fc54785cc8487af47eb8280b94c0e878e3f4d51f7d619cdeb6614f.
World peer: Q/run74-hatchet-city-world-peer-review.json,
SHA082be932a25d4ee7550d1c425a564055c266a12299e82e510458f1fb3bbb0732.

After cleanup, rejected-tactical diagnostics and same-session final-result exit-code
collection were integrated. The 51 targeted canonical checks passed (6 manual,
40 lifecycle, 5 final-result); independent integration review is COMPLETE:
CQA/qa-reporting-source-update-independent-review.json,
SHAc09f5d877834bc289e94b70070209ac2d905ea4d329461805116b8dd851ba14e.
New manual source SHA6daa5d10a5f6b5d2ba88b483691736983a7913a83b56f769748af0b82e946245;
new session source SHA12dcb67f032c1379b0e89ae76d81ececba4ebdb87bfe8ae651939fadec515ed7.
These fixes do not infer the cause of exit or rewrite run73/74 historical receipts.

G36 shared view now exists locally: 144 baseline hardlinks plus three distinct v2
copies, 147 selected rows. Actual identity peer:
CQA/g36-shared-view-actual-independent-review.json,
SHAe7f217b68d1fd8d5c43d668f0cbd26abe53e7f396c757787da4ef1e634a6acf8.
The two whole dependency-pair overlays also exist locally at slot1049: six files,
6,536 bytes, exact two-resource allowlist and absent installed targets at this review.
Actual pair peer: CQA/g36-pair-overlay-actual-independent-review.json,
SHA9324a54891ebd48fde92e1ac32485668a9107f1f51f59fe931bc6de9fbe14e18.
Pair completion SHAdc29da4d522719348e59aa5d51f63fe991c9eecefc6e445146d9be7fafa9d2ce.
Neither view nor pairs have been staged or runtime-qualified. The draft runtime
adapters retain unset final bindings and require completed source/control-flow peer
review before any new case. No new runtime is authorized by this checkpoint.

User requested stopping here and handing off to Carbon. No deployment, release-pin
promotion or commit occurred. Native Linux remains Ethan's explicitly deferred
post-shipping validation with detailed same-run logs; it is not a passed gate.
CQA means C:/Users/goode/Clonedivers-QA; Q means CQA/qa/v230-holistic.
The dated sections below are historical and are superseded by this checkpoint.

## Current checkpoint - 2026-12-01 18:29 UTC: city Hatchet passed; reporting fixes integrated

Run74 completed the sampled city Hatchet sequence: P19 baseline, draw, W.3 retention
(~0.961m endpoint displacement), overhead swing/follow-through, settled ready pose,
and P19 return. All10 recorded tactical samples125/125HP, same avatar401; lastphase
84.164seconds after landing18:21:46.004810Z. Actual city streets/highrises visible.
Fixture planet100/D1/op50/record72/mission435/type105/seed1560485352/tags[3].
Ordinary slots[118,13,8,23], B22/body0/P19; .7, Chaos+HeavySEAF excluded.
Q/run74-hatchet-city-world-peer-review.json SHA082be932a25d4ee7550d1c425a564055c266a12299e82e510458f1fb3bbb0732.
No audio/hit/damage/completion/finecontact/allLOD claim; outdoor73 remains partial.
Root outcome Q/run74-root-outcome.json SHA9d39a939fab0eb8c6446f2869869410c19ed3aa91eacbbaba28f3700d321c686.

Ordinary Return confirmation bbda2a5f3f sent J1.2 then post-transition scene guard
refused; fresh observe7191a0916a proved ship. Actual Quit97ef0809 exitednaturally0
18:26:20Z, no recorded engineLog/networkCensus collection errors. Old harness exit{}
clean:false retained historically. Stop18:26:32Z restored8/8; prefs exactrestore
Q/melee74-preferences-restored.json SHAef5834fabcfa01fb37c96036db787a953ec683ef7a35cd7ad56899277b474dfb.
Independent cleanup Q/gate-audit-run74-cleanup.json SHA3981d88969fc54785cc8487af47eb8280b94c0e878e3f4d51f7d619cdeb6614f.
No game, active candidate or active harness marker. No running exec sessions.

AFTER74 cleanup root integrated two reviewed source fixes. Canonical manual_qa_step
SHA6daa5d10a5f6b5d2ba88b483691736983a7913a83b56f769748af0b82e946245 preserves
exact rejected tactical state in receipts; all guards unchanged. Harness session.py
SHA12dcb67f032c1379b0e89ae76d81ececba4ebdb87bfe8ae651939fadec515ed7 fills missing
Windows exit code only from validated same-session final result, never inventing how/clean.
51canonical tests passed (6manual,40lifecycle,5final-result), fresh startupfacts passed.
CQA/qa-reporting-source-update-20261201/complete.json SHAdf94160a85cd095c055668cbbc51a8d2a9c846f23da12502689013a49409b8ed;
original source bytes preserved there. Integration peer pending, no runtime qualification yet.
Old73/74 sourcepins remain historical; do not rerun their frozen tools against new sources.

Next: G36 whole dependency-pair matched LEGO A/B, same view/code/settings and P19-only
route (dedicated melee excluded). CQA/g36-matched-fixture-candidate-01 remains inert;
fixture/assets agents prepare small runtime adapters, root prepares one actual shared view.
No large view, overlay slot or runtime exists yet; current after74 facts must be bound.
No deployment/release promotion/commit. Linux validation remains Ethan post-shipping.


## Current checkpoint - 2026-12-01 18:10 UTC: run74 city start in progress

Root started final Hatchet city bundle CQA/run74-hatchet-city-final-01; exec87409,
log CQA/run74-start-actual.log. No ship or gameplay acceptance yet. Final plan
ec6c53f26279516c11960523810a947f006686e8ea819c6de2970ef90f137f62;
independent peer e489f5f28d328c3393a6b99310bca606e7b9ed7c10bc160d2be0829d0b45a8ab;
controller6ddd4407c21f7c25fe263dc71157be2b3804ce99891c76be6b53a62de13b6ab2.
Fresh Q/melee74-original-preferences.json SHA
db18815d4c5ee56170703724f7c1130d832a05e0cc71895c32fb97e87b972d39 at18:09:48Z,
docs absent/logs none CRLF original timestamp. Prelaunch no game/active markers,
Steam267308 and45,630,095,360B free. Single city[3]/D1 fresh catalogue required,
same .7/B22/P19/exclusions, one900s landing clock; no invented fixture or acceptance.
Helpers and plan stay in final folder; runtime evidence Q. Use explicit wrapper
-PythonArguments array. Root owns all runtime; release agent audits saved startup.

Run73 fully restored and independently accepted for cleanup, root outcome
Q/run73-root-outcome.json SHA077f6a1bd505bbab6568951f62e0e971735f8f40b52d4fb40e3b0fb235001423.
Hatchet outdoor remains draw-only partial. Exact spawning refusal is already in
controls.jsonl; saved review CQA/run73-landing-refusal-saved-review.json
SHAbe259073eb6f4ef2b3dbd2284e258e3194e1d5965b8ab60e66901900671c5524.

Two SOURCE-ONLY reporting candidates await integration AFTER74 restoration:
CQA/manual-rejected-tactical-candidate (candidate6daa5d10..., rootpeer95b25a52...)
and CQA/harness-final-result-candidate-01 (session12dcb67f..., peerd725eee1...).
Both preserve all existing guards/classification;5focused methods each passed.
Canonical manual685c/session61a6 remain unchanged for74. Do not activate mid-run.
G36 readiness CQA/g36-post73-matched-ab-readiness.json SHA9841d002526269c51fbd50e596950b2e7e7578196c3dff3fe6db5ff3f36f57f4;
assets agent prepares inert matched LEGO A/B, no large view or staging yet.
No deployment/commit/release promotion. Ethan Linux post-shipping unchanged.


## Current checkpoint - 2026-12-01 18:02 UTC: run73 partial; installation and preferences restored

Run73 Hatchet outdoor is draw-only PARTIAL, not a full sequence or mission completion.
Actual planet100/D1 op2/record2/mission37/type86/seed1817893057/tags[1], START FUEL PUMPS;
B22/body0/P19 and ordinary slots [118,92,23,8] verified. Landed17:49:30.305414Z.
P19 baseline and Hatchet draw visible. Move refused17:50:27.615838Z with zero input/samples.
Saved controls read reports life3, ready:false, state4, avatar still spawning. Later image is
consistent with respawn; death/damage cause remains unproved. No movement/attack/swap acceptance.
World peer Q/run73-hatchet-outdoor-world-peer-review.json
SHA03dea0588766fd17d16483a60b54e2274e9d7a15b723fed9906e81e4d09e847e.

Ordinary Return to Ship acknowledged17:53:14Z. Actual Quit Game confirmation held1.2s,
receipt melee73-ui-quit-confirm-d13b06c3; process exited before cleanup. Forge result records
exitCode0/gameExitedNaturally, but collection had engine-log/network-census sharing violations;
harness stop has missing exit fields and clean:false. Preserve this classification limitation.
No native crashes observed. Stop exited0 and restored8/8 original SHAs18:00:42Z.
Preferences restored exactly: Q/melee73-preferences-restored.json
SHA5c8b213fc5d559c013038705857991f39537b0c9bd038ac8875e355c90e98822.
Fresh root process check18:01:42Z finds no game processes:
Q/run73-post-cleanup-process-check.json SHA888b39a03d8f8f54dece54c2262852731d3def2d81d972437f36c7e6fc29b043.
Independent cleanup peer Q/gate-audit-run73-cleanup.json passed, SHAe21e1aea56bb224dfba9fbb46c8ae03bd1a64e836303947aa955dcf42c8cf1b0. No active game or staged candidate remains.

Final ordinary controller SHA81fb4bbb963628e918af22c796c7cf820dc34ef5ad4a97c038d23bf640097e55.
Run74 Hatchet city remains INERT at CQA/run74-hatchet-city-draft-01 pending accepted73 cleanup,
new pins and bounded next-case review; no trial, preferences snapshot or runtime exists for74.
Three agents continue cleanup audit, saved spawning-refusal diagnosis/diagnostic candidate,
and G36 matched same-wearer A/B preparation. Source work preserves all runtime guards.
All three core, nine dependency and cache migrations are accepted with retained originals;
blocked deletion stays stopped. No deployment, release-pin promotion or commits.
Ethan's native Linux validation is explicitly post-shipping with detailed logs, per user;
it remains unqualified until evidence. D11/D12 completion and remaining asset/audio/release gates stay open.


## Current checkpoint - 2026-12-01 17:22 UTC: run73 staged and idle on ship

Actual73 start exited0. Final plan f4a011eb16b4d688ef98abc8788680f1fa7c68bc3cbf0a7afe3d66590ce92c9b;
final peer84e0383c6c17fcf5f49e9972d907ae89fd2c4b63433d73292f925ab8a1dfa230.
Original preferences Q/melee73-original-preferences.json SHA706a38d099ba5528a01786dce400854f5311fc468504d85cd601e605126ce7fc
(Docs absent; Logs none CRLF, exact prior timestamp). Actual no-op proof passed146unchanged
rows out of157allocationrows,144selectedfiles. Shared peak9,610,056B plus2GiBreserve,
required2,157,093,704B versus46,506,360,832B free. Eight changes staged17:19:12Z;
backup CQA/rollback-backups/20261201T171855Z. Saved allocationPlan passed to stage.

Game275824, harnessrun Q/harness-home/runs/20261201-111912-mods-hellforge,
Forge sessionf023cc3f718b4fd88ba18ab92c3e0e86. Ship observed17:20:25Z;
actual B22armor3414071094/helmet3964228207/body0/P19secondary3981773112 match.
Eighteen modules loaded; Chaos and HeavySEAF absent. Ship image viewed by root.
No mission selected, catalogue queried, Hatchet chosen, drop or Ready yet.
Trial Q/reviewed-melee73-trial.json status awaiting-ordinary-melee-picker-loadout-review.
Root owns next ordinary per-action navigation; separate controller source/peer underway.
Do not launch another game or alter current installation. Stop+exact restoration remains required.

Cache final peer979b5a5d127a12be1e776a05c2bf747c553b94fa23779f8af0206dbac1cc4702 passed:
all3referring workspace links resolveC cache, physical original identity retained.
Linux remains Ethan post-shipping; no deployment or release pin promotion.


## Current checkpoint - 2026-12-01 17:16 UTC: migrations complete; staging fix active; run73 finalizing

Nine-root Cutover completed16:56:56Z, receipt d34aafbcd71e59c5dcb5573bf929d108732c328ac11e7465170b57e9fa44280d;
independent peer1d2a9e355b74d473ce353b3e79d38fdf7f2966695632846a108fc2d6ab8eb15e.
All nine D aliases resolve to canonical C trees; physical originals remain retained.
Cache Cutover completed17:14:28Z, receipt 8e9e82bf2ab720a2eab994d2481b9ec092c8d84831ad0ee1ca8e40292fa501db
at CQA/asset-kit-cache-migration-execution-20261201-cache01-Cutover/complete.json.
Its bounded final peer is pending. No migration process remains; retained originals must stay.

Canonical staging source was activated17:05:14Z: holistic_qa.py
65fea7d4c44777dd022197c8859ddac6d8058131682878ea0703275a3f90b388 and staging_noop.py
b78f954fbf4f3a4d0d2fdb312cd85a8217f3252d4431bbf9ea3a0dfa393f0285.
Actual update receipt5fc7989570df878a650e5f4d653915ec4765dbd1e7d20445d0dd68cfecbb1ae0;
new supported startup facts8203fae57541e7601b9f4e34e71065538405df2270a1125b5785ca0c0cbcebd3 passed.
The original source bytes/inode and historical activation pins remain preserved.
No-op content/space proof and actual staging/game have NOT run yet.

Fixture agent is finalizing run73 from reviewed source wiring and schema-v2 fixture,
binding new facts8203 and accepted network5fd. Independent final plan/pin review,
fresh original preferences, current Steam facts and actual space proof precede start.
Root owns runtime. No run73 trial, preference snapshot or gameplay accepted yet.
Ethan's native Linux validation is explicitly post-shipping with detailed logs, per user;
it remains unqualified until that evidence. Other QA/release gates remain open.
No blocked-cleanup retry, co-op approval reopening, commit, deployment or release-pin promotion.


## Current checkpoint - 2026-12-01 16:48 UTC: all nine aliases switched; final verification active

Cutover's full destination-before verification passed16:37:16Z. All nine intent/done
pairs completed16:37:17-20Z. The nine old D source paths NOW ARE junctions to canonical
C destinations; physical originals remain at .core-retained-20261201-deps03 siblings.
Do not assume those D roots are still physical sources. Keep both canonical C trees
and retained originals/common Git untouched until final acceptance.

Exec10806 remains active. Full after-alias verification started16:37:20Z, Python261212.
Active log remains CQA/core-migration-dependencies-nine-execution-20261201-deps03-Cutover-attempt02.log;
output directory CQA/core-migration-dependencies-nine-execution-20261201-deps03-Cutover.
No final complete.json or accepted Cutover yet. Current network/storage/source pins
and next-step sequence remain as recorded below. No source activation or gameplay.

G36 matched-runtime recipe CQA/g36-matched-runtime-ab-preparation.md SHA256
a56a9d51cc60c7e1c126cfcf6b8bbda112d4ec59298b805e4054af3682ec540e identifies the actual
55/56 wearer discriminator: LEGO armor3819612061/helmet4016909011 versus B22
3414071094/3964228207, with other gear/v2/overlay/code candidates held constant.
Fresh A/B must retain the failing LEGO wearer, not treat B22 visibility as its control.
Assets agent is preparing CQA-only tiny-fixture support for a prepared-file view with
unchanged v2 triplet plus one pair overlay; existing asset_overlay supports only one
triplet and run73's allocation adapter excludes overlays. No live view/hardlinks,
asset rebuild, runtime slot/case allocation or canonical source edit is authorized
by that preparation. Wait for source/fixture review and fresh actual capacity.

No co-op approval reopening, blocked-cleanup retry, deployment or release-pin update.
Ethan's native Linux remains explicitly post-shipping validation per user.


## Current checkpoint - 2026-12-01 16:27 UTC: Cutover active; run73 preflight schema fixed in candidate

Cutover10806 remains active, unchanged executor, actual log ending
core-migration-dependencies-nine-execution-20261201-deps03-Cutover-attempt02.log.
Source-before passed16:17:44Z; full destination-before verification started16:17:45Z
(Python13108). No alias/final Cutover acceptance yet. Keep nine/commonGit freeze.

Source review found run73 erroneously required top-level review.installerExitCode,
absent in the accepted5fd network review. The correctly pinned installerResult
already carries exitCode0 and remains checked. New fixture variant ONLY removes
that redundant missing-field check; five focused tests and independent peer pass.
Use CQA/staging-noop-candidate/run73-network-schema-v2/run73_fixture.py at final73
integration, SHA3c567ab707b50adcce8597eee035c30b2d0a3195a6467b5afe13e32ac6d2edf7,
not the older run73-wiring fixture. Peer SHA256
228143baca25e0a5ebeab5ede38fa6a721bcdb6bde96d3471aac22edf9133c2c.
Normal supported startup writes per-session network probe reports, not installed
marker/programlist/egress. Conditional installed-rule repair DOES rewrite those
files and must continue to invalidate pins. No lifecycle exemption was added.
Trace CQA/run73-network-proof-lifecycle-source-review.json SHA256
9a235a8dcd21cfca1b1510200809c728b3d37e2034a60e57b94ae1f1a1454c99.
Original candidate/currentQ/history5fd and q/helper/source-update remain unchanged.
New fixture PLAN_SHA stays unset until actual migration/sourcequalification/finalpins.

Bounded existing event-log check for run69 was inconclusive: Sysmon absent,
Security log access denied before event querying. No event records, elevation,
new instrumentation or alternative access. Sender/cause stays unknown. Receipt
CQA/run69-bounded-existing-process-eventlogs.json SHA256
0efe7cd5ad8dda3c2e5428f79f7dc371b7662bf5e1bac6088bc9b885b749fb9b.
Prepared Windows release-copy draft remains internal/unpublished; nativeLinux is
explicitly post-shipping on Ethan's machine. Other outstanding gates remain open.
No runtime, co-op approval reopening, rejected cleanup retry or deployment.


## Current checkpoint - 2026-12-01 16:18 UTC: recovered Copy accepted; Cutover running

Recovery full verification and source-after both passed; runner30068 exited0.
Full verification a834c5eb1b0341da6a5a53b0acb68b598a996d9648c28e519c5c8bb785eb0c7d;
source-after65e33fda2dcfa6cc35507ae74d40cf338cbab9e84c56a046d0b82e81efbf20fa.
Saved result peer9e44df33c5445b6fd81c7f2aa2d15e3ad3e26518c75ad29f3cd9ef39979ead38
verified9 roots,209,283 names,617 hardlink groups,254,122 ACL nodes, exact8 owners
and251,381 permitted AI-bit clearings. No new payload scan by the peer.
Truthful recovered Copy CQA/core-migration-dependencies-nine-copy-recovery-01/complete.json
SHA d2db3bf9c1918318730456a958e26951399795707f1016f488ddf71c9c684f1e.
It preserves original failed Copy exit1 and repair provenance, records new exit0 checks,
and fabricates no transfer counters. Completion binding peer58d43e80d7282696b4d1f0bbb76076f47278dd43e96eafa207735c41900853a6.

Actual Cutover now running in exec10806 with unchanged executor df2def...41849,
RunLabel20261201-deps03 and recoveredCopyd2db above. Correct active log:
CQA/core-migration-dependencies-nine-execution-20261201-deps03-Cutover-attempt02.log.
Output directory is the same basename without-attempt02.log, ending -Cutover.
Initial invocation array-splatted strings to a PowerShell script and failed Phase
ValidateSet before the executor body; no execution directory or file operation began.
Saved deps03-cutover-invocation-binding-failure.json. Corrected invocation uses a named
parameter hashtable from the same pinned template, with all prerequisite pins rechecked.
Do not mistake the first empty/base log for the current run or repeat this binding error.

Cutover must complete original source-before, full destination-before, journaled
retained-original moves/aliases and full after-alias verification. No final Cutover
acceptance or game launch yet. Nine roots/common Git/frozen helpers remain frozen.
After actual Cutover+peer: old-q readiness, new staging source activation/readiness,
final73 pins and fresh preferences/space/content proofs, then Hatchet gameplay.

Ethan native Linux validation is explicitly post-shipping per user; final artifact
identity remains unset. Supported logging handoff CQA/ethan-native-linux-validation-handoff-v2.txt
SHA d911bcfd1b997520fd1ab4a631273a27673ec5a4a0795f8144f7ae3c44607e72.
The suspected report-root defect was NOT reproduced: ZIP already carries observed
canonical root and its preference field is presentation metadata. Isolated refactor
is unqualified, not built/activated; no canonical report source changed.
G35 audio reference f6eeeada28e53e38e4e56e47d12477a50c7e73e447c2f975f291640a4fa6cdf1
records actual assistant audio-input limitation and need for human listening.
No co-op approval reopening, rejected-cleanup retry, deployment or release-pin update.
Earlier checkpoints are historical.


## Current checkpoint - 2026-12-01 15:55 UTC: exact attribute repair passed; full recovery verification active

The all-nine metadata scan confirmed exactly two mismatches among254,122 nodes.
Both destination attributes were corrected Archive32->Normal128 at15:50:56Z.
Actual repair CQA/deps03-attribute-repair-01/complete.json SHA256
017232c5e6e476317ee42a39b283c194fb88c194b3fde4a0687c0c65baf60536.
Independent actual-repair peer CQA/deps03-attribute-repair-actual-independent-peer.json
SHA94ad413ae5ad854c1e2b73be89b122534e1f3b9a163d7cbb5252eac668fb3b10:
all6 journals agree; both sides42 bytes total retain hashes, identity, size, mtime,
nlink1, empty streams and modern descriptors. Original sources unchanged.
Repair executable8324a96049ac0bd4016a7985a02624cf16efa6844c14c8562db07ef25bd9a5e1;
source peer e6520ccb842bb4c99beef6072092d0a53ee7434ed82fbb80ad4b8835e1954982.

Fresh unchanged full verification started15:52:33Z under exec30068 (Python265208).
Directory CQA/core-migration-dependencies-nine-copy-recovery-01, full-verification.log.
Runner CQA/core-migration-dependencies-nine-recovery-run.ps1 invokes the original
full verifier and then original source-after metadata check with pinned idle/freeze
checks, retaining command exits. It does not finalize Copy. Failed Copy03/log remain
unchanged; no bulk recopy or Cutover. After both commands exit0, obtain independent
actual-result review and create a truthful recoveredCopy completion with failure,
repair, new verification and source-after provenance. Existing Cutover still requires
its own destination-before and post-alias checks; retain original D trees.

Future cache executor separately corrected exact anchor attributes after hardlinks:
CQA/asset-kit-cache-migration-execute-attributes.ps1 SHA256
72c5136a0bac9d7708e4c2a4845345365fb2df2098340e507563140b1c922b24.
Four actual tiny-loop cases pass, with original three failures reproduced; shared
hardlink identity preserved. Independent peer2bbb7a6ebde8ee2ff467068e248b13a45bbe237003671c73974554f0be772d16.
Frozen originals unchanged. Actual cache move has not run and is not a gameplay gate.

Local WSL listing returned not installed. Availability result saved at
CQA/native-linux-availability-20261201.json. The user answered that Ethan's machine
is available but native Linux must be tested after shipping, with detailed logs.
This moves native Linux to explicit post-shipping validation, not a passed result.
Exact answer: CQA/native-linux-user-validation-plan-20261201.json SHA256
eeabda2359506217238e0abb26bb2eeed0ab0d3e16e4d44cf861536574b3efa2.
Prepare a supported logging handoff. No OS install or co-op approval reopening.
Canonical staging source remains old590bc, run73 unstarted, network qualified5fd302.
Rejected cleanup remains stopped; no deployment. Earlier checkpoints historical.


## Current checkpoint - 2026-12-01 15:46 UTC: Copy verification refused; exact attribute defect isolated

Actual Copy94467 exited1; it is NOT accepted and no Cutover ran. Full verification
reached empire-forge and refused an NTFS metadata dictionary mismatch. Failure receipt
CQA/core-migration-dependencies-nine-copy03-failure.json SHA256
3debbf10ac90aebfe26fb5e50a976e39bc2e3ca7e2e5f57782e2708294e6096b
preserves the exact error and log hash. Original nine D trees remain untouched.

A bounded saved-inventory metadata comparison checked233,673 empire-forge nodes:
exactly two files expected Normal128 but copied Archive32, no alternate-stream name
or size differences. Both are test fixtures below tie-prerequisites-astra/source/
artifacts/tests/02184e63e8d24cc5ad1f646a43710274/hosts: read-only and
read-only-no-newline. Locator SHA8280a7860073169e18d894adc7e204862c933cef9f22b5c35d308bd3ae038899
at CQA/deps03-empire-metadata-mismatch-locator.json. An all-nine attribute-only
scope check is in progress; no payload rescan or repair yet.

Tiny owned-file reproduction confirms File.Copy adds Archive when absent; the
executor explicitly restored only directory attributes. Exact SetAttributes restores
original file flags while preserving tested bytes/mtime/ADS. Probe receipt SHA256
5cb3265383f3fbeabf8d1d65f0c3f127430cf288d168a29ae21c728fdc23acc5.
Prepare a finite-path, journaled attribute repair, then obtain an unchanged full
verifier result in fresh recovery evidence. Do not overwrite the failed attempt,
re-copy135GB, waive exact metadata comparison, or claim earlier partial hashes as a
completed verification. Frozen helpers remain unchanged. Canonical staging source
activation/run73 still waits on actual accepted migration. Network isolation remains
qualified5fd302 from the successful third administrator attempt. Rejected cleanup
remains stopped; no game or deployment. Earlier checkpoints are historical.


## Current checkpoint - 2026-12-01 15:37 UTC: network update qualified; copy verification active

The user requested a third UAC attempt. The existing approved installer then started
and exited0 at15:25:17Z. C-path isolation independent review is qualified:
CQA/core-migration-network-isolation-independent-review.json SHA256
5fd302cfd9bb67187c83ba9304ed9261b574d71db66e412f11430ffe66d46aa5.
It binds the third process result, installer report, marker, exact three-program list
and egress report: canonical C root, provider619632a2-ea89-7957-2875-0add963da62a,
24 filters, backend40558. External IPv4/IPv6 and other-loopback denial passed;
backend loopback10061 is connection refusal with backend absent, not HTTP health.
No game launched. Earlier two canceled OS requests remain historical, actor unknown.

Nine-root Copy session94467 completed bulk data transfer and permission application:
254,122 nodes checked,251,239 changed. Full destination content/metadata verification
is still running; no Copy completion or dependency Cutover accepted. Original D roots
and frozen migration helpers remain unchanged. Do not restart or scan trees for progress.

Guarded no-op staging candidate passed source and focused controls review. Candidate
q65fea7d4c44777dd022197c8859ddac6d8058131682878ea0703275a3f90b388,
helperb78f954fbf4f3a4d0d2fdb312cd85a8217f3252d4431bbf9ea3a0dfa393f0285.
Separate activation/new73 wiring peer passed:
CQA/staging-noop-candidate/activation-independent-peer-review.json SHA256
e0b5365889684177811be9ba3a56ebfe0b5c633b05487e65b6fdaa10984ca0aa.
No activation or actual content-proof allocation forecast yet. Canonical q remains590bc;
actual nine Cutover and later old-source readiness are mandatory before supersession.
Historical activation/readiness pins remain immutable. New source qualification and
accepted network review must be bound in final73 before staging. Rejected cleanup
remains stopped. No deployment or release-pin promotion. Earlier checkpoints historical.


## Current checkpoint - 2026-12-01 15:24 UTC: bulk copy done; permission application active

Dependency Copy session94467 is still running. Bulk file transfer reached206,400
unique anchors; ACL application is past160,000 of254,122 nodes. Full destination
verification and source-after check remain pending; no dependency Cutover accepted.
Use saved copy-progress-*.json and Copy.log, not repeated destination tree scans.
Current C free47,200,927,744 bytes is already23,130,199 bytes below the old run73
47,224,057,943-byte whole-pack staging forecast, before the optional242MB cache move.
A guarded allocation-plan correction is being developed in CQA candidate files only:
content-proven no-op rows may be excluded only when staging refuses their drift before
backup/temp allocation; changed rows retain new+2old costs and existing reserve.
No guard bypass, deletion/reuse credit, canonical QA source activation or stage has
occurred. Historical q590bc/activation/readiness pins must stay immutable; any accepted
source correction requires a new explicit qualification chain and future73 repin.

The user explicitly approved the C-path isolation update, then explicitly requested a
second Windows prompt after the first failed. Both Start-Process RunAs requests returned
Windows' "The operation was canceled by the user" before any installer process started.
First15:02:09-15:04:11Z; second failure completed15:08:37Z. Actor/cause remains unknown:
this can not establish that the user clicked Cancel. Exact errors are retained in
CQA/core-migration-network-install-process.json and
CQA/core-migration-network-install-attempt02-process.json. No installer report, probe,
network change or game launch occurred. Do not automatically retry. Root asked whether
either UAC prompt appeared; that visibility question remains unanswered. Chat approval
is recorded, while Windows consent is incomplete. Tool and interactive console both
reported session1, so a different-session explanation is not established.

G36 A/B diagnostic artifacts passed independent byte-level review:
CQA/g36-dependency-pair-ab-independent-artifact-peer.json SHA256
3a79994ee9258d127711fa2f42a0e687ba63f6662bd68dcf0c48dab8dee9f97d.
No runtime allocation/staging/hand-fit acceptance. Rejected duplicate cleanup stays
stopped; no deployment or release-pin promotion. Earlier checkpoints are historical.


## Current checkpoint - 2026-12-01 15:00 UTC: dependency Copy active; diagnostic assets prepared

Nine-root manifest completed14:39:29 UTC, SHA1873394e4e2e46ac930575c62fa6e126e8e3a5f5b63fc8bc84e38ff9d098d2cb.
It records209,283 file names,206,400 unique anchors,617 closed hardlink groups and
254,122 non-reparse metadata nodes. Unique data135,075,681,691 bytes; destination
cluster-rounded data135,587,557,376 bytes plus20GiB reserve fits current capacity.
Independent manifest peer SHA0955e585efaadb89d7d522345d0110d555405fc8fc1fe38d5c39425acd0f7784.
Named supplement SHA cc37c9b050511edbf1de39a821c653e862812383b2d5a687d251aafc4f567a64
has19 descriptor classes:2 exact prior classes and17 newly tested classes.
All17 owned temporary DACL applications/readbacks and153 negative controls pass.
Exactly8 historical Administrators-owned nodes receive the copying user's ownership
on the new copies; source ownership/ACLs stay unchanged. All other group/DACL/control
checks remain strict, with only the previously defined AI-bit-clearing allowance.
Final policy peer SHA b90f0d941b2a1922cd4da6016c07a5b3074b67522865733543aede749087ed08.

Actual guarded Copy is running in exec session94467. Log:
CQA/core-migration-dependencies-nine-execution-20261201-deps03-Copy.log.
Its source-before check passed14:48:10 UTC. A name-only concurrent destination count
at14:58 found42,374 of209,283 expected names; this is progress, not verification.
No Copy completion or dependency Cutover is accepted yet. All nine source trees,
common Git metadata and migration helpers remain frozen. Original D trees remain.
Use the exact tool/manifest/freeze/policy pins recorded in the execution and final
peer receipts; do not restart, alter helpers mid-run or treat partial targets as complete.

A separate future asset-kit-cache plan/tool set passed source and tiny fixture review,
including ADS/ACL/retained original/referring junction behavior. Actual cache migration
waits for accepted nine-root final receipts, fresh freeze/manifest/capacity/policies.
Tool peer CQA/asset-kit-cache-migration-tools-independent-peer.json SHA256
5ea59be4a1de31b018e0bcc7b2ced419078e78dd84c208a67c0b5f570f6b962c.
This one242MB cache is referenced by three build-workspace junctions; it is not proven
to block gameplay. No actual cache move occurred.

G36 static closure has complete archive-directory coverage for only8 of180 selections;
190 unavailable indexed variants leave172 incomplete. Five candidate resources load
last; four existing dependency overrides match the prior fixture. No new defect proven.
Native/v2 and selected baseline UNIT joint hashes/order agree; the extra BONES channel
resolves at joint14. Native/v2 rig tables match; selected baseline rig/state-machine
bytes differ, without a qualified evaluated-pose/state-machine interpretation.
A whole-pair A/B diagnostic is prepared using existing supported archive packing:
A exact selected BONES/state-machine pair, B exact native pair, same typed IDs/order
and header, unchanged v2 resources. Both tiny archives roundtrip exactly. Build receipt
CQA/g36-dependency-pair-ab-20261201/report.json SHA256
498393354281f096694387d51e3fd17e273804fc825b76501e26ad2d32d6c672.
The local1198 filename is not runtime slot allocation. Global sharing remains unqualified;
no grip fix, runtime or production acceptance follows. No staging/game/network action.
C-path network approval remains pending; earlier rejected cleanup remains stopped.


## Current checkpoint - 2026-12-01 14:32 UTC: resumed; dependency manifest running

Resumed after the three agents reported usage-limit failures. No game/launcher/runner
was active on resumption. Read-only canonical Git/path/facts checks passed again:
CQA/core-migration-readiness-02/complete.json SHA256
a9ff998bcad0f1c38f4524ccd18f9316b8795ee02233865e925ee174df38ff0b.
All three D aliases still target the canonical C roots; retained original root
folders remain physically present. This is not a new full retained-tree hash.

The expanded nine-root migration tooling passed independent source review, tiny
Copy/Cutover fixtures and focused guard controls. The four added leaf folders
preserve the previously external hardlinks; no unrelated source roots were added.
CQA/core-migration-dependencies-nine-independent-peer-review.json SHA256
48e93239648fec07ba1cf8d43f7be61a26a50c526621db7f649be7050611a526.
All writers renewed the nine-root/common-Git freeze; fresh receipt deps03 SHA256
b3b595eb7c1a8b474151ad5e50d33c2d5651d663c82f057efa6fc8cd335f612f.
Root started the full manifest in exec session50717; output directory is
CQA/core-migration-dependencies-nine-frozen-20261201-deps03, log is the same path
plus .log. It is still running, not accepted; no actual dependency copy started.
After actual manifest completion, scan named ACLs and derive/review exact policies
using core-migration-dependencies-nine-postmanifest-acl-recipe.md. Its metadata-only
proposal generator passed7 focused controls and root source peer0904c9d159043c2759194a467af17ab2324b689e41e3cee9a13b87f7f9eb0ab3.
Do not carry core16-owner exceptions into this new scope or skip unknown classes.

Run73 Hatchet outdoor bundle binds actual72/migration/activation/preference lineage.
Its source and wrapper addendum passed; one explicit network review pin remains
unset and prevents staging. Q/run73-wrapper-independent-peer-addendum.json SHA256
b815a52fa5e00b0c0601a9dab2679934207d8d6e0e91e85db09b296d7684084a.
NEW73 uses cached offline Python3.13.2/Pillow11.0.0. A concrete process-environment
restoration bug was reproduced and corrected in both wrappers: originally absent
variables are removed instead of becoming empty strings.4 NEW73 and3 shared mocked
controls pass. Shared wrapper now SHAead05b59d8d93fa77d4d96fb0bfb0ff18489c2a9c9f1d1aeb00f2c40a73c18da;
original90d5 bytes are archived. Historical receipts retain their original pins.
No run73 trial, preference snapshot, staging, gameplay or network action occurred.
The earlier explicit C-path network-isolation approval remains pending.

New assemble_stud_blaster_candidate.py creates a local G36 JSON proposal only.
Actual r55 smoke found a global-slot gap; the corrected selection-derived bindings
are1044 unless droids and1048 with droids. Exactly one reviewed v2 triplet appears
in each of180 profile/option selections. All678 baseline rows, metadata, policy and
version are unchanged;11 focused controls and independent review pass.
CQA/g36-local-assembly-independent-peer-review.json SHA256
830372c9c90d931e29760d02876ebf8e52b245992de7f6afb543ba0b3197d283.
Local candidate SHA8f3ea74d90df99704ecf7b8f8d2e05a8c766d968a6eba63627ae82c48f3437c4.
No assets were rebuilt/copied/staged/uploaded; override closure and runtime acceptance
remain open, including failed LEGO grip and B22 fine contact/distance/lighting.
No release promotion/deployment. All earlier policy-rejected cleanup activity remains
stopped without retry. Earlier checkpoints below are historical.


## Current checkpoint — 2026-12-01 02:47 UTC: core migrated, canonical configuration active

The dev, lab and HellForge roots now reside under C:/Users/goode/Clonedivers-QA/project.
Their original D paths are junctions; all three original physical trees are retained
with .core-retained-20261201-core02 suffixes. Continue working through the authorized
D:/ClaudeWork/clonedivers-dev alias; do not use the OneDrive checkout.

Core Copy02 and final Cutover passed full content/stream/link verification:
119,447 files, 88,242,161,917 logical bytes, 200 hardlink groups and 145,758 ACL nodes.
Security scope explicitly allows 16 recorded copy-owner changes and 83,282 recorded
clears of the ACL auto-inherited bookkeeping bit; access rules/group remain exact.
SACLs were unreadable, so no full SACL-preservation claim is made. Original trees remain.
CQA/core-migration-execution-20261201-core02-Cutover/complete.json SHA256
8317b454d7a353022684a4688a5521f0e6e0deca4d20d158803a1b2a286dc7f8.
Independent bounded saved-result/actual-alias peer:
CQA/core-migration-core02-cutover-independent-peer-review.json SHA256
6247b8c07d8013c4260bb6f193be95d594450311918ec039a7082a4eecc01304.

Reviewed canonical QA configuration and launcher preferences are activated, with
original inode and independent byte archives. Activation complete SHA256
aefe0e88a5928ab3c63864895b9184e0f60c6b2ea99c3e599328c1663e449a2a.
CQA/core-migration-readiness-01/complete.json confirms read-only Git/worktree/path
and harness facts (SHA1b6833d0b28e56a27be01091c53880668fb1bcefc30348ff6d16b2f1e6997ef8).
CQA/core-migration-preference-bridge-01/complete.json proves historical72 preference
bytes/mtime/absence against canonical paths (SHA4df7f59ff13d1571ab82d578b8b423c76285fa6273097a7d6aec772f3f74ceef).
This baseline is not a run73 rollback snapshot. No new game has launched.

Gameplay is held for C-path network-isolation qualification. Existing copied reports
still name D programs. Exact three-program maintenance proposal and independent byte
preimages are prepared; the user has been asked specifically to resolve the earlier
canceled administrator/UAC prompt. No installer/probe/elevation/co-op change executed.
CQA/core-migration-network-preimage-01/complete.json SHA256
1a5c006957b3f1e0164b7f3907006dd072735fa6ab566d4216c434c8169a6460.

Dependency manifest attempt deps01 refused before content hashing: five planned roots
have hardlinks outside their scope. Metadata planning identifies four related build
folders closing 198 groups/486 external names, adding 19 unique files (~3.21 GB).
No dependency copy is accepted. Expanded scope/tools/freeze require review. Planning
receipt CQA/dependency-hardlink-closure-investigation.json SHA256
e8b8f4c88c7c7c49a231bb0a952f45276960ccd86c5c03435b3dd5a0e98d2e43.
Directory-size-only observations are recorded, not treated as frozen acceptance.

Generated duplicate-copy cleanup is STOPPED after automatic approval review rejected
the independent receipt-writing command before dispatch: exact reason
"rejected: blocked by policy". No specific classification reason was supplied; do not
speculate or retry via another agent/tool. No payload hashing/deletion occurred.
CQA/core-migration-copy02-cleanup-policy-stop.json SHA256
3c25c2d67c382265c3495221404f27b102fc03393e0bbda6d35448b7faa1c5d3.
The older rejected D archive deletion also remains unexecuted.

The user separately denied initiating Steam shutdown. Run69 sender remains unknown;
bounded owned-source search found no literal shutdown command but cannot exclude other
actors/dynamic commands. Saved user response SHA d095c0b5fc535cca1c289338dc4c5de8152d54c55644fab549850c01f791581e.
Run71/72 narrow Baton acceptance remains unchanged; Hatchet/Shovel, partial city melee,
D11/D12 completion, detailed assets/audio, co-op/native Linux and release regression
remain outstanding. No deployment or release-pin promotion. Earlier checkpoints below
are historical. CQA means C:/Users/goode/Clonedivers-QA.


## Current checkpoint — 2026-12-01 01:17 UTC: run72 closed, narrow city Baton pass

Run72 stopped normally and restored eight installation originals at01:13:34 UTC.
Independent cleanup verifies all eight SHA values, both exact preference states
(bytes/mtime/absence), no game/active candidate and no recorded native fault.
Q/gate-audit-run72-cleanup.json SHA256
e0a387df3f1d6671ec682929f4a80a4c07680281b0b9dde52c6317e6f3ce955d.
Actual ship Quit highlight/dialog were independently reviewed; backend natural
exit0 completed01:13:17.5137988Z, jobActiveAtStop1/jobEmptytrue. Preserve the
harness summary's missing exit metadata separately; do not infer a crash from it.

run72-stun-baton-city-world-peer-review.json accepts only `.7` Empire/lighter/B22
city Baton draw/blue tip, short movement, sampled raised swing/arcs/follow-through,
settled-ready and P19 return. No hit/stun/damage/audio, continuous animation, fine
grip, all lighting/LOD/mode/tier or mission-completion acceptance. Together with71,
G22 has six sampled terrain cells, two partial city cells and four unobserved
Hatchet/Shovel cells. Full G22/G38 and other release gates remain open.
Runtime is held for core migration preparation/verification. No core files have
been moved or canonical config activated by this audit; no deployment/pin update.
Earlier checkpoints below are historical.

## Current checkpoint — 2026-12-01 00:55 UTC: run71 closed, narrow outdoor Baton pass

No active game or staged candidate. Root restored eight installation originals at
00:53:27 UTC; independent verification also confirms the two original preference
states exactly (bytes, timestamp and absence). Receipt:
C:/Users/goode/Clonedivers-QA/qa/v230-holistic/gate-audit-run71-cleanup.json,
SHA256 019df3af35bb89b33896d4f19715e9a5b801e8d71b44c791f41f75dbcae56581.

Run71 `.7` Stun Baton on lighter Empire/B22 has sampled outdoor draw, short movement,
raised swing/blue arcs, follow-through, settled-ready and P19 return evidence per
run71-stun-baton-outdoor-world-peer-review.json. No hit/stun/damage/audio, continuous
animation, fine grip, all lighting/LODs/modes/tiers or mission completion is accepted.
Baton city remains unobserved. G22 now has five sampled class/terrain sequences,
two partial city cells and five unobserved cells; full G22/G38 remain open.

Actual ship Quit highlight/dialog independently reviewed after ordinary return.
Backend natural exit0 at 00:53:14.2838797 UTC, jobActiveAtStop0/jobEmptytrue; saved
loader text contains no recorded native fault and collection-error fields are null.
The harness stop summary separately lacks exit metadata and says clean:false;
this does not erase the direct backend evidence. Operation/Abandon HTTP200 was
recorded at 00:52:13.1018277 UTC; no Mission/End or earned-result statistics exist
in the saved mission bodies. Initial preference-restoration invocation used a
wrong trial filename and failed reading before journal/mutation; correcting the
caller argument succeeded. This is a caller error, not a game failure.
No deployment or release-pin update. Earlier checkpoints below are historical.

## Current checkpoint — 2026-12-01 00:47 UTC: run71 mission Start accepted

Saved backend accepted Mission/Start HTTP 200 at 00:46:07.8817122 UTC.
Accepted SetMaxRewards identifies mission e0f964ac-d780-4b11-afaf-932cf86ee4dc;
its cap of 15 is not an earned reward. Trial records landing at 00:46:39.668852 UTC.
Declared/current selection is planet 100, D1, operation/record 1/1, mission 43,
type 89, seed 1279378647, tags [1], race 2. These catalogue fields are retained
separately from the more limited Start request body. Saved snapshot and bodies:
C:/Users/goode/Clonedivers-QA/qa/v230-holistic/gate-audit-run71-start.json.
Eight files remain staged. Root owns runtime; Baton draw/attack and mission
completion remain unaccepted by this audit. No helper/source/trial edits or
runtime calls were made. Prior ship and cleanup checkpoints below are historical.

## Current checkpoint — 2026-12-01 00:39 UTC: run71 active on ship

Run71 reached ship at 00:38:41 UTC after Steam was restored as a prerequisite.
PID 261760; Forge session 5f624f8dc3484da6bee081c4c7d0a409; harness run
20261130-183745-mods-hellforge. Eight candidate files remain staged; root owns
ordinary fixture selection and all runtime actions. No mission Start or Baton
world acceptance is established by this checkpoint.

Independent saved-file identity review verifies all eight staged hashes and their
original backups, all 36 source pins (including the corrected lifecycle ownership
source), 18 positive loaded modules and dedicated melee 1.5.2-clonedivers.7.
Chaos and heavy SEAF remain excluded; FRV/G36 overlay slots 1048/1100/1101/1102
are absent. Receipt: C:/Users/goode/Clonedivers-QA/qa/v230-holistic/gate-audit-run71-identity.json,
SHA256 1dfd3f24d3de199d605b3e264f5ad2f9f14e0c4e9501ea93a0e2c0ceb2df7950.
No runtime calls or trial edits were made by this audit. Run70 remains an unlaunched,
restored prerequisite failure; run69's posted-close sender remains unresolved.
No deployment or release-pin update occurred. Earlier checkpoints below are historical.

## Current checkpoint — 2026-12-01 00:31 UTC: run70 never launched, restored8/8

No active game or staged candidate. Run70 staged eight files, then refused launch
because Steam was absent: registry ActiveProcess pid0 and no steam.exe. Root
restored the eight originals at00:30:02.647853Z. No PID, harness run, Forge session,
Baton selection, Ready or game/backend log was created; no clean-exit/Quit claim.

Independent gate-audit-run70-cleanup.json verifies8/8 original files, no process/
active candidate, and both preference states unchanged exactly against the prior69
snapshot pinned by70 plan (SHA549b876cc8a63d5a47223920380cf04331f9767bde36e5a8b3eadb426b32eb26).
No fresh70 preference snapshot was taken before this startup refusal; no selection
or preference restore action was required. Cleanup receipt SHA
4884913eba283314ddbbe33e9df4217073d5e91aaa47162cc0b957f914b3d849.
Steam absence is a new observed startup blocker, not proof of run69's initiating
WM_CLOSE cause. Run69 sender remains unresolved; both Baton terrains unobserved.
Lifecycle source correction and support-report collection-error fix retain their
independent peer passes; no runtime qualification, deployment or release-pin update.
Steam incident supplement: saved bootstrap/console text records explicit `-shutdown`
at18:07:10/18:07:14 Central (00:07:10/00:07:14Z), after game WM_CLOSE00:07:02.070Z
and watchdog termination00:07:05.081Z. Independent bounded reread of the two named
logs confirms excerpts and UTC conversion. Initiator/relation remains unproven.
Evidence: Q/run69-steam-shutdown-text-supplement.json and independent text review
Q/run69-steam-shutdown-independent-text-review.json,
SHAa37cc2e953180ac33f5ba3c12167683f3088635505bc411f838e8b89a08d09f7.
Root's bounded recent-tool/two-known-rollout search found no issued shutdown
command; it is not complete absence proof. User denied closing the game. Root
started ordinary Steam silently/hidden at00:33:28Z (PID267308) to restore the
prerequisite; no new game or runtime acceptance follows. Immutable69 cleanup unchanged.

## Current checkpoint — 2026-12-01 00:09 UTC: run69 unexpectedly exited, restored8/8

No active game or staged candidate. Run69 city Baton case exited before Baton
choice/Ready. First NONE→MACHETE highlight step completed; the next down command
refused because no active isolated game existed, before input/receipt creation.
No requested menu Quit, Mission/Start or Baton selection/save/world acceptance.

Independent gate-audit-run69-cleanup.json verifies eight installation originals
and both unchanged exact preference states, no game/active candidate or recorded
native fault, and zero Mission/Start requests. Backend records natural exit0 at
2026-12-01T00:07:06.7599430Z, jobActiveAtStop1/jobEmptytrue. This does not establish
exit cause or a G38 menu-Quit pass. Saved clean-exit module text contains startup
initialization/wrapping only. engineLogError and networkCensusError both report
IO_SharingViolation_File; no causal connection to the exit is established.
Receipt SHAe9e337da3eb8f6d967002d7131334f879910555221f74e202b3f421c5caa555a.
Run68 remains a distinct unlaunched catalogue mismatch; Baton outdoors/city remain
unobserved. No deployment or release-pin update. No native investigation performed.

Later clarification: the user explicitly denied closing the game. Root separately
read current clean-exit.log recording posted WM_CLOSE at00:07:02.070Z and watchdog
TerminateProcess(0) at00:07:05.081Z. This later text is separate from the frozen
module-log cleanup snapshot; sender/cause remains unresolved. Provenance review is complete in
Q/run69-unexpected-exit-source-review.json, linked to the separately pinned
Q/run69-clean-exit-current-text-supplement.json. Frozen cleanup remains unchanged. Local support-report collection-error preservation passed17 focused
formatter checks plus12 NoSession checks; independent source peer PASS. See
2026-12-01-support-collection-diagnostics.md and CQA/support-collection-review/
independent-peer-review.json (SHAb7451e81b4424b857aa29e8666a975a2a776e2af7f9ff25f2d06162324ecc79f);
no shipping publish. Read-only launcher/request audit found no stop request in the
available147 backend HTTP rows; only a00:06:59.999 heartbeat in the15-second window.
Original/copied stop-observation.signal and logs/session-runner.log are absent.
Those game-backend logs are not a lifecycle-control audit: sender remains unresolved.
Evidence: Q/run69-launcher-lifecycle-readonly-review.json.
Lifecycle source fix independently reviewed: `stop`/`finish` retain the expected
session identity across waits/reloads/cleanup; `watch`, smoke and soak pass their
original manifest. Peer review found and reproduced the initially missed watch
replacement case, then verified its fix. Nineteen focused controls and29 existing
mocked lifecycle tests pass; three synthetic dump cases excluded. Final session.py
SHA61a6de1274b6ef46ef93564df160dc3d34d1bbdcf2cd87fbd7a352bc19cd5b78.
Evidence: Q/harness-session-ownership-final-review.json and independent peer
Q/harness-session-ownership-independent-peer-review.json,
SHAc91aea50b8247a9a90cfb9f96c8ddaed6afc1b282c241ff09e212975d0f719f5.
These are bounded ownership checks, not an atomic global lifecycle lock or a
complete per-input mailbox guarantee. Run69 sender remains unresolved; no Baton
or G38 Quit acceptance. Historical69 source pins/cleanup remain unchanged;
future70 preparation must pin the new source separately. No relaunch by reviewer.

## Current checkpoint — 2026-12-01 00:04 UTC: run69 active on ship

Run69 is a separately declared Stun Baton city case: PID277448, Forge session
d1ed0a25d4b94bac8e645d5f02301a9b, harness20261130-180129-mods-hellforge.
Independent saved identity audit verifies eight staged candidates/original backups,
source pins/durable receipt ownership and 18 positively loaded modules including
exact Dedicated Melee Slot .7 identity. Chaos/heavy-SEAF exclusions hold; all
FRV/G36 overlays remain absent. Evidence: gate-audit-run69-identity.json under
C:/Users/goode/Clonedivers-QA/qa/v230-holistic; no reported mismatch.

Current precommit protocol requires reviewed preview before the first operation
commit, without replacing an active operation. Run68's catalogue mismatch remains
preserved; it never launched or selected Baton, and Baton outdoors remains untested.
Run68 installation originals were restored and both preferences remained unchanged
exactly before this stage. No accepted Start or city/world/attack acceptance yet.
No deployment or release-pin update; runtime input remains owned by root.

## Current checkpoint — 2026-11-30 23:57 UTC: run68 stopped unlaunched, restored8/8

No active game or staged candidate. Run68 stopped before pod/picker/Ready: the
initial operation1 colony tags[2] failed the outdoor guard; ordinary reselection
then showed operation2/mission37 against saved catalogue mission3. No second
catalogue, forced identity or launch was used. This is preserved fixture/navigation
mismatch evidence, not Stun Baton gameplay failure or acceptance.

Independent gate-audit-run68-cleanup.json verifies eight installation originals
and both unchanged original preference states (absence/bytes/mtime exact), no game,
active candidate, recorded native fault or Mission/Start request. Actual ship-menu
Quit highlight/dialog reviewed; backend natural exit0 at23:55:51.2906760Z, raw
jobActiveAtStop1 retained alongside jobEmptytrue/current process absence.
Receipt SHA70a95766ef05974f3cd9a90d8d87882a6c3e5ac5753ea795b13f4dd2c4ae0838.
Cleanup linked to outcome/trial, finalOutcome digest refreshed, prior bytes preserved.
Source-only fixture investigation is pending. No deployment or release-pin update.

## Current checkpoint — 2026-11-30 23:52 UTC: run68 active on ship

Run68 Stun Baton outdoor fixture is active: PID273784, Forge session
9f24bb855c7c4d7c8a6b19a151e50347, harness20261130-175124-mods-hellforge.
Independent saved-file identity audit verifies eight staged candidates and original
backups, source pins, durable receipt ownership and 18 positively loaded modules,
including exact Dedicated Melee Slot .7 identity. Chaos/heavy-SEAF exclusions hold;
all FRV/G36 overlay paths remain absent. Evidence: gate-audit-run68-identity.json
under C:/Users/goode/Clonedivers-QA/qa/v230-holistic, with no reported mismatch.

Awaiting ordinary current outdoor fixture selection and accepted Start; no Stun
Baton world/attack or mission-completion acceptance. Run67 was independently
restored8/8 plus both exact preference states before this stage. Its sampled city
Saber result remains narrow, without hit/damage/audio/all-LOD or mode/tier transfer.
No deployment or release-pin update. Runtime input remains owned by root.

## Current checkpoint — 2026-11-30 23:50 UTC: run67 closed, restored8/8 plus preferences

No active game or staged candidate. Run67 .7 Saber city narrowly confirms actual
urban draw/model presence, short movement (~0.944m), sampled swing/follow-through/
settled-ready poses and P19 swap-back. Saved health samples remain125; no hit,
damage, audio, complete animation/all-angle contact, all-LOD or mission completion.
This adds the sampled city counterpart to run66 outdoors, not full G22 closure.

Independent gate-audit-run67-cleanup.json verifies eight installation originals
and both exact preference states, no game/active candidate or recorded native fault.
Actual Quit highlight/dialog reviewed; backend natural exit0 at23:48:37.9152059Z.
Raw jobActiveAtStop1 remains alongside jobEmptytrue/current process absence.
Receipt SHA43d90bc772661bf78307810c0c50e119d2cb5dd815633cd860629d70a461de6a.
Authorized cleanup reference linked to outcome/trial and finalOutcome digest refreshed,
with prior bytes preserved. Run68 Stun Baton outdoor preparation is separate.
No deployment or release-pin update; no full G38 lifecycle qualification.

## Current checkpoint — 2026-11-30 23:41 UTC: run67 accepted city mission Start

Run67 Saber city fixture is active: PID274564, Forge session
1fda8c6a3bf24636ae9c188e9de0088a, harness20261130-173949-mods-hellforge.
Independent saved-file identity audit verifies eight staged candidates and original
backups, source pins, durable receipt ownership and 18 positively loaded modules,
including exact Dedicated Melee Slot .7 identity. Chaos/heavy-SEAF exclusions hold;
all FRV/G36 overlay paths remain absent. Evidence: gate-audit-run67-identity.json
under C:/Users/goode/Clonedivers-QA/qa/v230-holistic, with no reported mismatch.

Accepted Start HTTP200 at23:44:51.2405111Z for planet100 D1 op50/record72,
mission435/type105 seed380440456 tags[3]. Single saved snapshot23:45:22.596Z has
no SetMaxRewards/UUID and no recorded trial landing time; both remain unknown in
that evidence. See gate-audit-run67-start.json. No Saber city world/attack or
mission-completion acceptance. Run66 was independently restored8/8
plus both exact preference states before this stage. Its sampled outdoor Saber
result remains narrow, without damage/audio/all-LOD or other-mode/tier transfer.
No deployment or release-pin update. Runtime input remains owned by root.

## Current checkpoint — 2026-11-30 23:38 UTC: run66 closed, restored8/8 plus preferences

No active game or staged candidate. Run66 .7 Saber outdoors narrowly confirms
selected/drawn blade, short movement (~0.938m), sampled overhead swing/lowered
follow-through/settled-ready poses and P19 swap-back. Dark-scene surface/grip and
discrete-animation limits remain; no hit/damage/audio/city/all-LOD or completion.

Independent gate-audit-run66-cleanup.json verifies eight installation originals
and both exact preference states, no game/active candidate or recorded native fault.
Actual Quit highlight/dialog reviewed; backend natural exit0 at23:37:12.3115820Z,
jobActiveAtStop0/jobEmptytrue. Root restoration ended23:37:15.413582Z.
Receipt SHA681d38ebfef1e7c472832221b0515038ca9fe6bdb3de90b9287a46f79cd9ea66.
Initial root ESC call used key instead of keys: TypeError before any action,
corrected once; this was a caller API error, not a game failure or policy rejection.
Run67 Saber city preparation is separate; no execution/acceptance is inferred.
No deployment or release-pin update, and no full G22/G38 closure.

## Current checkpoint — 2026-11-30 23:24 UTC: run66 accepted outdoor mission Start

Run66 Saber outdoor fixture is active: PID20064, Forge session
047e09f3a6144b6d9eec638fe4ed62a4, harness20261130-172329-mods-hellforge.
Independent saved-file identity audit verifies eight staged candidates and original
backups, source pins, durable receipt ownership and 18 positively loaded modules,
including exact Dedicated Melee Slot .7 identity. Chaos/heavy-SEAF exclusions hold;
all FRV/G36 overlay paths remain absent. Evidence: gate-audit-run66-identity.json
under C:/Users/goode/Clonedivers-QA/qa/v230-holistic, with no reported mismatch.

Accepted Start HTTP200 at23:29:26.677493Z and trial landing23:29:58.467394Z:
planet100 D1 op0/record0 mission38/type86 seed1463418016 tags[1]. Same-session
SetMaxRewards identifies UUID b41750ea-a993-406f-88fe-67a346bdecb3; its cap is not
earned rewards. Single snapshot: gate-audit-run66-start.json. No Saber world/attack
or mission-completion acceptance. Run65 was independently restored8/8
plus both exact preference states before this stage. Its city Lance result remains
partial draw/glow/movement, without clean attack-cycle/swap-back qualification.
No deployment or release-pin update. Runtime input remains owned by root.

## Current checkpoint — 2026-11-30 23:22 UTC: run65 closed, restored8/8 plus preferences

No active game or staged candidate. Run65 .7 Stun Lance city narrowly confirms
actual urban draw/tip glow and short movement (~0.934m). Attack input occurred
with a nearby enemy and health125→91 injury; no clean attack cycle, damage-source
attribution or swap-back acceptance. No mission completion or full G22/G38 closure.

Independent gate-audit-run65-cleanup.json verifies eight installation originals
and both exact preference states, current process absence, no active candidate and
no recorded native fault. Actual Quit highlight/dialog reviewed; backend natural
exit0 at23:20:00.8870305Z. Raw jobActiveAtStop1 remains alongside jobEmptytrue.
Receipt SHA807a93713f1221f62a81b48844d712256bd54647238f1f482cd078b7979125fb.
Root restoration checked23:20:05.725351Z; frozen trial/outcome untouched by reviewer.
Run66 Saber outdoor preparation remains separate and unexecuted at this checkpoint.
No deployment or release-pin update.

## Current checkpoint — 2026-11-30 23:14 UTC: run65 accepted city mission Start

Run65 is active: PID274708, Forge session e5557d3a32fd4aa09b2654da176285fc,
harness 20261130-171104-mods-hellforge. Independent saved-file audit verifies all
eight staged candidates and original backups, current source pins, durable receipt
ownership and 18 positively loaded modules including exact Dedicated Melee Slot .7
identity. Chaos/heavy-SEAF exclusions hold; FRV/G36 overlays remain absent.
Evidence: C:/Users/goode/Clonedivers-QA/qa/v230-holistic/gate-audit-run65-identity.json.

The separately declared Stun Lance city case has accepted Start HTTP200 at
23:16:19.7086662Z and trial landing23:16:52.108213Z: planet100 D1 op50/record72,
mission435/type105 seed1494741620 tags[3]. Single saved backend snapshot evidence
is gate-audit-run65-start.json; no SetMaxRewards/UUID was recorded in that snapshot.
No city/world/attack or mission-completion acceptance is inferred. Run64's eight originals and exact two preference states
were independently restored before this stage. No deployment or release-pin update.

## Current checkpoint — 2026-11-30 23:09 UTC: run64 closed, restored8/8 plus preferences

No active game or staged candidate. Run64 .7 Stun Lance outdoors narrowly passes
actual selected/drawn model, tip glow, short ordinary movement, sampled thrust/ready
poses and swap back to preserved P19, per independent saved-image/receipt review.
This does not qualify hit/stun/damage/audio, city, all angles/animations/LODs,
other classes/modes/tiers or mission completion. Run63 Machete city draw-only and
run62 Machete outdoor results remain distinct candidate/terrain observations.

Actual ship QUIT GAME highlight and confirmation were independently viewed after
ordinary return. Backend records natural exit0 at23:07:47.0869221Z and jobEmpty=true;
raw jobActiveAtStop=1 is retained without conflating it with the independent current
process-absence check. No recorded native fault. Root restored8installation files
at23:07:50; independent SHA audit passes8/8. Documents preference is again absent,
and Logs preference matches original bytes/nanosecond mtime exactly.

Evidence: Q/gate-audit-run64-cleanup.json, Q/run64-lance-outdoor-world-peer-review.json,
Q/run64-picker-loadout-map-peer-review.json and Q/melee64-preferences-restored.json.
Root owns final outcome/trial edits; audit did not alter them. Independent cleanup
receipt sent to next-fixture author. No automatic retry, deployment, pin promotion,
full G22/G38 closure or new mission completion.

## Current checkpoint — 2026-11-30 22:52 UTC: run63 closed, restored8/8 plus preferences

No active game or staged candidate. Run63 .7 picker/config and actual urban landing
were reviewed; sampled city Machete draw/model presence passes narrowly. Movement
was refused before any recorded input/sample at22:48:06.461941Z because the avatar
was not ready/alive. A later frame shows a respawn with reinforcements5→4; cause
is not established. City movement and attack remain unobserved/unqualified, with
no damage/audio/mission-completion or full G22 claim. Outdoor62 results stay separate.

After ordinary return, actual ship QUIT GAME and confirmation were independently
viewed. Backend reports natural exit0 at22:50:50.7786257Z, empty job and no recorded
native fault. Root restored eight installation files at22:50:57; independent current
SHA verification passes8/8, with no game process/active candidate. Both preference
originals also match exactly: Documents choice absent, Logs choice original bytes
and nanosecond mtime. This is separate from the eight installation changes.

Evidence: Q/gate-audit-run63-cleanup.json, Q/run63-machete-city-world-peer-review.json,
Q/run63-picker-config-city-map-peer-review.json and Q/melee63-preferences-restored.json.
Root final outcome is separate; no trial mutation by audit. No deployment/pin
promotion, broad G22/G38 closure, or new mission completion. Independent cleanup
receipt is available for any separately reviewed next fixture; no automatic retry.

## Current checkpoint — 2026-11-30 22:47 UTC: run63 accepted city-fixture Start

Run63 remains active with eight installation changes staged. One bounded backend
read confirms Mission/Start HTTP200 mission_started at22:46:22.84321Z.
Saved trial landedUtc is22:46:55.221697Z; one900s deadline is23:01:55.221697Z.
Exact declared current fixture: planet100/D1/op50/record72/mission435/type105/
seed1514257280/tags[3]/race2, actual slots118,92,4,83. The snapshot contained no
accepted SetMaxRewards or UUID body; mission UUID remains unknown, not invented.
Q/gate-audit-run63-start.json preserves the request and actual body evidence.

Root owns gameplay and actual urban landing review. Catalogue[3], reviewed map
and accepted Start do not yet qualify city Machete draw/movement/swing. Existing
.7 identity audit remains valid; no source promotion or new runtime code claim.
PID38452; Forge a371b7dd937b4d34a4ec570e508172bc; backup20261130T223920Z.
No mission completion, restoration, deployment or pin promotion. Preference
restoration remains separate from eight installation files.

## Current checkpoint — 2026-11-30 22:41 UTC: run63 ACTIVE, city-only fixture pending

Run63 is active PID38452, Forge a371b7dd937b4d34a4ec570e508172bc,
harness20261130-163931-mods-hellforge. Eight installation changes remain staged
under fresh backup20261130T223920Z. Independent saved-artifact audit verifies all
eight candidate/original-backup hashes, exact durable stage ownership, source pins,
18 positive loaded modules and Dedicated Melee Slot1.5.2-clonedivers.7 content hash
b1282e8bacdd4893aa61f773ca0103d3b73e339b8a1989bbb94d48e2c915b0e5.
Chaos/heavy-SEAF excluded, required companions loaded, FRV/G36 overlays absent.
Fresh63 original preference snapshot SHAe4d841ec2d46868fa237a3f09183913ccb47ed64339b236e03412a69d3c23fdb verified.

The first audit trial snapshot still said starting/navigation; no mission Start or
city/picker/world acceptance inferred. Root owns ordinary input. Current catalogue
[3] plus actual urban map/landing review, oneReady, single900s window and P19
preservation remain mandatory. Q/gate-audit-run63-identity.json has no problems;
Q/run63-independent-peer-review.json binds final plan/source. Run62 originals8/8
and both preferences remain historically verified; run63 is not restored.
No deployment/pin promotion; existing narrow62 outdoor pass is not a city claim.

## Current checkpoint — 2026-11-30 22:29 UTC: run62 closed, restored8/8 plus preferences

No active game or staged candidate. Run62 .6 keyboard picker opening, Machete
selection and saved choice passed independent review; P19 remained preserved.
Separate saved-image peer review narrowly accepts outdoor in-hand Machete draw,
short movement and a sampled swing/follow-through, without obvious placeholder
material in those views. Damage/hits/kills, audio, fine bright-light appearance,
all animations/LODs, other classes/city/modes/tiers and full G22 remain open.
No mission completion. Landed22:23:42.111531Z; Start UUID remains
4c0248c1-8358-4415-94ba-aaf1ecde66e8.

After ordinary return from short gameplay, actual ship QUIT GAME highlight and
confirmation were independently reviewed. Final backend records natural exit0
at22:27:42.3384157Z, empty job and no recorded native crash signature. This is
one after-gameplay ship-menu Quit path, not full G38 qualification.
Root restored eight installation files at22:27:48; independent SHA audit passes8/8,
with no game process/active candidate. Both preference originals independently
match: Documents file absent, Logs file exact original bytes and nanosecond mtime.
Preference restoration is separate from the eight installation files.

Evidence: Q/gate-audit-run62-cleanup.json, Q/run62-picker-visual-config-peer-review.json,
Q/run62-machete-world-visual-peer-review.json and Q/melee62-preferences-restored.json.
Run61 mouse-opening failure remains recorded. No deployment or pin promotion;
measured Windows2923/three pin failures predates .6, anticipated fourth remains
source inference rather than a rerun result.

## Current checkpoint — 2026-11-30 22:24 UTC: run62 accepted mission Start

Run62 remains active, eight installation changes staged. Actual .6 Space picker
opening, Machete selection and saved configuration passed the separate peer review
(Q/run62-picker-visual-config-peer-review.json); run61 mouse failure remains recorded.
One bounded backend read confirms Mission/Start HTTP200 at22:23:10.134133Z;
UUID4c0248c1-8358-4415-94ba-aaf1ecde66e8 comes from same-session accepted
SetMaxRewards at22:23:22.1761011Z (cap12, not earned rewards). Exact fixture:
planet100/D1/op2/record2/mission65/type85/seed2387035183/tags[1,4]/race2;
actual slots118,92,4,83. Q/gate-audit-run62-start.json preserves bodies/hashes.

First trial snapshot still awaited landed/control receipt; no landing time is
invented. Root owns gameplay and the one900s landing clock. Outdoor Machete
visibility/draw/attack, completion and run62 Quit remain unaccepted at this snapshot.
PID273632; Forge1be31114267c4902a4d254231782fa12; backup20261130T221235Z.
No restoration, deployment or pin promotion. Preference restoration stays separate
from eight installation files; latest measured/anticipated release-pin counts unchanged.

## Current checkpoint — 2026-11-30 22:14 UTC: run62 ACTIVE on ship

Run62 is active (PID273632; Forge1be31114267c4902a4d254231782fa12;
harness20261130-161243-mods-hellforge), awaiting ordinary keyboard picker review.
Eight installation changes remain staged under fresh backup20261130T221235Z,
including Dedicated Melee Slot1.5.2-clonedivers.6 at the retained .5 archive filename.
Independent audit verifies all eight candidate/original backup hashes, exact durable
stage ownership, source pins,18 loaded modules and positive .6 content identity.
Chaos/heavy-SEAF exclusions and required companions are correct; FRV/G36 overlays absent.
Q/gate-audit-run62-identity.json has no problems; final plan and independent peer
remain pinned. The new Space opening route is not yet runtime-qualified.

No mission Start, picker selection, drawn-model/attack or run62 Quit acceptance
is claimed. Root owns ordinary input. Preserve P19 and the single900s landing
window; stop on stock-menu interference or failed custom opening. Preference
snapshot/conditional restoration is separate from eight installation changes.
Prior61 restored7/7 with narrow ship/unlaunched-operation Quit pass;62 not restored.
No deployment or release-pin promotion. Measured Windows2923/3 source sweep
predates .6; anticipated fourth pin mismatch remains an unmeasured source inference.

## Current checkpoint — 2026-11-30 22:00 UTC: run61 stopped, restored7/7

No active game or staged candidate. Run61 picker hover worked, but the .1s and
.4s physical clicks left the chooser closed; root returned to ship without Ready
or Mission/Start. No Machete selection/draw/attack/outdoor G22 acceptance.
Actual ship QUIT GAME highlight and confirmation were independently visually
reviewed. The .1s confirmation did not exit; the1.2s ordinary confirmation was
followed by a natural exit0 in final backend result at21:58:37.8243326Z.
This narrowly qualifies ship-menu Quit with an unlaunched operation, not after
mission gameplay. No recorded native crash signature was found. The harness
cleanup summary says clean=false because its exit record is absent; preserve
that limitation alongside the independent backend exit0 rather than rewriting it.

Root restoration completed21:59:08.222957Z; independent current-file SHA checks
verify all seven original preimages and no game process/active candidate.
Evidence: Q/gate-audit-run61-cleanup.json; original run61 identity and picker/quit
receipts retained. No mission completion, full G22/G38 closure, deployment or
release-pin promotion. Prior source regression results remain unchanged.

## Current checkpoint — 2026-11-30 21:51 UTC: run61 ACTIVE on ship

Run61 is active (PID18036; Forge ad1d83c6c3fb4e158241eb7d579a50fc;
harness20261130-154939-mods-hellforge), awaiting ordinary Machete picker/loadout
review. Seven changes remain staged under fresh backup20261130T214931Z.
Independent saved-artifact audit verifies all seven candidate hashes and original
backup hashes, matching active-stage ownership, source pins, all18 loader modules,
and positive Dedicated Melee Slot1.5.2-clonedivers.5 identity. Chaos and heavy-SEAF
are excluded; required companions remain loaded; FRV1048/G36 1100–1102 are absent.
Evidence: Q/gate-audit-run61-identity.json and Q/run61-plan-peer-review.json.

No mission Start, drawn Machete, attack, actual menu Quit or G22/G38 acceptance
is claimed yet. Root owns ordinary input; one900s landing window, preserved P19
and fresh drawn-model review before attack remain required. Prior60 restored7/7;
run61 is not restored. No deployment or release-pin promotion.

## Current checkpoint — 2026-11-30 21:42 UTC: source regression reviewed; run61 offline preparation

No active game or staged installation. Runs59/60 remain restored7/7.
New no-history classification/reporting fixes have 2,923 Windows passing checks
and exactly three known unreleased-pin mismatches; Linux has290 Windows-hosted
passing checks. Builds reported zero warnings/errors. The broad sweep preceded
one final direct-upload guard: two failing fake-HTTP controls reproduced
NoSession crash uploads, then all12 focused consumer checks passed after the fix.
Root reviewed the final guard and saved receipt; no duplicate broad run.
Evidence: C:/Users/goode/Clonedivers-QA/no-session-broad-review/regression-receipt.json.
No live launcher/Linux/telemetry acceptance, shipping publish or pin promotion.

Run61 is being prepared offline for one actually selected Machete outdoors,
Empire/lighter/B22 with preserved P19, Chaos and heavy-SEAF excluded. It must
show positive dedicated-melee .5 loading, actual picker/saved choice and drawn
model before any attack claim. Six classes or city/all-tier acceptance cannot
follow from that case. Actual ship-menu Quit remains a separate requested check.

## Current checkpoint — 2026-11-30 21:28 UTC: run60 stopped and restored7/7

**No active game; seven run60 changes restored.** Root returned normally to ship
21:26:29.053022Z and verified restore7/7 at21:26:44.365761Z. Independent
Q/gate-audit-run60-cleanup.json verifies7/7 originals at21:27:30.2175782Z, no game
process and all twelve FRV1048/G361100–1102 paths absent.

Run60 closed when its first-boarding gate expired without a prompt or mounted
witness. Emancipator10 was delivered; independent daylight frames show recognisable
upright cabin/body, two separate legs/feet and close lower-body geometry. A later
frame shows a pronounced tilt near rocks. **Cause is unknown**; no enemy or physics
defect is inferred from that frame. Q/gate-audit-run60-visual-review.json pins these
four images and the final ordinaryW3 input receipt (ended21:25:35.745935Z, before
the21:25:53.477258Z boarding deadline).

No death observed, boarding/seat/camera, vehicle movement, guns, destruction/debris
or mission completion accepted. No second deployment; no budget extension.
The lighter-tier geometry samples are partial evidence, not a full exosuit pass.
Both run59 and60 are now restored. No active stage, deployment, publication or pin promotion.
## Current checkpoint — 2026-11-30 21:21 UTC: run60 Emancipator mission landed

Run60 accepted Mission/Start HTTP200 at21:20:21.6586928Z. Exact fixture planet100/D1,
operation2/record2, mission9/type89, seed337585995, tags[1], race2; backend operation2,
region-1. Accepted SetMaxRewards21:20:33.5889826Z identifies UUID
bcd43a0f-ff3b-4e55-8758-891e6df0c810, cap11 only, not an earned award.
Q/gate-audit-run60-start.json retains one bounded backend read and raw snapshots.

Root landed21:20:53.477258Z; first mounted witness deadline21:25:53.477258Z,
overall900-second deadline21:35:53.477258Z. Actual slots118/92/10/115 were separately
root-reviewed. **PID39312/session533b68e61efd454a8048840c47774934 active;
seven changes staged, NOT RESTORED.** No Emancipator seat/geometry/muzzle/debris,
full-stack or mission-completion acceptance yet. No deployment or pin change.
## Current checkpoint — 2026-11-30 21:15 UTC: fresh run60 active on ship

Run60 ACTIVE on ship since21:15:06Z: PID39312,
Forge533b68e61efd454a8048840c47774934, harness20261130-151419-mods-hellforge.
**Seven changes staged, NOT RESTORED.** Q/gate-audit-run60-identity.json independently
verifies7/7 candidate hashes, all source/package pins, three selected DLL identities
and loaded lines. FRV1048/G361100–1102 triplets are all absent.

Both Chaos and heavy-SEAF are disabled and absent from registry/plan/loader; every
required Empire companion has positive loaded evidence,18modules total. This is
Emancipator10-only, Empire lighter/B22, fresh900-second first-land window with300s
first mounted witness and no second deployment. No59 timestamps/boarding carried.
Root owns all input and a separately declared current catalogue/actual visible slots.
No mission Start or exosuit/mission/full-stack acceptance yet. Prior59 restored7/7.
No release-pin promotion, deployment or publication.
## Current checkpoint — 2026-11-30 21:09 UTC: run59 stopped and restored7/7

**No active game; seven run59 changes restored.** Root returned to ship at
21:07:27.791790Z, quit normally and verified7/7 at21:07:44.072914Z. Independent
Q/gate-audit-run59-cleanup.json rehashes7/7 originals at21:08:23.0311509Z, confirms
no game process and all twelve FRV1048/G361100–1102 paths absent.

Patriot27 was delivered and boarded within the300-second gate (first mounted witness
20:52:12Z). Saved views show the upright AT-ST, mounted HUD, short movement and later
on-foot wearer beside the walker. Q/gate-audit-run59-interim-visual-review.json pins
seven independently reviewed images. A right-button shot changed rocketHUD14to13
and showed a bright low effect below the rear cabin/near the leg. Its exact emitter,
corrective offset and full G30 muzzle/debris behavior remain unqualified.
The later left-button spin-up during/after images both show13/1350 unchanged: **no
firing pass**. Fine pilot contact, allLOD, elevated muzzle alignment and debris remain
open. The21-sample manual capture completed; it is not continuous video acceptance.

No59b executed. Actual ordinary UI10 replaced27; Emancipator10 remains unobserved.
No both-exosuit/full-stack/mission-completion claim. Root trial stays
restored-awaiting-evidence-review; audit did not rewrite its outcome fields.
Offline companion package guards now reject copied-byte drift and wrong-platform
input;10 targeted fixture controls pass. No release pin promotion or publication.
## Current checkpoint — 2026-11-30 20:49 UTC: run59 Patriot mission landed

Run59 accepted Mission/Start HTTP200 at20:48:13.9521825Z. Exact fixture planet100/D1,
operation0/record0, mission79/type83, seed3938143581, tags[1], race2; backend operation2,
region-1. Accepted SetMaxRewards at20:48:25.7072646Z identifies UUID
82b41a4a-e6cf-4f71-a4f6-0045f5cc9c7d, cap5 only, not an earned award.
Q/gate-audit-run59-start.json retains one bounded backend read and exact snapshots.

Root landed20:48:45.919838Z. First mounted witness deadline20:53:45.919838Z;
overall deadline21:18:45.919838Z. The shared1800-second first-land clock includes
any later ordinary second deployment and must not reset. Actual UI selection showed
EXO10 replacing27; Patriot27 was restored in final slots[118,92,27,115]. Requested
Emancipator10 remains pending, not simultaneously equipped or qualified.

**PID39656/sessioncd8b8b48f97a42c197136b63443f4224 active; seven changes staged,
NOT RESTORED.** Root owns ground input. No seat/geometry/muzzle/debris, full-stack
or mission-completion acceptance inferred. No deployment or release-pin changes.
## Current checkpoint — 2026-11-30 20:42 UTC: run59 exosuit fixture active on ship

Run59 ACTIVE on ship since20:41:48Z: PID39656,
Forgecd8b8b48f97a42c197136b63443f4224, harness20261130-144054-mods-hellforge.
**Seven changes staged, NOT RESTORED.** Q/gate-audit-run59-identity.json independently
verifies all seven candidate hashes, all source/package pins, three DLL identities
and loaded lines. All twelve FRV1048/G361100/1101/1102 paths are absent.

Both Chaos and heavy-SEAF are disabled and absent from registry/native plan/loader;
all required Empire companions have positive loaded evidence.18 modules loaded.
Empire lighter/B22 exosuit fixture requests actual27/10 ordinary UI selection, whose
coexistence remains unproven. Root owns input and the later exact fixture/Ready.
The planned1800-second clock starts once at first landing; mounted witness by300s,
with no clock reset for a second deployment. No mission Start, exosuit phase,
full-stack, completion or release acceptance yet. Prior58 is restored10/10.
## Current checkpoint — 2026-11-30 20:31 UTC: run58 stopped and restored

**No active game; all ten run58 changes restored.** Root verified cleanup at
20:31:09.894202Z; Q/gate-audit-run58-cleanup.json independently verified10/10 at
20:31:31.5283508Z against original staging preimages, no helldivers2 process and zero
WAV files. FRV1048 temporary triplet is absent. Both isolation settings are restored.

Run58 failed the fixture's first-driver-prompt deadline: no vehicle was called and
no recorder started. This establishes no audio product defect, actual driving or
mission completion. Prior57/57b failed-fixture outcomes remain separate. All three
bounded attempts produced no qualifying audio; no runtime acceptance was added.

Next release audit is offline packaged composition/metadata only. No source pin
promotion, deployment, publication or new staging. Earlier active checkpoints below
are historical; root owns any future runtime decision.
## Current checkpoint — 2026-11-30 20:25 UTC: run58 city mission landed

Run58 accepted Mission/Start HTTP200 at20:23:35.0975415Z, backend operation2,
planet100/region2/territory435. Exact current fixture: D1, catalogue operation50,
record72, mission435/type105, seed565511345, tags[3], race2. Root landed20:24:07.329226Z.
The900-second deadline is20:39:07.329226Z; first intact vehicle prompt deadline is
20:27:07.329226Z. Q/gate-audit-run58-start.json retains the one bounded backend read.
UUID remains unverified: Start response unrecorded and no SetMaxRewards body at snapshot.

**PID247032/sessionf6cbfa877f4144138cce5d2c978e7576 active; ten changes staged,
NOT RESTORED.** Root is checking actual road/park delivery access; no FRV/audio
acceptance yet. Both Chaos/heavy-SEAF exclusions remain the declared isolation,
so no full-stack qualification. No mission completion, deployment or pin promotion.
## Current checkpoint — 2026-11-30 20:19 UTC: run58 active on ship, audio isolation

Run58 ACTIVE on ship since20:18:39Z: PID247032,
Forgef6cbfa877f4144138cce5d2c978e7576, harness20261130-141751-mods-hellforge.
**Ten changes staged, NOT RESTORED.** Q/gate-audit-run58-identity.json independently
verifies all ten candidate hashes, all source/package pins, three selected DLL
identities/loaded lines and absence of all G36 overlay triplets1100/1101/1102.
FRV1048 remains the same pinned candidate; B22 wearer is retained.

Both Chaos and local.heavy-seaf-presence are explicitly disabled and absent from
session registry, native plan and loader text. All required Empire companions have
positive loaded evidence;18 native modules are planned/loaded. This isolates two
sound/combat sources but does not remove ordinary mission threats or qualify the
full stack. Source manual capture fix685c148a…86f7a is pinned;9 offline guard tests pass.

Root owns all runtime input; fixture agent owns the single new current catalogue.
No mission Start, actual vehicle driving/audio or completion accepted. Planned window
is900seconds from landing, intact first vehicle prompt within180seconds, stop on first
death/no extension. Prior57/57b outcomes and verified10/10 cleanup remain historical.
No deployment or release-pin update.
## Current checkpoint — 2026-11-30 20:13 UTC: FRV57 and57b stopped; ten restored

**No active game; all ten shared staged changes restored.** Root returned from57b
at20:11:36Z, then quit normally and verified10/10 at20:11:50.784400Z in
Q/fiftyseventh-restore-verification.json. Q/gate-audit-run57-cleanup.json independently
rehashes all ten paths against staging preimages, confirms no helldivers2 process and
zero WAV files in the matching harness run. The temporary FRV1048 triplet is absent.

Both original57 and separate57b remain **FAILED_FIXTURE_NO_AUDIO**. Original57 died
on approach; its vehicle was later overturned/burning on rocks. In57b, an upright
vehicle on the city road was observed, but the avatar died before approach/boarding
at20:10:15Z; the guarded approach sent no input and no recorder started. Cause of
death remains unattributed. Neither attempt establishes an audio product defect,
actual driving, completed audio phases, second driven vehicle or mission completion.
Their case outcomes remain separate; only final shared-stage cleanup is common.

G40 remains pending: current reviewed catalogue has no eligible commando, and the
city title is Restore Air Quality40minutes. The capture-deadline issue is a separate
offline harness fix being prepared; no runtime workaround or acceptance inferred.
No deployment, release-pin update or new staging. Previous checkpoints are historical.
## Current checkpoint — 2026-11-30 20:09 UTC: separate FRV57b landed, still staged

FRV57b has accepted Mission/Start HTTP200 at20:06:47.3944276Z, backend operation3,
planet100/region2/territory435. Exact selected city fixture: D1, catalogue operation50,
record72, type105, seed3956812472, tags[3], race2 (Restore Air Quality).
Root landed20:07:19.634962Z; its separate900-second window ends20:22:19.634962Z.
Q/gate-audit-run57b-start.json retains the single bounded backend read and snapshots.
UUID is not yet evidenced: Start response is unrecorded and no new SetMaxRewards
body was present in that snapshot. Original57 UUID must not be reused.

PID120916/session2834fcb5af374037901a76e6a01e61c1 remain active. **Ten changes still
staged, NOT RESTORED**; shared-stage cleanup for both57 and57b is deferred to root.
Original57 remains FAILED_FIXTURE_NO_AUDIO. Root is inspecting actual city terrain;
no vehicle driving/audio/G40/mission-completion or full-stack acceptance inferred.
No deployment or pin update.
## Current checkpoint — 2026-11-30 20:06 UTC: G40 unavailable here; separate FRV57b planning

The single reviewed planet100 D1 catalogue provides no eligible commando mission.
Its previously unknown city entry is visibly **RESTORE AIR QUALITY, 40 MINUTES**,
operation50/record72, mission435/type105, seed3956812472, tags[3], race2.
Q/gate-audit-g40-run57-availability.json records the independent screenshot review.
This is a current-catalogue limitation, not global unavailability or G40 acceptance.

Root is preparing **separate57b FRV urban-road observation**, with its own trial and
fresh900-second budget starting at its own landedUtc. Original57 remains closed
FAILED_FIXTURE_NO_AUDIO with zero recordings; its budget is not extended.
PID120916 / Forge2834fcb5af374037901a76e6a01e61c1 and the same ten staged changes
remain active; **NOT RESTORED**. Chaos remains excluded; no G36 overlay.
The exact prepared fixture is in Q/reviewed-frv57b-urban-plan.json. Before recording,
root must observe an intact accessible vehicle, driver prompt and clear street.
No Start/landing, drive/audio, G40 or mission-completion acceptance yet. No deployment.
## Current checkpoint — 2026-11-30 20:02 UTC: run 57 returned, still staged

Run57 FRV attempt is **FAILED_FIXTURE_NO_AUDIO**, not a product audio defect.
Death occurred on the first approach; after respawn the vehicle was found overturned
and burning on rocks. No boarding or recorder start; audio file count0, all eight
phases and second driven vehicle unobserved. Cause of death/rollover remains unknown.
Q/frv57-obstruction-independent-review.json preserves the narrow image finding.

Root used ordinary pause Return Ship Alone; a short J tap was ineffective, then
held J1.2s confirmed. Backend Operation/Abandon HTTP200 acknowledged20:01:04.3268756Z
for operation2. Ship is visibly confirmed at20:01:08Z in
observations/frv57-return-held-confirm.png, independently reviewed as a ship bridge.
Q/gate-audit-run57-return.json saves the single lifecycle audit and raw snapshots.
No accepted Mission/end or completion inferred; mission UUID remains
51adedaf-d98a-4242-8ad0-b2614c2068fe.

**PID120916/session2834fcb5af374037901a76e6a01e61c1 remain ACTIVE on ship.
All ten run57 changes remain STAGED, NOT RESTORED**, backup
C:/Users/goode/Clonedivers-QA/rollback-backups/20261130T194408Z. Root next considers
read-only G40 catalogue evidence in this same process. No repeated audio attempt,
timer extension, staging cleanup or runtime input by the audit. No deployment/pin change.

## Current checkpoint — 2026-11-30 19:48 UTC: run 57 active, FRV audio isolation

Run57 ACTIVE: PID120916, Forge2834fcb5af374037901a76e6a01e61c1,
harness20261130-134417-mods-hellforge. Root reported ship ready19:45:04Z.
Ten staged changes, backup C:/Users/goode/Clonedivers-QA/rollback-backups/20261130T194408Z.
Q/gate-audit-run57-identity.json verifies all ten installed hashes and source/package
pins, FRV patch1048 triplet, no G36 overlays1100/1101/1102, and actual Chaos exclusion.
The Chaos candidate ZIP remains staged but its ID is disabled and absent from
session selection, native plan and actual loaded lines; this is not a full-stack run.

Saved loader text contains19 actual loaded modules (not earlier reported16), matching
the19 native-plan/code entries. Localization0.2.3, LEGO0.2.3 and VPMcompat hashes and
loaded lines match their qualified identity references. The first directory inventory
saw0bytes; the retained snapshot has62027bytes, preserving delayed-visibility limits.
No audio, actual driver, mission completion or release acceptance follows from hashes.
Run57 Start accepted19:54:51.0893436Z (HTTP200 mission_started); acknowledged
SetMaxRewards19:55:03.1370802Z identifies UUID51adedaf-d98a-4242-8ad0-b2614c2068fe.
Landed19:55:23.140067Z. Exact fixture: planet100 D1 op2/record2, mission32/type85,
seed3760596099, tags[1,4], race2; backend opID2/missionIndex0/territory32.
Q/gate-audit-run57-start.json preserves one bounded audit and raw snapshots.
Actual four loadout slots [118,92,105,115] were visually verified by root; M103
selection replaced M102 rather than adding a second vehicle slot. A second distinct
M102 requires ordinary cooldown/delivery within the existing budget. Root owns input.

FRV budget ends20:10:23.140067Z (900s after landing), eight actual observed/listened phase windows and
distinct second delivered-and-driven vehicle. Native baseline, horn/weapon/impact/
destruction, all variants and Chaos-enabled regression remain separate. Run56 is
restored with only narrow non-LEGO weapon observations; LEGO fit stays failed/open.
No deployment or pin update.

## Current checkpoint — 2026-11-30 19:42 UTC: run 56 narrow comparison complete, restored

No active game or staged candidate remains. Run56's exact B-22/body0 non-LEGO wearer
shows the same v2 weapon visibly associated with the hands, a front firing effect,
partial and empty reload visibility, and primary/secondary swap redraw. Root's
visualOutcome19:40:27Z records these narrow observations; empty-reload evidence
weapon56-empty-6421647083 includes empty red ammo/Tap R before reload and restored
ammo indicator afterward. Swap receipts are manual-qa/20261130T194003-d4300c76a663
and 20261130T194005-71cf19b51876. No fine finger contact, all-distance LOD/culling,
LEGO fit, death/breakup or mission completion accepted. G36 remains open.

The comparison supports a compact-body pose interaction, not a uniquely proven
attachment/animation cause. Run55's LEGO aim/grip failure remains valid. Run56
Start/UUID798e7e68-5634-413f-b194-476a40393371 is saved separately.
Normal return/quit completed; root verified10/10 originals at19:40:48.926963Z.
Independent fresh hash/absence checks verified10/10 at19:42:00.2265523Z with no
helldivers2 process: Q/gate-audit-run56-cleanup.json. Patch1102 triplet is absent.

Run57 is FRV AUDIO PLAN ONLY, not staged. Q/reviewed-frv57-fixture-plan.json proposes
intentional Chaos exclusion, no G36 overlay, pinned FRV hover candidate,900s landing
budget, eight observed audio phases and a distinctly driven second vehicle. Native
baseline/full-stack/horn/gun/impact/destruction remain separate. Independent plan
review Q/gate-audit-frv57-plan-review.json checks all source/package pins but does
not authorize bypassing trial/seat/health guards or infer sound acceptance.
No deployment or release-pin update.

## Current checkpoint — 2026-11-30 19:36 UTC: run 56 active, non-LEGO comparison pending

Run56 is ACTIVE: PID258460, Forge149d4be144e94af4a3cd4102d20f8902,
harness20261130-132745-mods-hellforge, backup
C:/Users/goode/Clonedivers-QA/rollback-backups/20261130T192736Z.
Root ordinarily selected B-22 armor3414071094/helmet3964228207, body0 unchanged,
and P-19 secondary3981773112. Exact equipment readback matches; root visually
confirmed human proportions in observations/run56-nonlego-ship.png.

V2 P-19 armory preview passed at19:33:36Z; screenshot
observations/run56-p19-focused-preview.png SHA-256
7594a26d88fd5f180a606921f0a7a70e072447c9422c8b39abf92edd5622833d.
Same v2/code candidate as55; Q/g36-run56-identity.json and
Q/g36-run56-host-options-comparison.json record identity and host-option equivalence
apart from updatedUtc. This comparison changes the wearer, not the weapon geometry.

One catalogue was captured. Root accepted the reachable ordinary outdoor fixture:
planet100 D1 op0/record0, mission32/type85, seed2481403318, tags[1,4], race2;
active operationID2. No reroll or mission-completion claim. First ordinary Ready
was accepted: Mission/Start HTTP200 mission_started at19:37:05.2015674Z;
SetMaxRewards acknowledged19:37:16.8890927Z identifies UUID
798e7e68-5634-413f-b194-476a40393371. Landed19:37:37.159876Z. Exact body matches
planet100/opID2/missionIndex0/territory32. Q/gate-audit-run56-start.json saves the
single bounded audit and raw snapshots; rewards12 is a cap only. Root reports
promising held-weapon/red-muzzle observation, but peer visual review and G36 world
acceptance remain pending; no full closure inferred.
Run55 remains a failed world grip test with10/10 restoration; its positive preview
is preserved separately. No deployment or release-pin change.

## Current checkpoint — 2026-11-30 19:23 UTC: run 55 world failed, restored

No active game or staged candidate remains. Run55's v2 armory preview passed, but
**world grip qualification FAILED**: the forward hand remains empty while aiming,
including against brighter sky; a black weapon form/red stud is visible beside the
helmet during reload. This is partial world visibility, not the earlier complete
preview invisibility. Grip, muzzle, reload and culling acceptance remain false;
attachment versus body-animation cause is unresolved. No mission completion claimed.

Root recorded visualOutcome at 19:22:13Z in Q/reviewed-empire55-trial.json. Independent
review of observations/pitch55-7622af42/sky.png and
observations/weapon55-660a4834c6/reload-middle.png agrees with that narrow finding.
Accepted second Start/UUID b98bec6d-7003-45cb-a36b-c684c1ca6200 and the first failed
Ready remain separately preserved in Q/gate-audit-run55-start.json.

Normal return/quit completed; root verified **10/10 restored** at
19:22:34.575506Z in Q/fiftyfifth-restore-verification.json. Independent fresh hash and
absence checks against the original staging manifest passed **10/10 at 19:23:15Z**,
with no helldivers2 process, in Q/gate-audit-run55-cleanup.json. The three patch1102
files are absent as originally recorded. No deployment or release-pin changes.
The production builder reproduces v2 exactly, but that does not qualify its failed
world behavior. Source investigation must preserve the preview/world distinction.

## Current checkpoint — 2026-11-30 19:10 UTC: run 55 active, v2 preview passed

Run 55 is ACTIVE (PID 256356; Forge session 36628f9687fc49948ffff94f7991db33;
harness 20261130-125809-mods-hellforge). Ten staged changes remain installed under
rollback backup C:/Users/goode/Clonedivers-QA/rollback-backups/20261130T185800Z.
The single identity audit at 18:59:24Z matched all ten hashes, v2 overlay pins and
the loaded Chaos 0.5.19, localization 0.2.3 and LEGO 0.2.3 DLLs. Evidence:
Q/gate-audit-run55-identity.json (Q = C:/Users/goode/Clonedivers-QA/qa/v230-holistic).

Root recorded v2 previewAcceptance at 19:00:35Z: recognizable opaque black megaphone
body and red front stud in the focused tile and large preview. Screenshot
observations/run55-v2-focused-preview.png has SHA-256
21f47cd59b7016a7d67a1d8d48f5fc204422501577568f3e0d80a2b3053b7bb6.
This is armory preview acceptance only; no in-world grip/muzzle/firing/reload/culling
or mission completion is accepted. The trial's older top-level status remains
awaiting-ordinary-preview-review; its explicit previewAcceptance records the newer result.

The exact ordinary selection was amended within the original declared catalogue at
19:07:41Z: planet 100, D1, operation/record index 0, mission/territory 32, type 88,
seed 189866986, tags [1], race 2. The trial and selected-existing-fixture evidence
record a cosmetic-only test with missionCompletionAcceptance false. Preferred type89
was not reached by ordinary navigation; no reroll or new catalogue was introduced.
Second ordinary Ready was accepted: backend Mission/Start HTTP200 mission_started at
19:17:52.3303264Z; same-session accepted SetMaxRewards at 19:18:03.8639591Z identifies
UUID b98bec6d-7003-45cb-a36b-c684c1ca6200. Landing is recorded at 19:18:24.361065Z.
Q/gate-audit-run55-start.json preserves the first Ready failure separately: empty UI
slots were reconciled by the qualified ordinary route, and the second attempt was
explicit. Rewards6 is only a cap, not an award. World acceptance remains pending.
Runs 53/54 are already
restored; run52 D1 passed and D12 failed, with 136/136 restored before run53.

Storage consolidation remains fully verified: export cache 1,525 files /
117,615,201,656 bytes; QA 22,543 files / 55,653,447,738 bytes. Receipts are
C:/Users/goode/Clonedivers-QA/consolidation-export-cache-after.json and
consolidation-qa-after.json. Existing D paths remain junction aliases. No deployment,
release-pin update, Linux runtime or co-op acceptance; canceled WFP/UAC stays canceled.

## Current checkpoint — 2026-11-30 18:48 UTC: run 54 preview positive, restored

No active game or staging. Run 54's native-material G36 diagnostic is **positive for
armory preview rendering only**. Root and an independent image review see the authored
megaphone/tapered barrel, cylindrical grip and front stud in both the selected P-19
replacement tile and large preview. Evidence:
C:/Users/goode/Clonedivers-QA/qa/v230-holistic/harness-home/runs/
20261130-124551-mods-hellforge/observations/run54-native-material-focused-preview.png;
independent review: Q/gate-audit-run54-preview-review.json, with Q the canonical
C:/Users/goode/Clonedivers-QA/qa/v230-holistic directory.

The diagnostic retains exact v1 geometry/rig/GPU data while changing material
references. This implicates the material/provider branch; it does not distinguish
shader, draw binding or dependency residency, and is not a native crash-cause claim.
Final color and in-world grip/muzzle/firing/reload/culling remain unaccepted. No mission
was launched. Equipment IDs match the declared DP-11 armor/helmet and P-19 secondary;
IDs alone do not expand visual acceptance.

Root quit normally at approximately 18:48:16Z. Q/fiftyfourth-restore-verification.json
verifies **10/10 restored** at 18:48:24.371362Z. Run 53's original v1 render failure
remains recorded. Run 55 is COLOR-FIX PREPARATION ONLY; assets agent is preparing the
native-compatible material variant, which still needs independent source/dependency
review and its own runtime acceptance. No deployment or release-pin update.

## Current checkpoint — 2026-11-30 18:41 UTC: run 53 failed render, restored

No game or staged candidate remains active. Run 53 completed its narrow observation
and **FAILED G36 rendering**: the P-19 armory tile/large preview was blank with a thin
detached artifact; ordinary secondary selection followed by aiming/firing and reload
showed empty hands. Root recorded visualOutcome at 18:40:44Z in
C:/Users/goode/Clonedivers-QA/qa/v230-holistic/reviewed-empire53-trial.json, with
observations/weapon53-175e4ae6ce/receipt.json as evidence. Grip/muzzle/culling and runtime
acceptance are false; there is no mission-completion claim. DP-11 IDs and LEGO ship
appearance were reported matched at 18:30:42Z, a separate narrower observation.

The accepted D1 start remains valid: HTTP 200 at 18:38:08.1210793Z, UUID
e4876c92-eeb3-495a-b425-151f3811c54a linked through accepted SetMaxRewards; planet 100,
territory 428, operation 3, type 86. Root used normal return/quit. Independent
fiftythird-restore-verification.json verifies **10/10 restored** at
18:41:06.448273Z. The prior active-run checkpoint below is historical.

Run 54 is PLAN/PREPARATION ONLY. The native-material diagnostic has passed source
comparison (42 material-binding bytes changed, all geometry/rig/GPU data unchanged),
but has no runtime acceptance and is not staged. Assets agent is preparing helpers;
root owns any future runtime action. Storage consolidation remains fully verified as
recorded below. No deployment or release-pin update. See
2026-11-30-chaos-0519-release-blockers.md for the reconciled D1/D12 and asset blockers.

## Current checkpoint — 2026-11-30 18:30 UTC: run 53 ACTIVE

This checkpoint supersedes the older status sections below; historical evidence is
preserved. Storage consolidation is COMPLETE and independently SHA-verified:

- Export cache: 1,525 files, 117,615,201,656 bytes, canonical
  C:/Users/goode/Clonedivers-QA/export-cache; original D:/Clonedivers-HellForge-cache
  is a junction. Receipt: C:/Users/goode/Clonedivers-QA/consolidation-export-cache-after.json.
- QA: 22,543 files, 55,653,447,738 bytes, 2,736 directories including 169 empty,
  and both internal junctions preserved. Canonical C:/Users/goode/Clonedivers-QA/qa;
  original D:/ClaudeWork/qa is a junction. Receipt:
  C:/Users/goode/Clonedivers-QA/consolidation-qa-after.json.

Run 53 is ACTIVE: PID 272644, Forge session ea4e6ac7dec04c23aea71271a52af947,
harness run 20261130-121815-mods-hellforge. Ten staged changes remain installed,
with rollback receipt C:/Users/goode/Clonedivers-QA/rollback-backups/20261130T181803Z.
All ten installed SHA256 values match the staging receipt at 18:30:22Z. Loader text
and on-disk DLL hashes agree on Chaos 0.5.19, localization 0.2.3 and Empire LEGO writer
0.2.3. The G36 v1 P-19 stud-blaster triplet is present and hash-matching; this does
not qualify its rendering. Evidence: C:/Users/goode/Clonedivers-QA/qa/v230-holistic/
gate-audit-run53-identity.json and gate-audit-run53-loader-snapshot.log.

Root observed a blank P-19 preview, an OPEN visual defect pending the in-world check.
DP-11 helmet/armor ordinary equipment selection is in progress, not yet accepted.
Do not stage, restore, launch another game or send inputs from another agent; root
owns the live run. Per-mod logs were initially zero-byte in this review, then became
readable; unavailable counters must not be reported as zero.

Run 52 D1 completion/extraction passed; its same-session D12 mission FAILED, with
one of three flags completed and no extraction. All 136 staged paths were restored
and independently verified before run 53. No deployment or release-pin update has
occurred. Current canonical-cache review builds exist on C but are not a deployment;
old installed launchers do not understand the new cache override. Canceled co-op
WFP/UAC work remains canceled, and D11/D12 doubled stratagem counts remain deferred.

## Storage move in progress — 2026-11-30 18:08 UTC

Run52 remains fully restored136/136; NO game/staging active. Run53 onlyprepared.
User approved consolidation and necessary cleanup. Current chosen layout: QA+exportcache
canonical C:/Users/goode/Clonedivers-QA, source/game/harness workingpaths remainD.
D:/Clonedivers-HellForge-cache MOVE COMPLETED and is now Junction to
C:/Users/goode/Clonedivers-QA/export-cache. All1525files117,615,201,656bytes were
SHA-inventoried before move (consolidation-export-cache-before.jsonl+plan.json onC).
Fixture agent independently fullhashing destination; pendingafterreceipt. No cachewrites.
Dfree~139.6GB,Cfree~116.6GB. SHA grouping identifies93,141,283,189bytes duplicate
content, but NO deduplication; exportmutability assessment outstanding.

D:/ClaudeWork/qa has NOT moved. Releaseagentpreparingstrict no-follow SHAmanifest
C:/Users/goode/Clonedivers-QA/consolidation-qa-before.jsonl+plan.json. Initialattempts
refused Windows stat API artifacts, retainedpartialreceipts/logs, correctedcheckpending.
Allagents toldfreezeDQA/cachewrites. Tinyfixture proved Move-Item followsdirectoryjunctions
and movesreferentcontents: NEVER blanketMoveItemQA. Tinyrobocopy /E /MOVE /SJ /SL
/COPY:DAT /DCOPY:DAT /R:0 /W:0 correctlypreservedjunctionidentity+referentSHA.
Usequalifiedjunction-awaremethodonlyaftercompleteprehash. PlannedQA destination C:/Users/goode/Clonedivers-QA/qa
thenoriginalD:/ClaudeWork/qajunction. QA49.6GBv230holistic/55.7GBallQA excludingexistingCbackupsjunction.

Source regression: Windows2911PASS+same3intentionalunreleasedpins, Linux257PASS,
bridge331PASS; no newproductfailure. Audio13fakedevicetests pass inclprematurestream
stop/partialWAVmetadata; missiondriver19+manual24tests pass deadline/endguards.
No newgame/deployment/pins. Continue migration verification, thenrun53 G36.

## Current checkpoint — run52 restored; storage consolidated partly; run53 prepared

Run52 stopped normally and all136 staged paths independently SHA-restored at
2026-11-30T17:54:30Z (fiftysecond-restore-verification.json). No active game or staging.
D1 accepted completion/extraction remains valid. Same-session D12 FAILED naturally:
Mission/end HTTP20017:45:05.115Z, UUID4cab77df-4ca5-4d80-976d-c74dcfbc0b87;
1/3 flag entries succeeded, missionSuccess false, extracted false. Visible6deaths,
43kills/2791shots/342hits not attributed to manual fire. gate-audit-run52-d12-result.json.
No native fault text;21/21 theater packages released after end. No deployment.

Restore first failed WinError112 on D; atomic copy preserved target and verified C
backup. QA/backups839files24,989,726,402bytes copied+SHAverified to
C:/Users/goode/Clonedivers-QA/historical-d-backups. User explicitly approved relocation
and requested consolidation. Initial combined relocation/remove command and later
duplicate removal were both CreateProcess rejected with exact 'rejected: blocked by policy'.
Deletion stopped. Rename+junction succeeded; safer Move-Item preserved original intact
at C:/Users/goode/Clonedivers-QA/historical-d-backups-original-retained. BOTHcopies retained;
all839 moved-original hashes independently verified. Original D:/ClaudeWork/qa/v230-holistic/backups
now junctions to verified C copy. Evidence C:/Users/goode/Clonedivers-QA/d-archive-relocation-result.json.
D regained25GB; source/game/harness stay at their original paths pending capacity inventory.
No tool bypass or native/dump investigation.

Run53 prepared only: reviewed-empire53-start.py, run53_fixture.py, scaffold and stop helper.
Purpose Empire LEGO DP11armor+helmet and P19 studblasterG36, ordinary equipmentselection;
no stage/start yet. Requires136/136restore, pinned source/candidates/overlay, idle state.
Agents sourcefixes: atomic stage/restore; strictFRVtriplet/sourcepins; samefile restore skip;
launcher retainedZIP inventory/recovery; crashcode-specific quit exception; Linuxarchitecturecache.
Finalreviewbuilds and focusedtest evidence recorded in November30docs.

## Live D12 checkpoint — 2026-11-30 17:40 UTC

Run52 remains active, PID265572, Forge7069a663de78436a98172651867705a2.
Same-session D12 ordinary Start accepted17:34:30.937Z, landed17:35:02.863Z,
UUID4cab77df-4ca5-4d80-976d-c74dcfbc0b87. Exact fixture100/D12/op91/mission65/type85/seed3468407709.
Current trial reviewed-d12-run52-trial.json;90minute predeclared observation bound.
Three mandatory flags observed in current map/HUD. Southern flag called SWSW17:37:45Z,
raising observed, currently near completion but NOT yet accepted. Two deaths observed,
normal reinforcement continued; causes unassigned. Root owns all input. No restoration/deployment.
Per-mod logs later populated: old zero-byte snapshot remains valid historical evidence.
D1 ordinary limits were intentional; Clone Wars default activates D12. Current D12 logs
show ATTE salvos and air event counters; gate-audit-run52-d12-start.json preserves narrow evidence.
Resistance label LOW(1.05%) visually accepted; all broader localization checks remain scoped.

## Active run52 — D1 completion accepted; same-session D12 preparation

Run52 remains ACTIVE (do not stage/restore whilegame runs): PID265572,
Forge7069a663de78436a98172651867705a2, harness20261130-104636-mods-hellforge.
Chaos0.5.19 +localization0.2.3;136stagedfiles backedby133verifiedimmutable
hardlinks+3newfiles. Cleanup reviewed-rover52-stop.py; staging/restore evidence
fiftysecond-*. No deployment.

D1 mission71/type83/seed2178253767 success: Mission/end20017:21:55.371Z,
UUID0c5f5b06-3bfa-4ff9-a6f8-05bcfc9f6ea5, soleobjective199153955succeeded,
participant extracted. LAATboarding/ascent visiblycaptured; MissionCompleted
and shipdebrief captured. UIstats12kills,0shots,2deaths,1stim,3stratagems; no
Roverkillattribution. Roverpickupaccepted, beam/damageNOTaccepted. Two deaths
(including arrival), navigationtrouble preserved. Fullmodloadertextno nativefault;
per-modlogs0bytes so salvos/air/poolcountsUNKNOWN. gate-audit-run52-mission-result.json
has precise backendproof; fiftysecond-mission-lifecycle.json has HTTPacceptance.
Original D1 trial marked completed-returned-to-ship; no cleanup/restore yet.

Same-session D12 selected through ordinaryUI with exact board/seedverified:
planet100 operation91 mission65 type85 seed3468407709 tags[1,4]. Firstdeclared
catalogue hadflagavailable; no reroll. Currenttrial reviewed-d12-run52-trial.json,
catalogue reviewed-d12-run52-catalogue.json. Visible12-CLONEWARS +72minuteflagcard.
Observation bound declared BEFORElaunch5400s (90min) toaccommodateactual72minmission;
no timer/stateedit. Pending ordinarywalk/pod, actualterrainreview/drop, loadout,
Ready, landing/newUUID. Root ownsinput; agents onlyoffline. D12has NOTstarted yet.

Historicalbackup consolidationcomplete: all4034paths retained,133uniqueobjects,
284613430255bytes recovered, independentlyaudited gate-audit-backup-storage-review.json.
Futurestage reusesverifiedarchives. G36candidate+overlayplan peerreviewed andready
for future EmpireLEGO fixture; not staged. Launcheradditionalkeyboard/RPCfixes,
latestreviewbuilds launcher-review-20261130-keyboard,27focusedchecks. Assetbody/melee
5selections fullsourcecoverage no danglingdeclareddependencies; othertierinputs
incomplete, livechecksopen. See scopedNovember30docs. No co-opreapproval/nativehook
or dumpinvestigation; double stratagems stilldeferred.

## Active run52 — ordinary briefing; exact fixture verified

Game265572 / Forge7069a663de78436a98172651867705a2 / harness
20261130-104636-mods-hellforge. Fresh startup completed16:48:21Z.
Staged136files,133verified historical backup hardlinks+3newfiles; no9.7GBcopy.
SameChaos0.5.19 +localization0.2.3; productionnotdeployed. Stop/restore with
reviewed-rover52-stop.py and independent fiftysecond-restore-verification.json.
Root owns live input. Agent work is offline only.

Exact ordinary-selected fixture: planet100,D1,operation1,mission71,type83,
seed2178253767,tags[1],race2. No85/89/88available; original declaredpriority
selected83 without reroll. Board/activeoperation/record verified. Normalwalk/E
into far-right pod produced actualmap+correctD1footer. wait_for_briefing falsely
timedout because Probe.hellpod hardcodes firstpod, observedstate3/open while
localavatar entered another. Fixtureagent fixing exactlocalpod lookup using
existing supported seater/manager source; no newhook/nativecall. Root waits
beforeconfirm/Ready. Reviewed keyboardM1 at northeast outsidecommander danger;
reviewed-rover52-normal-map.{png,json} saved. No missionstart yet.

Historicalbackup dedup resumed session22690 afterstagecomplete; receipts preserved
in rollback-backup-dedup-20261130[-resume].jsonl. Over120GBalready recovered with
all paths retained. No archived bytes intentionally changed. Newstagefiles untouched.
G36 gameassetcandidate/readback now exists; notstaged/runtimequalified.

## Current — run51 staging failed; originals verified; storage repair ongoing

Run51 failed BEFORE game launch with WinError112 (disk full), preserved in
reviewed-rover51-start.log and trial.json. Partial staging restored automatically;
all44 recorded originals independently SHA-verified in
fiftyfirst-restore-verification.json. No active game or candidate staging remains.
C had~200MB free and D~7GB. Inventory found31 rollback directories holding
294,320,861,674 logical bytes. Root is consolidating only restored, SHA-identical
.bin archives with atomic NTFS hardlinks, preserving every historical path;
rollback-backup-dedup-20261130.jsonl records each operation. Future staging backup
reuse is being fixed/tested independently. No user files or QA evidence deleted.

Run52 will use a fresh receipt after storage repair: same Chaos0.5.19 and
localization0.2.3; ordinary planet100 selection and reviewed keyboard landing,
Rover pickup then bounded manual observation/objective play. No run52 launched yet.
Manual-step CLI independent review caught stale trial receipt checks; now17 tests
pass after per-boundary receipt/session/lifecycle/budget revalidation.
Launcher mode rollback defects fixed with26 targeted controls; Windows2877pass
and3 expected unreleased-pin mismatches, Linux245+bridge331 source checks pass.
No configured local Linux runtime found. G36 procedural872-triangle source exists;
rig/material integration continues. No runtime/release acceptance inferred.

## Current — run51 preparing; run50 restored

Run50 completed bounded Rover capture,108 frames. ACQUIRED ROVER+1 and deployed
drone visible in frame002; approach succeeded, health125 throughout, no living
target encountered. Approximate route stopped at a building near(-20.28,20.64).
No beam/damage/mission-completion acceptance. Automatic return/quit completed;
originals136/136 restored16:31:22Z, independently checked16:31:27Z. A late manual
handoff-marker change did NOT intercept the already-running cleanup; marker was
removed. Preserve fiftieth-acceptance-review.json, not a success beyond pickup.

Run51 preparing: reviewed-rover51-start.py (exec58077), trial/startlog and
fiftyfirst-staging.json track state. Same Chaos0.5.19; adds distinct localization
0.2.3 candidate SHA d63708fd9ffa62e0fd819ba82e3d7c7e9697b1cb78b042a7d3b5c76e5033389b.
This metadata-only followup to0.2.2 has identical C code (775checks), corrected
unsupported100%description claim; no release pins changed. Stager now supports
explicit localization candidate and verifies expected manifest ID before writes;
5 source tests pass. Old installation/package backed up normally.

Run51 reads only planet100 catalogue and declares first outdoor family85/89/88/83;
no native mission commit/briefing. Root uses ordinary selection and reviewed
keyboard drop. The pickup script now hands healthy runtime back immediately for
visual step navigation, not an unattended120s route. Root owns runtime throughout;
1800s mission QA boundary supports actual objective/extraction work. Stop/restore
with reviewed-rover51-stop.py and independent fiftyfirst verification. Root must
not issue concurrent input while a launch/call/pickup script owns runtime.

Swarm ongoing: additional launcher rollback fixes/test builds; bounded manual-step
CLI; procedural LEGO megaphone/stud asset investigation. Nothing deployed; canceled
co-op remains canceled; binary/native-hook investigation remains stopped.
Earlier active/current paragraphs below are historical.

## Active run50 update — ordinary flag fixture launched

The ordinary path to planet268 remains unresolved; a Luxuriant label in the Sten
view did not establish membership/selectability. No upload mission was launched.
Root explicitly declared a separate current visible D1 flag fixture BEFORE normal
selection: planet100, mission20/type85, operation3/index0, seed1856561348,
region tags[1,4]. This is not an upload replay or controlled timing comparison.
Normal galaxy J selection and physical walk/E into the pod produced the correct
terrain map and D1 footer. Reviewed keyboard cursor confirmed landing
(-100.8879,-44.5686). Route goes north65m, east100m, then east45/south20, using
this map's scale; not a guaranteed traversable navmesh path.

Run50 ordinary Ready accepted and landed16:28:08Z. reviewed-rover50-trial.py
(exec80498) owns all runtime input until completion. It calls/picks up Rover and
captures during a120s bounded approach to an actually observed target, then15s
of no-player-fire target observation. On captured success it retains the active
mission for immediate root review/objective work within600s of landing; all
failures clean up. Root must inspect its status before issuing live input.
Cleanup remains reviewed-rover50-stop.py with independent136-file restoration.
Localization0.2.2 candidate775checks and launcher review binaries exist but are
not staged/deployed; see scoped agent notes. Earlier active sections historical.

## Current runtime — run50 reviewed route/capture preparation

Run49 ended cleanly,136/136 originals restored16:13:06Z and idle verified.
Accepted exact normal-UI fixture and non-centre landing; approach0.607m.
Rover pickup remains unaccepted (screenshot still interaction progress), no
nearby living targets, no beam capture. fortyninth-acceptance-review.json retains
that distinction. No native fault or deployment.

Run50 now active: Forge3b3e8e1552ac4d63942baa9a29a7cc34. Root is preparing
ordinary galaxy/pod selection and a reviewed current-map route. Uses the same
unmodified0.5.19 candidate. reviewed-rover50-* and fiftieth-staging.json record
state. New script holds interaction1s, captures continuously during bounded
current-map traversal to first observed target, sends no player fire. A successful
15s target capture retains runtime for immediate root objective work (600s total
observation boundary); failures return/quit/restore. Root must eventually run
reviewed-rover50-stop.py and verify fiftieth-restore-verification.json. No other
agent touches runtime. Earlier active checkpoints below are historical.

## Active swarm checkpoint — November 30, run49

User explicitly authorized sustained parallel work; no budget-based stopping rule.
Root owns runtime; fixture/navigation, assets/audio and launcher/gate audits run
independently. See 2026-11-30-{fixture-navigation,assets-audio,gate-audit}.md.

Run49 is active: Forge070c84ad90c6435ea5d518c4edce3f81, harness
20261130-100252-mods-hellforge; unmodified Chaos0.5.19 with136 staged files.
Exact D1/type89 mission38 on planet100 found in the first catalogue. Native
selection/briefing produced stale D12 footer and no terrain preview. Ordinary
Escape/Tab/Q-to-D1/Left/J/J selection retained the exact fixture; ordinary E pod
entry produced terrain map and correct D1 label. Absolute mouse point did not
move map cursor; physical arrow keys did. Reviewed M1 cursor at client650,324
confirmed world(-108.8761,-21.2032); no centre fallback. Run49 now launching the
prepared call/pickup/immediate-capture sequence. Status/evidence in
reviewed-rover49-trial.json, reviewed-rover49-sequence.json and associated logs.
No new gameplay acceptance until review/cleanup. Root must return/quit/restore
and independently verify fortyninth-staging.json before any next session.

Launcher source audit reproduced/fixed long-log marker loss, CPU-memory/VRAM
misclassification and stale nightly embedded-manifest discovery; further update
rollback review is ongoing. FRV saved phase labels were inadequate for startup,
acceleration/braking/shutdown acceptance. No pins/deployment changed. Canceled
co-op approval remains canceled; stopped binary/native-hook activity remains
stopped. All earlier current/active sections below are historical.

## Latest clean checkpoint — no game/staging active; fixture preflight refused

Run48 Forgeaadf1f9f235e4ae9bfa15214d1b2b02c refused BEFORE selection/drop/Ready:
the generated D1 catalogue offered types83,86,83 and city105, no upload type89.
No Mission/Start was accepted. This is a correct fixture guard, not gameplay QA.
Ordinary quit0, originals restored07:14:21Z; independent136/136 hash verification
and no active harness state/staging/game confirmed afterward. Evidence
fortyeighth-{acceptance-review,restore-verification,run-report}.json. All earlier
active-run notes below are historical; exec60753/63624 and all earlier sessions
have finished. No deployment/release pins changed.

Accepted progress this continuation: source Chaos0.5.19 (projectile result
accounting, bounded WAITING retry, AT-TE anchor/readiness) has30179 native,
69 menu and28 delivery checks; run42 eight-minute full-feature combat pass;
run44 two same-process D12 rearm passes with new firing counts and full package
release. Do not turn these into native-root-cause or full-release acceptance.

Additional harness fixes: waypoint-facing recovery, failed-aim cooldown,
post-control-loss distance reset (14 driver tests); non-mission tactical
observations return not-ready while mission qualification errors propagate
(10 control tests, including game-Lua reproduced failure); explicit fixture
type/difficulty/optional-ID selection (3 tests). Harness README now documents
physical input/tactical APIs. Preserve both dirty worktrees; no commits made.

Live Rover trials remain partial/failed: run46 proves a0.657m approach and
ACQUIRED ROVER; no accepted beam/damage capture. Run45 failed D11 normally;
run47 died before pickup and also changed mission type. Original errors and
failed evidence are retained. Do not launch another session merely to reroll
the mission catalogue or replay the unreviewed default0,0 drop. Next useful
work is read-only review of saved profile/operation fixture persistence to make
the upload setup reproducible, then actual briefing-map landing review before
another bounded visual test. No new live run is currently queued.

Full QA remains incomplete: D11/D12 objective-to-extraction completion,
Rover/other assets/audio, long soak, co-op/Linux and release regression. Canceled
co-op/WFP approval remains canceled; doubled stratagem counts remain deferred.
Stopped binary analysis/native-hook investigation has NOT resumed; no new
cyber_policy rejection occurred during these source/settings/gameplay checks.

## Current — run48 briefing only; inspect landing before any drop/Ready

Run47 stopped before pickup: enemies on the default(0,0) landing point killed
the player before delivery observation. Primary evidence is called/delivery
screenshots and ready=false/spawning; secondary runner error was missing nearby
JSON. It selected flag type85, unlike run46 upload type89, so it was NOT a clean
capture-timing comparison. No fault/dump; quit0,136/136 restored07:04:33Z.
fortyseventh-acceptance-review.json rejects pickup/beam acceptance.

combat_soak.fixture_mission_index now requires declared difficulty/type and
optional mission ID, refusing missing/ambiguous fixtures;3 tests pass, including
actual run47 options. Tests are fixture-selection-tests.log. This addresses
mission-selection drift, not the underlying visual QA gate.

Run48 now starting BRIEFING ONLY: reviewed-upload-start.py/.log, receipt
reviewed-upload-trial.json, staging fortyeighth-staging.json, exec60753. Requires
D1/type89/outdoors on planet100. It deliberately stops at
status=awaiting-reviewed-landing and captures reviewed-upload-briefing-map.png.
No drop or Ready sent by this script. Inspect the actual map with purpose-built
harness screenshots and choose a landing area through ordinary player input.
Do not call Deployer.drop() blindly: it confirms the untouched cursor at0,0 and
falls back to centre when refused. After a reviewed choice, direct guarded
drop_confirm can verify the chosen coordinates; do not silently replace it with0,0.
Then select/verify loadout and ordinary Ready if the map selection is valid.
Cleanup: reviewed-upload-stop.py. No concurrent game calls until bootstrap exits.
No active mission observation budget until launch; save landedUtc before any
continued bounded Rover observation. Nothing deployed; co-op prompt stays canceled.

## Active checkpoint — run47 synchronized Rover capture

Run46 D1 confirmed arrival0.657m from the current observed pod approach and
visible ACQUIRED ROVER. Player died during the analysis gap before capture;
beam remains unqualified. Bounded recovery also failed. No fault/dump, quit0,
136/136 restored06:56:09Z. fortysixth-acceptance-review.json records partial
evidence, not a beam/mission pass. Never attribute absent enemies to Rover damage.

Run47 removes that observation gap: rover-synchronized-trial.py/.log (QA root),
exec63624, sequence receipt rover-synchronized-sequence.json, session receipt
rover-synchronized-trial.json. Components rover-synchronized-{start,call,observe,stop}.py;
staging fortyseventh-staging.json. One ordinary D1 launch with unchanged0.5.19;
prompt call, require single observed delivered pod resource de6f09bc8eaebe27,
approach its face, physical E, pickup screenshot, eligible living target<40m,
immediate8s image/health capture with3s ordinary forward movement and NO player
fire. Refuse missing pod/arrival/target; no blind retry. Always return/quit/restore
in finally. Do not issue concurrent game calls; review outputs after completion.
This is a capture-timing fix, not another product candidate or D11 qualification.

## Current — run45 failed normally/restored; transition fix tested; run46 D1 fixture active

Run45 Forge6dab65f78a2f46628e1c3886e97633e5 D11 territory61/type84 failed
normally after three minutes; all recorded objectives false/extracted0. Physical
Rover call was acknowledged, but repeated deaths prevented pickup. No beam,
route-arrival or mission-completion pass. A post-drive E input occurred after
mission-ended and cannot qualify pickup. No fault/dump; quit0 and136/136 restore
at06:43:42Z. Saved fortyfifth-acceptance-review.json preserves the rejection.

The debrief exposed an expected-state observation bug: tactical() called
local_player(4) before its readiness guard and threw on ship/loading. Harness
controls.lua now returns ready=false for non-mission states before avatar reads;
in-mission ownership/layout errors still propagate. Game-Lua fixture reproduces
the old failure and passes ship/loading/spawn/resume cases after the fix.
10 control tests pass (tactical-transition-before.log / after.log). No native
hook changes; source SHA is recorded by the next fixture.

Run46 is a DISTINCT lower-pressure D1 Rover asset fixture, not another D11
retry or retroactive acceptance. Bootstrap rover-controlled-start.py/.log,
receipt rover-controlled-trial.json, staging fortysixth-staging.json, exec88685.
Call helper rover-controlled-call.py/.log, exec79158, waits for bootstrap's
awaiting-bounded-observation status before any game calls, then calls the HUD-
observed SWAWDD Rover code, retreats and captures delivery. No concurrent game
calls until both complete. Ten-minute observation budget from landedUtc.
Cleanup is rover-controlled-stop.py; capture tool rover-controlled-observe.py.
Unmodified0.5.19; D1 mission46/type89 planet100/region1 selected ordinarily.
Do not claim D11/D12 completion from D1. No CUA, co-op prompt or deployment.

## Latest — run44 rearm PASS/restored; run45 Rover/current-map observation starting

Run44 Forge2e077f54fe7f42349558546bc32ff7ce passed two ordinary D12 city
deployments in one process:67.779s/45.416s controlled observation; new AT-TE
salvos16/10 (second baseline16); both friendly/enemy air events and fresh hulls
in each. Ship returns4.87s/4.58s. Package releases21/21 then20/20, none retained.
No native fault/dump; ordinary quit0,136/136 restoration verified06:34:20Z.
Saved fortyfourth-acceptance-review.json. This qualifies bounded same-process
rearm, not long soak, route arrival, objective completion or visual payloads.

Run45 bootstrap: D:/ClaudeWork/qa/v230-holistic/rover-current-map-start.py
(.log), receipt rover-current-map-trial.json, staging fortyfifth-staging.json;
exec11543. Unchanged0.5.19, D11 observed outdoor mission on planet100, ordinary
Ready, OPS/MG/Rover/Patriot. On successful landing bootstrap leaves the session
active for manual purpose-built harness observation. TEN-MINUTE mission budget
starts at receipt.landedUtc, then return/quit/independently verify restore. Launch
failure cleans up. No concurrent game calls while bootstrap is launching.
Acceptance: current-map short waypoint arrival, physical Rover delivery/pickup,
visible muzzle-to-target beam, signed target-health observations without player
fire (do not hide confounding other actors). Not a mission-completion claim.

Harness README corrected to document actual physical input/read-only tactical
APIs and limits; preserves existing worktree changes. No new native hooks.

## Current — run43 route FAILED/restored; run44 independent rearm test active

Run43 (Forge08a0bf22f8e04ea4856fd64c48c2be51) failed its first60s waypoint:
closest18.426m to(40,-30), then death/respawn; no arrival and no second mission.
Two recovery attempts recorded (second correctly withheld vault after losing
control). No native fault/dump. Return/quit0;136/136 hashes restored06:26:56Z.
fortythird-acceptance-review.json records rejection; do not turn timeout into
a pass. A route from the previous generated map is not sufficient navigation.

Run44 is a separate same-session rearm test, not a navigation retry. Unmodified
0.5.19 (same SHA as run42), combat enabled, two ordinary D12 city launches;
each45..120s after control, both friendly/enemy air events, actual AT-TE deploy,
and positive NEW SDK-confirmed salvo count relative to each prelaunch baseline.
Counters persist between missions, so positive total alone is insufficient.
Return after each deployment; quit and independent restoration mandatory.
Runner: D:/ClaudeWork/qa/v230-holistic/bounded-second-deployment-0.5.19.py
(.json/.log), prefix fortyfourth, exec44892. Do not issue concurrent game calls.

Source driver fixes pass14 tests; simulated prior behavior reproduces all three
defects (navigation-recovery-before.log). Failed aiming now consumes cooldown;
control loss resets old distance baseline; recovery aligns before each move.
Saved FRV whole-source audio correlation was inconclusive (maximum absolute
correlation0.123). frv-saved-capture-correlation.json does NOT prove absence or
pass startup/stop/horn paths; RPM pitch/mixing can defeat offset-only matching.
No deployment or binary investigation. Continue current-map navigation and
remaining assets/audio/full QA after reviewing run44, not an unchanged loop.

## Latest — run42 bounded full-feature PASS; navigation fixes under qualification

Run42 completed482.252 seconds with unmodified0.5.19, air/ATTE/enabled=1.
Eleven friendly and ten enemy air runs were scheduled;99 SDK-confirmed AT-TE
salvos; maximum518 walking AI/2500 live entities. No native crash or dump.
Ship return5.26s, ordinary quit0; originals restored06:13:42Z November30,
136/136 independent hashes matched. No active game or staging remains.
Evidence: fortysecond-acceptance-review.json, fortysecond-navigation-review.json,
bounded-full-features-0.5.19.* in D:/ClaudeWork/qa/v230-holistic.

This is ONE bounded combat stability pass, not full QA or native root-cause
proof. All13 runner legs failed to arrive (two were waiting-for-player legs,
eleven driver receipts timed out). No objective completion or extraction.
Two AT-TE positions near Z48/47 met the predeclared city band but actual terrain
contact is unverified. Air-run scheduling is not visual aircraft/payload proof.

Navigation review found arbitrary distant destinations changed every40s;
recovery sidesteps could run relative to the last combat camera direction.
mission_driver now faces the waypoint before sidestep and vault, stops the
second movement on lost control, resets the distance baseline after unavailable
control, and applies cooldown to failed aiming so it cannot starve movement.
Fourteen targeted driver tests pass (navigation-recovery-tests-v2.log).
Next live acceptance: short persistent route arrivals and a second deployment
in the same session to exercise rearming. Do not repeat another unchanged soak.
No deployment, release-pin change, co-op prompt, binary investigation or CUA.

## Latest — run41 partial, placement proven; run42 full-feature combat active

Run41 (Forge45d9755acc8f4861a98899e977df98a4,PID253268) reached431.5 seconds,
then the mission ended normally with
missionSuccess=false/extractedPlayers0. Final screenshot avatar-ready-12.png
shows the dead player. No native crash/dump. This is NOT an eight-minute pass
or successful mission; boundedAcceptance=false in fortyfirst-acceptance-review.json.

Placement acceptance IS supported: initial hull Z0.0 after CHAOS_LANDING,
six hull positions Z[0,0,-8.7,-0.1,1.4,1.2],84 SDK-confirmed AT-TE salvos through
reinforcements. Ground max485 walking AI/2344 live entities;1194 Bots/1310 Squids
spawn log entries. Air off. Return/quit completed; originals restored05:59:48Z,
136/136 SHA verification. Source fixes and narrower placement evidence remain
valid despite the unmet stability duration. Do not claim city crash resolved.

Run42 uses unmodified0.5.19 ZIP, SHA14911a27a76acb448c1749bc97c9de4f78a3098906f26a7cabd86bea540895f0,
air=1/ATTE=1/enabled=1. Full feature follow-up is an independent qualification
based on placementAcceptance, no prior native crash and verified restoration;
it does NOT retroactively accept run41's failed duration criterion. Combat input
is enabled (travel=False), unlike prior traversal-only tests, to exercise firing
and avoid relying on an unarmed traversal for the survival check. Same mission435,
40s legs,480s bound, stop on crash/placement failure/mission end, return and restore.
Requires both friendly/enemy air-run events, ground-height AT-TE deployment and
positive SDK-confirmed salvos. Air-run events indicate scheduled runs, not visual
aircraft/payload proof. No mission-completion claim.

ACTIVE runner: D:/ClaudeWork/qa/v230-holistic/bounded-full-features-0.5.19.py
(.json/.log alongside), exec session78770, evidence prefix fortysecond.
No game calls concurrent with this runner; monitor saved logs/receipts only.
After it finishes: independent acceptance review + restoration, continue useful
work toward original full-QA goal. User explicitly objected to stopping early.
No deployment, release-pin update, co-op prompt, binary investigation, or CUA.

Source artifact review source-fixes-0.5.19-review.json and
source-fixes-0.5.16-to-0.5.19.patch: only README/manifest/main C differ between
archived0.5.16 and0.5.19; all14 native headers unchanged. Unit/native30179,
menu69,delivery28 pass. Gameplay acceptance remains separate.

## Current — run40 rejected;0.5.19 readiness fix built; run41 in progress

User explicitly reiterated continued work ("so you just gave up?"). Continue
autonomously through evidence-based fixes/tests; do not stop after a milestone
or repeat unchanged long runs. Budget concern persists. No new policy error
occurred during this source/settings work; interrupted binary analysis stays
stopped. No CUA or co-op/WFP prompt used. All prior uncommitted work preserved.

Run40 (Forge2b3341b4ef3245a28a8f5d657aec8c99,PID253576) rejected0.5.18 BEFORE
traversal: AT-TE deployed05:43:55.391Z at(-83.7,-48.6,1500.2), whereas the landed
player Z was1.846. The existing projection helper can preserve seed altitude;
projection alone is insufficient. No native crash, return4.3s, ordinary quit0;
restored05:44:50Z and136/136 independent hashes pass. Evidence
bounded-atte-placement-fix.*, fortieth-acceptance-review.json and report/restore.
0.5.18 is REJECTED for placement, not accepted because unit tests passed.

Source review of existing harness controls.lua in_control found it excludes
avatar-controller flags &0x00800000 (still spawning), while Chaos collected
any life-state3 avatar, including pods.0.5.19 adds AvatarFinishedSpawning using
the same existing build25480438 read layout, bounded hash capacity/count/index
and fail-closed reads. CollectLivingPlayers now excludes spawning avatars;
grounded teammates remain eligible. No new native code hook or binary analysis.
Initial new assertion reproduced the old eligibility bug (avatar-ready-before.log).
Missing controller, bad index, spawning->ready, and mixed-player cases pass.

Native checks30179, menu69, delivery28 and strict build PASS. One build attempt
failed an existing enemy-air timing fixture because initialization seeded its
RNG from PID. That fixture now sets the standard0x9E3779B9 seed after init;
original failure log preserved, assertions not weakened. Logs
avatar-ready-build-0.5.19.log (failed), avatar-ready-mixed.log,
avatar-ready-build-0.5.19-v2.log (successful), avatar-ready-after.log.
0.5.19 ZIP SHA14911a27a76acb448c1749bc97c9de4f78a3098906f26a7cabd86bea540895f0.
Air-off-only QA variant SHAf58cab2f29a4adc30450c9ed9f85ba587debeaacdd6d5e2cfefab8f8fee300e4.

Run41 runner bounded-avatar-ready-fix.py/.json/.log (QA root) is active; shell
exec session65695. Evidence prefix fortyfirst. Same eight-minute D12 mission435,
type61, planet100,40s legs. AT-TE enabled, air off. Requires actual hull(s) within
80m vertically of the landed position (this city), positive SDK-confirmed AT-TE
salvo count, ground activity, no native crash, return, quit and hash restore.
Checks placement immediately after landing and each leg; stops early if bad.
If accepted, restore air runs and test the full feature set before claiming
crash resolution or mission QA. No deployment or release-pin changes.

## Run39 survived; concrete AT-TE placement defect reproduced and fixed

Run39 (Forge38e94a9e867b42a59dfcbef9bd9117e7) completed482 seconds of the
bounded air-off/ATTE-off traversal, returned to ship in5.52s and quit with code0.
No logged crash or dump. Ground activity remained: maximum492 walking AI and
2563 live entities;1416 Bots/1189 Squids spawn log entries. All12 movement legs
timed out, so no completed-route or mission-completion claim. Settings verified
on ship/landing/end; no air events, AT-TE deployments or AT-TE salvo attempts.
Original136/136 files restored05:38:02Z November30. Saved
thirtyninth-acceptance-review.json and corresponding report/restore verification.

Read-only log/source review then found run38's first AT-TE deployment at
05:15:04.612Z, position(22.5,-106.0,1500.1), before the landed snapshot05:15:17.
The air-target helper used for hull placement retains player altitude when its
ground projection fails. A new fixture with player Z1500 and unavailable ground
reproduced an unwanted spawn request (atte-placement-before.log).0.5.18 replaces
that hull-placement call with existing validated FindTheaterRingAnchor plus
46m all-player clearance. Missing ground or ground too far below a dropping
player defers deployment; ordinary projected placement and leapfrogging pass.
This fixes an established placement defect, not yet a proven city-crash cause.

0.5.17 firing-contract artifact is preserved, SHA
af12c568901734511ea2185d9cb297fdcfffcc36dc36d5342ad65ce2028af4ba.
0.5.18 includes that fix plus ground-only hull placement.30171 native and69 menu
checks pass; strict compile passed; packaging underway. Next: bounded0.5.18
qualification with AT-TE re-enabled, air off, require actual ground-height hull
deployment and SDK-confirmed firing, not mere feature disablement. Source
binary hooks remain unchanged; interrupted binary analysis has not resumed.

## Continuing work — run39 in progress; projectile-contract defect fixed in source

User objected to stopping after run38 and reiterated continued work. Run39
changes only atte_walker_support=1 ->0 from run38's air-off ZIP; all other
source/assets identical. Variant SHA647c811bcf1dfb999934e4fa68c8a0042a3cbe75b4eac1013c7026384eb06078.
Same mission435/type61,40-second legs,480-second bound, normal Ready. Ground
activity must remain; air and AT-TE events must be absent. Not a feature-removal
fix. Evidence bounded-atte-off-comparison.* / thirtyninth-*; outcome pending.

Independent SDK-contract review found a real firing/telemetry defect:
spawn_projectile results were ignored, consuming air-run bolts while packages
were still loading and incrementing salvo counters on refusal/loading/queued
results. New fixture reproduced an incorrect AT-TE counter before the fix.
0.5.17 source retains WAITING air-run bolts for retry with a five-second burst
deadline; counters increment only on DONE/REQUESTED (AT-TE: at least one bolt).
These are SDK execution/request confirmations, NOT visual rounds/damage proof.
Earlier AT-TE and distant-battle telemetry counts are attempts, not confirmed
salvos. This does not invalidate run38's zero air events or live-ground counts.

30167 native and69 Lua menu checks pass, including refusal/loading/queued,
waiting->resident, bounded timeout and virtual-battalion result cases. Strict
native compile passed;0.5.17 packaging still in progress. Existing0.5.16 ZIPs
preserved and the live comparison uses that unchanged baseline. No deployment.
Logs projectile-status-before/after/final/theater.log and
projectile-status-build-0.5.17.log. Native crash cause remains unresolved;
binary-analysis work remains stopped.

## Current result — run38 FAILED with air runs off; installation restored

Supported-settings comparison run38 (Forge7a3817f07a3b4698974fd427c6f91447,
PID22028) crashed November30 at05:18:41.257Z, about204 seconds after the landed
snapshot. Two native threads recorded c0000005 at exe+137633e. This differs
from run36's fault location; a shared cause is NOT established. No dump or
binary analysis was performed. Later mailbox timeout05:18:56Z is secondary.

Air-runs-off was verified on ship, after landing, and in the session-tagged
settings file after stop. Zero CHAOS_AIR_RUN events; all42 theater samples
had air_f=0/air_e=0. Ground activity remained: maximum495 walking AI,
2434 live entities,628 Bots/644 Squids spawn log entries,49 AT-TE salvos.
These are telemetry observations, not visual identity or mission-completion
acceptance. All four saved movement legs timed out; no completed route claim.
Runtime Chaos DLL SHA matched run36 exactly. Settings isolation establishes
that tactical air runs are not required for a city crash in this configuration;
it does not exonerate air runs or explain the new fault. Air-off is not a fix.

Stopped and restored05:19:19Z; independent136/136 hashes passed. No game,
active harness state, or staged candidate remains. No deployment. Candidate
0.5.16 remains unqualified; D11/D12 completion and remaining QA remain open.
Evidence: bounded-air-off-comparison-v2.py/.json/.log,
thirtyeighth-acceptance-review.json, thirtyeighth-run-report.json,
thirtyeighth-memory.jsonl, thirtyeighth-restore-verification.json.
Do not repeat this unchanged comparison. Further tests need a distinct
source/settings hypothesis and explicit acceptance; binary investigation stays
stopped after the previously confirmed policy interruption.

Read-only ground-support source follow-up: EntityAlive already reads signed
int32 health, EntityPosition rejects nonfinite XYZ, and AT-TE firing refreshes
the live hull transform and checks living players plus entity reserve. This
review did not establish a source defect explaining run38. No speculative
patch or additional gameplay run was made. A future AT-TE-off comparison is
only a hypothesis, not an accepted remedy; ground/theater activity would still
need verification. Preserve the failed baseline and air-off evidence.

## Supported-settings comparison setup and run37 preflight correction

User authorized the proposed bounded air-runs-off comparison with "start cooking".
This is a separate normal settings/gameplay test; interrupted binary-analysis
work remains stopped. One eight-minute D12 city run, original 40-second route
legs, no objective-completion claim. Stop on failure; restore and verify hashes.

`bounded-air-off-comparison.py/.json/.log` in D:/ClaudeWork/qa/v230-holistic
record the plan and outcome. Variant `chaos-invasions-0.5.16-air-off.zip` SHA
3dbd4ff34fbd65828343ff94e45dba9da0b019c3f3047e972c28537c0c90c8a2 differs
from baseline0.5.16 only in options.ini: air_runs_enabled=0. All22 other
archive entries are byte-identical. The package contains source compiled at
launch, not a prebuilt DLL. Ground waves and AT-TE support remain enabled;
effective config must match the live session PID before mission launch.
Signed-health harness correction is a documented difference from run36.
One surviving comparison would not establish cause, a fix, or release readiness.

Run37 reached ship but the runner checked parent LOCALAPPDATA instead of the
harness's redirected Paths.localappdata. No mission started; no native crash.
Stopped and restored05:11:45Z November30; independent136/136 hashes pass.
Actual bridge at D:/HellForge/userdata/environment/Local/Clonedivers/ChaosInvasions.values
matched run37 PID258084, air=0, enabled=1, ATTE=1. Modloader text records the
same compiled DLL SHA as run36:3d8bec36c7ec3158d2a16f5f14e96f57699b275f6a1b95536ee8223d99ff89d6.
Saved thirtyseventh-acceptance-review.json. Corrected runner uses Paths.localappdata;
run38 evidence is bounded-air-off-comparison-v2.* and thirtyeighth-*.

## Active fix loop — run36 FAILED; installation restored

### Reporting follow-up and source regression results

Detailed triage also incorrectly exempted the documented quit address on other
or unknown game builds. Two new assertions reproduced that issue; the exemption
now requires status.Build == supported build25480438. All42 focused diagnostic
checks pass after this final condition (crash-build-gating-before/after.log).

The full launcher fixture suite ran after the initial reporting fixes:2816 PASS,
2 FAIL. Both failures are release-consistency checks for experimental Chaos
source0.5.16 versus staged/pinned0.5.2. Release pins were deliberately not changed;
the candidate has not passed gameplay acceptance. Full suite was BEFORE the
last build-scope condition; final focused tests cover that added condition.
Log: launcher-regression-after-diagnostics.log. This is not an all-green release.

QA session_report.py now includes structured nativeCrashes from bounded64KiB
text-log tails (current root and legacy game layouts), keeps exact fault lines,
ignores guard-startup/fail-fast-only chatter and deduplicates copied lines.
Three regression tests pass; no game execution. Original run36 report remains
unchanged; derived thirtysixth-run-report-with-crash-evidence.json clearly records
the native failure before the secondary mailbox timeout. No binary investigation
was resumed. Source-reporting-fixes-review.json consolidates checks/limitations.

Outstanding: native city crash, successful D11/D12 completion, unqualified
assets/audio, co-op/Linux and final release regression. No new deployment or
runtime staging; original136 files remain restored. Source changes pending in
main dev plus the separate harness worktree. Do not erase earlier uncommitted work.


### Launcher failure-reporting fixes (source-only, no game launch)

User requested continued work. Native crash investigation remains stopped after
the confirmed policy interruption; independent source work continues.

L08 review reproduced 11 failed assertions before changes: root-level crash dump
and modloader-only crash with exit0 could be reported clean; root-level known
quit fault was not recognized consistently; unsigned numeric/decimal Windows
exit codes were missed; nonnumeric sandbox signal fields threw InvalidOperationException.

Fixed CrashTriage.cs and HellForgeClient.cs: include current session-root dumps,
keep logged crashes ahead of clean-exit classification, share bounded modloader
reads for documented quit detection, accept bounded uint32 exit representations,
and validate signal JSON type/range before arithmetic. Known quit notice now says
"Known game-exit fault — check the mission result." It no longer asserts a save.

New --crash-diagnostics-only test entry runs new fixtures and existing triage
regressions. 38 checks PASS; ordinary exit0 and intentional job-stop cases remain
clean. Source/test diff whitespace check passes. Saved logs:
crash-diagnostics-before.log (11 failures), crash-diagnostics-after.log, and
crash-diagnostics-final.log (38 passes). Built using existing D-drive .NET SDK:
D:/ClaudeWork/empire-forge/tie-prerequisites-astra/dotnet-10.0.403/dotnet.exe,
DOTNET_ROLL_FORWARD=Major; no new tool install. No live game, deployment or messages.
This closes these reproduced reporting defects, not full L08 UI/release acceptance
and not G10 native city crash. Preserve pre-existing edits in HellForgeTests.cs.


### Confirmed policy interruption; independent harness health fix

User confirmed "yeah, gone now" in response to the question about another
policy error. Exact error text is unavailable; classification trigger unknown.
Do not attribute the interruption to malicious activity or speculate about the
trigger. The interrupted crash investigation remains stopped; no retry or new
gameplay run. This does not cancel the original fix/QA goal. No deployment.

Independent source review found a reproducible harness defect: tactical health
and maximum were read as u32 although engine source event_polls.c EvpHealthOf
uses int32_t. A negative value (-51) became 4294967245 and passed current>0.
Corrected both reads to signed in the separate holistic-harness agent/controls.lua.
Kept lifecycle 0/1 behavior intact (1 may be downed; do not call every such unit
dead). Driver now rejects depleted health, old unsigned overflow values, invalid
maximum and life>=2 before choosing a combat target.

New test_tactical_health.lua executes the actual Lua tactical reader against
local allocated fixtures without a game. It failed on the original code and
passes after the fix, preserving current=-51 and unknown maximum=-1. Added to
harness test_controls.py. All 10 control tests and 10 mission-driver tests pass.
Saved tactical-health-before.log, tactical-health-after.log, driver-health-after.log.
Offline replay tactical-health-replay.json found two run35 samples where the old
picker would choose depleted targets and the repaired picker chooses living
ones. Those were travel=True runs; this is NOT proof shots were fired at them.
This fixes harness target selection, NOT the outstanding native city crash.
Source changed in D:/ClaudeWork/clonedivers-lab/holistic-harness and main dev
workspace; preserve both worktrees. Originals remain restored, 136/136 SHA pass.


### Run36 FAILED — outer traversal crash; user reports another interruption

Forge 9a21d1dc76e4476cb1a2597ae4afc99a, PID275996, candidate0.5.16. Normal tree
entry observed on ship11:17:02.684Z: exe+D3EADB ->7F4AC5 ->77DF52,
game909C20 ->53C945 ->581A50 ->FDC2B6. This proves installed guard actually runs,
but it recorded zero invalid-query rejections. At11:20:59.076Z game crashed
c0000005 at exe+D3E4AC reading0x329852a0100, in outer traversal before protected
mesh query. Do NOT attribute NaNs to this new run until dump locals are inspected.
Native pending-stack corruption is a hypothesis: rcx/rax contain tree-base pointer
where disassembly expects axis offsets; no source attribution yet. Saved
`tree-chain-d3e31c.asm.txt` begins a cold fragment, not the function prologue.
`tree-chain-7f4590.asm.txt` contains public ray worker. Matching archived image;
no live code changed by inspection. Guard0.5.16 is NOT accepted.

Dump crash-275996.dmp SHA38c0295989509b0fe086593e2dee64ef98be8dadcbe3035dab8a24f727b5b41f
in that Forge session. Mailbox timeout11:21:14Z is secondary, not the primary
failure. Runner restored11:21:33Z; independent136/136 SHA verified. No active game.
Evidence bounded-internal-query-stability.*, thirtysixth-acceptance-review.json,
thirtysixth-restore-verification.json. No deployment.

User latest says "ugh again". Asked asynchronously whether another policy/error
message or repeated-test frustration, requesting exact text. No explicit policy
rejection appears in tools visible in this chat. Do not speculate or bypass.
No new gameplay launch while clarifying; preserve any precise error if supplied.
Original request still keep fixing until fixed; this is not a cancellation.


### Run 34 failed; network expansion observed, distinct internal physics crash

Forge e3985957a5464de8b4205022661a32f6; candidate 0.5.14. Component-spawn
adoption fired at 10:47:42Z, prior_count=0. Ship and mission maps have 8192 slots.
Live counts exceeded 2048 (maximum saved watcher count 2411); stable watcher
samples have no list/hash disagreement. This validates that the new layout was
active, not complete gameplay qualification. All route legs timed out; travel=True
performs no firing. Do not describe this as a combat or completed-route pass.

At 10:53:37.555Z native exe+D7E155 crashed writing beyond its pending traversal
stack. Dump f232a74a7e5f8d9206aec09b1b470da5b0d9ee0f98535e100b5bb87c6877b5e6.
The query pointers in the stack are overwritten, but surviving SIMD spill copies
prove finite origin XYZ and NaN inverse direction XYZ (rbp+170/190/1A0).
The traversal repeatedly visits sentinel node0, whose bounds are inverted and
children all zero; real root node1 is populated. Do not suppress the entire mesh
based on empty node0. No source producer has been identified yet.

Evidence: thirtyfourth-preserved-query.json, thirtyfourth-saved-query.json,
thirtyfourth-crash-archive.asm.txt (archived unpacked matching build; crash dump
lacks those code pages), thirtyfourth-network-invariants.jsonl and derived
thirtyfourth-acceptance-review.json. Watcher field `avatar` actually reads the
PLAYER entity; this diagnostic labeling error is recorded without rewriting the
original samples. Runner failed, no ship-return or ordinary-quit pass. Restored
10:54:15Z; independent thirtyfourth-restore-verification.json passes 136/136.

0.5.15 adds a complete-6508-byte-pinned guard at internal exe+D7D040. It rejects
nonfinite origin/direction or NaN inverse components, preserving legal infinite
inverses for zero direction axes. Invalid calls leave the existing hit collector
unchanged, matching native no-hit behavior. First eight rejections capture query
bits and native call stacks to identify the producer. This is a mitigation plus
diagnostic, not an asserted source fix. Build/live results still pending.


Run 33 also REJECTED: the outlined FDDAD0 registration hook never ran. Mission
landed with map capacity 4096, count 1272 and two list/hash disagreements; no
traversal. Returned to ship and quit cleanly, restored 10:42:16Z; independent
136/136 SHA pass. One unavailable network state (id 261) appeared during return.
The incomplete candidate's relocated flags overlap its unrelocated inline map;
do not keep running this candidate or call it a successful fix.

OFFLINE ACTIVE PATH NOW IDENTIFIED: game+581320 SpawnEntityAddComponents contains
the inlined register block at 5816A6..58177E. Its SDK-documented fourth argument
ids is exactly EntityManager+8. Source docs in installed SDK hellforge_functions.h
at 6452; exact disassembly saved network-active-register.asm.txt. Every spawn,
including remote, runs this first component pass before its network map insertion.
This is concrete call-path evidence, not another guessed outlined entry.

0.5.14 adds a full-function-pinned wrapper at 581320, using the documented
HfFn_SpawnEntityAddComponents signature. It adopts the queue before forwarding
all original args. Existing ctor/dtor/outlined append wrappers remain. Full pin
is 1118 bytes including cold block; the ray helper's 362-byte limit was caught
in review BEFORE live testing. New chunked network-only pin checker validates
the entire body. Pre-helper artifact/log retained in QA with before-pin-helper
suffix and NOT tested. Final 0.5.14 build: 30107 native / 69 menu / 26 package
checks; SHA b1fb996de1915eb3b11f8d5201a563308104465b1e965caf72e0c95a46c27069.

Historical start note (superseded by FAILED outcome above): Run 34 started via bounded-network-components-fix.py/.json/.log,
exec 83719; thirtyfourth-* evidence. Strict ship gate requires initialized log
AND actual map capacity 8192 before mission launch. Then same eight-minute D12
city traversal, expanded consistent list, no unavailable payload, ship return.
Do not stage/restore concurrently. Review outcome before any next testing.

Run 32 confirmed that the ship queue ALREADY had 172 ids and a 4096-slot inline
map without the outlined constructor hook running. Thus 0.5.12 is NOT accepted.
The active initialization path bypassed that hook; exact implementation path
is still unknown. Test stopped deliberately during loading at 10:32:47Z after
normal Mission/Start was accepted 10:32:37Z. No landed traversal. Verified PID
identity before termination, evidence thirtysecond-preflight-stop.json. Restored
10:33:10Z, independent 136/136 SHA pass. Forge 6803abbaa99b47849b8ab7d1ebb09318.

0.5.13 additionally hooks the fully pinned native registration FDDAD0, whose
direct call sites are BA0513, FD9FD3, FDB9E3. If the native queue still has its
inline map, this path rehashes existing ids into 8192 slots before appending.
Count/ids/flags/sentinel/multiplier are preserved. Invalid/duplicate ids, an
unexpected layout or count already above 2048 refuses registration and logs
registration_refused; such a run must not be accepted. Constructor/destructor
wrappers remain for any paths using them. No repeat live mutation or timer loop.
New pure tests cover collision rehash, flag preservation and refusal without
queue mutation. 30104 native / 69 menu / 26 package checks passed. ZIP SHA:
3312d77a3e5a83d6d68b6aa39d0863e0aa52f9da2a30f98a8b69710ec5134de1.

Run 33 used bounded-network-registration-fix.py/.json/.log,
same criteria and snapshot paths under thirtythird-*. It required
the native initialized marker and 8192 map after landing before traversal.
Read the latest saved result before new testing. No deployment. Continue until
fixed and accepted; avoid claiming the layout fix is live-qualified yet.

Run 29 proved sensor correction but FAILED after 232 seconds on a later death
and ship return. Run 30 (0.5.11 diagnostic) reproduced the stall after 360 seconds.
Both intentionally terminated after a 60-second return timeout; neither is a
crash or clean-quit pass. Originals independently SHA-verified 136/136 each.
Run 30 restored 10:23:32Z, Forge 09c097964e50407e93dcfb1acbfaa6a1.

NEW PROVEN DEFECT: network list is still 2048 entries even though EM is 4096.
Native list ids at +1C run into flags +201C, +281C, state flags +301C and the
inline hash at +3020. Live capture at 10:16:53Z count=2062; later count=2392 with
25 list/hash disagreements. See thirtieth-network-overflow*, thirtieth-lifecycle
(especially after-death-network-queue), network-layout-site-review.txt and
network-queue-construct.asm.txt. Network unavailable IDs just above 2048 are
consistent with this corruption; fixing it still requires a live acceptance test.

0.5.12 moves flag arrays/state to +401C/+501C/+601C, leaves native ids at +1C,
and uses a separate 8192-slot map allocated/freed by wrappers around native queue
construction/destruction. Full lifecycle code and 84 affected instructions pinned;
all-or-nothing boot patch with verified rollback. Native ctor's old flag reset is
deliberately unpatched; wrapper resets new flags after the native initialization.
30092 native / 69 menu / 26 package checks passed. ZIP SHA:
820630ae2d0b2f3c0e8c128ce0dab64d1736a9ede919d4c7abc2c254349d1b70.
README source gained diagnosis text after packaging; binary/source code matches.

Run 31 ended without a mission: all layout pins installed, but the runner required
the native queue's constructor to have fired on the ship; it had not. Clean quit,
restored 10:29:16Z, independent 136/136 SHA pass. Forge
45616da2718b47e8882b5096b35ec6d5. The error string named ray installation but the
missing marker was specifically CHAOS_NETWORK_LIST initialized, not the ray hook.
Do not claim this establishes when the constructor runs.

Run 32 used bounded-network-list-mission-init.py/.json/.log.
Same 0.5.12 binary, changed diagnostic gate: capture ship queue state,
then require the constructor log and map capacity 8192 after ordinary mission
setup, before traversal. If native initializer still does not run, stop and
investigate; do not accept the layout from installed pins alone.
Do not stage/restore concurrently. Remaining criteria: installed/initialized fix,
eight minutes responsive city gameplay, consistent list above 2048, no unavailable
network payload, ship return, original SHA restoration. Captures thirtysecond-*.
capture_lifecycle.py defaults to thirtyfirst; run 32 passes explicit thirtysecond.
The capture now saves native queue and its pointed-to hash, and checks list/hash
agreement. It is read-only and external samples can race mutations; inspect them.
Do not accept the candidate from build checks alone. Continue fix/test loop.

### Previous sensor correction

User explicitly says keep working in a loop until fixed. Continue targeted
fix/test cycles; do not end at a partial mitigation. No deployment or co-op/UAC.
Run 26 identified sensor producer game.dll+7e5787 (its UnitNodeWorldPosition
call returns to 7e5695). Run 28 PROVED it requests native node=-1 on live units
with count=1: scavenger_predator resource aab438596f5e8fd9 and scavenger_spitter
72a83e49ced6db3d. Native WorldPosition indexes before the pose array; garbage
coordinates overflow the ray length. Visual asset cause remains unidentified.
Native root=0; the earlier Lua-root issue was Lua's one-based numbering.

0.5.10 corrects that caller to the unit's existing root when its requested node
is missing; valid nodes are unchanged. Dead/zero-node units give an unavailable
position rejected by the ray boundary. Whole-function pins gate the raw helpers.
Named SDK lookup failed in 0.5.8 because runtime mappings are older than headers;
0.5.9's raw-hook diagnostic succeeded. No safeguard/policy bypass occurred.
Build: 9328 native, 69 menu, 24 package checks passed. ZIP SHA:
d0843ebfb05b0628cc1a412a2a6c994d8473750d70e4ce043eef326fb59a5cf2.

Run 29 finished; bounded-sensor-node-fix.py .json/.log and twentyninth-* reports
are in D:/ClaudeWork/qa/v230-holistic. At least 262144 sensor corrections and no
invalid rays/enqueues were logged. Its lifecycle criterion FAILED as stated above.

Run 28 stopped after collecting node evidence, returned/quit cleanly, restored
09:52:10Z, independent 136/136 hashes passed. Run 27 stopped on ship for missing
SDK helper names, restored/verified. All evidence is retained. Run 26 had a
separate post-death noncontrol/white-world/ship-return stall, intentionally ended
after >3 minutes normal-return wait; not a crash/clean-quit pass. Original run
24's NaN origin-Z/length producer remains unproven. Continue until these are
resolved and accepted; no repeated unchanged long soak. Read latest QA append.
## Latest checkpoint — candidate 0.5.6 and bounded run 25

User requested proceeding with fixes. Candidate 0.5.6 passed strict/official
compilation, 9196 native checks, 69 menu checks and 22 package checks. It rejects
non-finite rays before native physics traversal and logs invalid enqueue callers,
with whole-function pins and unchanged native handles. ZIP SHA256:
7932845351fa97616c031fde70bda7f026d69d51d821a5d190cd158b470798be.

Run 25 / harness 2d3413f60f95 / Forge d0323418221a420b805cf7042db4ee5b:
- Both hooks installed. Ordinary Ready accepted 09:06:45.638Z; city landing
  captured 09:07:20Z. Same full Clones/VPM/FRV candidate, mission 435/type 61/D12.
- Ray boundary rejected one query at 09:10:50.979Z, mask 0x3f (origin and direction
  non-finite), world 0x80000004, filter 4221482, capacity 1. Combat continued.
  This differs from run 24's invalid origin-Z plus length (mask 0x44). No invalid
  enqueue was logged by the observed entry. Producer/timing remain unidentified.
- Mission ended unsuccessfully at 09:12:50.155Z, 330.57 seconds after control.
  Six-minute acceptance FAILED due early mission end; no crash observed. No
  successful completion/extraction. The runner did not automatically repeat.
- Returned to ship 09:13:06Z, clean quit exit 0, no dumps. Logged release 21/21
  owned packages. Original installation restored 09:13:32Z; independent SHA
  verification matched all 136 changes. No game/runner/active candidate remains.
- 67 telemetry samples, maxima 497 walking AI / 2276 entities, 8 friendly and
  7 enemy aircraft. Network guard logged counter 8 (lower bound). Spawn logs
  and package release counts do not qualify visual identity or memory cleanup.

Evidence in D:/ClaudeWork/qa/v230-holistic: bounded-city-ray-check.py/.json/.log,
twentyfifth-run-report.json, twentyfifth-memory.jsonl,
twentyfifth-restore-verification.json, twentyfifth-acceptance-review.json,
chaos-056-build.log and chaos-056-build-first-failure.log. Preserve rollback
C:/Users/goode/Clonedivers-QA/rollback-backups/20261129T090443Z.

An existing AT-TE test had assumed movement relative to the old player guaranteed
movement away from a randomized hull. It now measures from the actual hull;
the original failed build is retained. No unrelated production AT-TE change.

This is a tested mitigation, NOT a fixed upstream producer or qualified release.
Before another gameplay run, choose a targeted diagnostic that can identify the
unobserved caller and account for early player defeat; do not rerun unchanged.
Full QA/D11-D12 success, co-op approval, Linux and release gates remain open.
Nothing deployed. Earlier checkpoints below are historical.
## Previous checkpoint — run 24 (see current candidate note above)

One new bounded check was run, not a repeating soak. Run 24 / harness
`22fbffe6afd6` / Forge `3879155dd77742e293348430aaf425bf` loaded Chaos 0.5.5
and the same full Clones companions. Ordinary Ready was accepted at
08:32:51.949Z, city player control captured at 08:33:26Z. It crashed before
the six-minute criterion, with Windows recording c0000005 at
`helldivers2.exe+0xd3e4ac`. No mission completion or ship-return pass.
The candidate remains **failed/unqualified**, unpublished. At that checkpoint no 0.5.6 existed.

The original installation was restored at 08:39:05Z; an independent subsequent
SHA check matches all 136 journal entries. No game/runner or active candidate
remains. Preserve rollback `C:/Users/goode/Clonedivers-QA/rollback-backups/20261129T083025Z`.

Offline dump analysis found a different immediate failure from runs 21/22:
an AI ray-query record has origin `(13.4288, -176.0297, NaN)`, direction
`(-0, -0, -1)`, and **NaN length**. Internal scaled direction/reciprocals become
NaN. Traversal repeatedly enters empty node zero, filling a local pointer stack
and overwriting saved offsets at RBP+0xc10/+0xc18. R14 is 288 entries beyond
the stack start; 280 captured entries repeat the same node address. The fault
adds that node address to itself. The originating entity and producer of the
invalid height/length are NOT identified. Do not blame corpse cleanup, texture
tier, AI chunk scheduling, or the network guard without further evidence.

Saved evidence in `D:/ClaudeWork/qa/v230-holistic`:
- `bounded-city-guard-check.py`, `.json`, `.log`: one-shot runner, criteria, failure.
- `twentyfourth-run-report.json`, `twentyfourth-memory.jsonl`.
- `twentyfourth-crash-captured.json` / `.asm.txt`, `twentyfourth-stack-candidates.json`.
- `twentyfourth-traversal-evidence.json`, `twentyfourth-query-registers.json`,
  `twentyfourth-query-record.json`, `twentyfourth-query-origin-search.json`.
- `twentyfourth-archived-code-match.json`, `twentyfourth-ray-query-region.asm.txt`.
- `twentyfourth-restore-verification.json` (136/136).

The archived code snapshot's 128 bytes at the fault match the dump; further
disassembly is from that saved snapshot, not the packed executable. Raw stack
candidates are not a fully unwound stack. The AI batch-array global itself is
absent from this small dump. Next diagnostic requirement: identify the producer
or owning entity of the invalid ray and verify a narrowly scoped correction.
Do not rerun the unchanged six-minute scenario, or add an arbitrary traversal
skip and call the underlying defect fixed. No new gameplay code was changed
in this continuation. Existing source changes and separate harness remain intact.

Run 23 was also reviewed and summarized in `twentythird-run-report.json`: it
did reach the city, and logged six unavailable network payloads before stop;
it had no completion receipt. Run 24 logged unavailable-payload count 16 while
combat continued, but that does not qualify 0.5.5 overall. Latest tracked GitHub
issue/comment checks found no issue update later than the prior Nov 28 ledger.
Co-op WFP/UAC approval remains unanswered; no peer was launched or prompt reopened.

## User request and constraints

Continue the Clonedivers bugfix project, reconcile every historical note, build,
test through Carbon/Bingus's expanded gameplay harness, perform detailed full QA,
then update and deploy completely. The user authorized autonomous work and days
of testing, but is now concerned about substantial weekly-budget consumption
and two cyber-policy interruptions. Do not burn repeated runs without a concrete
question and acceptance condition. Prefer the existing harness over computer use.
No release has been published from these candidates. Never describe partial
tests, containment, or simulated completion as complete acceptance.

The previous chat was stopped and the original installation was restored and
SHA-verified at 2026-11-29T08:17:44Z. Preserve all changes and evidence. The user's
new-chat request resumes project continuity; it does not authorize bypassing a
policy rejection. Start by reviewing the current files and saved test results.

## Locations

- Work in `D:/ClaudeWork/clonedivers-dev`, branch `dev`, base `19096d1`.
  Many reviewed candidates and tools are uncommitted. Inspect status; do not reset.
- The saved Codex project points to `C:/Users/goode/OneDrive/Desktop/clonedivers`;
  that original checkout is not the development checkout. Leave it untouched.
- Harness: `D:/ClaudeWork/clonedivers-lab/holistic-harness`, branch
  `codex/holistic-qa`, base `7220ad9`, with uncommitted changes.
- Installation: `D:/HellForge`, game build 25480438, HellForge 0.5, SDK 20,
  engine 0.1.58. Exact engine source is a read-only worktree at
  `D:/ClaudeWork/hellforge-engine-0158`, commit 2436b97483f1ff277ad204ee06b6c2ab4e843efc.
  Older `D:/ClaudeWork/hellforge-src` checkout is not the installed engine revision.
- Evidence: `D:/ClaudeWork/qa/v230-holistic`; older evidence in `v230-resume`.
- Primary ledger: `docs/maintenance/2026-11-28-full-qa.md` (44 gameplay, 13 launcher rows).
- Full Clones export: `C:/Users/goode/Clonedivers-QA/exports/clones-full-v7`;
  prepared selection: `D:/ClaudeWork/qa/v230-holistic/prepared-clones-full.json`.
- Lighter Clones and Empire prepared selections: `prepared-attachments.json`
  and `prepared-empire.json` in the same QA directory.
- New rollback backups go to `C:/Users/goode/Clonedivers-QA/rollback-backups`.
  D: had about 10 GB free after cleanup by relocation. Do not generate large new
  exports on D: without checking space. A completed sixteenth-run backup moved
  to `C:/Users/goode/Clonedivers-QA/archived-backups/20261129T062722Z` with receipt
  `backup-relocation-sixteenth.json`. No active backup was moved.

## Confirmed policy interruptions

Previous chat ID: `01a223c8-061d-7891-b5a0-7de9a25807b6`.
Rollout: `C:/Users/goode/.codex/sessions/2026/11/28/rollout-2026-11-28T14-10-41-01a223c8-061d-7891-b5a0-7de9a25807b6.jsonl`.
At line 17347 (07:27:11.418Z) and line 17380 (08:15:35.090Z), task_complete
contains `codex_error_info: cyber_policy` and the generic message
“This content was flagged for possible cybersecurity risk.” No exact trigger or
specific harmful action is supplied. The actual project is authorized local-game
QA. The prior assistant inferred a false positive, but cannot establish the
classifier's reasoning. Do not claim the task was unsafe or invent a reason.
Do not rephrase/conceal activity to evade safeguards. Preserve these entries if
the user wants a support report; do not send an external report without instruction.
Recorded weekly utilization was 53% before the first failure and 54% before the
second; this does not establish dollar charges or refund eligibility.

A separate earlier automatic approval review rejected recursive deletion of
`D:/Clonedivers-HellForge-cache/exports/attachment-fix-dfa83125a9904d13a6f365d4d7d728e7`.
Nothing was deleted. Do not retry an equivalent deletion as a workaround.

## Latest candidates and observations

Chaos 0.5.5 is built but unqualified and unpublished:
`forge-mods/chaos-invasions/dist/chaos-invasions-0.5.5.zip`, 102988 bytes,
SHA256 `a152f4ca813a75b63d081dfc6c213b89d89b2c8120b8913621c9e59832ebcf02`,
content hash `640876de60ed3e63f313cb962e2e2e2b0c3402337f8a937fb1b516c0a7015d8c`.
Strict build, 8600 native checks, 69 menu checks, 21 delivery checks passed.
Build log: `chaos-055-build.log` in QA. Installed/public pins remain older versions.

Changes since 0.5.2 address three observed defects; full regression is outstanding:

1. City loading exhausted the 262144-body physics pool. Read-only telemetry in
   run 19 reached its exact limit. 0.5.3 expands only bodies and static actors to
   524288, retaining bounded combat/ragdoll pools and transactional write checks.
2. Run 20 exceeded the engine's 128 MiB scratch reservation: the next allocation
   ended at 129.6 MiB and the allocator failed. 0.5.4 reserves 512 MiB of address
   space while preserving demand commitment and native failure handling.
   Runs 21 and 22 successfully loaded the same D12 city ICBM mission with this.
3. Runs 21 and 22 then crashed about two minutes into combat in network-state
   application. The reader returned success with a NULL payload; the downstream
   entity/component lookup was absent. Run 22 had accelerated corpse cleanup
   disabled and reproduced the same failure, so cleanup is not required for it.
   0.5.5 adds a build-pinned full-state-reader guard: null payload means unavailable;
   valid state is forwarded unchanged through the normal SDK hook chain. This
   guard has only build/unit acceptance so far; do not call it a live fix yet.

Run 23 was interrupted by the policy failures and then deliberately stopped.
HF session `99d7b3a021a74d74ab51eb0987b35e91`, harness session `1d9d6f0b807d`,
run directory `20261129-012639-mods-hellforge`. The guard installed successfully.
Mission setup resumed around 08:14Z; do not assume the eventual mission outcome.
Inspect existing session log, backend receipts and observations before any rerun.
Memory files: `twentythird-memory.jsonl`, `twentythird-pools.jsonl`.
No candidate remains intentionally staged after the verified restore.

Run 21: HF `fec2c9691d3d4fc7bec12077b936adfe`, full Clones/all companions.
Run 22: HF `ebdc20e24a6b4f4bbd2dc7d237136016`, only faster corpse cleanup excluded.
Both have run-report JSON, dumps and memory/pool recordings in QA.
The city ICBM mission is planet 100, native mission 435/type 61/region tag 3.
Board index 9 matched recent runs but must be observed again, not assumed.
Each selection generates a different seed; these are the same mission family,
not identical maps. The three Launch ICBM HUD headings are intentional: the
SDK's city mission has three silos plus launch codes, power and fuel.

Other unpublished candidates:
- VPM compatibility `forge-mods/vpm-compat/dist/vpm-compat-0.2.1-clonedivers.1.zip`,
  SHA256 `df3d643b9c4b97b3edeee6b349333405948163ac0eebb820b060a23100a299d9`.
  Preserves the shipped 25 components; fixes relocated layout witnesses. A full
  ordinary mission and powered-hover early cancel passed. All 25 features and
  Linux are not independently qualified.
- CIS fleet v7, evidence `cis-fleet-v7-complete`: 3 Providence / 6 Vulture,
  root node 1, per-frame IdStrings and guarded world lifecycle. Bridge and surface
  Providence visible; fighter visual identity and composition still need review.
- FRV `frv-hover-v1`: 12 synthesized hover propulsion loops with verified bank
  structure and decoding. Actual drive audio recorded. Start/stop/transition
  one-shots still need classification; no claim that audio was heard by the model.
- Localization 0.2.1: suppresses vanilla timed recruitment captions for the
  Venator intro in Star Wars modes, preserving other subtitles/Regular.
- Weapon v6 selector-size repair passed Clones selector checks; detail/equipped
  variants and Empire tiers still have pending visual acceptance.

## Gameplay and harness qualification

Four successful missions have real backend completion/extraction receipts:
Clones Brood Commander, Clones Upload Data, Empire Raise Flag, Clones Raise Flag.
No D11/D12 completion accepted. The fifteenth run's Clones Raise Flag included
28:26 gameplay, 6 kills, 162 shots, 5 deaths, 3 stims, 7 stratagems and actual
debrief rewards. D11/D12 starts are accepted; completion and long soaks remain.

Use `tools/forge-lab/holistic_qa.py` and the existing harness. Staging/restoration
must be idle and reversible. `current-run.json` keys are `run`, `pid`,
`hellforge_run`. Before any new start, verify state and active-candidate journals.
The optional native observer is included only if `HD2H_CONTROLS_DLL` is set to
the harness's `native/lab-controls/harness_controls.dll` before start.

`combat_soak.select_combat_loadout` now uses visually verified keyboard navigation
and checks [118,92,115,27] (OPS, MG, Rover, Patriot) before pressing ordinary Ready.
Old coordinate-click assumptions are removed. Real Ready must be backend-accepted;
native ready-bit bypass is not an acceptance test. Movement driver uses physical
inputs and read-only telemetry, never objective/health/ammo/reward edits.
Controls and mission transitions now detect process exit; 9 controls tests and
98 forge-lab tests passed. Native helper root node 0 previously crashed: retain 1.

Normal movement/terminal inputs are qualified; ordinary Quit confirmation by mouse
is not. `Application.quit` succeeding does not count as the ordinary Quit UI pass.
Support thrown near tall buildings can land on roofs. Move away from drop points;
do not attribute all player deaths to support collision without the damage log.
Actual gear state must be observed after pickup. A requested delivery is not proof
of equipment behavior. Read the ledger for recorded input codes and mission evidence.

## Remaining scope and cautions

The full ledger is authoritative; do not mark all 57 rows complete based on this
handoff. Especially outstanding: dense D11/D12 stability and mission completion,
FRV transition audio, reciprocal real Robot Chicken greeting, remaining armor/
weapon/vehicle visuals, AT-TE and Rover behavior, mode/tier regressions, ordinary
Quit, launcher/update/repair/install regressions, Linux/co-op evidence and release
feeds/docs. Greeting is contained by disabling an unqualified trigger, not complete.
The intended startup movie is the 76-second Venator hyperspace arrival, NOT the
Clone Armory video or the Empire 38-second ChrisMastree cut. Audio reference match
was verified separately. Preserve user-owned Warbonds and save data.

Co-op peer testing has a pending user question about a previously canceled WFP
UAC step. There is no answer/approval for reopening it. Do not launch the peer,
reopen UAC or bypass WFP. Continue independent work. Linux native proof is absent;
do not claim Windows tests establish Linux behavior.

Double stratagem counts for D11/D12 are explicitly a future note, not this release.
Some previously brainstormed ideas were declined; see ledger before expanding scope.
No external messages, issue comments or support submissions are authorized merely
by the deployment request. Do not deploy until the requested QA is genuinely done.

AGY source chats were inspected using the skill at
`C:/Users/goode/.gemini/config/plugins/jb-handbook/skills/agy-session-inspector/SKILL.md`:
c76ace00, 4ab7e383, 68d1bae4. Prefer ledger and targeted historical lookups over
reloading the entire very large old Codex rollout into the new context.

0.5.15 offline checks PASS: 30144 native / 69 Lua menu / 28 package; ZIP SHA
b60cdda10460421aff7deca918af77ed63e4a2faf2bf6ac81d7e95442bc78d99.
README diagnostic paragraph was added after packaging; binary/source match.
Run 35 bounded-internal-query-diagnostic.py/.json/.log now active; Forge
9dcd2a9b77b34048b6b2b708db664f88, PID 249776. Internal guard installed successfully
11:04:22Z. First observed rejection plus 30 seconds responsiveness ends traversal;
six-minute maximum otherwise inconclusive. Requires ship return/restoration.
This diagnostic does not require mission completion or count as full QA.
Do not stage/restore concurrently; review the saved result before further runs.

### Run 35: bounded diagnostic inconclusive; ship return succeeded

Forge 9dcd2a9b77b34048b6b2b708db664f88, candidate 0.5.15. Six minutes responsive,
no internal-query rejection, therefore no producer captured and guard behavior
not live-exercised. Runner intentionally records failed diagnostic/inconclusive;
do not relabel it accepted. Returned to ship, native quit; restored 11:12:25Z,
independent 136/136 SHA pass. Evidence bounded-internal-query-diagnostic.*,
thirtyfifth-acceptance-review.json and thirtyfifth-restore-verification.json.

The diagnostic used 20-second legs while run34 used 40 seconds, changing the
route; this is not exact reproduction. Guard installation is proven but its
normal execution was not separately logged. Next candidate will log its first
actual entry/caller once and the next check will restore the original 40-second
route with the original eight-minute stability/ship-return criteria. It must
not depend on an invalid query occurring to measure that stability, nor claim
the invalid-query guard exercised unless a rejection is recorded. No deployment.

0.5.16: first native tree-query entry now logs once (observed=1), with a normal
caller trace marked rejected=0; this is explicitly not a rejection. Valid calls
forward all six arguments without a redundant second predicate. 30144 native /
69 menu / 28 package checks PASS, diff whitespace check clean. ZIP SHA
68c48446250ff2f5316fd0d78d72462c80c16121fa5e57323fdca5085008fc58.
Run36 bounded-internal-query-stability.py/.json/.log is staging, exec84267.
Same original 40-second waypoint legs, eight-minute bound, active-function proof,
consistent list above2048, no unavailable payload, ship return. Evidence prefix
thirtysixth; separately report whether invalid-query rejection actually occurs.
No deployment. Do not stage/restore while this runner owns the installation.
