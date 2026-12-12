# Clonedivers 2.4 feature and playback review

11 December 2026 · Windows build 25480438 · r22-269a · Clones r30 · Empire r59

**Release decision — hold.** The prior release candidate passed packaging and selected gameplay checks. It has outstanding feature requests, unverified individual sounds and no new multi-PC Linux result. Public feeds remain at 2.3.5.

This review covers all 93 user entries in *Clonedivers 2.1 Build Resumption*, 44 gameplay and 13 launcher checks in the November 28 and 30 QA ledgers and 11 repository issues. Step numbers identify source messages. The sections overlap where one request covers multiple systems. They should not be added together as a count of completed features. Historical instructions to publish or operate a specific session are recorded as history.

## Live audio follow-up

The Windows QA harness launched the full staged packs in invite-only D12. Process-specific WASAPI loopback recorded the game and its child processes at 48 kHz stereo. Simultaneous test tones verified separation from unrelated applications. No microphone or desktop mix was used. Listening samples were downmixed and level-adjusted for review. The local candidate retains the original levels in QA/audio. QA/audio-measurements.json contains clip hashes, peaks and RMS levels. The examples below establish audibility at the recorded times. They do not identify which bank won a conflict or prove the right sound played at every trigger.

| Recording | What was heard or observed |
|---|---|
| Clones bridge.wav and drop.wav | Mechanical ambience and electronic cues on the ship. A voiced launch announcement, launch effects and descent rumble in the drop. |
| Clones ground.wav, 0–13 s | Spoken clone dialogue and a second radio call on the ground. The recording starts mid-line. |
| Clones ground.wav, 13–25 s | Distinct rapid bursts after inputs at 15.82 and 18.24 s. Mechanical clicks follow reload at 19.78 s. |
| Clones ground.wav, 40–52 s | Two separated sidearm reports after inputs at 43.41 and 44.74 s. A return to rapid fire after 48.73 s is audible over radio calls. |
| Empire empire-ship.wav and empire-drop.wav | Ship movement, electronic chirps, spoken coordinates, pod announcement and launch effects are audible. |
| Empire empire-relay.wav, 0–13 and 20–29 s | Imperial speech, UI tones, radio support call, impacts and a passing engine sound. **Failed relay setup.** The ship readback accepted type 22 but the live mission menu listed Gunner FRV, with no FX-12. No shield appeared. This file cannot establish shield audibility or silence. |
| Clones clones-relay.wav | After a personal shield pack drop, a separate FX-12 call produced a visible inbound message, a blue dome and an audible sustained pulsing sound. See the comparison below. |

### Relay verification

The first Clones retry ended at the ordinary briefing with empty slots. Another attempt stopped at an invalid drop zone. Neither was scored. In session da2a3900d3a348ac88b419571d73cc76 the harness selected the actual briefing slots, confirmed four items including 22 and used ordinary Ready. The deployed menu showed separate personal pack and ground relay inputs. The first sequence called the personal pack. The corrected relay sequence followed at 20:11:54 local time. The 53-second recording began at 20:11:29.595. It captures the earlier pack landing and the relay activation.

| Clones r30 custom media ID | Match times in the relay portion | Full-band correlation at the reported peak | Early pack-only comparison, 2 kHz | Reversed comparison, 2 kHz |
|---|---|---|---|---|
| 18511614 | 35.61 s | 0.570 | 0.111 | 0.172 |
| 49360412 | 35.91 s | 0.353 | 0.111 | 0.136 |
| 106073361 | 39.66, 43.67 and 47.68 s | 0.673 at 47.68 s | 0.077 | 0.153 |

Comparing like-for-like at 2 kHz gave 0.556, 0.368 and 0.665 after the relay appeared. The comparison used the exact deployed r30 bank, the first 23 seconds as the pack-only control and the late window from 32 seconds onward. The repeated waveform was spaced about 4.01 seconds apart. This supports activation and sustained playback in this Windows Clones session. Hit sounds, natural shutdown and Empire FX-12 still need direct checks. Absolute level and player preference remain separate questions.

The first two completed audio sessions 0c9478af7d48430f9b16f88529dd0a61 (Clones) and dda2291edc7f4cf1a4b028ed95d24849 (Empire) supplied six clips totaling 248 seconds. Some transitions overlap. The relay test added 53 seconds. Selected excerpts were auditioned. No capture discontinuities were reported. Require the correct item in the deployed menu before counting an effect as tested.

### Heavy repeater and sentry

In Clones session d05f72cecae34b61a2ebb70f2919c930 the briefing identified the MG-206 replacement as **DC-15LE Heavy Repeater**. Step 11218 and the 2.3.3 release notes use DC-15A for the requested sound. These are different labels. This check follows the HMG bank and the selected Heavy Repeater slot. It does not certify a different item bearing the DC-15A name.

Ordinary Ready launched with four confirmed items. The call-in pillar named the Heavy Repeater and the pickup notification confirmed acquisition. In clones-hmg.wav three bursts follow inputs at 41.09, 42.55 and 44.57 seconds. A fourth sounded over a higher, faster effect around 87–90 seconds. All five distinct tuned 200 ms samples from the deployed r30 HMG bank match. The scores below are normalized correlations at 8 kHz. A match identifies the sound in the mix, without establishing volume preference or whether every event routes correctly.

| Representative media ID | Best match (s) | Forward | Reversed control |
|---|---|---|---|
| 343577731 | 43.50 | 0.937 | 0.380 |
| 29742087 | 41.43 | 0.921 | 0.356 |
| 16176572 | 46.61 | 0.816 | 0.390 |
| 32541924 | 41.23 | 0.742 | 0.364 |
| 430289425 | 43.00 | 0.728 | 0.371 |

The strongest of the same five in the first Clones mission was only 0.354. In the later overlapping burst two samples matched at 87.53 and 89.83 seconds with scores of 0.721 and 0.759. The separate 223 ms asset did not yield a clear match. A machine gun sentry was called and deployed in this run. A second rapid sound and visible activity around the sentry do not prove attributed damage or the source of every shot. A script variable error prevented a second relay call here. The relay conclusion uses the preceding confirmed deployment only. The local helper was corrected and syntax checked after this run.

The eight original recordings totaled 426 seconds and had zero capture discontinuity flags and zero samples at the PCM limits. This cannot rule out a missing individual sound. All four completed Windows listening missions returned to the ship. Original profile and settings hashes matched after restoration.

**Open listening checks.** player acceptance of the HMG sound, FX-12 hits and collapse, Empire relay activation and hum, FRV throttle transitions, NPC and sentry firing, orbital cues, voice pronunciation and missing or substituted lines, cutscene sound, the specific death cue and reciprocal salute. A background combat mix does not verify those events. Run repeatable triggers with matching visuals and compare clean versus crowded audio, including under Proton. Test the two packs separately. The personal shield is distinct from the reported relay.

**Highest priority gameplay gaps.** Observe physical arrivals with separated players, track visible custom bodies on death and measure late-mission faction variety. Verify incoming signs from a second client, verify orbitals against actual hulls, and rerun the host departure and return-to-ship cases. The Acclamator is excluded from the active fleet. The Empire salute is disabled. Selective red E-Web effects and AT-ST destruction debris remain open.

## Linux and multiplayer reports

Repository status at review time. Solo Windows results do not close these reports.

| Issue | State | Report and follow-up |
|---|---|---|
| [#53](https://github.com/owendavidgoode/clonedivers/issues/53) | open | The reporter observed crashes after the host left mid-mission in both packs. The r22 guard needs a two-machine Linux test. |
| [#52](https://github.com/owendavidgoode/clonedivers/issues/52) | open | D12 joiner crash and recurring ship-join freeze. Issue 53 reports improvement in the first failure only. |
| [#51](https://github.com/owendavidgoode/clonedivers/issues/51) | open | Empire ship crash after lobby closure rules out CIS Fleet as a necessary cause. |
| [#50](https://github.com/owendavidgoode/clonedivers/issues/50) | open | Post-mission ship crash. Lighter textures helped reported memory pressure. |
| [#49](https://github.com/owendavidgoode/clonedivers/issues/49) | open | Ship join froze despite a separate clean co-op run. |
| [#46](https://github.com/owendavidgoode/clonedivers/issues/46) | open | Long-session growth and memory retained after exit. Repeat before, during and after exit on Linux. |
| [#45](https://github.com/owendavidgoode/clonedivers/issues/45) | open | Joiner takes over after host disconnect with full swap. Repeat with memory telemetry. |
| [#44](https://github.com/owendavidgoode/clonedivers/issues/44) | open | Launch chain blocked after a crash. Recheck immediate restart under Proton. |
| [#43](https://github.com/owendavidgoode/clonedivers/issues/43) | open | RAM and swap growth plus joiner crash following host exit. |
| [#37](https://github.com/owendavidgoode/clonedivers/issues/37) | closed | D11 city world generation and account resync. Preserve regression checks. |
| [#28](https://github.com/owendavidgoode/clonedivers/issues/28) | closed | Account sync loop with automatic apply. Preserve cached account checks. |

## Player-facing content audit

Step IDs refer to the original session. The public baseline is 2.3.5. The 2.4.0 candidate uses game 25480438, gameplay r22, Clones r30 and Empire r59. **Tested** covers only the stated check. **Partial** means some implementation or prior evidence exists, with an important check outstanding. **Open** means the request remains missing, disabled or unverified. Historical runs do not qualify the current build.

Evidence paths are relative to `D:\ClaudeWork\clonedivers-dev`. **Q** is `docs/maintenance/2026-12-11-r22-d12-qualification.md`. **G** numbers refer to the acceptance list in `docs/maintenance/2026-11-28-full-qa.md` and the historical results in `docs/maintenance/2026-11-30-gate-audit.md`. **R** numbers refer to `docs/releases/v2.3.<number>.md`. Module paths start in `forge-mods/`. The current pins are in `Clonedivers/Resources/forge-gameplay-build25480438-r22.json` and `hellforge-{clones-r30,empire-r59}.json` in the same directory. Session IDs identify saved `mod-clonedivers.chaos-invasions.log` files under the QA HellForge session logs.

| Steps | Player request | Status | Evidence and limit |
|---|---|---|---|
| 1352, 1365, 3164 | Short D12 names | Tested | `chaos-invasions/src/chaos_invasions.c` and `tests/population_factory_test.c` select STORMTROOPER for Empire and CLONE WARS for Clones. The game supplies the number. D11 stays separate. |
| 3698, 3757, 3164, 4532 | Unlock D11/12, map size, layout and objectives | Partial | G04–06 recorded both ordinary starts and two D11 primaries. R3 addressed the unlock race. Q verifies D12 in both modes. Full mission layout, HUD, map and extraction agreement remain open. |
| 1365, 3164 | Mixed skins and default extras | Tested | `Clonedivers/HellForgeClient.cs` defaults to mixed droids and mixed Covenant, Delta Squad, Total War and Constant SEAF. Q records 180 selector/tier combinations per catalog. Saved choices and opt-outs can differ. |
| 3164, 11641 | Scorch, Fixer, Sev and armor colors | Partial | R0 restored all three helmets. G19 run 16 verified Full front, side and rear views. R4 and `vpm-compat/src/layout_patch.c` disable Match Your Colors 1.5 before initialization. R22 needs visual armor, helmet, cape and LOD checks across body types. |
| 3164 | Original item names in descriptions | Partial | `starwars-localization/README.md` maps 293 of 337 named entries to English UI text. 44 remain unmapped. Some mapped names are unchanged. |
| 3164 | Gonk Hellbomb label | Partial | The localization bridge uses Overloaded Gonk Droid and NUX-223 Hellbomb attribution. G24 still needs a model, prompt and explosion check in the candidate. |
| 3216 | Death Star in Empire | Partial | The same bridge changes DSS names, actions and map text. R0 records bridge dialogue. Full audiovisual and model coverage is unconfirmed. |
| 3773 | Missing or locked owned Warbonds | Partial | G01 run 4 opened all 16 owned premium pages after import and kept unowned pages locked. Run 10 reopened Ironclad. `Clonedivers.Tests/ForgeClarityTests.cs` covers sync. Repeat across restarts and modes on r22. |
| 3839 | Restore custom cutscene | Partial | R0 restored Venator arrival. G02 runs 1 and 13 recorded the 76-second film and audio. `starwars-localization/README.md` documents replacement-film caption handling. G02 still needs uninterrupted audio/video, skip and restart on r30. |
| 3164 | Outdoor purple melee placeholders | Tested | R0 records 12 class/terrain checks. R22 still pins dedicated melee slot .7. This was historical Windows Full testing only. |
| 3773 | LEGO megaphone and stud sidearm | Open | R0 verified the P-19 grip but excluded the reskin. `docs/maintenance/2026-12-01-carbon-handoff.md` records a separate ship preview. No release proof for that trial model. |
| 3164 | Reciprocal Stormtrooper salute | Open | `empire-lego-yoda/README.md` documents the bundled recording and disabled trigger pending reliable identification of both saluting actors. |
| 3216 | Remove Death Trooper voice, correct pronunciations | Partial | R0 removed the picker and recorded 49 Clones and 100+ Empire line revisions. Q found some replacement or original voice samples. Pronunciation and volume still need listening. |
| 10916, 11416, 11514, 11577, 11641, 13423 | Missing sounds in both modes | Partial | Q records 244 MAIN triplets per catalog, 165 Clones and 163 Empire streams hashed, Full decode and silent-voice checks. The listening follow-up confirms selected Clones and Empire sounds. Competing banks, specific voices, SEAF and orbital playback remain open. |
| 10909, 11084, 11184, 11191, 11213, 11218 | DC-15A HMG sound | Partial | R3 shipped the tuned 200 ms clip. The final listening run confirmed all five 200 ms HMG waveforms. The menu reads DC-15LE. Confirm naming and player preference. |
| 4532, 11641 | FX-12 shield sound and crimson Empire dome | Partial | R2 fixed bank sizes. R3 records earlier live audio. R4 adds Empire patch 1049. The Clones r30 test confirmed relay activation and looping audio. A fresh Empire throw with sound and color observed is outstanding. |
| 3216, 11641 | Green lasers changing color in clouds | Partial | R0 adjusted smoke. R4 added atmosphere correction in Empire patch 1048. Repeat green-beam comparisons through several weather and cloud states on r59. |
| 11641 | Red E-Web | Open | R4 omitted the global change because TIE and Star Destroyer effects share the particles. A selective red variant is unconfirmed. |
| 3164 | Turrets and sentries | Partial | G17 runs 42/44 confirmed AT-TE salvo results. The current Clones run confirmed a machine gun sentry call-in and deployment. Damage, attribution, emplacement and ally behavior remain open. |
| 3164 | Guard Dog laser | Open | G18 records pickups but no confirmed beam or damage. R22 includes Smarter Guard Dogs & Sentries. Repeat a visible targeting and hit check. |
| 3164, 3216 | AT-TE cockpit and visibility | Partial | `docs/maintenance/2026-12-04-functional-readonly-audit.md` records HUD .2 working. R3 restored opaque hull. `titanfall-walker-hud/README.md` documents F7 and AT-ST opt-out. Version 0.1.5 cockpit entry, exit and fallback need live Clones coverage. |
| 3164, 3216 | Clones driving AT-TEs | Partial | `chaos-invasions/README.md` and `docs/maintenance/2026-11-29-continuation-handoff.md` document automated support and confirmed salvos. Session 507c4884 logged two autonomous deployments. Actual clone pilots remain open. |
| 3216, 3773, 13423 | AT-ST seat, wider view, legs and low flashes | Tested | Q and `empire-atst-writer/tests/test_empire_atst_writer.c` cover hub fits and rest preservation. Session c2c278ae showed seated hubs and cabin-height trails. Evidence includes native-03, profile-05/06, opposite-09 and left-01/04. Orbit frames test geometry only. Every variant, exact attachment and high-rate flicker remain unverified. |
| 3773 | AT-ST destruction debris | Open | G30 requires an observed destruction sequence. Mounted gait and firing tests do not establish debris behavior. |
| 3216 | Lambda placement and animation | Partial | G31 run 14 completed extraction. R0 records alignment and folding wings. G31 still needs approach, ramp movement, boarding and extraction in the current candidate. |
| 3164, 4532, 10909 | CIS fleet, Acclamator, Lucrehulk and broadsides | Partial | `cis-fleet/README.md` describes patch 35. R2 updated the models and transitions. R3 removed a duplicate Acclamator. The current fleet test explicitly excludes the Acclamator. Step 10909 tolerated residual ship-relative motion. Surface and transition coverage remains limited. |
| 3164, 3216, 4532, 10916, 11084 | Friendly and hostile flybys, disappearing fighters, shootable LAATs | Partial | R2 covers eight payload profiles. R3 changed fighter LODs, climb-out and LAAT takeoff losses. Logged friendly/hostile runs were 11/10 in 507c4884 and 13/13 in c2c278ae. Repeat approach and post-unload losses, aircraft persistence and client visibility. |
| 4532, 4579 | Orbitals from actual visible ships on both sides | Partial | All seven orbitals used surprise mode. `PickSkyboxOrbitalOrigin` in `chaos-invasions/src/chaos_invasions.c` supports live and fallback positions. All four Empire origins matched preset coordinates. Visible hull alignment is unconfirmed. |
| 10916, 11084, 11099, 11270, 11577 | Inbound beams, signs and Reinforce | Partial | R4 added native balls, beams and HUD signs. Both final sessions combined logged 47 air runs, 47 beacon spawns and 47 intercepts. Confirm readable warnings and repeated player reinforcements under load and in co-op. |
| 3164, 4532, 13423 | Enemy death transitions and vanished bodies | Partial | R0 records MagnaGuard and wreck changes. Q records 215 cleanup requests aged at least 20 seconds in the final two missions. Queue age cannot verify visible corpse lifetime or every custom death transition. |
| 3164, 3216, 3773, 3839, 4532, 10909, 11084, 11577, 13423 | D12 pressure, species variety and physical arrivals | Partial | Q records 269 tracked arrivals across the final two runs and no visible bare-ground spawns in that sample. Composition varied. Long missions, factories, other spawn producers and co-op remain separate checks. |

### Other inherited content

Step 0 carries forward earlier work. These historical items have no separate request ID in this export.

| Gate | Status | Evidence and limit |
|---|---|---|
| G03 weapon selector | Partial | Historical run 8 verified three weapon previews. R0 fixed framing for built-in attachments. Check equipped scale and remaining models. |
| G20 and G37 cosmetics | Partial | The compact LEGO writer supports 79 garments. K-2SO eyes and limbs, body seams, LEGO animation and the Yoda death cue need current visual or listening checks. |
| G35 hover vehicle | Open | Earlier driving captures covered an isolated sound trial. R0 explicitly excluded FRV hover audio and no later promotion was established. |

## Gameplay requests and evidence for Clonedivers 2.4

Reviewed all 93 entries in the session export. IDs below are the original prompt IDs, grouped by gameplay outcome. General continuation, access, launch, release and status requests do not add gameplay requirements. Cosmetic, sound, launcher and distribution requests are outside this table except where they change gameplay or make an effect observable.

**Tested** means a recorded run exercised the stated behavior. **Partial** identifies a narrower test or source-only evidence. **Open** means the requested result is absent or unverified. Results are bounded to the recorded sessions. The later listening runs are recorded separately above.

### Evidence key

Paths are relative to `D:\ClaudeWork\clonedivers-dev`. **C** is `forge-mods/chaos-invasions/src/chaos_invasions.c`. **S** and **T** are its `src/` and `tests/` directories. **H** is `forge-mods/heavy-seaf-presence/src/seaf_laat_combat.h`. **F** is `forge-mods/cis-fleet/src/cis_fleet.lua`. **G** is `docs/maintenance/2026-11-30-gate-audit.md`. **Q** is `docs/maintenance/2026-12-11-r22-d12-qualification.md`.

Live references give line numbers within `C:\Users\goode\Clonedivers-QA\project\HellForge\logs\sessions\<session>\mod-clonedivers.chaos-invasions.log`. An **H** suffix switches to `mod-local.heavy-seaf-presence.log` in that session.

| Key | Windows solo D12 session | Mode |
|---|---|---|
| A | `93118766c20b4e789b0c32ce5cb00dad` | Empire, planning retest |
| B | `507c4884010f451689b9a62a57fe8872` | Clones, planning retest |
| D | `c2c278ae43bc4880a107dad053905c32` | Empire, final walker retest |

### Mission rules, population and stability

| Prompt IDs | Requested outcome | Status and evidence | Implementation and qualification |
|---|---|---|---|
| 1352, 1365, 3164, 3698, 3757 | Unlock D11/D12 and show the system number once with Clone Wars or Stormtrooper | **Partial.** Previously selected both difficulties through ordinary controls. Current Windows runs reached D12 in both modes. Fresh D11 unlock and complete title rendering on both clients remain unverified. | C 4777–4798, S `d12_native_slot.h` 704–742, 1327–1344. G 48, Q 17–25. |
| 1365, 3164, 11641 | Defaults and equivalent gameplay across packs | **Partial.** Both packs exercise the same D12 Clone Wars policy. Native fallback defaults select standard Chaos and SEAF with Clone Wars theater. That alone cannot establish every launcher toggle is enabled. | `forge-mods/shared/clonedivers_host_options.h` 77–96, Q 3, 17–23. |
| 3164, 4532 | Keep D11-scale large maps for D12 | **Tested** for sampled sizes. D12 uses the 1.9–2.0 scale range. Live radii were 700.4 m and 778.2 m. Map-dependent dimensions vary. | S `ultrakill_d12.h` 65–68, 338–380. C 6057–6063. A 316, B 315, D 316. |
| 3164 | Correct operation layout, objectives and map indicators | **Open** for full objective visibility and completion. D12 keeps the base mission and sets five optional draws and one secondary draw. This does not constrain mandatory sites to one. Earlier D11 showed two primaries. No final D11/D12 success, extraction and debrief chain established. | S `d12_native_slot.h` 1458–1462, S `ultrakill_d12.h` 368–371. G 50, 85, 711. `docs/maintenance/2026-11-30-d12-objective-landmarks.md` 13–21, 50–56. |
| 3164, 3216, 3773, 3839, 4532, 10909, 11084, 11577, 13423 | Reduce idle time, concentrate action near players, add distant swarms and recurring drops | **Partial.** New breaches target a 75–150 m ring and transports 85–175 m where placement allows. Virtual units remain separate from walking actors. A ended with 164 walking AI and 2,156 virtual units. Fresh solo D12 avatars receive 30 seconds of ground grace. Player-perceived density, all biomes and the long co-op case remain unqualified. | C 2135–2148, 3590, 3928, 4076, 6111, 7685–7721. S `policy.h` 8–19. A 314, 1561. B 313, 371. |
| 3164, 3216, 3773, 3839, 4532, 11084, 11577, 13423 | Visible arrivals only by carrier, breach or factory, including split players | **Tested** for Chaos solo ground dispatch. A recorded 192 births, 11 verified portals and no recorded bare-ground arrivals. Carrier loss cancelled six waiting escorts. B and D recorded 269 births combined. **Partial** for remote viewers, native spawns, other mods and frame-by-frame visual continuity. The source rule applies even when visibility is unknown. | C 5702–5844. S `chaos_bug_breach.h` 41–69. T `diegetic_spawns53_test.c` 98, 372, 515, 775. A 402–1485, 1561–1571. B 1252, 1311. D 1355, 1361. Q 7, 17–28, 39. |
| 3216, 3773, 10909, 11084, 11577, 11641, 13423 | Preserve enemy variety and balance without starving a faction | **Partial.** A recorded 28 Bot, 64 Squid and 100 Bug births. Its last live mix was 64/14/30, below the target Squid share. B ended at 14/46/22 with Squids native. D12 Clone Wars normally targets 50/25/25 with floors and crowding adjustments. The alternate rule uses 80/10/10. These are live targets, not cumulative birth shares. Species-level and sustained multiplayer balance remain open. | S `policy.h` 8–11, 217–270, C 7685. A 1561–1571, B 1283, Q 15–27. Use executable constants over stale comments at S `policy.h` 235–240. |
| 11084, 11092, 11182, 11577, 13423 | Model pressure, test long-run recovery and avoid repeating spawn regressions | **Tested** for bounded planning recovery. A aged 13 unresolved Bug requests after 60 seconds, retained capacity, then logged 27 more Bug births across four breaches. Live Bugs rose from 9 to 30. Fourteen were still reserved at reset. Persistent failures can exhaust hard limits. **Partial** for Monte Carlo. The 900-mission result covered 0.5.50. The current 0.5.53 has a 40-minute synthetic failure test and targeted live runs. | C 2866–2899, 2975–3029. T `diegetic_spawns53_test.c` 276–364. A 1335–1470, 1562, 1570–1571. Q 25–29. `docs/releases/forge-mods-2026-12-06.md` 17. |
| 10783, 10785, 11084, 11092, 11182, 13143 | Small repeatable checks and an integrated qualification run | **Tested** for the solo smoke-test workflow. The checker reconciles capped trace output and reservations with spawn windows. The failed Empire run is retained as a negative control. The six reserved passengers at mission end explain A’s 198 budget against 192 births. | `tools/qa-d12-session.py` 18–97, `tools/test-qa-d12-session.py` 32–66, Q 17–30. A 1561–1573. |
| 3164, 4532, 11514, 11602, 11641, 12501, 12547, 12594, 13143, 13423 | Missing bodies, heavy-load crashes, hitches and declining performance | **Partial.** Final Clones and Empire samples recorded 215 cleanup requests aged at least 20 seconds and restored templates without conflicts. No map-capacity refusals in A. Queue age cannot prove individual MagnaGuard, Cyborg or Bug visual persistence. Original multiplayer crash reproduction, frame-time and memory trends across long missions remain open. | Q 9–11, 40–57. G 54–56, 65. A 1569–1573. |

### Air, fleets, markers and support

| Prompt IDs | Requested outcome | Status and evidence | Implementation and qualification |
|---|---|---|---|
| 3164, 3216, 4532, 10916, 11084, 11577, 11641 | Both sides fly repeated attack runs with distinct models and no disappearing fighters | **Tested** for dispatch. B counted 11 friendly and 10 hostile sorties plus two gunships. D counted 13 each. **Partial** for results. ARC-170, Y-wing and Vulture assets and climb-out motion are defined. Model continuity, client visibility and actual impacts require visual checks. An older D11 run recorded all eight payload API statuses. | C 6857–7072, 7080–7123. S `menu_bridge.lua` 19–21, 188–200, 248–295. B 1252, D 1355. `docs/maintenance/2026-12-04-chaos30-full18-closure.md` 32. |
| 10916, 10949, 11084, 11099, 11577 | Real player-style red/blue markers for incoming attacks | **Partial.** The later request for real beacons supersedes tentative warning removal for air attacks. Chaos creates and grounds native balls. B logged 21 spawns and 21 intercepts. D logged 26 each. A logged 35 spawns and six intercepts. These events cannot establish that every player saw the beam or a literal hand throw. Orbitals follow a separate rule. | S `chaos_native_beacon.h` 152–222, 401–495. C 6983, 7044. A 330–1551, B 335–1239, D 330–1349. |
| 11270, 11577 | Reinforcement calls continue to work | **Partial.** Player, auto-reinforce and Heavy SEAF pass-through tests exist. B recorded a second full avatar and renewed grace. Ordinary teammate reinforcement and mixed-client behavior remain unverified. | S `chaos_native_beacon.h` 163–178. T `chaos_test.c` 7226–7236. B 313, 371. |
| 4532, 4579, 11084 | Friendly LAAT losses on approach and after unloading, with crash motion | **Tested** for both phases. A logged four approach and four takeoff losses. B shuttle 772 released cargo then went down on takeoff. D shuttle 890 repeated that sequence. Extraction craft are excluded. **Partial** for visual crash quality and direct player-caused damage. The configured cohorts include scripted AA. | H 1–26, 1315–1367, 1439–1460, 1801–1834, 1931, 2132–2133. AH 141, 159. BH 113, 153. DH 105, 129. |
| 3216, 4532 | Correct extraction shuttle placement and Lambda motion | **Open.** Earlier Empire boarding and extraction succeeded. Centering, wing movement, ramp and recognizable Lambda identity remain unqualified. Reinforcement LAAT tests cannot establish extraction behavior. | H 23–26, 68, 266. G 75. |
| 3164, 4532, 4579 | CIS and Republic fleet fighting overhead, Lucrehulks and Acclamators | **Partial.** Active ship and surface scenes include Venators, Providences, Lucrehulks, fighter pairs and pooled broadsides. **Open** for Acclamators. The resource exists but both active scenes omit it, and the fleet test explicitly rejects spawning it. The fleet README overstates coverage. | F 51, 73–115, 342–343, 382, 522. `forge-mods/cis-fleet/tests/fleet_test.lua` 100, 158, 377. G 57. |
| 4532, 4579, 10916, 11084, 11099, 11577 | Occasional surprise orbital fire from actual friendly and hostile hulls | **Partial.** A logged three friendly and two hostile barrages. B logged two and one. The code prefers fleet coordinates, but can substitute fixed positions. Matching visible hulls on every strike remains open. Ground beacons are explicitly disabled for these barrages. An inbound notice and 2.5-second telegraph remain. | F 443–485. S `menu_bridge.lua` 66. C 7234–7250, 7331–7347, 7367–7385. A 368–1484, B 374–1055. |
| 3216 | Empire DSS becomes Death Star | **Partial.** Curated text and related strike descriptions exist. Complete bridge, campaign map and spoken-line consistency remain unverified. | `forge-mods/starwars-localization/src/sw_curated_overrides.h` 5, 32–45, 65. G 76. |
| 3164, 3216, 3773, 13423 | Walker cockpit, mounted view, leg joints, muzzle height and wreckage | **Partial.** A and D exercised mounted Empire movement and camera. The daylight retest showed seated knee hubs and a cab-level trail across reviewed frames. Earlier Clones HUD readouts were observed. Destruction debris, every flash, rapid flicker and the complete Clones view remain open. | `forge-mods/titanfall-walker-hud/src/titanfall_walker_hud.c` 1–6. `forge-mods/empire-atst-writer/src/atst_policy.c` 269, 397–434. `forge-mods/empire-camera-pullback/src/camera_pullback.c` 1–6. Q 32–40. G 60, 74. |
| 3164, 3216 | Clone-driven AT-TE support | **Partial.** B recorded two autonomous deployments and 41 salvos by its final sample. The autonomous support routine does not establish a visible clone driver or terrain contact throughout a route. | C 7406–7485, 7565–7576. B 316, 372, 1252. G 59. |
| 3164, 10909, 11084, 11641 | Turrets and emplacement operation | **Open** for general sentry, HMG/E-Web and nearby troop firing and damage. Autonomous walker salvos are narrower evidence. Audio and color changes require separate review. | C 7565–7576. G 61, 78. `docs/maintenance/2026-11-30-remaining-asset-run-matrix.md` 126. |
| 3164 | Guard Dog Rover laser | **Open.** The asset and restoration routes exist. Earlier pickup and mission kills did not establish an unobscured beam or attributable target damage. | `tools/validate_clones_r26.py` 22, `tools/build-watcher-probe-audio.py` 5, 98. G 62, 614–624. |

### Interpretation

The strongest current evidence is physical dispatch, post-failure recovery, air scheduling and post-unload losses. Visual continuity, source-to-hull alignment, complete objectives and multi-PC balance still require direct observation. These runs used game build 25480438 on isolated Windows installations. Q 49–57 records the limits on platform, multiplayer, audio and shutdown evidence.

## Operations and inherited release checks

Read-only review of the 2.4.0 Windows and Linux Forge candidate. Paths are relative to `D:\ClaudeWork\clonedivers-dev`. **Q** denotes `docs/maintenance/2026-12-11-r22-d12-qualification.md`. **G** denotes `docs/maintenance/2026-11-30-gate-audit.md`. Published-version statements reflect repository records and feed files, without a new remote check.

| Request IDs | Historical request and current evidence | Status and references |
|---|---|---|
| 1779, 1797, 1932, 1943, 13311, 13324 | Review upstream changes while preserving the playable installation. The isolated candidate uses game 25480438, HellForge 0.5.0-beta, engine 0.1.58 and SDK 20. Newer Steam content and HellForge 0.6 are outside the qualified combination. Original QA settings and profiles matched after restoration. | **Partial.** `docs/FORGE-MIGRATION.md` 3–5, 25–30. `docs/releases/v2.4.0.md` 3. Q 55–57. |
| 10783, 10785, 11084, 11092, 11182 | Staged checks followed by integrated runs. The older 900-mission model covered Chaos 0.5.50. Current checks include a 40-minute simulated failure sequence, synthetic log tests and isolated Windows D12 missions with a failed negative control. | **Tested** in these scopes. `docs/releases/forge-mods-2026-12-06.md` 17. Q 17–30, 49. `tools/test-qa-d12-session.py` 32–66. |
| 11514, 12501, 12547, 12594 | A crash and missing changes raised version-skew concerns. Updating from 2.3.5 requires running Set up selected mode. Six companion archives and both appearance packs changed. Preserve adjacent local asset folders. Installation, corruption, repair, retry and rollback were exercised. No proof that version skew caused the reported crashes. | **Partial.** `docs/FORGE-MIGRATION.md` 65–81. `docs/releases/v2.4.0.md` 5–15. Q 47–57. |
| 12477 | Historical one-off request to clear the squad code. The code derives from selected gameplay identities. Published defaults moved from r21-baf2 to candidate r22-269a. No receipt here establishes that one-time user action. | **Unverified.** `Clonedivers/SquadFingerprint.cs` 9–11. `docs/STATUS.md` 5, 11. No settings changed. |
| 13337, 13341, 13348 | Windows and Linux Forge aligned at published 2.3.5. Both candidate projects use 2.4.0 and the same r22 catalog. The separate Linux Steam edition and bridge retain independent versions. | **Tested** for packaging. `Clonedivers/Clonedivers.csproj` 14, 38. `Clonedivers.Linux/Clonedivers.Linux.csproj` 9–17, 47. `docs/releases/linux-v2.4.0.md` 3–5. Q 49–51. |
| 12356, 13337, 13348 | Prior publication and current rollout are separate. The three checkout feeds still name 2.3.5. The 2.4.0 candidate remains local. Public dependency downloads from an empty cache, Linux/Proton play, multi-PC and long-session checks remain outstanding. | **Open** for 2.4 production. `manifest.json` 8120, `manifest-v3.json` 17734, `manifest-v3-current.json` 21485. `docs/STATUS.md` 3–11. Q 55–57. |

### Inherited gates

Original criteria appear in `docs/maintenance/2026-11-28-full-qa.md` 2062–2068. These checks do not introduce new user requests.

| Gate | Finding | Evidence |
|---|---|---|
| G38 | **Partial.** Earlier menu exits were narrow. Current supervisor returned to ship and the guard ended the process after three seconds. Ordinary ship and mission Quit, no orphan and clean relaunch remain unproven. | G 82. Q 55. |
| G39 | **Deferred.** Doubling D11/D12 stratagems requires distinguishing slots from uses. | G 83. |
| G40 | **Open.** Commando abandonment left a frozen 00:27 withdrawal banner in a standard mission. No current paired transition and legitimate countdown retest found. | G 84. `docs/maintenance/2026-11-30-withdrawal-lifecycle.md` 46–49, 61–64. |
| G41 | **Partial.** Prior ordinary D1 extraction and visible statistics passed. Current D12 returns do not establish successful objectives, extraction, reward reconciliation or D11/D12 debrief. | G 85, 711. Q 15–30, 55. |
| G42 | **Partial.** Current Vanilla Plus compatibility build logged Shallow Water Diving entering the mission and returning to waiting, without the earlier unsupported-avatar disable. Actual diving and Wine remain unverified. The separate Match Your Colors refusal is intentional. | G 86. `forge-mods/vpm-compat/README.md` 3–23. Session `c2c278ae43bc4880a107dad053905c32`, `mod-cowboybingus.vanilla-plus-megapack.log` 3, 16, 152, 167. |
| G43 | **Closed** for appearance. PAGE_2 and PAGE_3 follow the native template. Warbond ownership is separate. | G 87, native evidence across 18 US banks. |
| G44 | **Partial.** Earlier Clones playback removed the stray recruitment caption. Both Star Wars variants, unaffected subtitles and Regular playback still need final comparison. | G 88. `forge-mods/starwars-localization/src/sw_curated_overrides.h` 132, 170. |

## Launcher, platform and release checks

These 13 checks accompany the 44 gameplay checks in the earlier QA ledger. The evidence references use the corresponding rows in the November 30 gate audit and the December 11 qualification record. The older audit contains historical version pins. Use the current qualification record for build numbers.

| Gate | What has evidence | What still needs a current live result |
|---|---|---|
| L01 mode changes | Launcher fixtures and staged pack swaps | Switch modes through Apply and Launch, including repeat clicks, cancellation and restart. |
| L02 performance | Five tiers covered in manifest tests | Measure frame times, memory and fidelity under sustained load at each tier. |
| L03 disk and cache | Local package inventory, rollback and repair checks | Verify free-space warnings, interrupted downloads and cleanup against a real cache. |
| L04 account sync | Prior verified capture and owned-page checks | Fresh sync, cached restart and ownership boundaries in both packs. |
| L05 Linux process chain | Script changes and cross-platform tests | Crash under Proton and relaunch immediately with no leftover runner. |
| L06 verify and repair | Local corruption, retry and repair tests | Upgrade an existing install with optional mods and verify preferences survive. |
| L07 squad matching | Both local Forge editions use r22-269a | Two real clients with mismatched gameplay, permitted cosmetic differences and host options. |
| L08 diagnostics | Session and guard logs captured | Sharing violations occurred when collecting diagnostics. Recheck a complete crash report and a normal quit. |
| L09 accessibility | Earlier layout fixtures | High DPI, keyboard navigation, readable labels, clipping and persistent mute. |
| L10 integrations | Tray, presence and telemetry implementation documented | Configured end-to-end tests, including offline behavior. |
| L11 self-update | Recovery fixtures and local installer checks | Self-update, interruption, rollback and relaunch through the real installer. |
| L12 feeds | Windows and Linux candidate packages assembled and checked locally | Public dependency retrieval from an empty cache, signing status and feed validation. No promotion in this review. |
| L13 infrastructure | Prior workflow and input validation | Current scheduled execution and external integration status were not established. |

Earlier declined proposals remain outside the work list. The November 30 audit distinguishes those ideas from accepted requests.

## Index of inherited gameplay checks

The original November 28 QA ledger defines these 44 checks. This index preserves the requested scope · It does not carry old pass results forward. See the evidence sections above for current results and testing limitations.

| ID | Concern | Acceptance criteria |
|---|---|---|
| G01 | Owned Warbonds visible but locked / missing | All 16 owned tokens retained · owned pages open after restart and mode change, unowned remain locked |
| G02 | Startup intro lost / wrong Clone Armory movie | Untouched 76-second playback and matching audio · skip works · restart retains selection |
| G03 | Reskinned guns tiny in selector | Loadout previews and equipped scale/culling still need final-candidate checks |
| G04 | D11/D12 locked | Backend accepts both · normal carousel selects and starts operations on both |
| G05 | Duplicate D12 prefix / mode name | Exactly `12 - CLONE WARS` / `12 - STORMTROOPER` · Regular behavior remains consistent |
| G06 | D11/12 mission layout and missing objectives | Board, briefing, map and HUD agree · terminals, objective completion, extraction and debrief work |
| G07 | D12 empty · spawns disappear · too much idle time | Sustained combat, all foreign factions recur, enemies aren't culled in front of player |
| G08 | Chaos spool too slow / other types drop once | Time-to-first-wave, rotation, rearm after second mission · packages load and actual units arrive |
| G09 | Heavy SEAF crowds out enemies · tiny breaches · distant swarms | Player-focused pressure plus visible outer battle · bounded walking AI/director occupancy |
| G10 | SEAF/D12 crashes, including after TIE strafe | Dense D11/D12 multi-faction soak without pool overflow, constructor crash, or suppressing all action |
| G11 | VRAM exhaustion / 1 FPS / smear | Per-phase GPU/shared/private memory and frame times · long mission, second mission, exit/relaunch · no numerical skinning errors |
| G12 | Linux heap/GTT growth and host-migration crash (#43/#45/#46) | Host-loss logic review, reference balance, long-soak trends · distinguish Windows evidence from unavailable native Linux/co-op proof |
| G13 | Enemy CIS ships in destroyer and surface skyboxes | Actual Providence/Vulture instances clearly visible in bridge and mission, both droid options |
| G14 | Friendly/enemy Eagle Storm, different Clone Wars attack ships | Actual ARC-170/Y-Wing/LAAT/i/CIS runs and payloads · repeat calls and mission transitions |
| G15 | Clones driving AT-TE / autonomous prototype | Friendly fire-support behavior visible and bounded · do not claim real SEAF piloting |
| G16 | AT-TE Titanfall cockpit HUD | Correct mounted vehicle, useful visible HUD/readouts · exits cleanly, no FRV/Pelican false activation |
| G17 | Turrets do not fire / sentry safety | AT-TE guns, HMG emplacement, autonomous sentries and nearby SEAF · observe rounds and damage |
| G18 | Guard Dog laser broken | Beam originates at muzzle, targets/damage correct · no unrelated probe chatter |
| G19 | Scorch helmet missing / popping / messy armor | Scorch/Fixer/Sev, parade helmet, representative full armor catalogue · motion/death/reload/LOD and all texture tiers |
| G20 | K-2SO powered off, missing parts · stretched/melted armor | Eyes, arms, helmets, capes, body seams and animations · no invisible or elongated parts |
| G21 | MagnaGuard/Cyborg enemies pop on death | Live death transitions, severed pieces, collisions · no random disappearing living units |
| G22 | Purple melee `?` outdoors, fine in cities | Finish Machete city movement/use, Lance city clean attack/swap-back and both terrains for Stun Baton, Hatchet, Shovel · no transfer to damage/audio/all-LOD/classes/tiers |
| G23 | Item/stratagem/armor descriptions incomplete | Star Wars labels with original HD2 item named in description · catalogue-wide automated audit plus representative UI checks |
| G24 | Gonk hellbomb incorrectly named proton bomb | Overloaded Gonk Droid text, actual model and explosion align |
| G25 | Stormtrooper greeting on Clones and stim | Only reciprocal greeting of two confirmed Stormtroopers in Empire · no stim/reload/clone/unrelated-pose trigger · real clip and cooldown |
| G26 | Empire mixed droids/bots and Covenant/Illuminate defaults | Fresh and upgraded preferences, 80/20 droids/bots, both enemy families · user overrides retained |
| G27 | Turbolasers turn blue in bug clouds | Green beams before/inside/after clouds, different lighting, no invisible effects |
| G28 | AT-ST invisible / monopod / blurry | Both exosuits visible, correct limbs, all tiers, held/mounted/unmounted/death states |
| G29 | AT-ST pilot seat low/visible | Preserve raised seat and camera · cockpit and exterior checks |
| G30 | AT-ST lasers too low and debris wrong | Muzzle alignment during aim/fire and coherent destruction debris |
| G31 | Lambda middle missing, landing offset, no movement | Approach, landing center, wing/ramp movement, boarding and real extraction |
| G32 | DSS should be Death Star in Empire | Bridge/map/status and spoken lines · correct Clones mode text |
| G33 | Remove Death Trooper voice · wrong Vader/SEAF/phonetics | No obsolete picker · Imperial British lines, Stormtrooper radio, proper names, RC volume/silent lines and voice preview |
| G34 | SEAF MGs / other guns sound vanilla · orbital sound weak | Sample weapon classes, turrets, all orbitals · sound follows firing and stops correctly |
| G35 | FRV still combustion engine | Hover start/idle/throttle/coast/reverse/stop, boarding, destruction and two vehicles · preserve gun/horn/impact sounds |
| G36 | Classic LEGO megaphone + gem-stud blaster | Appropriate mid-tier weapon replacement, recognizable silhouette, selector and firing/muzzle checks |
| G37 | LEGO body proportions / breakup / Yoda audio | Preserve accepted proportions · movement, death/dismemberment and Yoda-only death cue |
| G38 | Clean quit from game menu / relaunch | Real in-game quit from ship and mission, no stale runner, no hidden crash, next launch succeeds |
| G39 | Double-strategem counts for levels 11/12 | Retain as deferred · clarify slots versus uses before implementation |
| G40 | Stale destroyer withdrawal banner after abandoning commando mission | Commando abandon → standard mission clears banner · normal withdrawal still works |
| G41 | Mission statistics unavailable after successful extraction | Qualify ordinary UI launch and mission reporting, then repeat objective/extraction/rewards/debrief |
| G42 | Shallow Water Diving disables itself after eight unsupported-avatar errors | Check relocated entity layout compatibility · no silent runtime self-disable |
| G43 | Suspected raw PAGE_2 / PAGE_3 labels in owned Warbond pages | Preserve native template · ownership checks remain G01 |
| G44 | Vanilla recruitment captions over the Venator intro | Suppress that movie's timed caption in Star Wars modes · preserve other subtitles and Regular intro |
