# Offline gameplay log acceptance checklist

`tools/forge-lab/audit_dec04_acceptance.py` is a small saved-log analyzer, reusing `session_report.native_crashes`. It performs no game control/probes, package changes or asset hashing. Its machine-readable reports deliberately keep `releaseQualified=false`: logs cannot certify art, perceived audio, extraction success or joiner notice rendering.

```powershell
uv run python tools/forge-lab/audit_dec04_acceptance.py <HellForge-session-directory> --difficulty 12 --expected-version 0.5.28 --minimum-seconds 600 --out <new-report.json>
uv run python tools/forge-lab/test_audit_dec04_acceptance.py
```

Difficulty is explicitly caller-supplied, not independently recovered from a screenshot. The ten-minute floor is configurable analysis scaffolding, not a claim that ten minutes completes the user's full QA objective. No log-output absence is converted into feature acceptance.

## Measurable gates and unknowns

- Require `CHAOS_INIT` to match the exact `--expected-version` taken independently from the owned QA plan. Never infer the expected candidate from its own log. The Python API returns `unknown` when no expectation is supplied; the CLI requires an explicit value. A matching string does not replace ZIP/DLL hash verification. Keep earlier candidate evidence separate.
- Population: D12 applies these checks by default. For independently verified normal Clone Wars D1–D11, pass `--normal-clone-wars`; without that explicit scope, those normal-mode gates remain not applicable. Require at least three mature samples with at least 100 recognized ground descriptors after a 30-second warm-up, and at least 120 continuous mature census seconds for ratio evidence. At least 80% of mature samples and each of the final three samples must place primary faction within 80% ±5 percentage points and each foreign faction within 10% ±5 points. A separate `longPopulationCensus` gate requires the configured census floor; `longTheaterCensus` remains D12-only. Census gaps over 45 seconds break continuous coverage, preventing disconnected missions/snapshots from masquerading as a long run. Heavy-row coverage applies to D12 and explicitly scoped normal D7+; low-difficulty infantry tests cannot qualify that gate.
- Species report uses peak actual logged counts by roster row. Required challenging evidence currently includes Bots Factory Strider 33 / Vox Engine 56; Bugs Bile Titan 17 / Impaler 28; Illuminate Harvester 1 / Veracitor 27 / Gatekeeper 28. Missing observations are marked insufficient, not proof their authored row is broken. Full per-row peaks and `CHAOS_HEAVY_UNAVAILABLE` package-closure warnings remain available. Native heavy residency rejections at the final queue recheck are not individually logged, so no warnings does not prove every heavy package loaded.
- Air: require API acceptance for all eight friendly profiles on D11/D12; keep DONE, REQUESTED, QUEUED and WAITING distinct. Track exact run/profile/step/kind/type WAITING keys and later acceptance; refusal/expiration fails the retry evidence gate. REQUESTED/QUEUED never mean execution or impact. Log sampling and one-log-per-wait behavior can leave unknowns. All actual model/payload matching remains a visual gate.
- Reclamation: report claimed aggregate emergency distance and walking pressure; flag any logged threshold below 260 m. Per-entity nearest-player distance/age is not emitted by current logs, so absence of a near-deletion line cannot certify no nearby disappearance. `CHAOS_PRUNE_*` is tracker bookkeeping, not destruction evidence.
- LAAT: require at least one cargo-release arrival and one shootdown; report exact cohorts/entities/HP/synthetic damage. Reject extraction Pelican resource enrollment. This verifies mixed mechanical outcomes, not indefinite troop persistence or extraction boarding.
- Require owned package release counts to balance with retained=0 when cleanup logs exist. Record mission/faction budget-stop reasons without treating an intended governor stop as a fault.
- Current .25 logs do not record notice send/receive/display. Host/joiner overlay and migration observation therefore remain manual/unknown. Native crash scans are exact and exclude ordinary `corpse freeze` counters. The report separately retains game-clock-freeze lines, matched unsupported explosion/projectile warnings and raw runner exit fields; absence of a native crash line is not a clean-exit conclusion.

Four synthetic negative-control tests pass: sparse snapshots cannot pass duration, WAITING is not accepted before retry, REQUESTED is not DONE/impact, expired/95 m shedding cannot pass, and D1 does not qualify D12. (The WAITING control includes multiple assertions.)

## Prior-run validation

- First short D12 (`dec03-playtest-01`, .23): `acceptance-audit-02.json` in that directory. Candidate-version gate fails; continuous census span **179.579 s** is insufficient for long QA. Composition evidence itself is positive: ten mature samples, 90% within target tolerance; final sample **319 Bugs / 44 Bots / 44 Squids**, 78.38% / 10.81% / 10.81%. Vox Engine and Bile Titan were not observed in the per-row census. Eight-profile runtime coverage is insufficient and notices/near deletion remain unknown. **Not release-qualified.**
- D1 functional .25 (`dec04-functional-01`): matching `acceptance-audit-02.json`. Candidate, native-fault scan, mixed LAAT outcomes, extraction non-enrollment and package cleanup show positive evidence. D12 ratio/species/duration/air gates are explicitly not applicable; notice/near deletion remain unknown. This D1 cannot qualify the expanded D12 theater. **Not release-qualified.** Earlier `-01` snapshots remain preserved.

## Source and asset release boundaries

Current source retains the 560 walking-AI hard ceiling, 256 descriptor reserve, director stop/resume 480/430, 14-slot background reserve, frame-paced queue and all-peer foreign package barrier. Added heavy rows are D7+ and limited to one added row per six-unit ground batch. Transport/immediate fallback draws stay infantry-only. Both surge and virtual promotion account for mission budget; D1's logged mission-budget stop after 36 spawned units is expected configuration behavior. Source-level eligibility is not actual species/render acceptance.

The latest asset ledger additionally lists **textured06** fleet art and **neutral02** AT-TE material trials. They have not acquired blanket acceptance merely because prior refined03 artifacts passed structure checks. Textured06 needs actual same-lighting comparison against neighboring native capitals; neutral02 is still a native-effects holographic material without the original painted armor albedo route and has only a Full-tier trial. Do not substitute a Full triplet across other tiers. Stitching, flight, culling, material/bounds and user art acceptance require the specific candidate's live evidence.

Hyperspace fleet lifecycle remains unresolved; host-local aircraft visuals and actual joiner notices need separate co-op evidence. Empire gameplay updates share the catalog but do not authorize copying the Clone fleet shard into Empire. Preserve released r26/r55 inventories and accepted G36; do not promote unrelated old stud-blaster/FRV partials. FX-12 second-run waveform lifecycle evidence is recorded separately and does not authorize speculative bank changes.

Current managed results, including the pending HUD .2 versus embedded .1 pin mismatch, are in `2026-12-04-managed-r18-results.md`.

## Dec04 closure and sampling review

Root subsequently accepted HUD .2 functionality and neutral02 AT-TE visuals in visuals-02; textured06 fleet art was rejected and textured07 remains pending. The run was D1 equipment QA, with no mission-objective completion claim. Air owns the accepted HUD promotion and managed recheck.

The offline analyser now excludes repeated census timestamps from ratio evidence and records their count; malformed or non-midnight backward chronology prevents composition acceptance. Identical counts at different valid timestamps remain legitimate stable census samples. Existing >45-second continuity breaks still prevent sparse sampling from supplying a long run. Six bounded synthetic tests passed, including a replayed good-ratio tail that previously inflated the in-tolerance fraction and an unchanged, regularly sampled population that correctly retains composition-only acceptance. A composition pass still does not satisfy the ten-minute floor or release qualification. Closed visuals-02 report is `C:/Users/goode/Clonedivers-QA/dec04-visuals-02/acceptance-audit-closed.json`, with all D12 gates not applicable.

A further gap control requires 120 seconds of continuous **mature** census evidence for composition: low-population early continuity cannot qualify a later sparse good-ratio tail. Final targeted result: **7 tests PASS**. No gameplay or package change follows from this offline-analysis correction.

## Normal-mode capacity limitation (before .28 interpretation)

Root's later analyser update requires an explicit owned-plan `--expected-version` and explicit `--normal-clone-wars` to apply composition checks belowD12. It adds `longPopulationCensus`; `longTheaterCensus` remains D12-only. Omitted API version expectation is unknown, not an automatic .25 failure. Root reports ten bounded controls passed in `dec04-acceptance-analyzer-version-scope-tests.log`; old reports remain preserved and `releaseQualified` remains false.

Normal caps are total owned12/per-faction6, not D12 capacities. If recognized foreign ground actors come only from Chaos-owned spawns, combined foreign count is at most12 (less if owned primary units occupy capacity). Exact80/10/10 is possible only up to48primary+6+6=60total. With ±5pp tolerance, `N/(N+12)≤0.85` requires primaryN≤68, yielding at most80total. At the analyser's mature floor100, primary is at least88% even with both foreign caps saturated. Thus a mature100 primary-composition pass is unattainable under these assumptions. Other recognized foreign sources may alter the bound, but their actual presence/ownership must be established; do not assume them.

Retain `primaryComposition=insufficient` and report actual shares honestly. This result is not by itself a .28 rejection, permission to raise caps, or grounds to weaken/report-pass the gate. Assess actual native roster initialization, readiness/deferred-aware deficit decisions, refusal behavior, cap/budget preservation and actual species separately. Periodic15-second census fixes observability; it does not increase population capacity. Full derivation and source distinctions: `2026-12-04-normal-composition-feasibility.md`. No candidate or evaluator changes were made for this assessment.

## Candidate identity and normal-mode scope update

After .27 exposed an ordinary-mission initialization bug, root removed the stale hardcoded .25 identity and added the explicit normal-mode scope described above. New controls check absent/mismatched/matched expected versions, D11 scope and continuous evidence, and low-difficulty missing evidence without pretending heavies are applicable. All **10 tests passed**, saved in `C:/Users/goode/Clonedivers-QA/dec04-acceptance-analyzer-version-scope-tests.log`. Existing historical reports remain unchanged. This analyzer is not in the frozen .07 staging/input source pins and does not modify the installed candidate or turn any log result into release approval.
