# November 30 full QA gate audit

This is an independent evidence reconciliation, not release approval. It supplements
`2026-11-28-full-qa.md` without rewriting that ledger. Worktree: `D:/ClaudeWork/clonedivers-dev`;
the OneDrive checkout, original install, separate harness and prior dirty changes are preserved.
No game launch, staging, input, deployment, publication, binary analysis or new native hook
was performed by this audit. Canceled co-op WFP/UAC approval remains canceled.

## Evidence reviewed and acceptance boundaries

Reviewed the continuation handoff first, the full QA ledger, November 28 account-sync,
spawn-pressure and live-feedback notes, and source/tests described below. Directly reviewed
`fortysecond-acceptance-review.json`, `fortyfourth-acceptance-review.json` and
`fortyeighth-acceptance-review.json` in `D:/ClaudeWork/qa/v230-holistic` (called **Q** below).
Earlier screenshots/audio/backend records referenced below are ledger evidence, not newly
replayed or newly listened-to evidence. Historical AGY decisions are reconciled from the
ledger's previously inspected `c76ace00`, `4ab7e383`, `68d1bae4` source mapping; this audit
did not reload those huge chats or independently fetch current remote issue comments.

Latest reviewed candidate is Chaos 0.5.19, ZIP SHA256
`14911a27a76acb448c1749bc97c9de4f78a3098906f26a7cabd86bea540895f0`.
Saved source checks: 30179 native, 69 menu, 28 delivery. Run42 accepts 482.252 seconds of
full-feature D12 city combat, return/quit, and 136/136 restored files. It has 99 SDK-confirmed
AT-TE salvos, 11 friendly/10 enemy scheduled air runs and 518 walking AI/2500 entities peak.
All 13 route legs lacked arrival; there is no objective/extraction acceptance. Run44 accepts
two short same-process deployments, 16 then 10 **new** confirmed salvos, both air sides,
21/21 then 20/20 package releases and 136/136 restoration. Those are bounded successes,
not long-soak, visual identity, native root-cause, Linux/co-op or release acceptance.

Run48 is a correct preflight refusal: catalogue types83/86/83/city105 did not contain the
required D1/type89 fixture. No Mission/Start; quit0; 136/136 restore. Run46 accepts only
current-map approach/pickup; run47 died before pickup on a different mission type. The
saved failures remain failures. A later runtime owner may append newer evidence separately.

Status vocabulary: **Accepted** means the stated narrower behavior has evidence; **Partial**
means some requested behavior has evidence but the row remains open; **Pending** means no
sufficient acceptance in the reviewed record; **Failed/open** retains a reproduced failure;
**Closed** and **Deferred** are explicit disposition decisions. All historical acceptance
still needs final-candidate regression where later changes can affect it.

## Every gameplay and asset gate

| Gate | Disposition and concrete evidence | Remaining acceptance |
| --- | --- | --- |
| G01 Owned Warbonds | Partial: official fresh sealed capture/import preserves 16 premium tokens (17 total); run4 opens all owned and keeps unowned locked; run10 Ironclad restart opens. Account-sync note and Q account-fixture-preview/import, warbond-owned-page captures. | Verify all ownership across restart and Clones/Empire/Regular mode changes on final candidate, retaining user data. |
| G02 Venator intro | Partial: correct 76s/1824-frame asset restored; runs1/13 untouched playback; Q venator-audio-verified.json correlation0.96871118. Earlier opening-crawl acceptance was the wrong film and is superseded. | Final clone/commando selection persistence, full playback/audio synchronization and skip behavior. |
| G03 Weapon scale | Partial: v3 rejected, v5 incomplete, v6 run8 accepts Counter Sniper/Punisher/Slugger selector scale; earlier primary/secondary/throwable sweep. | Detached Punisher/Slugger/P-35 details, equipped scale/culling and Empire/all-tier variants. |
| G04 D11/D12 unlock | Accepted narrow behavior: ordinary galaxy keys select D12 in run10 and D11 in run15, with accepted backend starts. Raw harness selection alone was insufficient. | Final-candidate regression in both Star Wars modes; completion belongs to G06/G10/G41. |
| G05 Difficulty names | Partial: run10 galaxy displays exactly `12 - CLONE WARS`; stale briefing after native selection did not recur with normal selection in run15. | `12 - STORMTROOPER`, Regular behavior and no duplicate prefixes through ordinary UI. |
| G06 Mission layout | Partial: D11 run15 shows two primaries; D11/D12 starts accepted. Special city ICBM intentionally has three silo headings; SDK major_objectives denotes secondary objectives. | Explicit board/briefing/map/HUD mapping of 2-primary/8-optional and 1-primary/5-optional policies, real terminals, successful D11 and D12 extraction/debrief. Do not remove intentional silo steps. |
| G07 Recurring combat | Partial: guarded pre-ledger native-faction holds; run42 dense combat and repeated Bots/Squids arrivals. | Sustained final-candidate native-faction coverage, visible recurrence and no living-unit culling; logs alone do not prove appearance. |
| G08 Spool/rotation/rearm | Partial: run44 same-process rearm accepted with fresh hulls, both air sides and new confirmed shots; package releases exact. | Timed first actual arrivals, full faction/type rotation and visual delivery through longer repeated missions. |
| G09 SEAF/enemy balance | Partial: independent walking-AI census and roster guard source/tests; guarded pre-ledger holds at480/512 roster, run42 peak518 walking AI. | Player-focused and outer battle visual pressure across factions/difficulties, bounded director/AI occupancy over long run. |
| G10 Dense-mission crash | Failed/open overall: historic loading/body/scratch, network and traversal failures remain recorded. Run42 is one bounded pass and run44 rearm pass, not proof all crashes fixed. | Dense D11/D12 long soak, repeated missions and successful objective/extraction with all requested action retained. No resumed binary investigation. |
| G11 Memory/performance | Partial: run10 cycle peaks/return reductions; run14 79 samples; run15 156 samples. Full/lighter city crashes do not prove VRAM exhaustion. | Phase-aligned dedicated/shared/private memory and frame-time trends through long/second mission and exit/relaunch, all tiers, no skinning errors or smear. |
| G12 Linux/host migration | Partial source/Windows evidence only: owned-ref release and migration tests; run44 releases21/21 and20/20. See source audit below. | Native Linux heap/GTT trends, real peer host loss/migration and repeated-session stability. Canceled approval remains a hard boundary for peer setup. |
| G13 CIS skyboxes | Partial: bridge Providence visible and 3/6 spawn lifecycle; v7 closer surface candidate. Prior all-unit transform probe failed; manual Providence placement is not final acceptance. | Clearly visible final Providence/Vulture identities and composition on bridge and surface, both droid choices, transitions. |
| G14 Aircraft/payloads | Partial: repeated scheduled friendly/enemy events in runs42/44; run15 aircraft visible. | ARC-170/Y-Wing/LAAT/i/CIS identity, actual payloads/damage and repeated calls/transitions. Scheduled events alone are insufficient. |
| G15 Autonomous AT-TE | Partial:0.5.19 placement and SDK-confirmed salvos runs41/42/44. Run40 rejected Z1500.2 placement; run42 Z48/47 terrain contact remains unverified. | Visible friendly support, terrain contact/placement and bounded movement; never claim actual SEAF pilots from prototype behavior. |
| G16 Walker HUD | Partial: run11 mounted AT-TE HUD1755/1800, two100/100 mounts; closes on death, no FRV activation. | Mounted readouts during movement/fire, normal exit, F7 behavior and Pelican-negative check. Inputs after death did not qualify controls. |
| G17 Turret firing | Partial: SDK DONE/REQUESTED shot accounting fixed0.5.17; run42/44 confirmed AT-TE results. Earlier salvo numbers were attempts. | Visible rounds and target damage for walker, HMG, sentries, nearby SEAF with safe interactions. |
| G18 Rover | Partial/failed capture: pickups in runs7/11/46, run46 approach0.657m. Runs45/47 failed observation; no beam/damage acceptance. | Reproducible reviewed landing and physical pickup, live target, muzzle-to-target beam and signed health evidence without player-fire confounding. |
| G19 Clone armor | Partial: run16 full-tier Scorch/CE-35, Fixer/CM-10, Sev/SC-30 front/side/back; Sev movement. Dark lighting limits materials; DP-11 attribution unresolved. | Full representative catalogue/parade helmet, motion/reload/death/LOD and all five tiers. |
| G20 K-2SO/body integrity | Pending final visual evidence; prior repair claims are leads. | Eyes/arms/helmets/capes/seams and animation across requested variants without absent/elongated parts. |
| G21 Enemy death transitions | Pending live identity/death evidence; existing corpse/wreck overlays do not qualify behavior. | MagnaGuard/Cyborg deaths, severed parts/collisions and no disappearing living units. |
| G22 Outdoor/city melee | Partial: run62 .6 Machete outdoors drawn/short movement/sampled swing; run63 .7 Machete actual city drawn/model present only. City move refused before input after avatar loss; attack unattempted. Run64 .7 Stun Lance outdoors draw/move/sampled thrust/swap-back; run65 city draw/glow/move, attack interrupted by enemy/injury; runs66–67 .7 Saber outdoor/city draw/move/sampled swing/ready/P19 swap-back. Run68 Baton stopped unlaunched on catalogue/board mismatch; run69 unexpected exit before Baton choice/Ready; run70 Steam-absent launch refused. No observation. | Machete city movement/use; Lance city clean attack/swap-back; Stun Baton, Hatchet and Shovel outdoors and city. No damage/audio/all-LOD/class/tier transfer. |
| G23 Descriptions | Partial: localization source/audits; run13 bridge loads1201 overrides/25 curated Clones entries. | Catalogue-wide naming audit plus representative actual UI; include original HD2 item name in descriptions. |
| G24 Gonk | Pending text/model/explosion agreement. | Actual Overloaded Gonk Droid name, model and explosion together. |
| G25 Greeting | Contained, unfinished: unqualified pose trigger disabled, real Robot Chicken excerpt staged;221 native checks in prior note. | Verified Empire reciprocal greeting between two confirmed Stormtroopers, proximity/facing/cooldown and stim/reload/death/Clones negatives; clip listening. Disabling playback is not completion. |
| G26 Empire defaults | Partial source/launcher fixture evidence. | Fresh/upgrade80:20 droid/bot and Covenant/Illuminate defaults, both families actually present, explicit user overrides preserved. |
| G27 Turbolaser cloud color | Pending visual evidence. | Green before/inside/after bug clouds under varied lighting; no invisible effects. |
| G28 AT-ST geometry | Pending final live evidence; old runtime/mesh repairs remain unqualified. | Both exosuits, correct limbs, held/mounted/unmounted/death and every tier. |
| G29 AT-ST seat | User-accepted prior fix to preserve. | Final interior/exterior raised-seat and camera regression. |
| G30 AT-ST muzzle/debris | Open request from AGY/live-feedback note; not fixed by selector changes. | Aim/fire muzzle alignment and coherent destruction parts; protect pinned assets. |
| G31 Lambda | Partial: Empire run14 actual boarding/extraction succeeds, but visible Lambda identity remains unqualified. | Geometry middle, landing center, approach/wing/ramp motion and final visual identity. |
| G32 Death Star naming/VO | Pending final bridge/map/status and spoken-line checks. | Correct Empire Death Star and Clones-specific text/voice. |
| G33 Voice rebuild | Pending representative audio/UI acceptance. | Removed Death Trooper picker, Imperial British/Stormtrooper radio/proper names, RC level/silent lines and previews. |
| G34 Weapon/orbital audio | Pending playback acceptance across requested classes. | SEAF MGs/other weapons/turrets/all orbitals tied to firing and correct stops. |
| G35 FRV propulsion | Partial:12 loops replaced,1254 other samples retained; decoded PCM matches; run7/11 actual drive captures and reverse41km/h/5000RPM. Saved whole-source correlation max0.123 is inconclusive. | Auditory start/idle/throttle/coast/reverse/stop, boarding/destruction and two driven vehicles; gun/horn/impact preserved. |
| G36 LEGO stud blaster | Open recovered request. | Appropriate mid-tier megaphone/gem-stud replacement, recognizable selector/equipped silhouette and firing/muzzle. |
| G37 LEGO proportions/Yoda | User-accepted proportions to preserve, prior source fixes. | Movement/death/dismemberment and Yoda-only death cue final regression. |
| G38 Ordinary quit/relaunch | Partial: some early normal exits; later actual confirmation unqualified because raw mouse never reached game. Native harness shutdown is not menu acceptance. | Actual ship and mission menu Quit confirmation, no hidden fault/stale runner, then ordinary relaunch. |
| G39 Doubled stratagems | Deferred explicitly. | Future clarification of slots versus uses; do not implement for this release. |
| G40 Withdrawal banner | Failed/open: run1 commando abandon then standard mission retained frozen00:27. | Fix and repeat that transition; normal withdrawal remains functional. |
| G41 Stats/extraction | Accepted narrower D1 lifecycle: runs4/7/14/15 plus run52 candidate0.5.19/localization0.2.3 have ordinary Start/end, objective success and extraction. Run52 has root-reviewed visible stats; award delta remains unknown. Run3 ready-bit bypass invalid for backend stats. | D11/D12 successful lifecycle and release regression; reconcile any retained display/backend reward discrepancy. |
| G42 VPM self-disable | Partial:0.2.1-clonedivers.1 exact original DLL/25 components preserved; run15 three starts without unsupported-avatar disable and powered hover early cancellation. | All25 features and Linux/Wine behavior; do not substitute older public0.1.0. |
| G43 PAGE_2/PAGE_3 | Closed as native styling: Q native-page-label-proof.json covers18 US banks and native PAGE<c=#COLOR>_</c>#PAGE_NUMBER template. | Preserve template; no cosmetic repair. Ownership remains G01. |
| G44 Intro captions | Partial accepted Clones playback: localization0.2.1 run13 removes Prosperity; run12 duplicate-ID staging invalid and fixed separately. | Final Star Wars mode variants, other subtitles and untouched Regular intro. |

## Every launcher/platform/release gate

| Gate | Disposition and evidence | Remaining acceptance |
| --- | --- | --- |
| L01 Mode/apply/launch flow | Partial: Windows source/UI fixtures include queued-operation/double-click/lifecycle protection; full suite below. | Actual final UI Apply/Update & Launch/cancel, launch feedback and no Clones-to-Empire accidental launch. |
| L02 Performance ladder | Partial: hardware/tier/step-down fixtures and current lower-tier recommendation tests pass. | Five real tiers, actual memory/frame-time suitability, upgrade choice preservation and overrides. |
| L03 Disk/download/cleanup | Accepted specific cached-source deletion fix: live-feedback offline144-file exporter and fixture regression; rollback and source-preservation tests present. | Final interrupted download/resume/low-space/copy-backup recovery and safe cleanup in representative real installs. |
| L04 Account sync | Partial: real signed capture/backend verification/promotion; source coordinator readiness/elevation fixtures; prior2785 Windows/245 cross-platform checks. | Final full launcher UI Windows sync, Linux-specific flow, stale seals/no loops/one capture window and profile preservation. Do not repeat canceled unrelated peer setup. |
| L05 Linux stale chain | Source/fixture acceptance only;245 cross-platform checks pass after the stale appearance-size expectation is corrected below. | Linux process-chain cleanup and ordinary next launch on actual supported runtime; Windows execution is not Linux proof. |
| L06 Verify/repair/upgrades | Partial: enabled same-version optional package hash drift repaired and disabled/alternate choices respected (windows-tests-optional-repair.log). | Final catalogue pins after qualification, full verify after actual repair/upgrade and disabled choice preservation. |
| L07 Match/host settings | Source/fixture acceptance only; exact gameplay hash matching and host-only paths. | Real mismatch rejection, permitted skin/tier differences, host-only controls and migration/late join across peers. |
| L08 Diagnostics | Reproduced code0/root-dump/uint32/build-scoped quit defects fixed earlier; long-line evidence loss, allocation/tool false positives and crash-priority defects fixed here.70 focused checks pass. | Final UI/report behavior and privacy, real session reports including failures; no external upload was performed here. |
| L09 Theme/accessibility | Partial source/layout fixtures. | Actual high-DPI/key navigation/readability/clipping, mute persistence, changelog and tactical line. |
| L10 Tray/presence/dashboard | Source implements tray, Discord IPC and telemetry worker client. DiscordRpcClient.DefaultAppId is empty; presence needs explicit ID or CLONEDIVERS_DISCORD_APP_ID. Fixture evidence does not establish external configuration/delivery. | Final desktop tray notices/presence with configured Discord, worker/dashboard endpoint verification; identify unavailable integrations honestly. |
| L11 Self-install/update/rollback | Partial fixture acceptance; new preflight preserves rollback when current/download is missing or empty,4 recovery checks pass; full suite includes migration/setup checks. Review binaries built below. | Real Downloads launch, old-to-new Windows/Linux upgrade, failed-update recovery and current published feed/executable. |
| L12 Release feeds/docs/assets | OPEN: source0.5.19 intentionally differs from pinned0.5.2; latest broad run has three expected mismatches (Chaos staged metadata, Chaos pin, localization pin). Older two-failure runs and release dry-run284 assets are historical. | Complete gameplay/platform/asset gates, then exact final manifests/docs/credits/builds, upload/hash verification before feeds flip, ordinary published install/launch. |
| L13 Optional infrastructure | Partial: nightly workflow exists daily09:00UTC plus manual; stale r15/r25/r54 inputs repaired to derive actual embedded resources,5 offline checks pass. Conditional Azure signing needs six secrets and verifies signature before packaging; no enrollment/payment proof. | Actual scheduled job execution/link health and signing service state need confirmation. No purchase or account enrollment authorized by this audit. |

Previously declined ideas remain declined: squad share codes, Steam offline warning,
USB transfer, separate loadout-guide UI, era presets and music replacement. A brainstorm
or configured-in-source integration is not evidence the user approved new scope or that
an external service is operating.

## Source-only Linux/co-op audit

`chaos_invasions.c:HandleHostMigration` releases pending spawn reservations, prunes tracked
entities, resets perception/share state and advances the mission epoch. Promotion republishes
state; demotion resets the spawn queue, virtual battalions and local AT-TE control without
removing a replicated hull. `Tick` preloads resources for all peers, then returns from the
joiner branch before the authoritative spawn path. `TestMidMissionHostMigration` covers
replicated live units, death pruning, inherited budget/cooldown, promotion without new landing
grace, and demotion canceling reservations. Separate AT-TE regression checks demotion does
not remove the replicated vehicle. These are meaningful source fixtures, not actual peer proof.

`ReleaseChaosOwnedPackages` reads a bounded valid reference map, decrements only present
positive references, rereads after each release and retains unprocessed ownership when a
read fails. This supports exact owned-reference accounting; it does not establish all native
engine heap/GTT allocations were freed. Windows logs confirming zero retained references
cannot close Linux leak reports or host-loss crashes. No claim is made that the later
build-pinned native changes are Wine-qualified.

Linux issue44 source review confirms `PatchLinuxInnerWrapper` excludes a subshell with
the same command line and is idempotent; a fixture preserves an upstream BASHPID-fixed
script. `LinuxStaleSessionGuard` requires an incomplete session, preserves the persistent
Steam bridge host and launcher bridge, refuses cleanup while a known game/controller is
live, and checks process start time before ending an orphan. Synthetic proc fixtures cover
these cases. No actual process cleanup was triggered by this audit.

## Concrete diagnostic fix and validation from this audit

CrashTriage previously called `SanitizeLogLine` while reading the bounded log tail. That
function truncates to240 characters, so a real crash or DXGI fault after a long log prefix
could disappear **before** classification. A completed wrapper exit0 was then called clean.
New fixtures reproduce four failed assertions: launcher and detailed triage for a long
modloader crash, detailed triage for a long engine fault, and detailed triage for a long GPU
fault. Original failure evidence is Q `gate-audit-long-log-before.log`.

Fixed internal readers/classifiers to keep the original64KiB-bounded evidence. Public
modloader-tail and report output remain sanitized and length-limited; report sanitization
now occurs after selecting relevant lines. HellForgeClient uses the same internal evidence
for crash and documented-quit classification. Existing root-dump, normal job-stop, uint32
exit, malformed JSON signal, build-scoped quit and privacy regressions remain intact.

- Q `gate-audit-long-log-after.log`:48 PASS,0 FAIL.
- Q `gate-audit-launcher-regression.log`:2826 PASS,2 FAIL; exit1. The exact failures are
  `Chaos Invasions source manifest matches staged r8 version...` and
  `r17 artifact 'clonedivers.chaos-invasions' (0.5.2) matches forge-mods hellforge-mod.json...`.
  They are the pre-existing deliberate candidate/release-pin mismatch, not new gameplay
  failures. No test assertion or release pin was weakened to hide them.
- `git diff --check` for the three edited C# files passes. Tests used the existing
  `D:/ClaudeWork/empire-forge/tie-prerequisites-astra/dotnet-10.0.403/dotnet.exe` with
  `DOTNET_ROLL_FORWARD=Major`; no SDK/tool installation.

Follow-up: generic `out of memory` and an unattributed `E_OUTOFMEMORY (0x8007000e)` were
also being described as GPU/VRAM failures, even for a CPU scratch-arena log. Two assertions
reproduced that misclassification in Q `gate-audit-memory-classification-before.log`.
The classifier now requires explicit video/VRAM or D3D12/DXGI context for allocation
errors. Specific GPU fault detection remains. Q `gate-audit-memory-classification-after.log`
passes all56 diagnostic assertions, including both negative cases and explicit GPU
allocation positives. This is a reporting correction, not a claim to repair native memory.
The final Windows full-suite run after both fixes is Q `gate-audit-launcher-final.log`:
2834 PASS, the same2 deliberate source/release-pin FAIL, exit1. No new regression is hidden.

## Nightly manifest discovery and source regression

The old nightly workflow checked gameplay r15 with an exact18-artifact expectation and
appearance r25/r54, while both launcher projects embed gameplay r17 (19 artifacts) and
appearance r26/r55. New `tools/nightly_manifest_inputs.py` derives the three logical resource
roles from both actual csproj files and refuses missing/duplicate/unresolved/outside-root
resources or Windows/Linux disagreement. The workflow checks every selected gameplay
artifact, samples the selected appearance manifests and records actual paths/counts in
its report. No manifest, package pin or feed was changed by this repair.

Q `gate-audit-nightly-before.log` reproduces the actual workflow's r15-vs-r17 mismatch.
`gate-audit-nightly-final.log` passes5 offline tests: future revision selection with stale
files retained, missing resource, duplicate role, platform disagreement and actual workflow
initialization. The entire embedded Python job also compiles. Q `gate-audit-nightly-receipt.json`
records selected resources/19 artifacts/zero HTTP requests. This does not prove remote URLs
are published or that a scheduled GitHub run passed. Local Python work used the Python
engineering skill and existing uv, without installing dependencies.

The first full Linux fixture run failed its exact reduced512 total. Q
`gate-audit-linux-selection-before.log` shows144 files,5354114864 bytes and the unchanged
correct Venator intro SHA. The old expectation5354108448 predates CIS Lua embedding:
historical manifest at5c83b51 has patch35 size67248; current selected patch35 size73664,
exactly6416 more. Updated only the test total and added an exact reduced512 CIS shard SHA
assertion (`a09d72d99af117ede3d3b22188c39705ba09c21508e4deb913d41289cf83f474`).
Q `gate-audit-linux-fixtures-after.log`: all245 cross-platform checks pass on Windows.
This changes no production asset or Chaos release pin and claims no native Linux acceptance.

Q `gate-audit-release-contract.log` passes9 local mocked release-contract checks, including
upload failure preventing feed publication, resumed artifact reverification, idempotence,
changed-input rejection, hosted-digest checking and retaining the same feed commit on
retry. No upload, feed push or external message occurred; callbacks were fixture doubles.

No commits were made. The C# files were already dirty; this audit preserves the earlier
diagnostic changes. Final release is still blocked by the outstanding conditions above.

## Follow-up priority, recovery and local review builds

The root requested continued classification/rollback review and local review artifacts.
Additional confirmed defects and exact evidence:

- Q `gate-audit-priority-before.log`:6 failures. Successful `pasta installed` and
  `passt installation verified` messages falsely matched the missing-tool regex;
  the known quit offset also suppressed a separate or unattributed engine access
  violation in both launcher status and detailed triage. Install-word boundaries
  now exclude success wording. Known-quit classification checks both logs and
  refuses unrelated/unattributed engine faults; identical known-quit evidence in
  both logs remains allowed. `gate-audit-priority-after.log`:66 PASS.
- Q `gate-audit-primary-crash-before-v2.log`:2 failures. An earlier ALAMO041 or
  missing-network-tool message hid a later native crash/dump. Native crash evidence
  now takes precedence over those notices, preserving the specific GPU classifier
  and no-session prerequisite guidance. `gate-audit-primary-crash-after.log`:70 PASS.
  The first `...before.log` was an invalid test invocation: compiling the test host
  overlapped an existing fixture run and hit MSB3027 file locking. It is retained;
  the v2 reproduction ran after that fixture process completed. No game was involved.
- Q `gate-audit-update-before.log`:3 failures. SelfUpdate.Swap deleted an existing
  `.old.exe` before checking current/download existence and accepted an empty download.
  The fix rejects missing/empty inputs before consuming rollback and rejects link
  endpoints. It retains the established second-move rollback.4 isolated filesystem
  assertions pass in `gate-audit-update-final.log`, including a real sharing-lock
  failure during the second move. The intermediate `...after.log` exposed the test
  helper's missing InvalidDataException catch; that test-only error is preserved.

Final follow-up Windows suite, Q `gate-audit-launcher-complete.log`:2852 PASS, the same
2 intentional Chaos0.5.19 source versus0.5.2 release consistency failures, exit1.
Q `gate-audit-linux-complete.log`:245 cross-platform checks PASS on Windows.
Q `gate-audit-bridge-complete.log`:331 bridge/plan/protocol fixture assertions PASS.
No production package pin, feed or runtime setting was changed.

Local self-contained Release builds pass with warnings as errors. Build artifacts are
under Q `launcher-review-20261130`, for review only; no artifact was executed or installed.
The SDK10 initially lacked restored linux-x64 targets; offline caches held8.0.30 but
not a complete matching host set. Ordinary NuGet restore retrieved SDK-selected8.0.33
dependencies, then both Linux builds passed. No runtime version override was retained
in project files. Initial build/restore errors and final logs are all saved as
`gate-audit-build-*` and `gate-audit-restore-*`.

| Artifact | Bytes | SHA256 |
| --- | ---: | --- |
| `launcher-review-20261130/windows/Clonedivers.exe` (file version2.3.0.0) | 76567668 | `6e5f7344130abdc4071561b6f41f6851a41cdd6efdab95d34a5fc648741abf2a` |
| `launcher-review-20261130/linux/clonedivers` (Forge0.12.0) | 44387473 | `47848c0fd16831c9c20f724383fc948c638054622f6bbd4311f49ebc64fd4614` |
| `launcher-review-20261130/linux-bridge/HellForge.Launcher.ClonediversBridge` (0.5.0) | 68294437 | `578b181b717c292702cc69928d7c9c7e764be1637c591928baf3604ead8e611c` |

The existing companion builder also generated local `linux-companion/companion.json`
and a copy of the bridge with its license, retaining its explicit Linux gameplay/co-op
qualification limitation. Q `gate-audit-build-artifacts.json` records exact binaries.
These launchers still embed deliberately unreleased catalogue pins; they are not a
completed release package. Successful cross-compilation is not Linux runtime proof.

## Independent navigation and localization review

Reviewed the separate harness's new exact-fixture discovery, ordinary briefing wait,
capture provenance and reviewed-cursor confirmation paths. No binary qualification,
game read, input or native call was performed. New isolated fake-state tests live in
`D:/ClaudeWork/clonedivers-lab/holistic-harness/tests/test_mission_review.py`.
Q `gate-audit-mission-review-before.log` reproduces 10 failing subcases in 5 tests:

- Exact-fixture verification accepted a conflicting active planet or difficulty
  when the active index and selected fields still matched. Reviewed confirmation
  then reached the mocked drop call.
- Phase-zero briefings flagged `aborted` or `exiting` were accepted by ordinary
  briefing wait, review capture and reviewed confirmation. The latter reached
  the mocked drop call. The existing ready guard already treats both flags as busy.

The fixture/navigation source owner corrected these guards; this reviewer owns
the independent tests and final verification. Q `gate-audit-mission-review-after.log`
passes all 5 new tests/10 subcases. Q `gate-audit-mission-existing-steps.log` passes
all 25 existing simulated deployment-step tests, including positive review/wait paths.
The initial explicit Steps invocation used the repository root instead of `tests/`,
so module import failed; `...existing-steps-import-error.log` preserves this harness
invocation error. The corrected invocation ran only `test_mission.Steps`, excluding
optional binary qualification tests. These are source-contract defects, not claims
that a saved live run encountered either state.

Localization review examined all ten corrected curated rows (six FRV counterparts,
three substitution templates and the screenshot-supported resistance label), their
C-test placement and the distinct 0.2.2 source package. Q
`gate-audit-localization-review.py` / `.log` / `.json` records 22 independent assertions
passing: complete placeholder multisets against saved supported-native text evidence,
exact FRV citations, sorted unique tables/counts, source/package identity and unchanged
hook source. The only package differences from 0.2.1 are README, version manifest and
curated strings. ZIP SHA256 is
`65be5e8da7b21294bb08c423b892d67de426e3d580b43e4bc3ddae4c6d2885a3`.
The initial review parser missed adjacent C literals, then rejected C hex escapes;
both reviewer-only errors are preserved in `...initial-parser-error.log` and
`...hex-parser-error.log`, and the corrected reviewer decodes both forms.

No additional localization defect was found. Existing tests exercise the new Clones
rows through the topmost path and Empire FRV rows through the merged path, with an
existing merge-precedence invariant. The name/citation audit is not UI foreign-key
mapping: 44 SDK labels remain unmapped. Invasion `#LEVEL` and DSS `#AMOUNT` remain
unresolved and unchanged. The author's 775-check build and this independent source
review do not establish live acceptance of the 0.2.2 candidate.

## Mode transition recovery follow-up (L01/L03/L06/L11)

Source review found two additional recovery defects and reproduced both using
temporary filesystem exports plus an injected fake CLI, with no actual installation,
CLI invocation, game process or network change:

1. Appearance configuration saved `--steam-udp yes`, but the snapshot and rollback
   only tracked multiplayer/local backend. All three modes incorrectly reported a
   restored outcome while a previously disabled relay setting stayed enabled.
   Q `gate-audit-mode-rollback-before.log` records three failures. `HellForgeStatus`
   now captures nullable `SteamUdp`, and preflight/rollback/final verification compare
   it. Legacy snapshots without the field do not invent a preference. The contract
   is supported by the local official `hellforge-engine-0158/src/HellForge.Cli/Launch.cs`
   status/settings source and its `docs/external-launchers.md`, not a live CLI probe.
2. Interrupted appearance recovery classified its own companion enablement changes
   as unrelated gameplay edits and refused recovery. Q
   `gate-audit-mode-companions-before.log` records three failures after known completed
   commands followed by an unknown outcome. The unrelated-state comparison now
   normalizes only mode-companion enablement. Identity/version/options and unrelated
   optional choices remain protected; negative controls cover a changed companion
   version and an independently enabled optional mod in all three modes.

`Clonedivers.Tests/ModeRollbackTests.cs` adds 26 checks, all passing in Q
`gate-audit-mode-companions-final.log`. They cover Clones, Empire and Regular rollback,
companion and order restoration, false/true/unknown relay preferences, a false restore
acknowledgement that must leave recovery pending, and a new client restoring from
durable metadata. The full suite calls the fixture on a worker like the neighboring
async suites; its first integration used the UI test synchronization context and
stalled. That run was stopped and preserved in `gate-audit-mode-windows-stopped-test-context.log`.

An additional attempted reproduction hit genuine C: low space (46 MB versus the
exporter's 64 MB reserve) before creating a transaction. The rejection and initial
fixture's missing-intent exception remain saved in `gate-audit-mode-companions-low-space.log`
and `...initial-fixture-error.log`. The source guard was retained. Subsequent tests
used process-local TEMP/TMP under Q `test-temp` on D:, with each fixture cleaning only
its own temporary directory.

Final Q `gate-audit-mode-windows-final.log`: 2877 PASS, 3 deliberate release consistency
failures: Chaos source 0.5.19 versus pinned 0.5.2 (two checks), and localization source
0.2.2 versus pinned 0.2.1 (one check). Pins remain unchanged. Q
`gate-audit-mode-linux-regression.log`:245 Windows-hosted cross-platform checks PASS;
`gate-audit-mode-bridge-final.log`:331 fixture checks PASS. Scoped diff checks pass.
Earlier local launcher review binaries predate these two source fixes and are not
the current final source build. Real Apply/launch, Linux/co-op, upgrade/download
recovery and final qualified release checks remain outstanding.

## Read-only Linux execution capability inventory

At 2026-11-30T16:38Z the Windows `wsl.exe` stub exists, but `wsl --list --verbose`
explicitly reports **Windows Subsystem for Linux is not installed**. No current-user
Lxss distribution entries or WslService/LxssManager services were found. `vmcompute`
is running; that alone is not a Linux target. No wine/wine64, bash, Docker, Podman,
VBoxManage, vmrun, qemu-system-x86_64, multipass or Get-VM command was discoverable.
Evidence: Q `gate-audit-linux-capability-inventory.json`, `gate-audit-wsl-list.txt`
(raw CLI encoding), `gate-audit-wsl-list-readable.txt`, and `gate-audit-linux-vm-tools.json`.

No configured local Linux execution target was discovered. Runtime acceptance needs
an external Linux host or separately authorized environment provisioning. This was
an inventory, not proof that no unregistered/off-PATH VM could exist. No subsystem,
distribution, Wine process or installer was started; no co-op prompt or network
setting was opened or changed. Existing Windows-hosted tests and cross-compilation
still do not satisfy Linux runtime QA.

## Manual-step guard and future staging reuse

Independent fake review of `tools/forge-lab/manual_qa_step.py` reproduced three
failures: writing `stop`, `returnToShip` or `restorationVerified` after the first
capture still allowed the next input because the trial JSON was cached. The source
owner added repeated byte/SHA checks at operation boundaries. The independent
`test_manual_qa_review.py` plus owner tests now pass 17 tests, saved in Q
`gate-audit-manual-step-{before,final}.log`. These are offline adapter fakes; this
review issued no game input.

Root reported run51's staging backup exhausted disk space and separately restored
its verified originals. This audit implemented future reuse in `holistic_qa.py`:
one completed `restoration.json` index per stage, then hash/size/stat verification
of only the selected historical `.bin` before linking a new per-run `.bin` path.
It rejects a backup aliasing either the current installed file or its recorded
historical installed target. No installed file is used as a hardlink source.
Existing restore paths and previous hashes stay unchanged; additive `preservation`
metadata records copy/link provenance. No historical backup is rewritten here.

First unique originals and unsupported-link fallbacks use exclusive independent
copies, a size-plus-64-MiB free-space preflight, flush/fsync and SHA verification.
Atomic state writes now flush/fsync before replacement; the backup and state receipt
precede installed-file mutation. Copy errors remove only the newly created partial
backup. Corrupt claimed history fails closed. Source changes detected during hash
or between verification and link refuse the link without touching installed bytes.

Q `gate-audit-staging-reuse-tests-final.log`:12 new backup tests plus5 existing
holistic tests PASS. One isolated fake stage-and-restore checks one index construction,
the verified receipt before installed writes, per-run hardlink identity, and unchanged
original/history content after restoration. Additional controls cover low space,
copy interruption, unsupported links, existing evidence, escaping metadata, installed
aliases and both source-change windows. No real staging/restoration was invoked by
this agent; root owns any subsequent runtime acceptance. Root's separate historical
deduplication tool is outside this change and was held off during staging preparation.

## Refreshed local launcher review builds

All three current-source builds pass Release with warnings as errors. New artifacts
are under Q `launcher-review-20261130-mode-recovery`; earlier review artifacts remain
preserved. Linux test restores had replaced RID assets, so initial no-restore publishes
reported NETSDK1047. Restoring the already available linux-x64 dependency graph and
publishing again passed; initial and final logs are retained as `gate-audit-mode-build-*`
and `gate-audit-mode-restore-*`. No project pin changed.

| Current review artifact | Bytes | SHA256 |
| --- | ---: | --- |
| `windows/Clonedivers.exe` | 76567668 | `6a6dbe1fbeddceeb76218eb7135ef516e7078e966153cfc670c5cf8ac17dcb75` |
| `linux/clonedivers` | 44387729 | `dc7d475ded10a43594cc4a0b4c61a4847525590afb9ebd8ce8adbbb82dbd792b` |
| `linux-bridge/HellForge.Launcher.ClonediversBridge` | 68295973 | `3dcf732c7aba034e58058bb298996342532f8092e4fad169e98ee8038e5f8e59` |

Q `gate-audit-mode-build-artifacts.json` records the binaries. The existing companion
builder also produced `linux-companion` with its explicit runtime qualification
limitation. These contain the relay/companion recovery fixes but retain the intentionally
old gameplay release pins. No review binary was executed, installed or published.

## L09/L10 focused accessibility and configured-integration review

Reviewed the shipped Avalonia shell rather than relying on legacy WinForms layout
tests. Performance-tier and Advanced action cards exposed automation invocation but
were not focusable and had no keyboard activation. Setup drive cards were plain
pointer-only borders without accessible labels. Hidden-control fixtures reproduced
the focus/activation failures. Cards now support unmodified Enter/Space, skip disabled
controls, provide a keyboard focus adorner, and expose labelled drive choices.
Drive selection uses current busy state. No window was shown or foreground changed.

Discord's client accepted any non-close reply as successful, including explicit
errors, malformed replies, unrelated nonces and a Ping without an acknowledgement.
In-memory fixtures reproduced these false successes. The fix requires DISPATCH/READY
for handshake and the matching SET_ACTIVITY nonce without an error for set/clear;
it answers Ping with Pong and bounds unrelated-frame processing. This follows
[Discord's primary RPC protocol documentation](https://docs.discord.com/developers/topics/rpc).
Existing private-pipe fixtures now echo the actual request nonce. The no-app-ID
fixture explicitly disables real connection attempts even if its environment is configured.

Q `gate-audit-accessibility-integration-before.log` records 11 failures before the
product fixes. `...after.log` passes19 focused checks:6 keyboard/accessibility,
9 in-memory IPC response checks and4 existing private-pipe/concurrency checks. Initial
review fixture errors (ambiguous Panel type, hidden setup not refreshed) and an attempted
override of Avalonia's sealed Border.Render are preserved in the separate compile,
preview and sealed-render error logs. The final focus cue uses Avalonia11.3.22's
documented FocusAdorner template instead. New checks are wired into the relevant
existing suites, but no full mass suite was rerun for this scoped follow-up.

Read-only configuration inspection found no process-level CLONEDIVERS_DISCORD_APP_ID;
the source default remains empty. Q `gate-audit-discord-configuration.json` records
only presence/format booleans, no identifier. The telemetry client still validates
HTTPS endpoints and rejects credentials/query/fragment; no external report or
Discord presence was sent. Actual configured Discord delivery, dashboard service,
tray behaviour, screen-reader output, visible keyboard traversal and high-DPI layout
remain unaccepted.

Fresh warning-as-error Release builds of the changed Windows and Linux launchers
pass in Q `launcher-review-20261130-accessibility`; old review folders are preserved.
Q `gate-audit-accessibility-build-artifacts.json` records:

| Artifact | Bytes | SHA256 |
| --- | ---: | --- |
| `windows/Clonedivers.exe` | 76567668 | `88804e3d120629bc24da156faa3bec89ed01a0a474c4cbe7d68a652624f59309` |
| `linux/clonedivers` | 44388433 | `89d106f6ebbf30b13d7a7286f116e4f14a93e33187cb7d0d9a209d4bfd1e3e6d` |

The bridge has no UI/Discord source dependency and remains the previous mode-recovery
review artifact. No binary was executed or installed and release pins remain unchanged.
Separately, the navigation owner's local-seat update required `world.seated=True`
in this review's aborted/exiting fixture; all5 tests still pass in
`gate-audit-mission-seat-review-final.log`, now isolating the intended busy flags.

## Independent historical backup deduplication review

Q `gate-audit-backup-storage-review.py` performs read-only metadata accounting and
three representative SHA256 checks; its saved JSON receipt passes. All31 baseline
directories retain their exact archive counts and logical sizes. Every4034
manifest archive reference resolves, every path in both dedup receipts still
shares its recorded canonical file identity, and there are no unreferenced archives.
The baseline records counts/bytes rather than an exhaustive historical filename list;
the manifest and dedup receipt paths provide the explicit path-preservation evidence.

| Accounting for historical `.bin` archives | Bytes / count |
| --- | ---: |
| Logical bytes before and after | 294320861674 |
| Distinct file identities after | 133 |
| Unique file data bytes after | 9707431419 |
| Unique allocated bytes after (Windows FileStandardInfo) | 9707712792 |
| Released data bytes, both receipt sums | 284613430255 |

The released sum exactly equals logical bytes minus unique data bytes. Allocation
counts archive data only, not NTFS metadata or unrelated disk activity. Every
historical object's link count is fully explained by current archive aliases,
including new run52 aliases; no unexplained links remain. Run52
`20261130T164600Z` is absent from both dedup mutation receipts and excluded from
historical byte totals. First, largest and latest representative archive hashes
match their manifests with stable stat identities across hashing. The review did
not rehash the entire294GB collection or modify any archive/install/runtime.

## Follow-up launcher compatibility and manual-step review

The changed launcher source was reviewed together: the nullable appended SteamUdp
field preserves older saved records; recovery compares known settings and companion
identity/options; self-update preflight still feeds the existing rollback path;
raw bounded crash evidence remains sanitized at display boundaries; shared Linux
source links and embedded resource paths remain consistent. No additional defect
was found in those paths. Existing targeted recovery/diagnostic results above remain
the evidence; unchanged large suites were not repeated.

One additional L09 defect was reproduced: an automation peer tested only the card's
own IsEnabled and could invoke a card whose parent was disabled. Both immediate
and queued checks now use IsEffectivelyEnabled. Two unshown-control regressions
cover disabled ancestry at request and at dispatch. The corrected focused suite
passes21 checks in Q `gate-audit-accessibility-parent-final.log` (8 UI,9 in-memory
IPC,4 existing pipe/concurrency). The first after-log retained a fixture attachment
issue: setting the parent disabled before adding the unattached child did not
propagate effective state; the final fixture disables after adding the child and
keeps the two invocation baselines independent. No visible accessibility acceptance
is inferred from these source fixtures.

Fresh warning-as-error Windows and self-contained Linux review builds pass in
Q `launcher-review-20261130-accessibility-v2`; hashes are saved in
`gate-audit-accessibility-v2-build-artifacts.json`. The initial Linux command omitted
the required self-contained flag and failed NETSDK1176; the final explicit
self-contained command passes. Earlier artifacts/logs are preserved. No launch,
installation, publication or gameplay release-pin change occurred.

Independent review also found a new manual-step timing gap: saving the pre-send
receipt could consume the remaining deadline or allow a concurrent trial stop
after the previous guard check. The navigation owner reproduced expiry/stop cases
and fixed invoke to recheck after saving and immediately before input, preserving
unconditional key-up release. Independent current tests pass24 in Q
`gate-audit-manual-presend-independent.log`. These are fake adapter checks only.

## Run52 scoped interim text review

Q `gate-audit-run52-interim.json` and its adjacent text snapshot directory record
read-only evidence at17:13:52Z from Forge session
`7069a663de78436a98172651867705a2`, harness `20261130-104636-mods-hellforge`.
The loader records Chaos0.5.19 DLL SHA
`e8de974d420be66eb9219c33993bf360310e206b4e7c2c49b2e7631f58a5cd45`
and localization0.2.3 DLL SHA
`f8edb04e7ee856c6ba36790f82edfd196b4895be6f98c3da160b883b3264c417`.
The saved accepted mission start is16:55:01Z; the reviewed trial records planet100,
D1, mission71/type83, operation1, seed2178253767. Captured complete modloader text
contains no native crash/access-violation/unhandled-exception marker.

AT-TE salvos, air events and pool peaks are unknown. Both Chaos and localization
per-mod log files are empty in this snapshot. Source calls the SDK logging API,
the session plan names this log directory, and run42's report uses the same Chaos
per-mod filename (442704bytes in that earlier run). No alternate run52 counter
source was established. Empty telemetry is not evidence of zero activity. This
interim review makes no visual beam, damage attribution, salvo, extraction,
mission-completion or final cleanup claim; the root owns later evidence.

## Independent G36 asset-overlay staging review

Reviewed `asset_overlay.py` and its narrow `holistic_qa.stage` integration without
real staging. Mode/build/base selection, triplet pins, patch order, filename
collisions, exact resource allowlist, target preimages and staged-target conflicts
are preflighted before backup creation. Existing BackupIndex preservation and
durable receipt-before-write paths remain in use for all overlay rows.

The review reproduced a hash/read race where the manifest could change between
hash verification and JSON parsing. The owner now hashes and parses one byte buffer.
The review also identified the gap between initial per-row verification and copy
after backup/receipt work. The owner now retains pinned source/previous hashes and
rechecks after durable backup/receipt and idle verification immediately before copy;
the installed digest is checked against the pinned expected value.

New `test_asset_overlay_review.py` covers the manifest race and two post-receipt
concurrent-edit cases (source and installed preimage). Both edits are refused before
copy, preserving the original GPU or the independently changed preimage. Q
`gate-audit-asset-overlay-before.log` preserves the failing manifest reproduction;
`gate-audit-asset-overlay-final.log` passes24 unique tests:5 overlay,2 independent
review,12 backup reuse and5 existing harness evidence checks. The initial owner
count28 included5 duplicated imported fixture tests; discovery is corrected.
No game asset compatibility or visual G36 acceptance follows from these tests.

## Keyboard continuity peer-review fixes and run52 mission result

The navigation agent's independent source review identified two remaining L09
issues. Unshown-control fixtures reproduced four failed assertions: Space key
autorepeat caused repeated activation before release, focus loss did not cancel
the held action, and setup refresh detached/recreated the selected drive card.
ActionCardBorder now arms Space on key-down and invokes once on key-up, cancelling
on focus loss or inherited disable. Setup drive controls are retained by root
across selection/telemetry refreshes; removed drives are removed, reordering moves
existing controls, and busy/label/selection state is refreshed. This preserves the
keyboard target instead of replacing it after selection.

Q `gate-audit-keyboard-continuity-before.log` saves the failures;
`gate-audit-keyboard-continuity-final.log` passes27 focused checks, including drive
reorder/removal/busy controls and all existing RPC cases. The peer independently
checked24 additional RPC parser cases without sockets, pipes or network, recorded
in Q `launcher-rpc-peer-review.json` and the separate launcher peer review document.
Both Windows and self-contained Linux warning-as-error review builds pass in
Q `launcher-review-20261130-keyboard`; source and artifact hashes are in
`gate-audit-keyboard-continuity-receipt.json`. No visible focus traversal,
screen-reader or Linux runtime claim is added, and nothing was installed/published.

Q `gate-audit-run52-mission-result.json` independently preserves the exact backend
mission bodies. Mission end was accepted at17:21:55.371Z. The body records
missionSuccess=true, difficulty1, planet100, territory71, operation2 and mission UUID
`0c5f5b06-3bfa-4ff9-a6f8-05bcfc9f6ea5`; objective199153955 succeeded and the sole
participant extracted. There are no lootedItems/heavyLootedItems; one progressed
package3391943729 has factor1. Six badge id/amount pairs remain raw because their
combat-stat meanings were not established. The earlier maxRewards12 request is a
cap, not proof of awarded items/currency. Profile-stat requests return501, so no
awarded XP/currency or authoritative kill/death totals are inferred.

Root separately observed two deaths, Rover pickup and LAAT ascent/Extraction
complete. This report attributes those observations to root and does not independently
claim beam qualification. A later Operation/Abandon is retained separately from the
already successful mission-end result. Final shutdown/restore and full feature/release
acceptance remain separate from this narrow D1 completion evidence.

Root subsequently reviewed `observations/rover52-visible-statistics.png`: kills12,
accuracy0, shots fired/hit0/0, deaths2, stims1, accidentals0, samples0, stratagems3,
melee0, times reinforcing0 and friendly fire0. The mission-result report records
these as root-reviewed UI statistics, distinct from the unavailable profile-stat
API and undecoded badges. Twelve kills are not attributed to Rover. The later
18365 requisition/107 medal balance has no reviewed pre-mission comparison and
therefore establishes no award delta.

## Same-session D12 start and delayed per-mod log visibility

Q `gate-audit-run52-d12-start.json` saves an independent17:36:17Z snapshot with
source hashes and raw receipts. The second Mission/Start is accepted HTTP200 at
17:34:30.9377845Z for planet100/operation3/territory65. The selected and active board
fixture agrees: D12, operation index91, record99, mission65/type85, seed3468407709,
region tags1/4, race2. New UUID `4cab77df-4ca5-4d80-976d-c74dcfbc0b87` appears in
the subsequent same-session SetMaxRewards4 request and differs from D1's UUID.
Root's receipt records landedUtc17:35:02.863117Z. The prelaunch5400-second bound
was declared against the visually reviewed72-minute mission card; the review did
not change that bound or send input. Start and UUID evidence do not accept completion.

Later reads now expose the per-mod log history. The original17:13:52Z empty-byte
snapshots remain unchanged. The D1 segment records36 Chaos spawns and release of
all19 owned packages, with no theater telemetry. Source
`forge-mods/shared/clonedivers_host_options.h` intentionally keeps default
clone-wars theater overrides gated to D12+, explaining ordinary D1 intensity.
This is not evidence of a D1 theater regression or a zero AT-TE/air counter.

The D12 segment explicitly records live_diff12 at17:34:44.297Z, cap560,
faction cap420, squad24 and mission budget25000. Fifteen sampled theater records
through17:36:16.804Z reach17 AT-TE salvos,260 distant salvos and two friendly/two
enemy air events; sampled real-entity maximum1315 and walking-AI maximum466.
These are observed log counters/sample maxima, not visual aircraft/beam identity,
damage attribution or guaranteed utilization peaks. Captured modloader text has
no native fault marker. The root retains live D12 control and eventual outcome review.

Q `gate-audit-per-mod-logging-source-review.json` documents the source investigation.
Available loader source opens each mod's append handle separately from g_log;
ApiLog writes the former and loader Note writes the latter. Only difficulty
NoteDiagnostic is gated by --log-to-file; ordinary per-mod logging is not.
No source/config disablement was found. An isolated ordinary Windows temporary-file
fixture using the same append/share/open flags reads all41 written bytes while the
writer is still open, so those flags alone do not reproduce the visibility issue.
WriteLog does not report WriteFile failure, but no error code establishes such a
failure here. The cause of the earlier empty reads remains unresolved; no loader,
native hook, runtime configuration or installed binary was modified.

## Retained-ZIP gameplay integrity and repair rollback

Two concrete L01/L03/L06 integrity defects were reproduced in isolated filesystem
fixtures for older Forge layouts that retain a package ZIP beside unpacked files.
InstalledGameplayHashAsync verified each expected ZIP entry but accepted an extra
unpacked patch. It now checks the complete unpacked file inventory, rejects duplicate
archive targets/links, and detects extra, missing or modified files. A pristine
retained ZIP alone no longer attests extra content the runner could consume.

The connected failed-repair fixture then proved loss of pre-existing edits: backup
copied the pristine retained ZIP instead of the actual unpacked bytes. Backup now
snapshots the installed directory for both layouts; recovery content verification
also hashes the unpacked directory rather than trusting a retained source ZIP.
This restores the exact pre-repair content if import/configuration fails.

Q `gate-audit-gameplay-integrity-before.log` saves the extra-file false acceptance;
`gate-audit-gameplay-rollback-before.log` saves the lost-content failure and its two
cascading recovery failures. `gate-audit-gameplay-integrity-final.log` passes16
focused checks: clean/extra/changed/missing retained-ZIP attestation plus installation,
failed repair rollback, unknown acknowledgement, fresh-client recovery and successful
retry on both retained-ZIP and archive:null layouts. The regression fixture changes
catalogue entries only in memory and restores them in finally; release pins stay intact.

Windows and Linux-native bridge warning-as-error review builds pass in
Q `launcher-review-20261130-integrity`; source/artifact hashes are recorded in
`gate-audit-gameplay-integrity-receipt.json`. They include the peer's completed
diagnostic correction. Linux launcher artifact refresh is held for the other agent's
current update-selection review, avoiding a knowingly stale rebuild. No binary ran.

The Windows packaging workflow also previously published a ZIP with a checksum
for only the EXE. Its SHA256SUMS now covers both the EXE and the complete distributed
ZIP. Q `gate-audit-windows-package-checksums.ps1` executes the exact workflow block
on synthetic local files; both digests pass in its JSON receipt. The initial review
fixture used array -notmatch incorrectly and was corrected to test any matching
ZIP row; this was a fixture assertion issue, not a package failure. No signing,
network, release-pin update or publication occurred.

## Run52 D12 failed outcome and final telemetry boundary

Q `gate-audit-run52-d12-result.json` preserves exact end-body/log snapshots. The
second Mission/end was accepted HTTP200 at17:45:05.1157006Z, matching UUID
`4cab77df-4ca5-4d80-976d-c74dcfbc0b87`, D12/planet100/territory65/operation3.
missionSuccess=false and the sole participant did not extract. One of nine backend
objective entries succeeded: three repeated ID1204907413 entries have true/false/false,
and six other objective IDs are false. Root observed one of three flag stages complete.
This is a failed completion attempt, not a D12 objective/extraction pass; G06/G10/G41
remain open for successful D12 completion and final regression.

Before the accepted end boundary, sampled log totals reach124 AT-TE salvos,
1820 distant salvos,13 friendly air events and12 enemy air events. Recorded maxima
are1500 real entities,498 walking AI and2649 total theater units. Cleanup records
after end advance totals to125/1826/14/13, then release21/21 owned packages and
reset to standard at17:45:35.270Z. The report separates those intervals. Captured
complete modloader text has no native fault marker; no beam/aircraft visual or
damage attribution follows from these counters.

Root-reviewed `observations/run52-d12-visible-statistics.png` shows kills43,
accuracy12.3%, shots2791, hits342, deaths6, stims1, accidentals0, samples0,
stratagems6, melee0, times reinforcing0 and friendly fire0. Root reports ordinary
movement/flag/Patriot inputs without manual weapon firing. UI shots/kills may credit
autonomous fire; attribution remains unknown. Six visible deaths supersede partial
manual observations. The backend contains no explicit death field; its badges stay raw.

## Independent atomic stage/restore follow-up

The navigation owner reproduced partial-copy rollback failures and changed stage
and restore to a same-directory temporary copy, fsync, pinned hash verification,
idle/target-preimage recheck and atomic replacement. The original installed bytes
remain intact until the temporary copy qualifies. FRV preflight now requires exactly
three unique triplet entries and retains original source pins through copy verification.

Independent source read-through and targeted tests initially caught the owner's new
alias regression before its source fix completed; the failing log is preserved as
Q `gate-audit-atomic-stage-independent.log`. After the fix rejects a resolved target
whose filename differs from the approved overlay destination, the same8 methods
pass in `gate-audit-atomic-stage-independent-final.log`. Coverage includes partial
copy/hash/replace failures, concurrent preimage edits, restore verification races,
incomplete FRV triplets, changed source pins and prior overlay manifest races.
No actual staging or restoration was performed by this reviewer; staging source
remained frozen during root's real cleanup operation.

## Final Linux review build and restore-retry finding

After the peer's architecture-scoped update-cache fix stabilized, the current Linux
launcher built successfully with warnings as errors and self-contained linux-x64.
D had only98033664bytes free during root cleanup, so output and process TEMP were
placed on C rather than consuming D publish space. Artifact:
`C:/Users/goode/Clonedivers-QA/launcher-review-20261130-integrity/linux/clonedivers`,
44389329bytes, SHA256
`d4cd50785125ea169e834658bef58275cc2befeb7c0e15690f15a35795a27df0`.
The adjacent `linux-build-receipt.json` records source and binary hashes. This remains
a build-only result; no Linux execution, install or publication occurred.

Root's actual restore encountered insufficient D capacity during a temporary copy.
Independent `test_restore_retry_review.py` proves that restore currently calls
replace_verified even when the installed digest already equals the saved original.
The initial3-method run has1 expected failing no-copy assertion; corrupt-backup,
external-edit and edit-during-backup-verification controls pass. Its log is
`C:/Users/goode/Clonedivers-QA/launcher-review-20261130-integrity/restore-retry-before.log`.
Only the new isolated test file was added; staging source is frozen during root's
ongoing restore. The proposed fix must preserve backup integrity checks and reject
a target edit during backup verification before skipping an already restored row.

After root paused restore and explicitly lifted the source freeze, that fix was
implemented: verify the backup hash, recheck the installed original after verification,
then skip its copy. A changed target still refuses recovery. All11 focused methods
pass in `C:/Users/goode/Clonedivers-QA/launcher-review-20261130-integrity/restore-retry-final.log`,
with source hashes in `restore-retry-receipt.json`. Tests use synthetic C files only.
No real restore or relocation was performed by this reviewer. Root reported that
its separate relocation command was rejected before execution with exact text
`rejected: blocked by policy`; that affected activity remains stopped and was not
retried or replaced with another relocation method here.

## Consolidated launcher regression after the final source fixes

Root requested one consolidated Windows/Linux/bridge source run after the diagnostic,
update recovery, mode integrity, keyboard, Discord and Linux cache changes. All build
artifacts, fixture temporary files and logs went to C, preserving D QA/cache during
root's consolidation preparation. Evidence directory:
`C:/Users/goode/Clonedivers-QA/launcher-regression-20261130-final`.

- `windows.log`: 2911 PASS, exactly3 expected source/release-pin failures, exit1.
  The failures remain the Chaos source/staged version assertion, pinned Chaos0.5.2,
  and pinned localization0.2.1. No new product regression or weakened assertion.
- `bridge.log`:331 assertions PASS, exit0.
- `linux.log`:255 passing assertions before a test-only FileNotFoundException. The
  test assumed its output directory was four parents below repository source;
  `--artifacts-path` on C disproved that assumption. Original failure is retained.
- `Clonedivers.Linux.Tests/Program.cs` now locates the source repository by its
  manifest and test-project markers, walking invocation/output ancestors. It gives
  an explicit missing-source error instead of guessing an unrelated root. No launcher
  production source changed for this fix. `linux-fixed-locator.log`:257 PASS, exit0.
- `regression-receipt.json` records counts, exact expected failure messages, source
  hash and hashes of all four logs. Windows/bridge ran once; Linux ran again only
  after the reproduced fixture correction. Scoped diff checks pass.

These remain Windows-hosted source fixtures, not Linux process, co-op, release feed,
published install or game qualification. No pins, public artifacts or deployment
state changed. The read-only capacity and junction review is separately saved in
`docs/maintenance/2026-11-30-storage-consolidation-review.md` and its C QA receipts.

## Canonical relocated cache compatibility

The independent review in `docs/maintenance/2026-11-30-canonical-cache-peer-review.md`
records a reproduced bridge compile omission and preference-selection condition,
both corrected by the implementation owner. Ten independent bridge controls pass.
Root also identified a normalized UNC bypass, corrected with three explicit controls.
Final focused results: cache27, mode rollback26, account lease18 and disk cleanup7
PASS. These use isolated C fixtures; no live preference or cache change by this reviewer.

Updated Windows, Linux and bridge review builds all pass with warnings as errors.
Artifacts and exact hashes are in C:/Users/goode/Clonedivers-QA/
launcher-review-20261130-cache/review-receipt.json. They include all latest launcher
fixes and remain unexecuted/unpublished. Old installed launchers do not understand
the new persisted cache location; the compatibility alias alone does not make them
safe to use after the cache move. Platform/runtime/release gates remain open.

## Independent G36 v2 and launcher preview review

G36 v2 patch1102 actual-byte review passed 30 scoped controls (`Q/g36-v2-peer-review.json`, script/log `C:/Users/goode/Clonedivers-QA/g36-v2-peer-review.*`). Only two eight-byte UNIT material references differ from positive run54; all other UNIT/rig/skin/LOD and GPU geometry data are exact. Exactly UNIT+2 private materials+2 private LUT textures; native material clones change only LUT references, native parent retained, direct native dependencies available without selected Empire overrides, private identities noncolliding. DDS wrapper/stream exact, base LUT pixels independently matched documented channel edits and untouched fields, all mip values finite. Overlay SHA fbcbd9d9a7b7527f51642d0fdfe4b0a6488b96b36eb37fc99c2b7190a37275b9 and read-only preflight pass. This does not accept final color, opacity, world grip/muzzle/reload or gameplay. Native UV-zero sampling, preserved col16 mask interaction, and filtered LUT mip selection still require runtime appearance review.

Launcher source/preview review is in `2026-11-30-launcher-preview-peer-review.md`; 20 requested original renders readable at both scales. Setup memory guidance contradiction fixed with shared hints; warning-as-error Windows publish and supported 34-image render pass, both changed setup images visually checked. Synthetic Ready·Active mismatch distinguished from actual host defect; disabled-card CLICK TO SELECT caption handed to root. No deployment or pin update.

## Run55 closure — 19:23 UTC

V2 armory preview pass does not transfer to world grip. Independent saved-image review agrees: forward hand empty against brighter sky, black weapon/red stud visible beside helmet during reload. Root visualOutcome records runtimeAccepted=false; muzzle/reload/culling unaccepted and no mission completion. First Ready failure preserved; second Start accepted19:17:52.3303264Z, UUIDb98bec6d-7003-45cb-a36b-c684c1ca6200, landed19:18:24.361065Z. Fresh independent original-stage-manifest hash/absence checks pass10/10 at19:23:15.4890089Z after root normal cleanup; no game process. Evidence Q/gate-audit-run55-cleanup.json includes image hashes and Q/gate-audit-run55-start.json includes exact backend/body provenance. No active staged candidate or deployment.

## Run56 closure and FRV57 plan peer review — 19:43 UTC

Run56 root visualOutcome accepts only non-LEGO B22/body0 visible v2, gross hand association, front firing effect, partial/empty reload and swap redraw. Empty red ammo/TapR evidence precedes ordinary reload. Fine contact/allLOD/culling/LEGO fit/death and mission completion remain unaccepted; run55 failure retained. Independent original-stage hash/absence checks pass10/10 at19:42:00.2265523Z with no game process. Q/gate-audit-run56-cleanup.json and run56 Start receipt preserve scope.

FRV57 PLAN_ONLY reviewed against all actual source/package pins; Q/gate-audit-frv57-plan-review.json. Intentional Chaos exclusion is sound isolation, no G36 overlay.900s immutable trial landing budget, actual eight first-vehicle phases and distinct second driven vehicle required; preserve partial/inconclusive recordings. Loopback is mixed output, statistics do not prove identity. Sidecar startedUtc precedes device startup; align actual audio windows with events. Native baseline, full-stack, horn/weapon/impact/destruction and all variants remain separate. First reviewer path join incorrectly omitted bundle subdirectory; failed receipt retained and corrected against actual stage contract, no source/plan defect. No stage/input or recorder run by this audit.

## 20:37 UTC follow-up: restored58 and offline package integrity

Run58 independent cleanup10/10 at20:31:31Z, no game process/WAVs; failed first-driver
prompt fixture, no audio defect/completion inferred. Saved Q/gate-audit-run58-cleanup.json.
Offline package audit then reproduced a companion copy/source-hash race and fixed
metadata to record verified copied bytes, refusing changed source/corrupted copy.
Four targeted fixtures and58 actual local ZIP/tar composition controls pass.
See2026-11-30-package-composition-review.md and C:/Users/goode/Clonedivers-QA/package-composition-20261130/composition-review.json.
Unsigned review packages only; no pins, install, native runtime or publishing changed.

## Run61 closure — 22:00 UTC

Independent cleanup verifies7/7 original SHA values, no game process or active candidate. Picker hover only; physical opening attempts failed and no Mission/Start occurred. Actual ship-menu Quit highlight/confirmation reviewed; final backend records natural exit0 at21:58:37.8243326Z, no recorded native fault. This qualifies only ship/unlaunched-operation Quit, not after-mission G38 or outdoor G22. Harness cleanup clean=false reflects its missing exit record; both sources preserved. Evidence Q/gate-audit-run61-cleanup.json. No deployment/pins changed.

## Run62 preparation and source-pin accounting

Run62 prepared offline with .6 melee candidate, keyboard-only custom picker open,
exact FILETIME choice proof, eight expected installation changes and unchanged
single900s outdoor budget/P19. Five delta controls and final pin check pass;
independent peer40 hash/contract checks pass. Plan SHA
`7b6c56e90853ed2998476b49b79108aa122e2d1db7ab778a62da47a6e0f7e3de`;
Q/run62-preparation-review.json and Q/run62-independent-peer-review.json.
Preference snapshot/conditional restoration remains separate from eight installation
files. No runtime result follows from preparation.

Recorded broad Windows2,923 passes/three pin mismatches predates new melee .6 source.
The unchanged r17 .5 artifact versus .6 source will add an anticipated fourth
intentional mismatch by Milestone2Tests' version comparison. This is source review,
not a measured four-failure suite; no broad rerun or pin promotion was performed.


## Run62 closure — 22:29 UTC

Independent eight installation originals and both preference states match exactly; no game process/active candidate. Documents choice absent; Logs choice exact original bytes/mtime. Saved picker and world peers narrowly accept .6 keyboard opening/choice plus outdoor draw/short movement/sampled swing. No damage/audio/completion/all-class/fullG22 acceptance. Actual ship Quit after gameplay independently viewed; backend natural exit0 at22:27:42.3384157Z, no recorded native fault, not fullG38. Q/gate-audit-run62-cleanup.json saves hashes and scope. No deployment/pin promotion.


## Run63 closure — 22:52 UTC

Independent8/8 installation originals and both preference byte/mtime/absence states pass; no game/active candidate. Actual urban Machete draw only: movementguard refused before any input at22:48:06.461941Z; later respawn/reinforcements5→4 observed, cause unknown. City movement/attack remain unqualified. Actual ship Quit after return independently viewed, backend natural exit0 at22:50:50.7786257Z/no recorded native fault. Q/gate-audit-run63-cleanup.json and city peer preserve scope. No completion/deployment/pin promotion.

## G22 class/terrain reconciliation through run70

| Class | Outdoor evidence | Actual city evidence |
| --- | --- | --- |
| CQC-42 Machete | Run62, candidate1.5.2-clonedivers.6: selected extra slot with P19 preserved, drawn opaque blade, short ordinary movement, sampled overhead swing/follow-through. | Run63, candidate1.5.2-clonedivers.7: selected/drawn blade and model presence. Movement guard refused before input at22:48:06; attack not attempted. |
| CQC-19 Stun Lance | Run64, candidate1.5.2-clonedivers.7: draw/tip glow, short movement, sampled thrust/ready pose, swap back to P19. No hit/stun/damage/audio. | Run65 .7 city draw/glow and short movement; attack interrupted amid enemy/injury, no clean cycle or swap-back acceptance. |
| CQC-2 Saber | Run66 .7 draw/short movement/sampled swing, follow-through, settled-ready and P19 swap-back. No hit/damage/audio. | Run67 .7 city draw/short movement/sampled swing/follow-through/settled-ready/P19 swap-back. No hit/damage/audio. |
| CQC-30 Stun Baton | Pending | Pending |
| CQC-5 Hatchet | Pending | Pending |
| CQC-72 Shovel | Pending | Pending |

These are exact tested candidates/terrains, not automatic acceptance of a later
candidate or another mode/tier. No damage, hits/kills, audio, fine bright-light
materials, all animations/LODs or mission completion was qualified. City movement
and attack remain open; the later respawn/reinforcement change does not establish
its cause. Run61 mouse opening failure remains a separate unresolved route.
Run63 final outcome and trial now link independentCleanupReview to
Q/gate-audit-run63-cleanup.json SHA d8a6ed4be4415ba5feae13f6a484a28295596ad7ae8b68d682027bd38fab78bc;
all other evidence fields were preserved semantically and original JSON bytes retained.


## Run64 closure — 23:09 UTC

Independent8/8 originals plus both exact preference states pass; no game/active candidate. Outdoor .7 Stun Lance draw/glow, shortmovement, sampledthrust and P19swapback narrow peer pass; no hit/stun/damage/audio/city/completion. Actual Quit viewed, backend naturalexit0 at23:07:47.0869221Z/no recorded nativefault. jobActiveAtStop1 retained alongside jobEmptytrue/currentprocessabsence. Q/gate-audit-run64-cleanup.json frozen for65. Root finaloutcome/trial untouched.


## Run65 independent cleanup and partial city result

Eight originals and both exact preference states verified; no game/active candidate or recorded native fault. Actual Quit highlight/dialog independently viewed; backend natural exit0 at23:20:00.8870305Z. jobActiveAtStop1 retained alongside jobEmptytrue. Q/gate-audit-run65-cleanup.json freezes evidence for66. City Lance draw/glow/short movement accepted per saved peer; attack input amid enemy/injury125→91 does not qualify a clean cycle, damage source or swap-back. No completion/fullG22 closure. Trial/outcome untouched.

## Run66 independent cleanup and narrow outdoor Saber result

Eight originals and both exact preference states verified; no game/active candidate/native fault. Actual Quit highlight/dialog reviewed; backend natural exit0 at23:37:12.3115820Z, jobActiveAtStop0/jobEmptytrue. Q/gate-audit-run66-cleanup.json binds evidence. Outdoor Saber draw/move/sampled swing/follow-through/settled-ready/P19 return pass per saved peer; no hit/damage/audio/city/completion/all-LOD transfer. Initial ESC API key-versus-keys TypeError occurred before input, corrected once; not game failure/policy. Authorized independent cleanup reference linked to outcome/trial, and trial finalOutcome digest refreshed without other evidence changes.

## Run67 independent cleanup and narrow city Saber result

Eight originals and both exact preference states verified; no game/active candidate/native fault. Actual Quit highlight/dialog reviewed; backend natural exit0 at23:48:37.9152059Z, jobActiveAtStop1 preserved alongside jobEmptytrue/current process absence. Q/gate-audit-run67-cleanup.json links to closed outcome/trial with finalOutcome digest refreshed; prior bytes retained. City Saber draw/move/sampled swing/follow-through/settled-ready/P19 return pass per saved peer, health samples125; no hit/damage/audio/completion/all-LOD transfer. Root corrected a view-image pathname typo after successful swap without another action; no product defect inferred.

## Run68 stopped unlaunched and independently restored

Initial operation1 colony tags2 was rejected before pod. Ordinary reselection committed operation2/mission37 versus saved catalogue mission3; no picker/Ready/second catalogue or forced identity. Single saved backend request scan confirms zero Mission/Start requests. Eight originals restored and both preference states unchanged exactly; no game/active candidate/native fault. Actual ship Quit reviewed; natural exit0 at23:55:51.2906760Z, raw jobActiveAtStop1/jobEmptytrue retained. Q/gate-audit-run68-cleanup.json SHA70a95766ef05974f3cd9a90d8d87882a6c3e5ac5753ea795b13f4dd2c4ae0838 linked to outcome/trial; prior bytes preserved, finalOutcome digest refreshed. No Baton or fullG22 acceptance. Source-only fixture mismatch investigation pending.

## Run69 unexpected prelaunch exit, installation restored and preferences unchanged

Q/gate-audit-run69-cleanup.json SHAe9e337da3eb8f6d967002d7131334f879910555221f74e202b3f421c5caa555a verifies8 originals and both unchanged exact preferences, no game/active candidate/native fault and zero Mission/Start requests. Backend natural exit0 at2026-12-01T00:07:06.7599430Z does not establish a requested Quit: root did not request one, and clean-exit module text records startup only. engineLogError clean-exit.log and networkCensusError sharing violations are preserved as collection errors, not attributed exit causes. First highlight moved NONE→MACHETE; next down command refused at active-session guard before input/receipt. No Baton choice/save/world or G38 Quit acceptance. No raw binary/native investigation.

## Run69 supplemental provenance and local support reporting

User denied manual closure. Completed Q/run69-unexpected-exit-source-review.json binds Q/run69-clean-exit-current-text-supplement.json: posted WM_CLOSE00:07:02.070Z followed by watchdog termination0 at00:07:05.081Z; sender unresolved. Immutable cleanup snapshot unchanged. Q/run69-launcher-lifecycle-readonly-review.json records147 backend requests: only lobby heartbeat at00:06:59.9994786Z in the15-second window, no lifecycle-stop path. Original/copied stop-observation.signal and logs/session-runner.log absent; absence is not proof that no transient control request existed. Source identifies explicit launcher stop callers, not an invocation here.

Local support collection-error reporting fix:17 formatter controls plus12 NoSession controls pass, clean warnings-as-errors build, independent peer PASS. CQA/support-collection-review/independent-peer-review.json SHAb7451e81b4424b857aa29e8666a975a2a776e2af7f9ff25f2d06162324ecc79f. Classification/exit/upload/runtime unchanged; does not resolve69 sender. No publish.

## Bounded lifecycle ownership fix, independent peer complete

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

## Run70 preflight refused, no game created; installation restored

Steam registry ActiveProcess pid0/no steam.exe caused startup refusal after8stage. NoPID/run/Forge/backend created. Independent Q/gate-audit-run70-cleanup.json SHA4884913eba283314ddbbe33e9df4217073d5e91aaa47162cc0b957f914b3d849 verifies8 originals, no game/active candidate, exact unchanged preferences against prior69 original snapshot pinned by70 plan; no fresh70 snapshot/selection happened. No game-exit/nativefault/Quit classification applicable. Steam absence is not established as run69 initiating-close cause. No Baton acceptance or release promotion.

## Run69 Steam shutdown text supplement, timing verified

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
