# Isolated game audio evidence

Use Python 3.11+ with NumPy, vgmstream-cli and an offline launcher export as described in [the routing gate](../wwise-audio-packs.md). Run the offline tests from the repository root.

```powershell
python tools/forge-lab/test_record_game_audio.py
python tools/forge-lab/test_segmented_audio.py
python tools/forge-lab/test_audio_evidence.py
python tools/forge-lab/test_audio_events.py
python tools/forge-lab/test_title_evidence.py
python tools/forge-lab/test_title_excerpt.py
python tools/forge-lab/test_cue_check.py
```

## Recording contract

Recording requires 64-bit Windows with WASAPI process loopback, the private invite-only lab session and exactly one matching game executable in the bound QA installation. There is no microphone or desktop fallback. Linux/Proton recording remains unqualified. Do not override the session or supply an arbitrary PID. Use a separate operator-activity guard to stop capture and discard the entire take on user input. The recorder alone cannot certify a hands-off run. Independently verify isolation with simultaneous 440 Hz and 880 Hz tones from two separate synthetic processes. Preserve their separate process-only WAVs, time overlap and identities. The offline FFT gate checks that each final second contains its own dominant tone in both channels with less than 1% foreign amplitude. Spectral checks alone cannot establish simultaneous capture or certify another machine.

Call `record_game_audio.record(label, seconds, kind="continuous")` in a worker with a fresh label. Use a separate `kind="triggered"` capture for a reviewed action. Duration is 1–120 seconds. Leave at least five seconds before the trigger and 18 seconds after a relay deployment. During that recording, call `mark(label, event, item, item_type)` at identity, trigger, effect and stop in sequence. Identity and effect capture the bound game window and hash the image. Check the actual images against the briefing, visible effect and ordinary action log. A delivery marker alone cannot prove a visible dome.

| Item | Type | Use |
| --- | --- | --- |
| FX-12 Shield Generator Relay | 22 | Ground deployment |
| Personal shield pack | 43 | Separate wrong-item negative |
| DC-15LE Heavy Repeater | 32 | MG-206 slot, called DC-15A in the request |
| FWMB-10K Heavy Repeating Blaster | 32 | Empire MG-206 slot |

The CLI uses a positional label and either `--kind triggered --seconds 60` or `--mark identity --item "FX-12 Shield Generator Relay" --item-type 22`. Keep the run’s audio folder intact. Unique capture directories store observations. WAVs and JSON are published atomically without reusing earlier labels. The recorder checks the session before, during and after capture. Reject missing packets, bus silence, callback faults, wrong image or PID, session changes, mismatched hash, capture gaps inside the recording, discontinuities and any marker in edge padding. Monotonic stamps are Windows performance-counter nanoseconds. WAVs are stereo 48 kHz PCM16.

## Guarded multi-mission windows

Use a fresh 64-bit Windows harness process for each game session. The process loopback API captures the game PID and its descendants. Exclude live voice chat and any other personal audio routed through the game. Use the approved private lab with one game, a running `IdleGuard`, and the exact `hd2h.paths.Paths.for_hellforge` object used to launch it. The harness must already be importable. This option never creates a game, changes settings or sends input.

```python
from hd2h.state import State
from segmented_audio import Segments

manifest = State(paths.state).load()
with Segments(manifest, paths, check, seconds=3600) as audio:
    audio.control("bridge-neg", seconds=30)
    negative = audio.wait("bridge-neg")
    # Pass this callback to one reviewed relay action in the existing harness.
    def marker(event, item, item_type):
        return audio.mark("relay01", event, item, item_type)
    # The harness must emit identity, trigger, effect and stop before wait().
    # After that action, read its path using audio.wait("relay01").
```

Use `check` from the already armed idle monitor. It runs on background threads and must return exactly `True` while quiet. A false value, exception, stale activity monitor, game exit or changed manifest aborts the recording. On cancellation, let the exception leave the context. It discards unfinished audio. Prior completed windows remain under the bound run's `audio` folder. The game and harness directories must be canonical local paths. Do not share the capture folder or private manifest.

Set `keep_partial=True` on `Segments` only when diagnosing intermittent gaps. An interrupted interval with a verified game route and trustworthy timestamps writes a separate `.partial.wav` and `.partial.json` pair. The sidecar records the gap and discontinuity positions relative to that WAV in 48 kHz frames. Affected intervals still fail `wait()`, timeline validation and normal context exit. This option cannot recover user-interrupted audio or change the result of a failed test. Keep any partial evidence private.

For a guarded segmented run with suspected reader stalls, pass `buffer_ms=500` to `Segments`. The option accepts integer milliseconds from 100 through 1000. Omit it to keep the 100 ms WASAPI request. The option changes the requested device buffer only. The memory ring, capture clock, polling rate, gap checks, markers and control requirements stay the same. Use `keep_partial` independently.

With the buffer option, check `reader.capacityFrames` and `capacityMs` in each sidecar for the measured WASAPI capacity. A null capacity means the interface did not report one. Inspect `capacityResult` for its HRESULT. The clock and background thread fields identify the reader. `maxPollIntervalNs`, `maxPollAtFrame` and `anomalyCount` are cumulative through the snapshot. The bounded `readerAnomalies` list contains packet flags, poll intervals and clock and device position differences in frames. Incident positions are relative to the segment and can be negative for a gap crossing its start. The last 128 incidents are available before filtering. Use the complete segment gap and discontinuity lists for rejection. A device position cannot overrule a QPC gap. Interrupted windows without retained audio can leave a diagnostic `.dropped.json` under an active guard. Session failure or operator activity stops collection.

Entry primes seven seconds of audio. The 125-second memory ring exports only requested controls and labeled windows. Controls start at the next whole second relative to stream start. Each action retains at least six seconds before trigger and eighteen after trigger, plus identity and a second after stop. Give each sequence a fresh label. Multiple windows can overlap. The maximum window is 120 seconds. Normal exit waits for queued windows. Keep the same private game open until all are written. Reject incomplete markers, silence, timing gaps, discontinuities or expired pre-roll. A loading gap elsewhere in the ring does not disqualify unrelated windows. A native timestamp fault ends capture. The session limit is 30 to 10,800 seconds.

A bridge recording is a background control only. Use the actual personal pack for the relay negative. Use the observed Empire HMG label only when verified on screen. Guarded synthetic tests exercise windowing, concurrency, session changes and interruption offline. The streaming reader still needs a real private multi-mission trial with independent controls before relying on it for release evidence.

## Comparison

Use the variables in the routing gate example and set `$proof` to an offline controls directory containing the simultaneous tone WAVs. For a new capture supply an independent negative WAV from the same run, sidecars and markers. Keep continuous and triggered evidence separate.

```powershell
$common = @('--tones', "$proof\440.wav", "$proof\880.wav",
            '--decoder', $env:VGMSTREAM_CLI, '--launcher-dir', "$qa\exports\commandos",
            '--catalog', 'Clonedivers/Resources/hellforge-clones-r31.json')
python tools/forge-lab/audio_evidence.py @common --kind relay --capture "$run\audio\relay.wav" `
  --negative "$run\audio\personal.wav" --pid $gamePid --session $sessionId --out "$qa\relay.json"
foreach ($kind in 'relay','hmg') {
  python tools/forge-lab/audio_evidence.py @common --kind $kind --replay $proof --out "$qa\historical-$kind.json"
}
```

Historical replay requires the pinned Commandos positives `clones-relay.wav` and `clones-hmg.wav`, with `bridge.wav` and `ground.wav` controls. The first 23 seconds of the relay clip contain the personal pack. Historical inputs have no current session attestation.

Templates are decoded from the verified winner. Use a normalized correlation threshold of 0.32 on the 2 kHz relay tracks and 0.60 on the differentiated 8 kHz HMG mono track. Require a margin above reversed and wrong-event controls exceeding 0.08. Relay requires activation plus two hum occurrences spaced 4.011 ± 0.030 seconds apart. Neither a fade nor the third waveform proves shutdown. The five 200 ms HMG waveforms have event aliases. The separate 223 ms sample belongs to another event in Clones. Do not infer the posted event from a shared waveform. HMG thresholds cover the pinned Clones bank only.

A match documents waveform evidence. Listen at equal levels, inspect clipping and timestamps, and retain quiet, crowded and negative repetitions separately for each mode and tier. Check range, transitions, impact, visible expiration and simultaneous sounds independently. Runtime sign-off is separate.

For Empire use the r60 catalog, matching Empire export and the Empire item name. Its five HMG templates have 33024, 32639, 35312, 39168 and 43264 frames at 48 kHz. The 200 ms attacks are diagnostic only. Full-length Empire matches remain exploratory until independently calibrated.

## Ambient mission dialogue

Keep the continuous WAV and its sidecar together. Verify the session's active pack against the same export and content audit first. Supply two independent unrelated game-only WAVs, each longer than every candidate line. Use a fresh report path.

```powershell
python tools/forge-lab/audio_voice_evidence.py --capture "$run\audio\ambient.wav" `
  --pid $gamePid --session $sessionId --catalog Clonedivers/Resources/hellforge-empire-r60.json `
  --launcher-dir "$qa\exports\empire" --content "$qa\content" --decoder $env:VGMSTREAM_CLI `
  --control "$proof\bridge.wav" --control "$proof\ground.wav" --out "$qa\ambient.json"
```

The check verifies active stream owners and SHA256 values for `Mission_SEAF_VO`, groups identical bytes and skips clips under 250 ms or longer than the capture. It screens mono 2 kHz correlations at 0.25, then requires a differentiated 8 kHz correlation of at least 0.60 within 5 ms of the same offset and more than 0.08 above reversed and independent controls. Matches identify waveform playback only. Check audibility, concurrent speech, contextual fit and event identity separately. A miss can result from masking or time and pitch variation.

Use `--family seaf` (default), `extraction`, `control`, `admiral`, `eagle`, `crew` or `player`. The player family covers the four selectable soldier voice banks. Use one worker by default or `--workers 2`. Keep every aliased bank and stream in the report. The extraction family searches both pilot banks. For the three reviewed native pilot fallbacks pass `--native-data` with an offline copy of build 25480438 data including bundles.nxa. Without that input the unmatched native rows appear under `nativeNotScanned`. A missing exported stream still fails. Newly generated content reports bind the catalog and compressed inventory hashes. With historical reports verify those files independently.

For each mode record distinct equipped voice previews, then ordinary field calls and mission radio both alone and overlapping, including the extraction request, cancellation if it happens naturally, approach and liftoff. Repeat after restart. Verify selector and actor with separate visual evidence. Compare audible words, gain and clipping with the reference. One waveform cannot identify a unique event or prove speech intelligibility.

## Character cue controls

For a 0.2.5 log, add `--mode empire`, `--mode clonedivers` or `--mode commandos` to character_evidence.py with `--mod-log` to cross-check avatar, kit, body, eligible visual and duplicate attempts. Use a single uninterrupted session. A reused avatar/network pair is ambiguous. A log cannot prove peer identity, death state, audio playback or reciprocal behavior. Without the mode flag the historical check only counts attempts. For later candidate catalogs pass `--clones-catalog` and `--empire-catalog` to audit_character_audio.py alongside a new matching 360-row launcher witness.

Keep the greeting disabled while interaction identity is unresolved. The SDK 20 `respond_to_emote` structure carries two entities and an undocumented integer. It does not establish that the actors performed the same salute. The synthetic pose and WAV checks in `forge-mods/empire-lego-yoda/tests/yoda_test.c` temporarily force qualification in that fixture only.

Run this offline on the private 0.2.5 source ZIP. For historical observations use the matching 0.2.4 package. The optional input is a single completed character mod log from the same installation. Keep both local.

```powershell
python -B tools/forge-lab/character_evidence.py --package $package --mod-log $characterLog
python -B -m unittest discover -s tools/forge-lab -p test_character_evidence.py
```

The 360-selection audit in `audit_character_audio.py` applies the same checks before calling the offline host. They pin both supplied WAVs, their exact format and duration, the greeting source declaration and the reviewed source files. The original excerpt's declared source hash and trim come from `audio/stormtrooper-salute.source.json`. The check does not fetch or reproduce that source, determine distribution rights or verify a compiled DLL. Re-review any source change before updating the pins.

The log must match the reviewed package version. Current Clone and Commando sets arm 12/26 compact body bindings and Empire arms 14/26. Historical 0.2.4 counts were 16/30 and 14/30 respectively. Slots 4 through 7 are retired to preserve later indices. Test ordinary Clone DP-40 and AF-02 deaths on both body types as negatives, then compact LEGO Clone armor and Empire DP-40 and AF-02 as positives. A helmet alone never qualifies.

The optional log is an independent observation. The checker rejects missing or multiple arming lines, enabled greetings, greeting attempts and incomplete death requests. It only reports counts and variant coverage. A successful local playback request still requires listening and a matching visual death. The SDK event has no verified interaction type. Neither a log nor two simultaneous poses can count as a reciprocal receipt, so the greeting stays disabled.

Use two consenting testers on separate private QA installations for any later qualification. Compare the ordinary on-screen interaction and timing on both sides. Record only the role, observed result and number of cues for each trial. Do not export player IDs, session logs, dialogue recordings or invitation details.

| Condition | Evidence required |
| --- | --- |
| Empire pair, valid reciprocal Stormtrooper salute | Both perspectives confirm the same pair and interaction. Only a separately qualified build should produce one shared greeting. |
| Pair reversed, repeated inside cooldown, third actor nearby | No duplicates or reassignment. Repeat after cooldown to check rearming. |
| Single or cancelled salute, hug, handshake, stim, reload, Clones or uncertain identity | No greeting. |
| Confirmed local eligible LEGO death with the reviewed variant | One local death cue even if two observers report the same death. Check a second life independently. |
| Ordinary torso, dismemberment without death, remote-only death or lost entity | No local death cue. |

Check the character mod’s local playback path separately. A game-process waveform alone cannot establish reception by another client or successful playback through an external mod host.

## Cue-level pilot runs

Use separate manifest-matched recordings from one private game for each comparison. Preserve the underlying recipe, selector, prior mode, actual visible label and deployment result in the case log. For a guarded background negative use `Segments.control("bridge01", 30)` and wait for completion before the action. A type 43 personal pack negative requires its own full marker sequence with the normalized label `Personal shield pack` and reviewed images. The ordinary 22/32 action helper cannot produce that separate negative. Use `relay01` or `hmg01` for the marked action label and a new number for each trial.

```powershell
python tools/forge-lab/cue_check.py @common --kind relay --scene quiet `
  --capture "$run\audio\relay01.wav" --negative "$run\audio\personal01.wav" `
  --pid $gamePid --session $sessionId --out "$qa\relay-quiet-01.json"
python tools/forge-lab/cue_check.py @common --kind hmg --scene crowded `
  --capture "$run\audio\hmg01.wav" --negative "$run\audio\bridge01.wav" `
  --pid $gamePid --session $sessionId --out "$qa\hmg-crowded-01.json"
python tools/forge-lab/cue_check.py @common --kind relay --replay $proof --out "$qa\relay-baseline.json"
```

Supply the exact matching catalog and export in `$common` for each run. The pinned historical replay accepts Commandos only. Exit 0 means the requested waveforms matched. Exit 1 with an inconclusive report means insufficient waveform evidence. Invalid inputs fail before report creation. Verify the deployment and action from the original images, ordinary case and logs before assigning a match to an item. A visual-only fallback keeps the entity unresolved.

Read `references` for selector, patch, bank, decoded lengths and aliases. `comparison` retains marker times in recording seconds, ranked positive and reversed correlations, pre-trigger and unrelated controls, accepted waveform hits and channel or mono analysis. `summary.cues[].offsets` uses seconds from the trigger or start of the historical positive window. `summary.mixBefore`, `mixDuring` and optional `mixAfter` report whole-mix levels and clipped samples. Listen at matched levels offline without changing system volume. Keep original levels. The matcher performs no pitch search. Inspect packet gaps and quiet regions separately. The scene is supplied by the operator.

| Case in both packs | Evidence available | Still requires observation |
| --- | --- | --- |
| C01 slot 32 | Five templates in bank `9fbb55f24f28ca7b`, event `825e6711`. Coincident peaks within 15 ms form one group. Leading scores within .08 stay ambiguous. | Owned item, player slots, individual and overlapping onsets, sustained fire, stop tail, reload, range, alternate mix, ship transition. Onset groups are candidates, never a shot count. |
| C01 adjacent cue | Media 780946295 is referenced directly by `91cfe70a`. Its 223 ms Clones recording is separate. Empire shares its bytes with 16176572. | Establish the actual event in play. A missing match on a slot 32 sample cannot establish a defect. |
| C01 other families | Inspect the selected inventory and sound routes before choosing new templates. | Independent trials for each player slot, SEAF, sentry, impact, air, orbital, radio including restored pilot abort lines and simultaneous emitters. |
| C02 type 22 | Bank `e8a04c9d4ec99f36`. Event `f1987f01` reaches 18511614 and 106073361. Require activation before repeated hum. 49360412 also shares waveforms across events. | Observe briefing, inbound, active dome, cooldown, impact under load, natural end, inside/outside, pack switch. Check Empire crimson by day and night, Clones blue. Require independent marks for impacts and shutdown. Compare with known good and native reference. |

For each event keep three quiet, three crowded and three independent negative repetitions per pack on the reference tier. Add low/high smoke, Proton critical trials and controls for each variant. Use a dedicated one-game route on the tested OS. Windows process isolation does not qualify Proton. Unsupported routes, uncertain identities and transformed audio stay open for review.

## Passive title observation

In a protected, spawn-safe Windows supervisor with the approved harness already importable, wrap a fresh private launch. Keep the startup callback and idle monitor active until the probe finishes. Do not send input or navigate during this interval.

```python
from title_evidence import TitleProbe

# Inside the supervisor's guarded main function.
with TitleProbe(paths, check, label="title01", mode=mode, seconds=120, note=log) as probe:
    manifest = session.start(paths, **private_options, note=probe.note)
    report = probe.finish(manifest)
```

The game PID marker starts a child process-loopback recorder before the agent handshake completes. The worker captures only the bound game window at about 1 Hz, with frame time brackets and hashes. No existing session, repeated marker, late attachment or desktop fallback is allowed. A guard refusal invalidates the take. Leading padding over 100 ms, internal gaps or discontinuities move an otherwise verified recording to a separate `startup.partial.wav` and `startup.partial.json` pair. Use the returned capture path. These files retain all timing, padding and gaps for diagnosis. No partial recording qualifies as complete. Timestamp faults, missing route, identity changes and idle guard failures discard the take. Keep the WAV, JSON and capture directory together in the private run. A complete capture says nothing by itself about whether the title played.

```powershell
python tools/forge-lab/title_check.py --catalog $catalog --launcher-dir $export `
  --capture "$run\audio\title01.wav" --session $sessionId --pid $gamePid --out "$qa\title01.json"
```

Omit all three runtime arguments for asset-only verification. The check follows event 212772244 to sound 628788775 and media 193288922, verifies the selected Bink and PCM hashes, 1080p24 duration and underlying English caption key `E7E443A0`. The Clones and Commandos film is 76 s and Empire is 38 s. The Empire sound includes 16 ms beyond the film. A shared soundtrack does not identify which mixer path was active.

Runtime analysis estimates soundtrack boundaries with mono 2 kHz correlation, requiring a .45 full-length match and a .20 lead over the reversed control. Every full second must reach .30 within 25 ms, with at least half a second of recording on each side. Check the frame list for visual bookends and coverage, title and mode identity, animation, aspect, full playback, caption suppression, stutters and any skip. Frame sampling can miss short defects. The report shows gaps near the inferred film including a half-second margin. A partial take remains diagnostic and returns a nonzero exit even when the apparent movie interval is unbroken. Independent listening, title review, ordinary caption controls and a separate skip trial remain necessary.

### Complete soundtrack excerpt

After the supervisor publishes `session.json`, `before.json` and `title.json`, keep those receipts with the original private run. The following offline check uses only those artifacts, the matching launcher export and the recorded game evidence. Set `$case` to the supervisor evidence folder and use a new local output directory outside the game and source trees.

```powershell
$excerpt = @('--supervisor', $case, '--launcher-dir', $export, '--catalog', $catalog, '--out', "$qa\movie")
python tools/forge-lab/title_excerpt.py @excerpt
python tools/forge-lab/title_excerpt.py @excerpt --verify
```

This creates a private `excerpt.wav` and `excerpt.json` only when the full-length soundtrack match has visual coverage and a half-second unbroken margin on each side. The output keeps exact stereo PCM16 frames at 48 kHz, beginning at `firstFrame` and stopping before `endFrameExclusive`. The source status stays unchanged. Missing packets overlapping the interval by even one frame, uncertain timing, trimming, a broken process route or a different selection fail the check. The verification pass rechecks the files, supervisor hashes, source WAV and sidecar hashes, frame images, interval, excerpt bytes and receipt. `excerpt-complete` applies only to the extracted interval. A partial source remains partial. Never publish or redistribute the recording or infer subjective acceptance from this measurement.

## Voice revision provenance

```powershell
python tools/forge-lab/audit_voice_revisions.py --content "$qa\content" --r55 "$packs\empire-r55" `
  --manifest "$cache\v24_voices\manifest_v24.json" --out "$qa\voice-revisions.json"
```

The offline revision check needs the approved local source metadata and the nine inventories produced by the content audit. It verifies 170 revision jobs, 103 preview sources and 785 clean fourth-slot sources. Review pronunciation, context, overlapping speakers and subtitle timing separately. Keep metadata and recordings private.
