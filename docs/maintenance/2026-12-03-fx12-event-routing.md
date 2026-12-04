# FX-12 event routing audit

The user explicitly confirmed that the silent item was the **Shield Generator Relay emplacement (FX-12)**. Personal Shield Generator Pack (SH-32) deployment or pickup evidence does not answer this report.

Current scope after the user's repeated clarification: the user reports silence on **both Windows and Linux**. Startup, repeating loop and ending waveform presence is supported by the separate no-death Windows recording below. **Impact/hit sound is still unqualified:** no accepted controlled-hit recording was found, and the numeric event map does not establish semantic hit labels. Do not close the overall silence report from lifecycle matches or bank parity alone.

The original audit changed no audio assets, game state or installed files. A later isolated native-bank diagnostic view is now prepared at `D:/ClaudeWork/swarm-packs/fx12-native-ab-01-view/prepared.json`, with provenance and exact allowed-resource diff in `C:/Users/goode/Clonedivers-QA/exports/fx12-native-ab-01/candidate-receipt.json`. It changes only the bank payload and is not installed or runtime-qualified. Historical audit sections below retain their original scope.

## Inputs and reproducible evidence

- Bank `e8a04c9d4ec99f36` from `clones-full-v8/9ba626afa44a3aa3.patch_22`, 2,959,396 bytes, previously pinned SHA-256 `e7dd5a3f654173f9bfd65c815367def34cac038c3ef818003137082e7a1b1be6`.
- The bank dependency is the 56-byte native resource naming `content/audio/stratagems_shield_generator_relay`.
- Independent parser: [official wwiser v20260808](https://github.com/bnnm/wwiser/releases/tag/v20260808), downloaded 330,287-byte `wwiser.pyz`, SHA-256 `f4ba1368895adab285f27fa37b142e5da805bcc6fb77e8daba282dac65d89411`. This matches the repository's earlier pinned parser. Its diagnostic input removes the 16-byte HD2 wrapper and decodes only the bank-version DWORD to 154; the game bank remains unchanged. Parser completed without errors.
- Local outputs: `forge-mods/chaos-invasions/build/fx12-route-audit/fx12.xml`, `event-media-map.json`, `event-summary.log`, `native-entity-event-references.json`.
- Reproducible mapping tool: `tools/clonewars_v23/audit_fx12_hirc.py <parsed-xml> <decode-results.json> <output-json>`. It distinguishes Play from Stop/SetGameParameter actions, captures parent/bus/property/state/RTPC/switch routing, and links each reachable embedded source to its existing decoded WAV, duration and RMS.
- Decoded WAVs and metrics remain under `C:/Users/goode/Clonedivers-QA/exports/fx12-dec03-decode/`.

The parser finds **241 identified HIRC objects, 23 events, 121 Sound objects referencing 103 distinct source IDs**. All **102 embedded authored WEMs are reachable through at least one Play event**; the additional source `826207282` is the previously identified native generator plugin, not missing WEM data.

## Exact event-to-media groups

The JSON records complete IDs and branch paths. These are possible Play descendants, not a claim that every random/layer branch plays in every instance. Stop targets are recorded separately and excluded from the playable-media union.

| Event ID(s) | Play media count | Route/detail |
|---|---:|---|
| 126481839, 1150014765, 1977245629, 3881139314 | 0 | Native empty events, zero actions. Calling these alone produces no bank sound; no proof the emplacement calls them. |
| 824818055, 833332227 | 4 | Play container 146369368; stop target 1031276252 or 427718779. Media 616521061, 723758172, 727260354, 741557290. |
| 842075527 | 9 | Play switch 619369802. |
| 1053914396, 1216137070, 1219319543, 1275232655, 1285286648, 1387796363 | 9 | Play switch 52073944. |
| 1993227051, 2249207447 | 9 | Play switch 1044996473. |
| all three preceding nine-media routes | 9 | Same source set: 114397638, 168499731, 278425775, 319554007, 441711870, 515363888, 608633842, 832955386, 997280392. |
| 1089664907 | 6 | 118690578, 455940959, 536800880, 549782639, 951904627, 1042885561. |
| 2025645866 | 10 | 42486381, 51763317, 143871366, 169067221, 312431647, 409930589, 531928093, 657341348, 809496843, 931379593. |
| 3031565561 | 4 | 401000569, 647226785, 659560831, 691373051. |
| 3459901555 | 15 | Play layer 150464900 while stopping 62481653, 326525632 and generator 599294323. This is an exact paired-stop structure, not a recovered semantic event name. |
| 3745223301, 3868370385 | 13 | Play switch 1031276252 plus container 172276882; full source set in JSON. |
| 4053303041 | 35 + generator | Play layer 856313121 plus 62481653, 326525632 and 599294323; reset/set RTPC 1211230286. This is the matching start-like structure. |
| 4209715797 | 10 | 43077882, 91657208, 349896141, 508704583, 556304294, 584352599, 725363680, 764980417, 857574164, 893505259. |

For the paired start/stop group, 62481653 maps to ten WAVs (106073361, 366182564, 546866327, 691417838, 725510779, 813526152, 834088439, 893088978, 948742960, 1040424588). Container 326525632 maps to five (170811885, 500556047, 630937884, 738369256, 802841806). These are useful matching subsets for a timed activation/sustain/shutdown capture. The SetGameParameter action has 2,000 ms delay, 5,000 ms transition and offset -5.0; do not infer its current runtime value from those authored endpoints.

## Levels, state and bus findings

There is **no established replacement-bank data fault**. The hierarchy matches native HIRC; decoded samples are valid. Nevertheless sample validity alone cannot establish audible playback:

- Actor mixer **413767275** has **Volume -108 dB only in state group 473752168 / state 3984838174**. It parents the 3459901555/4053303041 branches and several other events. This is a conditional StateChunk property, **not an unconditional base mute**. Earlier investigation briefly flattened properties; the saved mapper now labels state scope explicitly.
- Actor mixer **380770555** has **BusVolume -192 dB only in state group 1165825774 / state 3172036529**. It parents the other major hierarchy through mixer 431179109. These native state IDs require actual active-state evidence before blaming them for silence.
- Four switch containers use group 2541007415, default 351424220. Their three authored switch alternatives (351424220 / 1610667814 / 2549736836) each select the same respective child, so the observed table does not establish a missing/default-branch fault.
- The bank has 14 nonzero output-bus overrides referencing 10 distinct bus IDs. They are external to the bank and ultimately depend on the game's main bus/output graph and runtime mixer state. The extracted FX-12 bank alone does not prove that output routing is active.
- RTPC-controlled volume, attenuation and state transitions remain capable of affecting audible output. Native-equivalent values do not establish that the emplacement posts the expected Play event in the current mission.

## Remaining semantic/runtime gap

The bank has numeric event IDs, not recoverable activation/hum/hit/shutdown labels. A bounded read of the native FX-12 entity resource family `ed13ddc480ec6910` (BONES, physics, entity metadata and UNIT) found no direct raw four-byte occurrence of these 23 IDs. This does not prove missing linkage: component/event indirection or hashed engine event identities may supply it. No guessed event name or unsupported hook was introduced.

Therefore the required next evidence is a timed actual output recording at deployment, sustained shield, controlled hits and shutdown, matched against the exact WAV subsets above. If supported existing telemetry exposes the posted event/state IDs, match them directly to this map. Do not claim a phase label from a numeric graph alone, or change native mute/state/bus settings without showing that the relevant condition is incorrectly active. The all-102-decode result excludes one class of malformed media; it does not close the user's silent-emplacement report.

## December 4 actual output comparison

Root supplied finalized `.../qa/v230-holistic/harness-home/runs/20261204-000849-mods-hellforge/audio/dec04-fx12-first.wav` for session 82f1fe0d178c / PID 262156. Its recorder sidecar reports complete, 3,968,000 stereo frames at 44,100 Hz, 89.977324 s, no callback errors. WAV SHA-256 `e3404332d76d3d472f4feb719ed69bafcb4bd11e55ebe86049b6e35ac8e1d1d0`. The existing `tools/analyze-frv-audio-capture.py` indexed inputs/screenshots without relabeling them as acceptance. Capture peak is -3.03 dBFS with zero rail samples; this quality check alone does not identify a sound.

New `tools/clonewars_v23/match_fx12_capture.py` performs channel-aware, locally normalized waveform correlation after polyphase resampling to 2 kHz for this bounded comparison. It ranks possible identities, retains time-reversed controls and never sets runtimeAudioAccepted. Synthetic tests prove a known-lag source mixed into background, reject an equal-energy unrelated reference and reversed reference, and keep silence at zero. No existing source-correlation implementation was found; the existing timeline/quality analyzer was reused.

Actual comparison covered 50 possible Play descendants of the paired 4053303041/3459901555 graphs. Strongest distinct decoded waveforms:

| Media | Full-capture correlation | Approximate offset / duration | Reversed control | Prethrow 0..12 s | Late 65..89.97 s |
|---|---:|---|---:|---:|---:|
| 49360412 | 0.6533 | 26.397 s / 4.2305 s | 0.2135 | 0.0517 | 0.0946 |
| 18511614 | 0.5078 | 26.0975 s / 3.3835 s | 0.1979 | 0.0617 | 0.0882 |
| 106073361 | 0.4589 | 30.150 s / 4.5530 s | 0.1210 | 0.0534 | 0.0653 |

A separate 0..8 s ambient window, ending before the first dial input at 9.6 s, gives correlation at most 0.062 for these three references. The visual deployment observation was at approximately capture +29 s; the strongest waveform onset is approximately 06:25:16.8Z, just before that observation. The throw input was approximately capture +16.6 s. Capture timestamps do not identify exact first-sample time, so alignment remains approximate.

Several media IDs contain identical decoded clips; they produce identical scores and must not be counted as independent matches. For example 49360412 has decoded WAV SHA `083a55db87c0092c8ee5d27b2cb10ae565377ec487872b545accc29ca56b64d6` and multiple aliases across both event families. The independent waveform checks above, temporal localization and ambient controls strongly support authored replacement audio being present in the deployment/early-dome output. They do **not** identify a posted event by name, establish perceived quality/volume, prove continuous hum or a shutdown sound, or establish every earlier silent-shield report fixed. Reverb, looping, pitch changes and shared audio can confound matching; absent matches cannot prove silence.

Reports under `C:/Users/goode/Clonedivers-QA/dec04-functional-01/`: `fx12-audio-timeline-01.json`, `fx12-waveform-matches-01.json`, `fx12-ambient-prethrow-control-01.json`, `fx12-late-control-01.json`, `fx12-ambient-id-controls-01.json`. Actual WAV/sidecar, existing decoded references and game files remain unchanged. Root retains listening and functional acceptance responsibility.

## Full-band level fit and sustained-loop limit

Root reported death/respawn during **06:25:32–06:25:49Z**, approximately capture +41.6..58.6 s. Consequently later recording content cannot qualify normal shield shutdown, and earlier lifecycle labels must not be read as a verified natural expiration.

`tools/clonewars_v23/fit_fx12_capture.py` refines the known onset within ±8 ms at the actual 44,100 Hz capture rate, resamples each original-amplitude decoded reference without RMS normalization, and fits a single scalar gain to one output channel. Results in `fx12-fullband-fits-01.json`:

| Media | Refined onset | Fit gain | Projected source RMS | Concurrent residual RMS | Projected/residual | Explained window energy |
|---|---:|---:|---:|---:|---:|---:|
| 49360412 | 26.39714 s | -14.68 dB | -30.88 dBFS | -29.27 dBFS | -1.61 dB | 40.8% |
| 18511614 | 26.09762 s | -20.44 dB | -31.73 dBFS | -27.65 dBFS | -4.09 dB | 28.1% |
| 106073361 | 30.14982 s | -25.56 dB | -41.11 dBFS | -35.50 dBFS | -5.60 dB | 21.6% |

The fitted source is lower than the concurrent residual in these windows, particularly the early loop candidate. It may be masked perceptually, but these figures are **not calibrated audibility/SNR thresholds**. The residual includes concurrent game sounds and any transformed part of the reference; spatialization, filtering, game/output levels and attenuation contribute to fitted gain. The templates overlap and their independently explained energy must not be summed.

For direct source-level comparison, the three corresponding original native WEMs were independently extracted from the existing native-bank archive and decoded with the pinned vgmstream tool. Their BKHD and 22,530-byte HIRC are **byte-identical** to the replacement bank. Raw authored/reference RMS is respectively **9.55, 9.66 and 13.30 dB higher** than the native originals, so these three replacements are not simply authored at lower overall PCM gain. Different content, durations and mono/stereo formats prevent treating that raw RMS difference as equal perceived loudness. Native/reference comparisons are saved under `fx12-native-reference-01/{routing-comparison,pcm-level-comparison}.json`; no bank bytes were changed.

There is an actual sustained-loop candidate: media 106073361 and its nine aliases are identical decoded audio under continuous random container **449325299**, `sLoopCount=0`, `bIsContinuous=1`; a second continuous container 462711742 is also present. Event 4053303041 plays their layer 62481653, and paired event 3459901555 explicitly stops it. The 4.55254-second authored clip retains the same duration as its native counterpart. This establishes the authored expectation more specifically than just finding a long WAV.

However, a follow-up search for that exact loop waveform in the pre-death **34.5..41.5 s** window finds only correlation **0.0692**, below its reversed control **0.0931**, despite the earlier 30.15-second match. All ten aliases in that container have the same decoded waveform, so alias switching alone does not explain a missing repeat. This does not prove silence—runtime layering, pitch/filter changes, selection or voice behavior may defeat this waveform test—but **continuous hum remains unqualified**. It should not be closed using the stronger activation matches.

Short unprocessed PCM excerpts for human review: `fx12-review-excerpts-01/deployment-22-to-35s.wav` and `early-dome-34-to-40s.wav`, under the functional output directory. They preserve captured samples and avoid the reported death/respawn interval. No shutdown excerpt is presented as normal lifecycle evidence. No speculative HIRC/volume modification was made.

## Second, no-death lifecycle recording

Root supplied finalized `audio/dec04-fx12-lifecycle.wav` from the same run/session. Sidecar: complete, 5,291,008 stereo frames at 44,100 Hz, **119.977506 s**, no callback errors; WAV SHA-256 `aef9a2db7ebd63a6af55fdc48b641e6768b95a64c66f3b84672325f44f5cc624`. Root reports no death or intentional firing; the three saved thrown/active/near tactical observations independently show avatar **561**, **125/125 HP**, life state 0.

All 102 references were compared, representing **59 distinct decoded waveforms**. The matcher now reuses identical-waveform calculations rather than counting duplicated aliases as independent evidence. Approximate capture offsets use `streamOpenRequestedUtc=06:41:00.017573Z`:

- Throw input +19.982 s; thrown screenshot +21.466 s.
- Strong start-like media **18511614**: +29.341 s, correlation **0.6704** (reversed 0.1926), followed by loop source **106073361**.
- Continuous-loop waveform onsets: **33.3940, 37.4045, 41.4150, 45.4260, 49.4365, 53.4470, 57.4580, 61.4685 s**, approximately **4.0106 s apart**. Correlations range **0.2762–0.6144**; the last matched 4.5525-second clip reaches approximately +66.02 s. The ~0.54-second overlap is a measured spacing difference, not an asserted implementation of the crossfade.
- Blue-dome active screenshot +61.676 s.
- Strong paired-stop-like waveform **49360412** at **+67.3395 s**, correlation **0.7349** (reversed 0.3686), approximately 06:42:07.357Z.
- W approach input +71.982 s (1.5 s); near screenshot showing no dome +74.674 s. The stop-like waveform precedes the approach input by approximately **4.64 s**. Thus the recorded ending cue occurs before that approach; the record still does not identify natural expiration versus damage from other actors.

Ambient control 0..15 s gives at most **0.08** correlation for these three references; late control 90..119.97 s gives at most **0.11**. This second recording resolves the first recording's narrow repeat-detection gap: repeated authored loop waveform is present through the blue-dome observation, followed by a distinct ending waveform and visual absence. Numeric event semantics and cause of shield termination remain unobserved; perceived sound quality/volume still needs listening acceptance.

Full-band independently fitted component/residual ratios are **-0.44 dB** for start-like 18511614, **-2.24 dB** for loop 106073361 and **+1.25 dB** for ending 49360412. The same projection limits above apply; these are not calibrated audibility thresholds.

Functional output reports: `fx12-lifecycle-{waveforms,timeline,repeat-traces,ambient,late,fullband-fits}-01.json`. Unprocessed review clips in `fx12-lifecycle-excerpts-01/`: `deployment-26-to-36s.wav`, `active-loop-53-to-66s.wav`, `dome-disappearance-65-to-75s.wav`. All derived excerpts preserve original captured PCM. No game, asset or audio-candidate modification was made.

## User report on both Windows and Linux; remaining impact gap

The user reiterated that the **FX-12 Shield Generator Relay emplacement is silent on both Windows and Linux**. This is a user report, not a newly captured two-platform comparison. The earlier Windows loopback recording establishes the presence of specific authored startup-like, loop and ending waveforms in that run. It does not establish acceptable perceived loudness on either affected system, nor does it qualify shield-hit/impact audio. The no-death lifecycle recording had no intentional firing, and no controlled, visually confirmed shield-hit capture has been accepted. A shield's disappearance alone does not identify a hit event or its termination cause.

During run `.14`, a read-only filesystem check of the selected installed Clones appearance pack found the sole FX-12 bank/dependency pair in `9ba626afa44a3aa3.patch_22`, with no later same-resource override within that pack. The archive SHA is `fbc1bf6dd540c70e35077b191912c6d73fcf6f9e4be821d64462287ff59f64a2`. Bank `e8a04c9d4ec99f36` is 2,959,396 bytes, SHA `e7dd5a3f654173f9bfd65c815367def34cac038c3ef818003137082e7a1b1be6`; its 56-byte dependency SHA is `7b794b6b011a3153b3161e016607b2cb779874c118c676fd620cacbe7eff8936`. These exactly match the analyzed bank and the saved Empire r55 comparison. This proves deployed file/selection equality, not a runtime Wwise bank-load or posted-event trace. No game calls or installed writes were made.

The builder retains 102 authored embedded samples while rebasing onto the current native hierarchy. Saved comparison shows native-equivalent HIRC for this bank. Event/media reachability is established, but semantic assignment of numeric events to shield impacts is not. Consequently there is no demonstrated impact-specific substitution or routing defect to fix, and conditional state mutes must not be converted into guessed unconditional gain changes.

The bounded next A/B, after restoration and separate authorization to prepare a candidate, is the current authored bank versus the exact stock-native bank for the same resource, changing only that bank payload in a fresh diagnostic view. Keep the existing dependency and all unrelated resources exact; use no HIRC edits, event guesses or gain changes. This is a proposed candidate, not a built or installed one. Record identical output-device/game-volume settings, a fixed-position no-hit baseline, deployment/sustain, several visually confirmed projectile strikes on the dome, and shutdown. Preserve raw audio and synchronized images/timestamps. Compare the hit windows with existing decoded references and no-hit controls; perceptual listening remains necessary.

If stock-native output is audible under matched conditions while authored output is not, that isolates an authored-media/playback interaction for further investigation. If both are quiet, shared runtime event/mixer/output or test-condition behavior remains plausible. If lifecycle sounds work but hit cues do not, investigate the hit path separately rather than claiming the entire relay is silent. None of those outcomes is presently established, and no new parser, decode, probe or audio candidate was created for this follow-up.

## Closed authored A17 recordings and evidence limits

Run `20261204-095725-mods-hellforge`, PID264612, HF session `7a9b2642d4334e439cbf1c3b83abb7f7` used the unchanged authored bank. The actual final `restored.json` records **135/135 SHA checks passed at16:29:03.363381Z**, SHA `6f8e52744f40d644a6a122275c63bea4da632eb3d1e599a52facf13c2fab6e28`. Its harness stop records ordinary quit/exit0 at16:28:09Z and finished16:28:13Z. Use these exact receipt times rather than the earlier approximate closure message. Fresh immutable closure evidence is `C:/Users/goode/Clonedivers-QA/dec04-fx12-authored-a-17/closure-evidence-01.json`.

Two finalized Realtek48kHz stereo captures each contain119.978667seconds with no callback errors or rail samples. `fx12-authored-a17-01.wav` SHA is `d955507bb1203d50ffb25a6aa84db24048ed708e7aea47719499ae55a3262662`; `-02.wav` SHA is `58d27bf379831565d82c2fe37af6d0be4dd0ad6ddf7d6c45c07ab9feaa37c991`. Saved analysis and explicit timestamped unprocessed excerpts are under `authored-a17-analysis-01/`.

The authored ending-reference waveform49360412 matches at16:23:24.491Z in capture1 (NCC0.7308, reversed0.3508, prethrow0.0752) and16:26:39.349Z in capture2 (NCC0.6922, reversed0.3006, prethrow0.0804). Startup/loop matches are weaker but above their prethrow controls; capture1 has three loop repeat candidates. This supports actual authored waveform output or identical bank aliases under these conditions, not recovered posted-event semantics or perceived audibility.

Both recordings are combat-confounded. The first deployment/dome observations span deaths and avatar479→498 with changed listener position. In the second, avatar498 was125HP at deployment with a nearby patrol; later movement was refused on death and avatar538 was observed. No controlled shield-impact shots were accepted. Neither recording establishes a clean A/B, shield termination cause, impact behavior or acceptable loudness on either affected platform. The user report remains open.

Ready's inspected/cached stratagem list was `[118,4,83,22]`. Independent image review subsequently confirms that `a17-root-006.png` shows four empty UI slots earlier, while final `a17-root-018.png` shows four filled icons before Ready. Cache/inspect agreement alone can be stale; the final visual review matters. These are different moments, not evidence of empty slots at final Ready. The original immutable closure is clarified by `closure-ui-clarification-02.json`, preserving both image hashes.

Separately, a size-only bank candidate corrects53 schema-proven `uInMemoryMediaSize` fields; it is not the bank used in A17. Independent byte-level review passed, but runtime causality is unproved. The positive A17 waveforms show that the existing size discrepancies do not universally prevent output. Corrected-candidate gameplay/listening and the broader Windows/Linux silence report remain unqualified; no fix or publication acceptance is implied by this closure.
