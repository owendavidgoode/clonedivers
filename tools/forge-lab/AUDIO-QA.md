# Isolated game audio evidence

Use Python 3.11+ with NumPy, vgmstream-cli and an offline launcher export as described in [the routing gate](../wwise-audio-packs.md). Run the offline tests from the repository root.

```powershell
python tools/forge-lab/test_record_game_audio.py
python tools/forge-lab/test_segmented_audio.py
python tools/forge-lab/test_audio_evidence.py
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

## Character cue controls

Keep the greeting disabled while interaction identity is unresolved. The SDK 20 `respond_to_emote` structure carries two entities and an undocumented integer. It does not establish that the actors performed the same salute. The synthetic pose and WAV checks in `forge-mods/empire-lego-yoda/tests/yoda_test.c` temporarily force qualification in that fixture only.

Use two consenting testers on separate private QA installations for any later qualification. Compare the ordinary on-screen interaction and timing on both sides. Record only the role, observed result and number of cues for each trial. Do not export player IDs, session logs, dialogue recordings or invitation details.

| Condition | Evidence required |
| --- | --- |
| Empire pair, valid reciprocal Stormtrooper salute | Both perspectives confirm the same pair and interaction. Only a separately qualified build should produce one shared greeting. |
| Pair reversed, repeated inside cooldown, third actor nearby | No duplicates or reassignment. Repeat after cooldown to check rearming. |
| Single or cancelled salute, hug, handshake, stim, reload, Clones or uncertain identity | No greeting. |
| Confirmed local eligible LEGO death with the reviewed variant | One local death cue even if two observers report the same death. Check a second life independently. |
| Ordinary torso, dismemberment without death, remote-only death or lost entity | No local death cue. |

Check the character mod’s local playback path separately. A game-process waveform alone cannot establish reception by another client or successful playback through an external mod host.
