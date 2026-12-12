# Clonedivers and EmpireDivers implementation plan

**Keep 2.3.5 public. Start with Wave 0 and controlled reproduction.** See the [independent review and disposition](2026-12-11-fable-review.md). This plan covers both shortlists, the feature ledger, the inherited G01–G44 and L01–L13 checks, and all 11 issue reports in that ledger. It proposes future changes. It does not authorize a release or claim those changes have shipped.

## Starting point and scope

Use local code d13a823 with evidence through 929dabd on codex/dec03-playtest. Compare against the published 2.3.5 installation and an untouched copy of the existing local 2.4.0 candidate. Pin game 25480438, HellForge 0.5.0-beta, engine 0.1.58, SDK 20, gameplay r22-269a, Chaos 0.5.53, Clones r30 and Empire r59. Do not reuse that fingerprint for changed gameplay. Record actual package hashes even for changes invisible to the squad code.

The [December 11 request ledger](2026-12-11-feature-requests.md) defines the source requirements. The [qualification record](2026-12-11-r22-d12-qualification.md) establishes the starting tests. Six Windows missions plus four listening runs provide narrow evidence. Logged dispatch, physical arrival seen by every viewer, task completion and player satisfaction are different outcomes. Preserve passing cases. Reproduce an open symptom before changing code.

- The last two gameplay samples logged 269 tracked arrivals and 215 cleanup requests. They cannot prove absence of visible pops across other producers, clients or custom deaths.
- The 900-mission simulation covered 0.5.50. The newer synthetic 40-minute test exercises failed callbacks. Neither establishes current long-session balance.
- Windows Clones matched all five 200 ms HMG variants and FX-12 activation and loop. Keep the original comparison files. The Empire mission menu lacked the relay. The later Clones HMG run skipped its own relay due to a helper error. Neither is a failed sound test. No live Linux, full multiplayer or blanket audio pass exists.
- The AT-ST daylight retest supports a wider camera, seated hubs and a cab-height trail. Recheck all variants, fast motion, flashes and destruction. The shutdown guard intervened in earlier exits. Supervisor success alone cannot pass a clean quit.

## Delivery strategy

Priorities describe urgency. Waves describe order. Within a wave, start each item when its named prerequisites pass. A code owner and an independent QA reviewer sign each result. Assign five parallel roles where possible. **Q** owns evidence, integration and release recommendations. **R** owns native lifecycle, co-op and performance. **G** owns simulation, missions, vehicles and air. **C** owns packs, audio, UI content and visual effects. **L** owns launcher, packaging and rollback. Roles are responsibilities, not named staffing commitments.

| Wave | Outcome | Handoff |
|---|---|---|
| 0 · Evidence | Pin baselines, reproduce failures and make false passes fail. | A fresh checkout can replay negative controls and produce a comparable run manifest. Book all A05 machine and account slots before qualification. |
| 1 · Reliability | Close crash, freeze, lost reinforcement, progress and exit paths. Audit all sound routes and reproduce mixed-bank dropouts. | Stable platform pair and repeatable baseline. Block live stress escalation on crashes, corruption or uncontrolled resource growth. Offline work continues. |
| 2 · Gameplay | Fix transport, death, balance, objective and audio defects with live and deterministic evidence. | Freeze the candidate rules, collect matched stress runs and run a complete operation per required configuration. |
| 3 · World and presentation | Integrate fleet, air, vehicle, cosmetics and secondary features behind independent switches. | Requalify the exact combination intended for release. Keep incomplete optional content out of default packs. |
| 4 · Release | Rebuild, upgrade, install, roll back and repeat the release matrix. | Publish a written go/hold decision. Activation is a separate owner action. |
| 5 · Experiments | Evaluate double stratagems and upstream integration separately. | Separate compatibility report. Neither experiment enters the stable candidate by accident. |

### Which build may ship?

Choose a manifest before integration. The two routes have separate proofs. There is no requirement to ship twice.

- **Stability repair, if needed first.** A07 selects a minimal patch on the published base. Q01 → Q02r → Q03r → Q04r. Include the transitive prerequisites of those rows. Exclude tuning, presentation and new audio from this minimal route. A separate stability repair cannot claim the whole feature list. If the patch cannot be isolated, hold it. Do not repackage the existing r22 bundle as a narrow patch.
- **Complete stable build.** Q01 plus G05, C01, C02 and the A07-selected rows → Q02 → Q03 → Q04. The default complete set includes G08, W01, W02, W04, W05, W06, C03–C09 and L02a and their dependencies before Q02. Test Q02 on the actual integrated set. Q04 verifies this closure and the outstanding list. Q02r, Q03r and Q04r are unnecessary on this route. A narrower selection needs written exclusions and cannot receive full sign-off.
- **Experiments.** W03b, W05b, C04b and C07b are separately tracked requests. Prototype status OFF-OPEN means the default scan shows the change absent or disabled and the request remains open. Adoption adds its row to A07, requires all affected tests and reopens Q02/Q03. Deferred X01 and X02 need separate decisions. G39 is deferred and G35/G36 are prototype-only. G13 and G15 have both a stable and a prototype portion. Account for each of the 57 inherited checks without counting an exclusion as success.
- **Approval.** Q prepares the evidence. A designated technical reviewer from a different role who did not author the tested change signs every row. L reviews Q-owned case infrastructure and G or C reviews Q-led results where independent. If no role is independent, assign a separate reviewer before closing. The requester decides release scope, naming and sound preference after a level-matched blind A/B and approves perceived density after an ordinary playtest. Record the choice before revealing variants. Subjective items remain pending until then.

### Effort, staffing and scarce lab time

Estimates are person-days for implementation, preparation and targeted checks. They exclude attended lab execution, machine waits, hardware procurement, porting beyond X02 discovery, licensing and repeated diagnosis. Estimate each common row only once if moving straight to the complete build. Separate branches may require repeated work. Re-estimate after Wave 0 and first reproduction.

| Scope | Rows | Engineering effort | Exclusions |
|---|---:|---:|---|
| Optional stability patch including prerequisites | 19 | 43–85 days | Includes the standalone seed adapter added after review. Conditional backports are extra. |
| Complete stable plan including prerequisites | 44 | 107–205 days | Includes common repair work. Excludes Q02r, Q03r and Q04r. |
| Prototype trials | 4 | 8–17 additional days | Prerequisites in stable plan. |
| Deferred studies | 2 | 5–12 additional days | Prerequisites in stable plan. |
| All 53 rows once | 53 | 126–247 days | Includes both qualification routes. Excludes rework. |

| Lab owner and task | Per tested build, minimum planning allowance | Scheduling rule |
|---|---|---|
| Q · A05 | Four OS pairs and one mixed trio, 30 min each | Reserve four machine profiles with independent accounts and three simultaneous users. Include constrained Linux and matched healthy control. |
| R · R01/R02 | Allow 20 min per qualifying failure trial | Budget baseline reproduction and additional confidence trials separately. Record actual duration before booking remaining cells. |
| R · R04 | 30 min per diagnostic cell, initially eight cells | Use two modes × two OS configurations × constrained and healthy. This is an early diagnostic. |
| Q · Q01 | 96 departures at an initial 20 min each, 32 paired-session hours | Add eight no-departure controls, two mixed three-player runs and repeats. Two active participants make 32 paired hours at least 64 participant-hours. |
| G · R06, G05 | Eight solo operations plus at least eight held-out runs per mode | Reserve 60–90 min per operation initially. Count overlapping evidence once only when the required workload is identical. |
| C · C01/C02 | Per event and mode, three quiet, three crowded and three negative samples | Measure a pilot batch, multiply by event inventory, platforms and tier coverage, include reset and independent review. No fixed duration before inventory. |
| Q · Q02 or Q02r | 12 × 90 min solo = 18 rig-hours plus two 120 min paired soaks = 4 paired-session hours | Run lighter, recommended and highest supported in each pack on both OS families. Add remaining-tier smoke checks. Repeat every Q01 cell on each shipping hash set. Add 32 paired hours for departures per set before controls and repeats. |
| L · Q03 or Q03r | Allow a half-day per platform for the first staged upgrade and recovery drill | Rehearse failure as well as success. Add empty-cache transfer time based on actual connection. |

The full build has a **44–80 working day gameplay staffing floor** with one G owner, including G01a → G02 → G04 → G05 → W03 → W04. The actual duration also includes dependencies and lab work. Allow 1–3 additional engineering days per transferred R fix to backport, resolve conflicts and compare behavior. A native interface mismatch needs a fresh estimate instead. If one person fills several roles, schedule by actual availability and avoid parallel foreground sessions. A single test desktop cannot certify the matrix. Never translate the person-day sum directly into a promised ship date.

**Lab booking calculation.** Q01 runs 32 paired departure hours. Budget another 32 for each distinct shipment, even after earlier success. For one release, the minimum planning allocation before controls, extra trials and solo work is 64 departure hours plus 4 paired soak hours, or 136 participant-hours for two active testers. For two releases use 96 departure hours plus 8 paired soak hours, or 208 participant-hours, assuming Q01 is shared only when its source and hashes are identical. Repeat Q01 separately for different bases. Add eight controls and two trio runs per matrix. For each signature and affected role allow 20 baseline attempts × 20 min = 6 h 40 min per configuration, plus 20 min per extra candidate attempt up to the cap. Count already qualifying trials once. Add actual solo, audio, recovery and independent review time. A05 records a named total per route, then revises bookings from observed durations.

## First work session

1. Q creates a machine-readable run manifest and exports the ledger rows. Make the initial failed Empire portal session, the empty briefing, a replaced audio winner and a forced quit into failing fixtures. Re-run the known positive controls.
2. R verifies A05 bookings and starts a Windows host plus Linux/Proton joiner with the frozen baseline. Capture one clean join and one controlled host departure. Record participant roles and evidence before attempting fixes. If the second machine is unavailable, leave the gate blocked and work from sanitized replay fixtures.
3. G reproduces the old eight simulation bands from their runner or records missing definitions. Compile the same adapter against the shipping policy. Trace one physical delivery, one interrupted delivery and one delayed callback.
4. C freezes original WAV and screenshot hashes. Re-run the three relay comparisons and five HMG comparisons. Export a list of missing, muted, fallback and conflicting media for every catalog combination.
5. Integrate instrumentation alone. Keep each subsequent fix in an isolated change with a negative test, a positive test and an independent revert. Serialize edits to shared catalogs and the central Chaos scheduler through one integrator. Only one interactive test controls the QA window at a time.

## Implementation backlog

[Download all work items as CSV](2026-12-11-implementation-plan.csv)

Each row names a deliverable, the implementation boundary and the evidence needed to close it. G and L numbers map to the ledger. Other numbers are original session steps. Hash-prefixed numbers identify repository issues. Estimates are proposed engineering days including targeted checks, before shared lab waits or external dependencies. They are planning ranges, not commitments.

### Wave 0 · Evidence and fixtures

#### A01 · Freeze comparable builds

**P0 · Q · 1-2 days** · Start here · 11514 L07 L12

Export Git revision, binaries, SDK, game, catalog, per-file and effective mod order hashes, pack selectors, save schema and tier. Record host options, match code, input bindings, region, GPU, OS and driver. Create read-only baseline copies and separate writable QA profiles. Map every existing artifact to its actual producing binary and commit. Mark unknowns cross-build and rerun. Compare pinned game and loader at session start and end.

**Pass when** — Deliberately stale pack, disabled required mod and mismatched gameplay are detected before launch. A fresh locked install matches its manifest. A restore drill recovers preferences and saves byte for byte. Any game or loader drift invalidates the case. Quarantine it for compatibility triage, then restore the pin or open X02.

#### A02 · Fail-closed regression runner

**P0 · Q · 3-5 days** · After A01 · 10783 11084 11182 13143

Extend tools/qa-d12-session.py and tools/forge-lab/session_report.py with a versioned run record per scenario, client and attempt. Attach event counts including suppressed records, hashes, screenshots, audio offsets, shutdown reason and peer role. Run lightweight checks per change and combine by artifact hash.

**Pass when** — Reject missing traces, empty samples, unstable IDs, truncated logs and cross-build evidence. Preserve prior failures on retry. Replay fec4a66c as a failure and 507c4884 as a bounded positive control only for applicable checks. Fail a changed gameplay hash retaining r22-269a. Verify the same rule on future revisions.

#### A03 · Ordinary actions and fixture isolation

**P0 · Q · 2-4 days** · After A01 · G04 G41 11270 4532

Extend tools/forge-lab/holistic_qa.py, mission_driver.py and combat_soak.py. Pin the external harness revision. Verify foreground PID and invite-only profile, displayed loadout and confirmed deployed item IDs. Use real briefing selection, ordinary Ready and a fresh accepted Mission/Start. Recheck after death and level change.

**Pass when** — Empty briefing, stale ship readback, wrong shield, missing mission start, focus loss, invalid zone and helper exception stop the case. Preserve evidence and restore input, profiles and settings even on timeout. A diagnostic shortcut cannot qualify the ordinary route.

#### A04 · Audio and visual evidence kit

**P0 · C · 2-4 days** · After A01 · 10916 11416 11577 G34

Move the reviewed process-only capture and comparison helpers from isolated-audio into tested QA tooling. Use a unique run directory and atomic file names. Record monotonic timestamps for trigger, on-screen identity, effect start, audio and stop. Keep separate continuous and triggered captures.

**Pass when** — Simultaneous independent tones prove isolation. Reject capture with the wrong PID, gap at trigger, discontinuity, silence of the entire bus or shared file collision. A deliberately wrong source and pack-only clip fail relay attribution. Never use microphone or unrelated desktop audio.

#### A05 · Book and validate the multiplayer lab

**P0 · Q · 1-2 days** · After A01 · G12 L05 #45 #46

Create a named calendar and role sheet for every matrix cell. Secure two independent Windows clients, two Linux/Proton clients, three simultaneous participants and genuine accounts. Include a representative constrained Linux machine, a matched healthy control, capture permission and disk budget. Q books the participants and non-author signers by name for each row. Record availability, concurrency and total person-hours using the lab formula below. Budget all baseline, candidate and retest attempts.

**Pass when** — Each OS pairing and mixed trio has a named slot, dry-run connection and capture check on an independent working control, time sync and restoration receipt. Require a memory-pressure reproduction profile for #45 and #46. Mark unassigned cells BLOCKED immediately. A failed product join opens R01 diagnosis immediately, even before this readiness gate can close. No closure without reviewers, participant slots and a signed total. Single-operator desktop work is limited to preparation, diagnostics and solo tests.

#### A06 · Freeze test criteria

**P0 · Q · 1-2 days** · After A01 A02 A05 · G07 G11 G12 G34 11084

Before candidate tuning, commit thresholds and trial definitions, including baseline choice and known failures for each hardware cell, metric units, minimum samples, intervals, held-out seeds, workload and approvers. Bind its digest to the A01 run manifest without editing existing results. Freeze the independent trial cap of 60 per affected signature and configuration, realistic amplification conditions and handling of censored cases.

**Pass when** — Q and an independent reviewer sign the policy hash. Verify a run with changed thresholds is rejected. Rebaseline in a new comparison set with controls rerun. Never change the threshold to make a candidate pass.

#### A07 · Release scope and artifact ownership

**P0 · L · 1-2 days** · After A01 A02 · L07 L12 12477

Map each changed binary, catalog, config, asset and feature flag to a work item and tests. Record a repair manifest and a complete manifest. Generate exclusions by set difference, list forced-off prototypes and enforce fresh squad identity for gameplay changes. Step 12477 was a historical one-time code-clear request. Take no action on current settings. Before any fix, select the route. Pin the published 2.3.5 tag, shipped hashes and source revision for repair, and d13a823 plus subsequent reviewed deltas for the full build. Trace source-to-binary correspondence. For each R row reproduce separately on its chosen base. If an issue is r22-only, leave that delta out of the repair.

**Pass when** — An unowned payload, unmatched digest, unsupported enabled prototype or omitted required evidence fails staging. A dry run reconstructs prior defaults. Separate unchanged control content from material changed since 2.3.5. Freeze the declared set in Wave 0. Re-evaluate payload coverage at both integration and packaging time. Require a clean build and reviewed backport diff for each fix transferred across bases. If 2.3.5 cannot be rebuilt or isolated, suspend the repair route.

### Wave 1 · Reliability and recovery

#### R01 · Join freeze and heavy-load crashes

**P0 · R · 3-6 days** · After A02 A05 A06 A07 · G10 G12 #49 #52

Use paired session logs, existing task, wound and archetype diagnostics and bounded last-event buffers. Separate ship join freeze, in-mission joiner crash and heavy SEAF or post-air-run failure. Compare stock, frozen r22 and one feature change at a time. Trace stalled owner, queue depth and outstanding work before changing code.

**Pass when** — Classify each report by phase, build and first bad event. Apply the intermittent-failure rule below. In the candidate regression cells require no stalled join, repeat crash, extra callback or stuck reservation under the original sequence and a matched healthy control.

#### R02 · Host departure and mission ownership

**P0 · R · 4-8 days** · After A02 A05 A06 A07 · G12 G38 #43 #45 #50 #51 #53

In forge-mods/chaos-invasions and clean-exit, tag work by lobby, mission and owner generation. Stop scheduling on handoff, reconcile in-flight work once, reject stale completions, rebuild host state from authoritative occupants, then resume. Keep disconnect distinct from deliberate application exit. Compare both packs without assuming CIS Fleet is causal.

**Pass when** — Test host exit on ship, in dense combat, during extraction and after return. Include late joins, second handoff, duplicate disconnect and a peer that stays. Exactly one authority survives, no ghost jobs or duplicates, the survivor can reinforce and start a second mission. Retain all client logs.

#### R03 · Exit, crash recovery and relaunch

**P0 · L · 2-4 days** · After A02 A05 A06 A07 · G38 L05 L08 #44

Trace game menu quit, session runner, Forge transport and Linux process-chain ownership separately. Match the exact child instance and launch token. Retire only owned stale state. Preserve first failure and retry diagnostic collection on transient sharing failures. Log guard intervention explicitly.

**Pass when** — Ship and mission quit, post-migration quit, simulated crash and restart all tested. Normal quit must complete unaided. Forced recovery is a separate outcome. No 12-hour wait, orphan or duplicate launcher. A concurrent unrelated session is untouched and a report opens after restart.

#### R04 · Memory, frame pacing and capacity

**P0 · R · 3-6 days** · After A02 A05 A06 A07 · G10 G11 G12 L02 #43 #46 #50

Use watch-game-memory.ps1, pool telemetry, frame-time traces and Linux process/GPU samples. Separate heap, shared GPU, resident textures, native pools, swap and retained driver cache. Bound outstanding work and release per-mission resources on return. Profile high and lighter tiers with identical content before reducing fidelity.

**Pass when** — Demonstrate the bounded 30-minute diagnostic run and the worst known tier. Full endurance is scored in Q02r or Q02. No persistent one-FPS state, smear, allocation failure or second-mission decline. Record before/after memory traces, occupied versus reserved capacity and performance by hardware. Never hide a regression by silently downshifting the user.

#### R05 · Reinforce during chaos

**P0 · G · 2-4 days** · After A02 A03 R02 A06 A07 · 11270 11577 G10

Separate player, teammate, automatic and Heavy SEAF calls from synthetic air events in chaos_native_beacon.h and the mission lifecycle. Reserve service for player calls, consume valid tickets once and clean stale mission state on transition.

**Pass when** — Solo death, manual teammate call, simultaneous event, blocked zone, no tickets, host migration and second mission. Each legal call restores the right player exactly once. Invalid calls retain the intended rules and feedback.

#### R06 · Real mission and rewards lifecycle

**P0 · G · 3-6 days** · After A03 A05 A06 A07 · G01 G04 G05 G06 G40 G41 #37

Compare operation records to the board, briefing, map, HUD and terminal events. Preserve mandatory objective IDs and optional draws. Correct unlock ordering and localized names. Clear abandoned mission timers by mission ID. Reconcile success, failure, extraction, rewards and stats against the accepted mission record with idempotent retries.

**Pass when** — Complete D11 and D12 through the ordinary carousel in both packs. Include city, open terrain, multiple required sites, abandon Commando then normal, real withdrawal and replayed debrief. One system number, correct Clone Wars or Stormtrooper title, no frozen 00:27 banner, one reward, retained unlocks after restart. Regular mode remains unchanged.

#### R07 · Effective sound routing

**P0 · C · 3-6 days** · After A02 A04 A06 A07 · G33 G34 11416 11577 13423

Extend tools/verify-wwise-audibility.py and pack builders to report the final event, bank, stream, bus, selector, duplicate owner and intentional silence. Resolve conflicting winners with scoped overrides or the known good original. Do not replace a deliberate silent leaf without testing its siblings.

**Pass when** — Enumerate all 180 selector/tier combinations per pack, verify all media ranges and decodes, and compare changes to a reviewed allowlist. Every unexplained missing, muted, competing or substituted event has a failing fixture. Verify attached streams from the actual launcher result.

#### R08 · Account and co-op identity

**P0 · L · 2-4 days** · After A02 A03 A05 A06 A07 · L01 L04 L07 G01 #28 #37

Trace HellForgeAccountSync.cs, HellForgeWarbonds.cs and SquadFingerprint.cs through apply, verified sync, cache and mode changes. Deduplicate concurrent sync. Keep entitlements authoritative, isolate account caches and align Windows, Linux and Bridge gameplay fingerprints.

**Pass when** — Fresh, upgraded, offline and expired sessions give clear results. All owned items in the fixture reopen after restart and switching modes. Unowned items remain locked. Reject gameplay mismatch, permit equivalent cosmetic or tier variants and protect host-only options. Exercise the public 2.3.5 peer against a changed candidate. Verify a clear pre-join rejection and recovery with matching builds.

#### L01a · Transactional install and repair

**P0 · L · 2-4 days** · After A01 A02 A07 · L01 L03 L06 L11 11514

Unify preflight in HellForgeGameplayInstall.cs, ForgeVerifier.cs, ForgeDiskManager.cs and LinuxForgePlan.cs. Stage and verify hashes before switching. Journal ownership and previous good revision. Recheck enabled optional content at launch. Preserve opt-outs and cache roles.

**Pass when** — Test apply twice, cancellation, partial import, stale same-version pack, insufficient space, deleted download, cache relocation, corrupt update and retry. Never remove the sole good copy. Restored profile, settings, mods and previous start all verified on both platforms.

### Wave 2 · Gameplay and sound

#### G01a · Visible arrivals from real sources

**P0 · G · 4-7 days** · After A02 A03 A05 R01 · G07 G08 G09 3839 4532 13423

Inventory Chaos, native, factory, scripted and allied producers. Assign source, generation and passenger IDs from reservation through unload, breach or factory exit. Validate anchors including static portals. For every viewer use conservative visibility. Delay, redirect to a valid source or cancel unsupported visible arrivals. Audit native producers before extending any interception.

**Pass when** — Reconcile requested, dispatched, cancelled, reserved and live counts including suppressed records. No observed bare pop at any active viewer. Verify remote and separated players, cresting a hill, late visibility, destroyed carrier, recycled ID, moved source, vanished factory, interrupted breach and join during unload. Unknown provenance fails the case.

#### G02 · Bounded planning and late arrivals

**P0 · G · 3-5 days** · After G01a R02 · G07 G08 G09 G10 13423

In policy.h and chaos_invasions.c track soft demand independently from hard reservations. Preserve the bounded 60-second solo credit rule until measured. Release hard reservations only on terminal owner confirmation or safe teardown. Use backpressure, cancellation acknowledgements and fair retries. Simulate co-op policy changes separately.

**Pass when** — Replay long stalls, late success, cancellation, duplicate completion, map reset and generation reuse. No double spending or unsafe release. Prove births resume after capacity becomes provably free. If exhaustion cannot recover, report failure explicitly. Preserve co-op authority and player headroom.

#### G03 · Custom death continuity

**P0 · G · 3-5 days** · After A02 A03 R04 · G21 3164 4532 13423

Trace living entity, death animation, template swap, ragdoll or wreck, dismemberment, cleanup request and actual disappearance. Check stock and custom death policy in faster-corpse-cleanup/src/corpse_cleanup.c. Repair missing template dependencies before changing age thresholds. Protect living and recycled identities.

**Pass when** — Film MagnaGuard, Cyborg, custom Bugs and stock controls at close and far range in both modes. Log state and renderer time per ID. No unexplained early vanish or live removal. Check host toggle, default 15 s and theater 20 s from queue entry, authorized special deaths, pressure and restoration. Measure cost against R04.

#### G04 · Current Monte Carlo model

**P0 · G · 3-5 days** · After G02 R04 A06 · G07 G08 G09 10909 11084 11577

Build a seeded driver wrapping the compiled shipping planner and transport outcomes. Port or reconstruct the eight historical bands, replay prior seeds, then expand to the matrix below. Track live counts, pending work, physical delay, cancellations, per-viewer quiet intervals and requested versus actual species. Store worst seeds as tests. Any reconstructed bands are a new baseline. Only compare to 0.5.50 if original source, band definitions, sampling rules and seeds are verified.

**Pass when** — Report build identity, seeds and distributions for both modes. Distinguish cumulative births from living ratios. No impossible arrivals, capacity violations, permanent starvation with free slots or irreconcilable accounting. Validate predictions against withheld live missions before tuning.

#### G05 · Pressure and variety

**P0 · G · 3-6 days** · After G04 G03 R05 A06 A05 · G07 G08 G09 G11 3164 3216 11577

Tune spool and grace, rotation, transport cadence, breach size, outer swarms and walking AI budgets independently. Keep the D11-scale map. Protect nearby pressure around each player and clustered or split squads. Limit allied crowding and reserve room for rare eligible types. Preserve opt-outs and avoid simply increasing total actors.

**Pass when** — Compare current and proposed policy on paired seeds and live sessions. Meet pressure and frame budgets below. Every eligible faction can recur after the opening and a second mission. Report species, deaths, time to first contact, p95 lulls and denial reasons per player. Verify 50/25/25 and alternate 80/10/10 separately. Track cancellations by producer and failure reason. In normal service require placement-only cancellations under 5% of eligible attempts over at least 200 attempts per mode. Keep legitimate transport losses separate.

#### C01 · HMG and missing combat sounds

**P0 · C · 3-5 days** · After R07 A03 A05 A06 · G33 G34 10909 11084 11218 11577

Map the DC-15A request to the actual DC-15LE Heavy Repeater MG-206 slot before renaming. Preserve the five matched 200 ms variants. Compare current and alternate mixes at equal playback levels. Exercise player slots, reloads, SEAF, sentries, impact, air, orbital, radio and simultaneous emitters separately.

**Pass when** — Follow the listening protocol below on both packs. Include quiet and crowded scenes, distance, stop tails and transition back to ship. Save comparisons for subjective approval. Establish intended ownership of the separate 223 ms asset before calling it missing. No unexplained silent triggers or return to unintended stock audio.

#### C02 · FX-12 relay and Empire dome

**P0 · C · 2-4 days** · After R07 A03 A05 A06 · 4532 11641 13423

Select via actual briefing, assert type 22 and the live relay label, retain the personal pack as negative control. Compare both packs with native and known-good audio. Split activation, continuous loop, impact and end events. Scope the crimson Empire material to that mode and preserve blue Clones.

**Pass when** — Require visible inbound, active dome and cooldown plus independent evidence for every claimed phase, with no fades attributed to shutdown without an observed end. Include natural expiration and impact under load, inside/outside positions and repeat after switching packs. Record Empire color in daylight and darkness.

#### G06 · Readable air warnings

**P1 · G · 2-4 days** · After G01a R05 · G14 10916 11084 11099 11577

Use chaos_native_beacon.h, air_notifications.h and the Air Wing integration to tie each run to a real grounded player-style marker. Correlate red or blue beam, HUD, owner, inbound time and cancellation. Do not change the separate surprise orbital policy.

**Pass when** — Local and remote viewers see one appropriate warning per eligible approach and none after cancellation. Verify terrain, weather, direct player throws, reinforce and same-frame competing calls. Count visible warnings, not only intercepted beacons.

#### G07 · Sentries and Guard Dog

**P1 · G · 3-5 days** · After G01a A03 · G17 G18 3164

Separate drop, pickup, deployment, targeting, effect origin, impact, attribution and recall. Compare stock and opted-in companion behavior. Check sentry mounts, AT-TE autonomous fire, HMG emplacement, nearby SEAF and Guard Dog Rover as independent actors.

**Pass when** — Use stationary and moving targets, obstruction, empty area, allied crossing, owner death and redeploy. Confirm visible beam origin, expected target damage and correct kill attribution. Normal ally rules and player credit must remain intact. A delivery or nearby kill alone fails proof.

#### G08 · Movement compatibility

**P1 · R · 1-3 days** · After A03 R06 · G42 11641

Trace Vanilla Plus support for the current avatar and mission lifecycle. Isolate the failing feature for unsupported variants, reset valid retry state, preserve genuine errors and leave Match Your Colors disabled as requested.

**Pass when** — Verify enter, move and exit shallow water, then second mission and mode switch. Test supported and unsupported avatars on Windows and Proton. No silent permanent disable after repeated events or unrelated armor recoloring.

#### Q01 · Crash and progression matrix

**P0 · Q · 5-9 days** · After A05 A06 R01 R02 R03 R04 R05 R06 R08 L01a · G10 G11 G12 G38 G41 L05 L07 L08 #28 #37 #43 #44 #45 #46 #49 #50 #51 #52 #53

Run the full role and phase protocol below. Include Linux ship join, late mission join, city generation, sudden departure, host exit after return, swap pressure, post-crash re-entry and ordinary rewards. Preserve issue-by-issue reproduction records.

**Pass when** — For every report list baseline, candidate, actual machines, trials and outcome. Apply the intermittent-failure rule and carry any exception explicitly. No observed critical regression, forced quit presented as normal, stale wait, missing reward or missing platform. Keep closed issues as controls. No issue is closed by this plan.

#### Q02r · Independent stability repair route

**P0 · Q · 4-8 days** · After Q01 A04 A07 · G10 G12 G38 G41 L05

For an optional early repair, integrate only A07-approved fixes on the verified published base. Require ordinary audio smoke controls on unchanged packs and the complete Q01 and R04 matrix on the final hashes. Allocate 2–4 of these days for a standalone deterministic adapter compiled against the 2.3.5 policy and its repair candidate. Use existing compatible simulation code if verified, otherwise implement the minimal replay input, RNG and output capture on this branch. Do not depend on G04. Compare 1,800 paired seeds on the base and repair with identical inputs and random streams. Check arrivals, shares, cancellations and quiet intervals in ordinary play as well as migration recovery.

**Pass when** — Require same-build repeatability and an intentionally changed fixture that fails comparison. An unavailable adapter blocks the repair. No unclassified gameplay delta. Under normal conditions require identical decisions for replayed identical state. Where timing inherently varies, require median share changes at most 2 percentage points and p95 delay changes at most 5% against baseline with no lost arrivals or new stalls. Any intentional density change, failed neutrality or changed audio disqualifies this minimal route. Replan it as the stable route or explicitly expand prerequisites and re-estimate.

#### Q03r · Repair packaging and rollback

**P0 · L · 1-3 days** · After Q02r · L03 L06 L11 L12 L13

Apply the identical Q03 packaging, compatibility, skipped setup, staged download and rollback protocol to the separate repair set. Select a distinct available patch version and immutable catalog if publishing is later approved. Do not switch the full candidate feed.

**Pass when** — Accept only the tested Q02r manifest. Reject any excluded feature entering the package through an indirect dependency, then pass the repair packet to Q04r. There is no dependency on the full route.

#### Q04r · Repair release decision

**P0 · Q · 1-2 days** · After Q03r · L12 L13

Reconcile actual hashes, named signers, all incident results, in-scope requirements and exclusions. Record exceptions and rollback owners. Verify no missing stage or mixed-build result. Reconcile all inherited checks with scope marked per gate, including unsupported Empire hulls, all prototypes and deferred decisions.

**Pass when** — A signer independent of Q and the release owner review the packet. Only the declared repair can receive a go decision. List unverified, excluded and unimplemented requests in plain language. Never imply full qualification. Any mismatch holds the release.

### Wave 3 · World and presentation

#### W01 · Friendly and hostile air runs

**P1 · G · 3-6 days** · After G06 G05 · G14 3216 4532 10916

Trace the Air Wing package, actor leases and per-run payload from approach through exit. Preserve residency across camera and LOD changes. Rotate eligible friendly and hostile aircraft, verify model and faction selection, and release leases on abort or teardown.

**Pass when** — Observe ARC-170, Y-wing, LAAT and hostile Vulture or equivalent supported variants across both modes. Track bank, model, payload, warning, visible climb-out and cleanup. No unexplained mid-run disappearance or stale marker on remote clients.

#### W02 · Transport loss and extraction

**P1 · G · 3-5 days** · After G01a R02 · 4532 4579 11084 G31

In heavy-seaf-presence/src/seaf_laat_combat.h separate combat transport life from extraction. Keep combat LAATs damageable on approach and after cargo release. Resolve manifest exactly once and use supported falling, impact and wreck states. Repair Lambda center, middle mesh, animation, wing, collision, doors and ramp alignment separately.

**Pass when** — Prove player-caused and scripted losses before and after unload with both peers observing. No duplicate passengers or stranded objectives. Extraction remains usable. Film Lambda approach, landing on uneven terrain, boarding, takeoff and completed debrief.

#### W03 · Fleet continuity and visible broadsides

**P1 · G · 4-7 days** · After G05 R04 · G13 4532 10909

In cis-fleet/src/cis_fleet.lua separate ship identity from mesh variants. Preserve Venator, Providence and Lucrehulk variety, opposing broadsides and bounded effects. Support both pack-specific origin providers.

**Pass when** — Validate bridge, surface, arrival, travel, abort and return, both droid selections, real visible instances and no duplicates or stale transforms. Preserve accepted ship-relative drift unless it causes a measured defect.

#### W04 · Hull-linked surprise orbitals

**P1 · G · 3-5 days** · After W03 G06 · 4532 4579 11099

For each pack resolve friendly and hostile visible ship identity, generation and current transform at dispatch. Remove fixed-origin fallback for hull-dependent strikes. Revalidate through movement and cancel if the source disappears. Keep the separate surprise policy and record any existing short notice.

**Pass when** — Match the rendered origin to the visible hull on both clients. Include moving ships, missing fleet, stale transform and Empire with no CIS module. No ground beam for these events. If Empire lacks an origin provider, suppress that event and keep the request open.

#### W05 · AT-TE cockpit and autonomous support

**P1 · G · 3-6 days** · After G07 R04 · G15 G16 3216

Isolate Titanfall-style HUD activation to the correct rider and vehicle. Preserve opaque exterior and accessible fallback. Separate automated support from the visible pilot experiment.

**Pass when** — Board, move, fire, exit, die, switch seats and redeploy. Verify HUD readouts, toggle, terrain contact, salvos and no false HUD on AT-ST, FRV or extraction craft.

#### W06 · AT-ST final pass

**P1 · G · 2-4 days** · After A03 R04 · G28 G29 G30 13423

Preserve shared leg pivots, higher seat and mounted camera handoff in empire-atst-writer, empire-camera-pullback and titanfall-walker-hud. Validate visual emitter placement against the cab and repair per-model wreck mesh, pivot and fragment handoff.

**Pass when** — Repeat all four model variants across five tiers. Sweep gait, maximum extension, slopes, aim, fast fire, high frame rates, destruction, ragdoll and exit. Require hubs within measured radius, no detached legs, low flashes, seat clipping, missing limbs or persistent camera overrides. Collect ordinary rear and diagnostic side views.

#### C03 · Voices and event coverage

**P1 · C · 2-4 days** · After R07 A04 A06 · G33 G34 3216

Build a per-mode line list for SEAF, Imperial, Vader, Stormtrooper, commander and RC voices. Remove obsolete Death Trooper picker entries and stale references. Review phonetics, substitutions, gain and intended silent branches with the actual emitted line.

**Pass when** — Audit every changed ID and listen to each reported line plus a stratified sample of unaffected lines. No wrong mode, missing line, unexpected stock fallback or repeated clipping. Check preview, mission, radio overlap and restart.

#### C04 · Salute and character cues

**P2 · C · 2-4 days** · After R07 A04 · G25 G37 3164

Gate the greeting on a verified reciprocal Empire Stormtrooper salute with a shared cooldown. Keep silent on uncertain identity. Bind the existing authorized Yoda death cue only to the intended variant.

**Pass when** — Confirm one greeting per valid pair across clients and exactly one Yoda cue on the intended death. Negative cases include Clones, stim, reload, one salute, normal death, dismemberment without death and repeat triggers. Missing permission or reliable actor identity keeps the trigger off and the request open.

#### C05 · Atmospheric effects and E-Web

**P2 · C · 2-4 days** · After A04 · G27 11641

Audit material, palette and particle ownership across Empire patches, weather and tier winners. Give the E-Web a distinct effect reference instead of changing a shared TIE or Star Destroyer particle. Preserve green ship beams and the intended Empire dome variant.

**Pass when** — Matched frames before, inside and after Bug clouds, smoke and storms at day and night. Red E-Web only, steady green turbolasers, no disappearing effects, cross-pack bleed or unintended vehicle changes.

#### C06 · Armor, model and selector integrity

**P2 · C · 3-5 days** · After A03 · G19 G20 G26 G37 11641

Enumerate garment and skeleton dependencies per tier. Check Scorch, Fixer, Sev, parade helmets, capes, K-2SO eyes, power, arms and attachments. Preserve compact LEGO proportions and repair breakup mappings. Keep armor matching off. Preserve mixed droid/bot and Covenant/Illuminate defaults and explicit user overrides.

**Pass when** — Catalog scan including all 79 compact garments. Film representative body types during preview, reload, running, death, dismemberment and distance changes. No missing power, stretching, popping or lost preferences on upgrade.

#### C07 · Preview framing and melee

**P2 · C · 2-4 days** · After A03 · G03 G22

Separate selector framing from world scale and check grip, attachments and visual origin on current assets. Validate dedicated-melee-slot registration on city and outdoor transitions.

**Pass when** — Compare primary, secondary and throwable previews against equipped scale. Run every supported melee class in both terrains, including swap-back. No purple placeholders, detached pieces or wrong culling.

#### C08 · Descriptions, Gonk and Death Star

**P2 · C · 2-4 days** · After R06 · G05 G23 G24 G32 11218

Rebuild the localization inventory from active catalog keys. Review the earlier 44 unmapped entries of 337 and unchanged names. Preserve original item names in descriptions, document the HMG naming decision, align Gonk prompt and model, and trace Empire DSS substitutions through map, actions, bridge, model and voice.

**Pass when** — No unexplained missing keys. Verify every exception and representative runtime text, Gonk interaction and effect, Empire presentation and unchanged Regular and Clones routes. Text coverage alone cannot close a model or voice request.

#### C09 · Intro and owned-page regressions

**P2 · C · 1-3 days** · After R07 R08 · G01 G02 G43 G44

Scope timed caption suppression to the custom Venator film. Keep ordinary subtitles and native page-number styling. Verify the launcher uses the right movie, caption and audio winner after mode switches and account refresh.

**Pass when** — Play the full 76-second Venator film and the complete Empire intro with sound. Test skip, restart, switching through Regular and back, no stray recruitment text over either variant and normal dialogue subtitles in all three modes. Reopen all 16 owned premium pages in the known fixture and confirm locked pages stay locked.

#### L02a · Launcher experience and integrations

**P1 · L · 2-4 days** · After R03 R08 L01a · L01 L02 L04 L07 L08 L09 L10

Exercise first-run, mode transitions, tier recommendations, diagnostics and conflict messages. Cover high DPI, keyboard, accessibility, mute persistence, changelog and tactical text. Test tray, presence and dashboard with configured test endpoints or offline fixtures. Preserve independent Linux edition identities.

**Pass when** — Readable layouts and focus order at 100, 150 and 200 percent. No unwanted tier, hidden crash or duplicate launch. Absent optional services never block play. Mark real configured integrations unverified until exercised with authorization.

### Wave 4 · Release staging

#### Q02 · Integrated acceptance

**P0 · Q · 3-6 days** · After Q01 G05 C01 C02 A07 G08 W01 W02 W04 W05 W06 C03 C04 C05 C06 C07 C08 C09 L02a · G04 G05 G06 G07 G08 G09 G10 G11 G12 G21 G34 G41 13423

Assemble the exact scoped combination. Include all selected optional rows as additional dependencies. Re-run critical functional, multiplayer, balance, audio and endurance cases against that build. Use separate sessions for scripted diagnostics and ordinary end-to-end results. Run all R04 endurance cells on this exact integrated build, including air, fleet, visual and balance changes in scope. Re-run every Q01 cell on the final release hashes, including all 96 departures, controls, three-player transitions and applicable extra statistical trials.

**Pass when** — Pass paired upgrade and clean-install journeys, full operations, transitions and blind review of sampled clips. Every finding links to a test result. Any code, pack or activation change invalidates affected evidence and reruns integration before approval.

#### Q03 · Package and stage release

**P0 · L · 2-4 days** · After Q02 · L03 L06 L11 L12 L13 11514 12501 12547 12594 13337 13341 13348

Build from clean checkout. Version gameplay and affected packs together. Validate Windows, Linux Forge and Bridge parity, installable layouts, permissions, signing status, feeds, asset URLs, archives and checksum files. Run forge-readiness, forge-packages, linux-launcher and nightly-link-check equivalents.

**Pass when** — Independently install from empty cache, upgrade from public 2.3.5, repair, roll back and relaunch. Verify staged dependencies before manifest promotion. Record unsigned artifacts and signing decision. Keep previous downloads reachable. No auto-publication. Skip Set up selected mode on upgrade and confirm stale content is detected before launch. Reject any shipped delta missing from A07 evidence. Require Q02 for this route even after a successful repair release.

#### Q04 · Full-build release decision

**P0 · Q · 1-3 days** · After Q03 · G01-G44 L01-L13

Reconcile all 57 gates and user requests to the signed scope and report exclusions automatically. Verify Q02 and Q03 ran on the full combination after optional rows landed. Verify configured workflows. Include explicit W04 missing Empire origins and prototype status even if their defaults are off.

**Pass when** — Every supported row passes for the stable milestone. A blocked noncritical row requires an explicitly reduced release and remains open. Display prototype, deferred and owner-exception items separately. Never report all requests delivered while any is outstanding. Reconcile using the same scope-aware sign-off rule as Q04r. G35 and G36 are exclusively prototype gates.

### Wave 5 · Separate decisions

#### X01 · Double stratagem experiment

**Deferred · G · 2-5 days** · After Q02 · G39

Document the choice between slots, charges or uses. Prototype each in an isolated ruleset after the intended meaning is selected, default off. Keep D10 and lower unchanged. Review UI limits, input, replication, capacity and cooldowns separately.

**Pass when** — No stable flag before explicit direction. Repeat balance simulations and mixed-peer mismatch tests. Confirm both D11 and D12, saves and rollback. Reject incompatible clients without altering regular saves.

#### X02 · Upstream compatibility study

**Deferred · R · 3-7 days** · After Q02 · 1779 1932 13311 13324

Inventory newer base-game content and HellForge 0.6 availability locally at execution time. Compare supported SDKs, schemas, resource and content IDs, save compatibility, lifecycle behavior and launcher contracts on a separate branch. Test one variable at a time where supported. Never assume the combination exists. If upstream drift blocks even baseline testing, A01 may open an isolated read-only compatibility assessment early. Defer migration work until the repair gate or a separate owner decision. On a repair-only schedule Q02r may substitute for Q02 after runtime staffing is free.

**Pass when** — Produce an adopt, defer or reject report per change, with actual versions, benefits, blocked interfaces and migration risks. No adoption without the complete gate matrix, clean install, profile-copy migration and rollback. Porting effort is estimated separately after discovery.

#### W03b · Acclamator trial

**Prototype · G · 2-4 days** · After W03 · G13 4532

Reproduce the historical duplicate and the current fleet test exclusion. Add a deduplicated supported variant behind an isolated switch with an asset manifest maintained by C.

**Pass when** — Exactly one intended instance, valid per-mode ownership, bounded traffic, travel reset and no duplicate across both droid modes. Otherwise OFF-OPEN.

#### W05b · Visible clone pilot

**Prototype · G · 2-5 days** · After W05 · G15

Prototype a driver on supported seat and animation contracts, with separate checks for terrain and exit. C supplies compatible authorized rig assets.

**Pass when** — An observer sees synchronized seating, motion and exit with no orphan after destruction. Autonomous salvos alone cannot pass. Otherwise OFF-OPEN.

#### C04b · FRV hover audio

**Prototype · C · 2-4 days** · After C04 · G35

Revalidate the previously isolated propulsion trial, map idle, acceleration, coast, reverse, stopping, boarding and destruction. Separate two simultaneous vehicles from other effects.

**Pass when** — Record all transitions and two-vehicle playback with no unrelated engine changes. Without approved inputs and verified routing keep the existing mix and report OFF-OPEN.

#### C07b · Megaphone and stud trial

**Prototype · C · 2-4 days** · After C07 · G36 3773

C inventories the compatible user-provided assets and prior P-19 preview. Revalidate the requested silhouette, framing, grip, attachment and visual effects without promoting an unverified trial model.

**Pass when** — Selector, equipped, movement and effect checks pass in both packs where supported. A grip-only result fails. Missing assets or incompatible rights leave this OFF-OPEN.

## Test protocols and proposed thresholds

These are proposed starting criteria, not measurements or prior approvals. Freeze tolerances against the baseline before tuning. Record any later revision with rationale, reviewer and new run IDs. A missing platform, missing case or absent control produces BLOCKED. A wrong fixture produces INVALID. A product defect produces FAIL. Only completed runs with linked evidence produce PASS. Keep historical failures and retries separate. A release-critical result other than PASS holds the candidate. The exception policy below covers only a documented change of scope.

### Evidence contract and automation

Keep the machine-readable case registry in tools/forge-lab with the new runner. Store outputs outside the checkout under a unique build/run/client directory. Record case ID, scenario, seed, participant role, machine tier, timestamps, commit, component hashes, game and loader versions, settings snapshot hashes, fixture validity, expected and observed values, pass rule, linked evidence hashes, cleanup result, review owner and verdict. Redact tokens and account identifiers. Retain local recordings and source assets outside distributable bundles.

| When | Automated work | Human or interactive work |
|---|---|---|
| Every change | Build relevant native tests and .NET projects. Run fixture checks, negative controls, catalog drift and affected deterministic seeds. | Inspect the smallest failing case. Review sources of new exceptions. |
| Each integration | Build all launchers, Bridge and native modules. Run Python, C/C++ and Lua suites, package verification, all selector and tier combinations and deterministic scenarios. | One isolated operator performs short affected checks. Stop on focus loss. |
| Nightly or before a candidate | Run full seeded comparisons, long synthetic failures, packaging, link checks and recovery drills. No automatic foreground use on a shared desktop. | Dedicated labs run multi-PC and endurance protocols. Compare test and public baselines. |
| Release candidate | Generate immutable evidence manifest, unresolved list and old/new results by gate. | Clean install, upgrade and rollback drill. Play an ordinary operation to rewards in each required cell. Independent QA signs the exact hashes. |

Start with the existing tools from the repository root. Run python tools/test-qa-d12-session.py, then python tools/qa-d12-session.py PATH_TO_COMPLETED_SESSION for a qualifying default, three-faction smoke session. Run tools/forge-lab/test_holistic_qa.py and test_mission_driver.py using their configured lab environment. Follow the pinned .github/workflows recipes for builds and staging. The proposed case registry and simulation adapter are deliverables. They are not present-day commands. Do not treat a synthetic pass as a live run.

### Platform and campaign matrix

1. Run solo Windows and native Linux with Proton separately for Clones and Empire. Complete D11 and D12 operations on each platform and pack, eight cells minimum. Include city and outdoor coverage per pack and difficulty, one regular lower-difficulty control per platform, a Commando abandon to normal transition, extraction, debrief, restart and a second mission in the same process. Use genuine accounts and separate profiles. No synthetic reward claims.
2. Use separate machines for Windows host with Linux joiner, Linux host with Windows joiner, Windows/Windows control and Linux/Linux. Run both packs. Test a new join, joining a busy ship and late entry. Swap the affected client between host and joiner. Include one three-player split-squad run per pack with an observer surviving migration.
3. For each pair and pack run the four departure phases in R02 three times on D12, alternating graceful and abrupt exits. Require both exit modes in every cell. This gives 96 planned departures before additional repros. Include one clean no-departure operation per pair and pack. Record lobby epoch, loadout, synchronized traces, exit reason and survival through two subsequent state transitions. After migration the survivor must complete one player-originated action and successfully start another mission. If a transition is unsupported, verify the documented safe return and record the product gap.
4. Group failures by phase. Issue #49 and the second symptom of #52 cover ship joins. #52 also covers the earlier joiner crash. #50 and #51 cover lobby closure after return in both packs. #53 covers in-mission departure. #43, #45 and #46 separate memory pressure from takeover. #44 covers stale launch waiting. #28 and #37 are closed regression cases. Any candidate recurrence blocks promotion. A small clean sample is not a reliability guarantee.

### Intermittent failures and exceptions

For each signature and role define a repeatable trigger first, including realistic timing variation, recorded disconnect timing, bounded simulated callback delays or a representative low-memory lab profile. Verify the same failure signature on the selected base. Keep induced stress and ordinary runs separate. Never induce destructive system-wide pressure. Freeze trigger, trial cap and environment in A06 before measuring the candidate. Start with 20 fresh independent baseline attempts on the affected configuration, include the affected public revision if available, and record k failures in N trials. Never pool incompatible causes or different roles. If k is positive, use a conservative one-sided 95% lower binomial bound p on the baseline recurrence rate. Require zero candidate failures in at least the smallest n with (1 − p) raised to n less than 0.05 and no fewer than the matrix minimum. Document p, n, trial grouping and achieved count. The rule tests recurrence at the baseline rate. It cannot prove that failure is impossible. Use independent fresh launches for the statistical count. Correlated repeats are supplemental evidence only.

Cap additional statistical qualification at 60 candidate launches per signature and configuration. Do not reduce the independent functional matrix. If n exceeds 60, try one stronger representative trigger with a new predeclared 20-attempt baseline and independent controls. If the failure never reproduces, mark UNREPRODUCED. If n still exceeds 60, record INCONCLUSIVE and hold the affected scope. Sixty clean trials give an upper one-sided 95% rate near 4.9% under independence, not proof of a rarer fix. Missing platforms are BLOCKED. No result is converted into a pass. A critical unresolved case holds the build. The release owner may narrow scope in writing for a pre-existing, isolated issue only after documenting affected configurations, user impact, monitoring and rollback criteria. It must remain listed, never counted as fixed. No exception for observed candidate crashes, progression corruption, unverified required platforms or a newly introduced regression.

### Balance, rendering and endurance

- Freeze the historic 900-seed comparisons where fixtures exist. Add 2 packs × 2 difficulty rules × 3 native factions × 2 terrain types × 3 player counts (1, 2, 4) × 25 seeds = 1,800 base simulations per build. Use the same random streams for paired builds. Separately inject blocked landing, loss before and after unload, delayed callback past 60 seconds, duplicate events, full pool, rapid transition, migration and split viewers. Compare both ratio presets on eligible D12 cells. A synthetic policy harness cannot prove rendered behavior.
- Report distributions per scenario, including outliers. Inspect live actors separately from virtual, queued and reserved counts. Start with a proposed target of median live share within 10 percentage points of the active preset over 5-minute steady windows, where at least 30 relevant actors are alive. Record all low-count windows separately. Exclude scripted pauses and configured grace from the pressure metric only. No eligible faction absent for more than 120 seconds with demand and free capacity. Proposed first contact within 45 seconds of grace ending and p95 active combat lull under 60 seconds. Compare rare species, nearest threat, lethal pressure, objective completion and casualty rate to matched player feedback. No dense-but-unplayable tuning by count alone.
- Hold back at least eight real sessions per pack, covering both terrains, from calibration. Use at least 200 independent contact intervals per pack, resample whole sessions for a 95% interval, preserve terrain breakdowns and collect additional sessions when tails are too uncertain. Do not pass an undersampled p95. Compare predictions with observed p50 and p95 pressure and arrival delay. Require the interval for relative error to fit within ±20% where the reference is nonzero. For a zero reference require an explicit absolute tolerance in A06. More than 20% deviation requires recalibration or a documented unsupported scenario before trusting the model. Split-player tests require synchronized video and event identity from each viewer. Review all anomalous joins and at least 30 routine arrivals and 10 deaths per target family in each pack where present. Zero unexplained visible bare arrivals and early removals in the reviewed sample. Report the sample size and misses. Even 0/30 independent observations allow about a 9.5% upper one-sided 95% miss rate. Correlated video cannot justify that statistical bound.
- Use matched hardware, resolution, cache warmth and tier. Run three 90-minute soaks per pack and platform covering lighter, recommended and highest supported settings, including at least two consecutive missions each. Add one 120-minute stressed mixed-platform session per pack and one short playability check for each remaining tier. Sample frame times and memory before launch, on ship, during surge, return, a second mission, exit and five minutes later. Retain raw series. Compare Windows private commit and Linux process memory separately from GPU cache and swap.
- Name the same-hardware 2.3.5 reference per cell when it is healthy. Otherwise use the last demonstrably healthy pinned build or a matched unmodified control with justification. Missing valid references block comparative claims. Provisional budget against a matched stable reference is at most 10% worse p95 and 15% worse p99 frame time, with no sustained 1 FPS, rendering smear or freeze. Flag private-memory growth above 256 MiB/hour after a 15-minute warmup or more than 10% additional retained private memory at matched post-return points. Repeat flagged runs. Reject repeated exceedance or any unexplained growth. Five minutes after exit require no owned orphan and at most 512 MiB excess non-reclaimable system memory versus matched idle controls after subtracting documented unrelated activity. Track driver allocations separately. A noisy background makes the case invalid until isolated. Reject unexplained sustained growth, pool exhaustion or a crash even if the public baseline also fails. Collect before/after data per change. Never average away a failing cell.

### Audio and art protocol

For each reported event record the actual selected item and variant, one quiet positive trigger, a nearby wrong-item or no-trigger negative and a crowded trigger, at least three repetitions per sound and condition on the reference tier in each applicable pack. Repeat live critical events on Proton, then an additional low and high tier smoke. Validate the capture route on each OS with an unrelated tone. Use an isolated game stream or dedicated isolated audio endpoint. A desktop mix, silent route or unclear source fails the fixture.

Compare normalized correlation with the exact deployed media, a reversed control, a wrong-event clip and a pre-trigger section at matching sample rates. Set a per-event decision threshold using known positives and negatives before testing the candidate. Log timing, repeats, peak, clipping, dropouts, channel and any pitch search. Correlation alone cannot prove subjective mix quality. Randomized or highly transformed sounds need synchronized visual evidence and independent listening or remain inconclusive. Keep the original HMG 41–47 and 87–90 second windows, the FX-12 pack-only first 23 seconds and the relay matches near 35.6 and 39.7–47.7 seconds as controls. Match gain for preference comparisons and retain original levels.

For art, capture the same pose, camera, light and distance before and after. Include native views alongside diagnostic orbits. Check texture dependencies, clipping, visibility, tint and motion over several frames. Use fixed masks for geometry comparisons and an independent reviewer for ambiguous effects. A successful build or an asset path cannot close a visual item.

## Integration and rollback

- Keep isolated toggles for scheduler policy, air, fleet, walkers and experimental visuals. Any gameplay-affecting difference must enter squad identity. Host options must replicate or reject incompatible peers. Diagnostic-only switches default off. Track asset ownership by mode and tier. A failed candidate restores the entire compatible catalog and pack set together.
- After each merge run the smallest negative/positive pair, then the component suite, then the combined matrix. Never mix evidence between release hashes without recording why a case is unaffected. Changes to shared loaders, state ownership or gameplay identity require rerunning both packs. A new artifact after sign-off reopens the affected cases.
- Use staging manifests and verify dependencies, hashes and rollback on both platforms before any production action. Keep the last verified 2.3.5 feed and installer, profile copies and compatible save schema. If an upgrade would make a save irreversible, block automatic rollout and test migration on copies first.
- A crash during migration, progression corruption, invisible mass spawns, widespread missing audio, unbounded memory or broken update chain stops the rollout. Freeze promotion, retain incident evidence, restore previous compatible manifests and binaries through the tested rollback route, verify both launchers and one real mission, then reopen the failing case. Never overwrite live progression with a stale QA snapshot.
- Release packet includes per-row status, evidence links, exceptions, rollback owner, build IDs, known issues, test machines, published dependency list, approvals and user-facing notes. No issue writes, uploads or feed changes are part of this planning task.
