# Chaos 0.5.19 acceptance and release blockers — 2026-11-30

**19:43 UTC update:** run56 non-LEGO B-22/body0 comparison records visible v2 weapon,
gross hand association, front firing effect, partial/empty reload and swap redraw.
Fine contact/allLOD/culling, LEGO fit and death/breakup remain unqualified; no mission
completion/fullG36 acceptance. Run55 LEGO grip failure is not superseded. Root normal
return/quit restored10/10 at19:40:48.926963Z; independent originals/absence10/10 and no
game process at19:42:00.2265523Z, Q/gate-audit-run56-cleanup.json. Run57 is FRV audio
plan only with intentional Chaos exclusion, no G36 overlay and900s budget; no stage
or sound pass. No deployment/pin changes.

**19:23 UTC update:** run55 v2 armory preview passed, but world grip qualification
failed: empty forward hand while aiming; black weapon/red stud visible beside helmet
during reload. Partial world visibility does not accept grip/muzzle/reload/culling.
No mission-completion claim. The first Ready failed; explicit second Ready accepted
Start19:17:52.3303264Z, UUIDb98bec6d-7003-45cb-a36b-c684c1ca6200, landing19:18:24.361065Z.
Normal return/quit and root10/10 restoration19:22:34.575506Z; independent fresh10/10
hash/absence checks19:23:15Z and no game process. Q/gate-audit-run55-start.json and
Q/gate-audit-run55-cleanup.json preserve precise scope. No active game/staging,
deployment or pin changes. Production builder exact reproduction is source evidence,
not release qualification of the world-failing asset.

**18:48 UTC update:** run 54's native-material diagnostic renders recognizable authored
geometry in the armory tile and large preview, independently visually reviewed.
Final color and all in-world weapon behavior remain unaccepted; no mission launched.
Normal quit and independent 10/10 restoration completed at 18:48:24.371362Z.
Run 55 is color-fix preparation only. Q/gate-audit-run54-preview-review.json preserves
the narrow acceptance and screenshot hash. This supersedes the preparation-only
status for run 54 below; run 53's original visual failure remains valid history.

**18:41 UTC checkpoint:** run 53 FAILED G36 rendering; normal return/quit and
independent 10/10 restoration completed at 18:41:06.448273Z. No active game/staging.
Run 54 is plan/preparation only for the source-reviewed native-material diagnostic.
There is no diagnostic runtime acceptance, deployment or release-pin update.

This reconciles saved evidence without rerunning tests or controlling the game.
It is not release approval. Canonical evidence root **Q** is
C:/Users/goode/Clonedivers-QA/qa/v230-holistic; historical D:/ClaudeWork/qa paths
resolve there through the independently verified junction.

## Candidate identity and accepted scope

The reviewed Chaos package is 0.5.19, ZIP SHA256
14911a27a76acb448c1749bc97c9de4f78a3098906f26a7cabd86bea540895f0.
Runs 42 and 44 explicitly pin that package, and run 52/53 staging and loader evidence
agree. The observed loaded DLL SHA256 is
e8de974d420be66eb9219c33993bf360310e206b4e7c2c49b2e7631f58a5cd45.
Saved 30,179 native, 69 menu and 28 delivery checks are source regression evidence;
they are not gameplay or release qualification and were not rerun for this note.

| Evidence | Accepted narrow result | What it does not establish |
| --- | --- | --- |
| Run 42, Q/fortysecond-acceptance-review.json | 482.252 seconds of full-feature D12 combat; 99 SDK-confirmed AT-TE salvos; sampled 11 friendly/10 enemy air counters; return/quit; 136/136 restored | All 13 navigation legs timed out. No objectives, extraction, accepted city route, long soak, visual payload/damage or release pass. |
| Run 44, Q/fortyfourth-acceptance-review.json | Two short same-process deployments; 16 then 10 new confirmed salvos; both air sides; 21/21 then 20/20 package releases; 136/136 restored | This is rearm evidence, not two completed missions. No accepted city route or long soak. Run 43 remains rejected. |
| Run 52 D1, Q/gate-audit-run52-mission-result.json | Accepted mission end, objective success and one extracted player; root-reviewed extraction/debrief statistics | D1 default clone-wars uses standard intensity, not the D12 theater load. Rover beam/damage attribution and reward delta remain unknown. |
| Run 52 D12, Q/gate-audit-run52-d12-result.json | Actual D12 start and combat; one of three flags completed; terminal failure reported coherently; package cleanup observed | Mission success is explicitly false and no player extracted. This does not satisfy D12 completion or prove all historical native failures fixed. |
| Run 53, Q/gate-audit-run53-start.json and reviewed-empire53-trial.json | Accepted D1 start for the amended G36 observation fixture; normal return/quit and 10/10 restoration | G36 FAILED: blank armory preview and empty hands after aiming/firing and reload. Type-86 amendment excludes mission-family/completion acceptance. No new completed-mission claim. |
| Run 54, Q/gate-audit-run54-preview-review.json | Native-material diagnostic authored geometry visible in selected tile and large preview; normal quit and 10/10 restored | No final color or in-world grip/muzzle/firing/reload/culling acceptance. No mission launched. Material/provider branch implicated, individual mechanism unresolved. |

## Exact D1/D12 lifecycle distinction

Run 52 D1 UUID: 0c5f5b06-3bfa-4ff9-a6f8-05bcfc9f6ea5. Start HTTP 200 at
16:55:01.2860878Z; end HTTP 200 at 17:21:55.3711915Z. Planet 100, territory 71,
operation 2, difficulty 1. Backend missionSuccess=true, objective 199153955=true,
one participant extracted. The later Operation/Abandon does not overwrite that
already accepted successful result. UI shows 12 kills, 0 shots/hits, 2 deaths,
1 stim and 3 stratagems. Kills cannot be attributed specifically to Rover or player
weapon fire. maxRewards=12 is a cap, not an awarded amount. No reviewed before/after
currency baseline exists; the queried profile-stat routes returned 501.

The later same-session D12 has a distinct UUID:
4cab77df-4ca5-4d80-976d-c74dcfbc0b87. Start HTTP 200 at 17:34:30.9377845Z;
end HTTP 200 at 17:45:05.1157006Z. Planet 100, territory 65, operation 3,
difficulty 12, mission type 85, seed 3468407709, region tags [1,4]. Its result is
missionSuccess=false, zero extracted players. Of the three flag entries sharing
objective ID 1204907413, one succeeded; all nine backend objective entries total
one success. The UI records six deaths, 43 kills, 2,791 shots and 342 hits. Root
reported no manual weapon firing, so autonomous/stat attribution remains unresolved.

The D12 record includes 116 sampled theater telemetry rows, sampled maxima of
1,500 real entities, 498 walking AI and 2,649 total theater units. The last pre-end
sample reports 124 AT-TE salvos. Air event rows reach friendly 14/enemy 13 before
the mission-end timestamp, while the last earlier telemetry sample contains 13/12;
these are different observation times, not interchangeable exact peaks. No captured
native-fault text was found in the reviewed record. The failed mission is not being
misclassified as a native crash or proof of a particular balance defect.

At 17:45:35.270Z all 21 owned theater packages were released and standard mission
state reset. At 17:54:30.896362Z independent restoration verified 136/136 paths
(Q/fiftysecond-restore-verification.json). That closes run 52 cleanup; the earlier
D1 result's historical "final shutdown/restore unqualified" list is superseded by
this later receipt. It does not close the other unqualified items in that old list.

## Concrete blockers and acceptance still required

| Gate | Remaining condition |
| --- | --- |
| G06/G10/G41: D11/D12 lifecycle | Final-candidate ordinary mission selection, correct intended objective layout, successful real objectives, extraction and debrief on both D11 and D12. The failed D12 run stays failed; no successful D11 completion receipt is established here. |
| G07–G11: sustained combat and performance | An agreed bounded longer run and repeated mission cycle with required features retained; reviewed route/terrain arrival, visible recurrence, stable director/AI occupancy, phase-aligned memory/frame-time evidence, ordinary return/quit. Short tests and lack of fault text do not establish a universal crash fix. |
| G08/G13–G18 and related visual gates | Actual asset/aircraft/payload identity, AT-TE grounding and muzzle/impact behavior, full intended rotation, Rover beam and isolated damage where requested. Logged dispatches/salvos and correct hashes do not prove these visuals. |
| G32/G36 asset work | Run53 v1 failed preview/world rendering. Run54 diagnostic passed armory geometry preview. Run55 v2 passed black/red armory preview but failed world grip, with partial visibility beside the helmet during reload. Muzzle/reload/culling remain unaccepted; runs53–55 restored. Run56 comparison is preparation only. DP-11 IDs/LEGO ship appearance are separate from weapon acceptance. |
| G12/L05/L07: platform/co-op | Actual supported Linux runtime and authorized peer mismatch/host migration/late-join behavior. Windows-hosted source tests and a Linux binary build do not qualify Linux. Canceled WFP/UAC setup remains canceled. |
| L01/L03/L06/L11: final launcher composition | Review-build UI and representative real install/update/repair/rollback after the canonical cache move, using the new explicit cache mapping. Older installed launchers cannot interpret it. Preserve account, mode and optional-package choices. |
| L12/L13: final release | Resolve remaining asset/audio/localization and release regression gates in the full audit, assemble exact qualified artifacts, update pins/manifests/docs only after qualification, verify packaging/feed/install behavior and applicable scheduled/signing infrastructure. Nothing has been deployed. |

The final launcher source regression was 2,911 Windows passes plus three intentional
unreleased-version pin mismatches, 257 Windows-hosted Linux checks and 331 bridge
checks. The later cache change has separate focused cache/mode/account/disk checks
and fresh review builds; do not relabel the old broad run as exercising that new code.
See 2026-11-30-canonical-cache-peer-review.md and its hashed build/test receipt.
These expected pin mismatches must not be hidden by promoting an unqualified package.

Other historical gates remain governed by 2026-11-30-gate-audit.md and the full QA
ledger. This focused note does not silently close them. Doubled D11/D12 stratagem
counts remain explicitly deferred. Preserve original failed/interrupted receipts;
reuse accepted evidence rather than repeating unchanged unsuccessful loops.

## Run 53 bounded start snapshot

Forge session ea4e6ac7dec04c23aea71271a52af947, PID 272644, harness
20261130-121815-mods-hellforge. First and only bounded request-log check found
/Operation/Mission/Start HTTP 200, mission_started, at 18:38:08.1210793Z.
The accepted SetMaxRewards request at 18:38:20.0066305Z supplies UUID
e4876c92-eeb3-495a-b425-151f3811c54a; a Start response UUID was not invented.
Start planet 100/territory 428/operation 3 matches the saved D1 fixture, type 86,
operation index 0, record 0, seed 1788487349, region tags [1], race 2.
Root trial records landedUtc 18:38:40.441288Z. Raw bodies, trial and amendment were
snapshotted under Q/gate-audit-run53-start; the mutable trial was not edited.

The later root trial records visualOutcome at 18:40:44.678538Z: failed-render,
blank P-19 tile/large preview with a thin detached artifact, then empty hands after
ordinary secondary selection and 0.5 seconds of manual fire and reload. Evidence is
the run's observations/weapon53-175e4ae6ce/receipt.json. Grip/muzzle/culling and
mission-completion acceptance are explicitly false. Q/fiftythird-restore-verification.json
records all 10 rows restored at 18:41:06.448273Z. These later outcomes supersede any
earlier "active" or "in-world pending" wording; they do not erase accepted start identity.
