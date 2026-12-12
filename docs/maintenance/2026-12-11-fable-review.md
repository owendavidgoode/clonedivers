# Independent review record

**Clonedivers 2.4 · December 11, 2026 · Chicago**

[Implementation plan](2026-12-11-implementation-plan.md) · [Requirements and evidence](2026-12-11-feature-requests.md)

Claude Code CLI 2.1.345 performed the reviews in print mode with model claude-fable-5-2. Each successful response reported that model in modelUsage. The reviewer received the plan and a request index for the first review, followed by the previous critique and a complete updated draft for each recheck. Built-in tools, MCP servers and session persistence were disabled. No repository write access was needed by the reviewer. The review concerns planning. It does not verify source behavior, hardware availability or a release.

## Decisions

- **First full review — revise.** Fable found no missing shortlist owner but flagged the release path, capacity assumptions, weak tests and ambiguous unsupported work.
- **Second review — start evidence and reproduction only.** Fable found the ten first-round points substantively addressed. It identified nine remaining corrections. Its 17-row repair estimate describes the intermediate draft.
- **Final CLI review — GO to start engineering. No approval to ship.** The reviewer found all nine second-round corrections resolved and cleared Wave 0 and Wave 1 reproduction. The quoted lack of build or test work applies to the newly proposed changes. Earlier r22 Windows evidence remains in the qualification ledger.

**Targeted follow-up.** Fable identified a remaining risk in the minimal repair route. The paired-seed driver originally belonged only to G04 on the full route. I assigned Q02r its own adapter and positive and negative controls, adding 2–4 engineering days. The reviewed repair estimate of 41–81 days therefore becomes **43–85 days**. The full stable estimate stays **107–205 days**. A targeted fourth CLI review confirmed that the standalone adapter resolves the dependency and that the 19-row estimate is correct. Low-rate crashes can remain inconclusive. A missing independent signer or an irreproducible public build still blocks the relevant gate.

## How the plan changed

| Finding | Disposition |
|---|---|
| A stability fix waited for unrelated presentation work. | Independent repair route Q02r, Q03r and Q04r on verified public source. The full build has Q02, Q03 and Q04. No cross-route ship dependency. |
| Machine, time and staffing assumptions were implicit. | A05 now requires booked OS pairs, a three-person session, constrained hardware, non-author reviewers, named operators and a person-hour budget. Booking is future work. A06 depends on A05. |
| Effort omitted live execution. | Separate engineering days, lab hours, repeated trials, release retests, backport allowance and the G staffing floor. A second build requires its own evidence. |
| Join, reinforcement and visible arrival checks lacked prerequisites. | R01 requires the lab. R05 requires the handoff work. G01a requires a stable join. All R fixes require a frozen base and criteria. |
| Low incident rates yielded impractical or misleading trials. | Predeclare realistic amplification, baseline count and cap. Preserve UNREPRODUCED, INCONCLUSIVE and BLOCKED. No automatic pass or removal of functional coverage. |
| Prototypes could be counted as supported. | W03b, W05b, C04b and C07b have separate switches and outcomes. Only C04b owns G35 and only C07b owns G36. Missing bilateral hull sources remain an explicit W04 gap. |
| Tuning criteria and evidence reuse were weak. | A01 maps inherited hashes. A06 freezes tolerances, workload, matched controls and holdouts. R04 includes the post-exit check. G05 measures placement cancellation. |
| A repair branch might change scheduling or miss audio regressions. | A04 is included on both paths. Q02r requires paired-seed neutrality and audio smoke controls, with escalation if either fails. |
| Qualification could apply to a predecessor. | Both release paths repeat Q01 and all endurance cells on final hashes. A07 verifies every change, dependency and exclusion against the signed manifest. |
| Optional details were implicit. | Add separate Empire intro, ordinary subtitle controls, Yoda cue, skipped-setup repair, pre-join mismatches and a no-action record for historical step 12477. |
| Subjective and technical sign-off lacked owners. | Non-author signers must be named in A05. The requester owns preference, release scope and release decisions. An automated waveform match cannot settle creative preference. |

## Final planning counts

The 53 rows comprise 16 shared items, three repair-only items, 28 additional stable items, four prototype trials and two deferred studies. The minimal repair includes 19 rows and the full stable route includes 44. Counts overlap. No prototype, exception or deferred study is marked as a completed implementation.

The CLI outputs and the exact reviewed documents remain local. The HTML review includes the original responses. The published release and the game installation were not changed.
