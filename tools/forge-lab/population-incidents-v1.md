# Empire D12 failure controls

The ten completed r22 local03 trials covered 1,416 s of assisted holds with clean exit. Five Empire trials on planet 114 contributed 756 s (44–235 s each). Five Clones trials on planet 90 contributed 660 s. None ran long enough to exclude a failure after five minutes. R23 probe M1 did return from planet 114 after 833 s. No report establishes a successful extraction.

The table uses the first 120 s after control. Entity and walking values are medians of observed theater samples. Birth counts use owned alias logs only. Explosion sums preserve the logged multiplicity of each group in coop diagnostics. Missing observations, suppression and logging cadence limit attribution.

| Session | Planet | Outcome and hold s | Entity | Walking | Births | Explosions |
|---|---:|---|---:|---:|---:|---:|
| r22 Empire, three eligible | 114 | clean 146–235 | 789–989 | 150–187 | 85–113 | 609–707 |
| probe01 M1 | 114 | return 833 | 781 | 151 | 75 | 724 |
| probe01 M2 | 114 | fault 37 | — | — | — | — |
| nocensus01 M1 | 114 | return 82 | — | — | — | — |
| nocensus02 | 159 | fault 309 | 812 | 157 | 68 | 730 |
| noair01 | 70 | growth stall 403 | 1031 | 204 | 90 | 819 |
| noairlighter01 | 205 | flat-memory stall 128 | 1448 | 161 | 128 | 266 |

The three type 3 fixtures used different planets and seeds. R22 Empire 185042 and lighter differed in Chaos .53/.55, Heavy .15/.16, cleanup .10/.11 and VPM .2/.3 by modset content hash. Control time is rounded to seconds. R23 return uses the mission reset and stall time uses the main-thread sample minus the observed gap.

## Signals worth isolating

- The two stalls logged a missing sensor node on Vox resource `bc242702fb46b7e7` at 64.697 s and 6.937 s before frame loss. No other episode did. Neither recorded an explicit original-variant request for that resource. Actor provenance is unresolved. The four earlier logged explosion sequences ending with type 146 in probe01 had no immediate failure.
- Lighter showed a Heavy cull over 49/48, followed 374 ms later by a shotdown clearing six seats, then a stall 2.406 s later. This timing pair was unique. The ten r22 holds recorded 22 six-seat clears. Logging is throttled and culls omit IDs, so a repeated actor cannot be established. No-air full last recorded such a clearance 165 s before its stall. The lighter run's last cleanup request was 17.723 s before the stall.
- For the two earlier faults, last alias births were 0.340 s and 19.329 s before failure. Both logged a Heavy enrollment within 7 s and a breach record within 4 s. No single high-density threshold or common triggering actor follows.

## Minimal controls in an isolated configuration

1. Keep the no-air settings, tier, D12 Empire and original type 3 planet 205 mission 400 seed 1089268495 if still selectable. Record substitutions explicitly. Compare only Chaos intensity off with the same supported mission and Heavy settings. Verify D12 remains selected and the effective off gate is present. Capture Vox corrections even if no Chaos rows are issued. Keep the existing early memory and stall cutoff. A 7-minute exposure covers both prior stall intervals.
2. If still failing with Chaos off, preserve that setting and isolate Heavy using a supported disabled-mod profile if available. D12 forces Clone Wars Heavy regardless of `heavySeaf=standard`. Verify the absence of automatic Heavy traffic. If Chaos off instead returns cleanly, repeat the original fixture with Chaos restored and Heavy isolated to separate their interaction. Match the loader, pack, other code hashes and tier.
3. Include a matched on-control if the board rotation changes. Stop on the first failure and archive the same telemetry. Never count unavailable fixtures, a short clean return or a changed native faction as a matched pass. Preserve the high-tier 30-minute acceptance gate.

Run `python -B population_incidents_v1.py <r22-24> <persistent>` from this directory and `python -B -m unittest test_population_incidents_v1`. The comparison reads existing local03 reports, staged mission logs and the associated completed sessions only. The first argument contains `harness/runs`, and the second contains `live` and `incidents`.


## Vox observation control

Run `python -B population_vox_fixture_v1.py --sdk D:/HellForge/app/sdk --zig D:/HellForge/tools/zig/zig.exe` from this folder. Temporary archives use d13a823, 7576370 and 2da5516. Each version passed two synthetic stock Bots callbacks, one positive foreign tracking control, missing and dead node checks, and the independent Chaos intensity and Heavy settings check. The hash of the checked sensor function plus guard header matched across all three. The callback and sensor policy tests are independent. They exercise neither the live renderer nor native attachment and posing.

Both no-air logs explicitly refused registration of the private Bots 11 copy because component 162 could not be copied. An original variant request records an entered project queue constructor. The native spawn callback and independent sensor observer require no such request. In the absence of a matching seat, a stock Bots spawn on a Bots mission is excluded from foreign tracking. The sensor observer checks the current descriptor's unit before reporting its resource. A corrected missing index selects the live unit root for a one-node actor. The resource and entity fields identify an observed actor only. They do not prove ownership, who spawned the unit, or why the game subsequently stopped.

The correction ordinal increments per process while unit log deduplication resets per mission. Later corrections on the same unit may therefore be absent. Logging does not measure all calls or confirm a valid rendered pose. No new defect in this path was established. Keep the guard in place. `chaosIntensity=off` disables the invasion setting and leaves independent sensor handling installed. Heavy remains in D12 mode. No Vox-specific selector was found.
