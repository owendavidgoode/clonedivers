# Clonedivers 2.4.0 candidate qualification

December 11, 2026 in Chicago. Private single-PC Windows missions on game 25480438, HellForge 0.5.0-beta, engine 0.1.58. The host used D12 Clone Wars, the full appearance pack, 22 ordered mods and the QA controls fixture. Public feeds remain on 2.3.5.

## Later listening and feature review

See the [feature review and listening evidence](2026-12-11-feature-requests.md) for four additional D12 sessions. The Windows Clones recordings confirmed the FX-12 activation and loop and all five tuned HMG sound variants. The Empire run confirmed selected dialogue and ambience. Event coverage remains incomplete. The following six-run qualification record predates the listening tests.

## What failed and what changed

- In the initial Empire run, 32 completed Bug portals issued **zero of 611 requests**. Static portals can lack a dynamic transform. A portal now qualifies through its verified creation anchor only when the entity identity, generation, resource, anchor and native burst agree. A missing or moved source blocks the request. The mod sends arrivals through transports, their landing zones, breaches or outposts.
- In both first retests, unconfirmed requests continued to count toward the live faction target. The solo D12 planner now drops that planning credit after 60 seconds. The hard capacity reservation stays in place for a possible late callback. Persistent failures can still consume the bounded pool. This change does not alter multiplayer planning.
- Cleanup now covers custom and native templates, respects the host toggle and migrates the old automatic turbo setting. Defaults are 15 seconds in standard play and 20 seconds in theater mode. A request timestamp measures age in the cleanup queue. It cannot establish the exact time a body disappeared from a player's screen.
- The walker uses shared hinge positions for the two leg segments, a common reference for the cab and its visual mounts, and a wider third-person camera. The HUD and camera coordinate their handoff. The gameplay simulation is unchanged by the visual corrections.
- The stability update checks the task pool and invalid task IDs implicated in the submitted crash logs. An incomplete installation rolls back. The launcher detects damaged or outdated enabled Chaos content before launch.

## D12 evidence

Counts cover the mod's own tracked arrivals. Native mission populations and independent mods have separate spawn paths. The three faction columns count arrivals over the whole run. The planner targets the current live population, so those columns do not measure the live ratio.

| Mode and build | Session | Bots | Squids | Bugs | Completed portals | Cleanup requests | Queue age (s) |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Empire before portal fix | fec4a66c | 39 | 55 | 0 | 32 | 42 | 20.001–24.640 |
| Empire after portal fix | c33900b2 | 55 | 51 | 54 | 5 | 70 | 20.000–24.628 |
| Clones after portal fix | 4f629b00 | 29 | 74 | 47 | 5 | 88 | 20.000–24.906 |
| Empire with planning change | 93118766 | 28 | 64 | 100 | 11 | 120 | 20.000–23.129 |
| Clones with planning change | 507c4884 | 39 | 23 | 71 | 7 | 95 | 20.000–24.962 |
| Empire with corrected pivots | c2c278ae | 11 | 53 | 72 | 7 | 120 | 20.000–24.666 |

The Empire planning retest lasted 235 seconds in mission. All 11 verified portal positions matched their nonzero anchors. After the first unconfirmed requests aged out of the ratio, four further breaches produced 27 confirmed Bug arrivals. Known live Bugs rose from 9 to 30. The last live sample showed 64 Bots, 14 Squids and 30 Bugs, short of the intended Squid share. A late transport failed before touchdown. Treat faction balance as a target that fluctuates with casualties and interrupted deliveries.

The game reported 192 arrivals in the Empire planning retest. The last mission budget of 198 included six reserved transport slots. The trace limits detailed records to 96 births, then reports suppressed records in its summary. The checker reconciles both fields against the individual spawn windows and accounts for open transport reservations separately.

Run `python tools/qa-d12-session.py PATH_TO_SESSION` on one completed three-faction D12 smoke session with default theater cleanup. It checks the session result, game file hashes, guard activation, birth totals, physical dispatches, ground counter, completed breaches and cleanup requests. A short or interrupted sample can fail for insufficient evidence. Run `python tools/test-qa-d12-session.py` for synthetic cases. The initial failed session remains a negative control.

## Mounted walker

The ordinary loadout menu, delivery, boarding prompt, HUD and mounted movement were observed in the Empire planning retest. The wider mounted profile was active from 00:55:15 UTC on December 12. Native camera health rows showed no watchdog trips. Three separate QA camera orbits temporarily replaced the native view for joint and effect inspection. The writer recorded 12,254 pilot updates with no reported leaf, math, chain or environment failures. The right-side tracer appeared at cab height. Exact attachment of every flash and high-frame-rate flicker remain unverified.

A side view at full extension suggested a knee offset. The solver put both segments on a common mathematical pivot, but the pivot differed from the center of the visible hubs in the current model. All four walker models use identical geometry across five texture tiers. The revised pivots use measured joint centers from the current asset. An independent offline test checks the two hub centers separately. At full extension the right offset fell from 0.950 m to 0.223 m and the left from 0.915 m to 0.072 m. Each is below the measured hub radius of about 0.464 m. The authored resting pose is preserved.

In the 215-second daylight retest the player boarded the delivered walker again. The 62 reviewed frames included the standard rear view and temporary side views from the QA harness. The knee hubs remained seated through flexion and extension. The visible white trail started at the circular cab fitting. The camera resumed its mounted profile after all three diagnostic orbit windows. Health rows recorded 5,860 pilot updates before the player left the walker, without a reported math, chain, leaf or environment fault.

The Clones planning retest used the same final Chaos, cleanup and audio as the packaged candidate. The later catalog change affects only the Empire walker writer. Across these last two missions the mod recorded 269 arrivals, no visible bare-ground spawns, 215 cleanup requests at least 20 seconds old, and 142 template restores per mission with zero conflicts.


## Sound and packaging

Both appearance catalogs passed 180 selector and texture combinations and 244 MAIN triplet checks each. The audit hashed 165 Clones and 163 Empire stream blobs. The staged full exports passed decode, stream wrapper, dead event and silent voice tests. Where custom voice audio was unavailable, the repair reused original recordings or other suitable voiced samples. A separate cross-bank check found no duplicate IDs within a single bank. Some banks reuse a media ID with distinct recordings or an intentionally muted layer. Playback under competing loads still needs listening tests. The game console remained empty on this machine.

The local release contains 129 Clones and 87 Empire changed files, totaling 4,961,185,355 bytes. The launcher checks the hashes of files beside it and can reuse prior downloads. The six new gameplay archives and 13 unchanged dependencies total 9,000,157 bytes. A clean official CLI installation reached zero missing dependencies and passed rollback, interrupted import, retry, no-op, corruption and repair checks. A fresh Git checkout matched all 119 reviewed package inputs and manifests.

Windows release tests passed with 3,587 PASS lines. Bridge tests reported 331 assertions. Both Linux editions passed 292 cross-platform checks apiece. The native tests include a 40-minute simulated sequence of unresolved requests, late callbacks and capacity exhaustion. The cleanup suites passed 438 policy and 77 live-protection checks. The guard installed all five hooks after ten pin checks in live runs.

The Windows candidate is unsigned. The Linux build was assembled on Windows, including the Debian package via Python from repository metadata. Package checks covered ELF architecture, embedded catalogs, executable modes and companion file parity. The local Linux archive includes the 216 appearance files and six new mods. It exceeds the FAT32 single-file limit.

## Remaining release checks

All test runs used isolated copies of the QA files. The original settings, host options, mod selection, default and QA profiles and user configurations matched their original hashes after restoration. Session histories and logs were retained. The supervisor reported success after returning to the ship. The shutdown guard ended the process after the three-second committed-quit grace period. The supervisor also recorded sharing violations collecting diagnostics. This does not demonstrate an unassisted game shutdown.

Before public release, verify the published dependency URLs from an empty cache, native Linux and Proton gameplay, multi-PC co-op, long-session stability, audible playback with overlapping banks, and the original multiplayer crash scenarios. No update feed was activated.
