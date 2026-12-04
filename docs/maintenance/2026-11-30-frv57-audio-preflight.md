# FRV57 audio preflight and listening boundary

Read-only preflight; no stream/device was opened, and no game input, staging or
network upload occurred. Root owns run57 and its bounded recording.

## Capture readiness

The offline cached environment successfully imports Python 3.13,
PyAudioWPatch 0.2.12.9 and Pillow 11.0.0:

```powershell
uv run --offline --no-project --python 3.13 --with pyaudiowpatch --with pillow python tools/forge-lab/record_game_audio.py frv57-hover-phases-01 --seconds 75
```

This is the root's prospective command, not an executed recording. The existing
recorder reserves unique names, validates loopback format and session identity,
checks callback/frame integrity and stream activity, and preserves partial WAV
with failed metadata when capture fails. Wait for its recording-start line and
retain pre-roll before the first ordinary action. Its current default-output
device is selected at recording time; imports do not establish device readiness.

The last saved endpoint was `Line (ZOOM L-8 Audio) [Loopback]`, stereo 44100 Hz.
Require the new metadata's actual device/rate/channels/status/callback flags.
Recording is the whole output mix, so speech/combat can mask vehicle sounds.
Wall-clock phase alignment remains approximate; `startedUtc` precedes stream
opening. `streamOpenRequestedUtc` narrows that context but is not first-sample
time. Monotonic elapsed duration does not establish sample-exact UTC alignment.

## Actual listening capability result

Tool discovery found no local audio-understanding endpoint. A bounded existing
hover-reference WAV excerpt was forwarded via `functions.audio` without printing
base64. The tool returned exactly:

> audio content omitted because you do not support audio input

Thus this assistant cannot hear these clips in this session. Emission/playback
links, WAV metadata, PCM statistics and whole-file correlation cannot substitute
for listening. No perceptual gate was accepted by this check. A human or an
audio-capable reviewer must supply the listening observations; retain reviewer,
time, exact clip hash and phase-specific notes. No remote upload is proposed.

## Auditable comparison procedure

1. Preserve the original recording and sidecar, staged bank hash, input receipts
   and HUD/state screenshots. Reject incomplete recording as full-phase proof.
2. Run the existing `tools/analyze-frv-audio-capture.py` against those exact files.
   Its timestamped windows are navigation aids, never automatic state acceptance.
3. For each independently witnessed state, tag a playback interval with source
   WAV hash, integer start/end frame, sample rate, screenshot and input receipt.
   Preserve unmodified source PCM if making short WAV clips; record derived hash.
   Keep transition pre/post-roll. Do not normalize away gain differences or mix
   native and modified trials into one purported run.
4. Reviewer listens to the tagged interval and corresponding saved reference,
   recording audible onset/continuity/change/cessation, clipping/pops, masking,
   and confidence. An uncertain/masked phase remains open. Compare native and
   modified **live** state-matched recordings when judging runtime preservation;
   a standalone source loop does not reproduce engine RTPC mixing or playback.
5. Keep startup/boarding, stationary idle, actual acceleration, moving coast,
   brake-to-zero, reverse, stationary idle return and exit/shutdown separate.
   Exit is not proof the engine shuts down. Horn, gun, impact, destruction and a
   second actually driven FRV are separate observations.

Source reference pair for media `1040024704` is already retained:

- Native-labelled decoded reference:
  `D:/ClaudeWork/qa/v230-holistic/frv-audio/engine-1040024704.wav`
  (48000 Hz mono, 623329 frames). Saved loop metadata identifies the matching
  native Wwise media; the present preflight does not re-decode its provenance.
  SHA256 `9d8fc9151b72e1cb06eccb52a43aa7d42e31a81c2369454beb1ede517fc4b250`.
- Modified authored reference:
  `D:/ClaudeWork/qa/v230-holistic/frv-hover-v1/1040024704.wav`
  (24000 Hz mono, 192000 frames), plus `1040024704.decoded.wav` independently
  decoded from the candidate. `independent-decode.json` records all twelve
  replacement media's lossless comparisons; `report.json` pins generated WAVs.
  Both WAV files currently hash to
  `d97b5dd3fabdd0739a34c6fc05852f65fe6ce484baf4b03712acf55388d0a7fd`.

These are loop references, not startup/brake/shutdown labels. The prior bank
audit preserved 1254 unrelated media and changed twelve propulsion loops; native
routing preservation is not live audible-state acceptance.

## Existing recording truth

Run `20261128-214608-mods-hellforge/audio/frv-idle-throttle-coast-reverse.wav`
starts after boarding and has no recorded exit, so startup/shutdown are absent.
Saved screenshots establish: idle650RPM/0kmh; throttle3646RPM/0kmh against a rock;
coast650RPM/0kmh; nominal brake4328RPM/33kmh after S; reverse5000RPM/41kmh;
idle-return1659RPM/13kmh. Acceleration, moving coast, brake-to-rest and stationary
idle return cannot be accepted from those filename labels. Prior offset-only
whole-mix correlation was inconclusive, not evidence of missing hover audio.

The eight-state procedure remains in `2026-11-30-assets-audio.md`; use the next
fixture only for the remaining actual states. Do not repeat an obstructed sweep
or extend the landed budget merely to fill labels. This preflight closes no G35
runtime audio or release gate.

## Saved ordinary briefing selection witnesses

Read-only re-view of run `20261128-214608-mods-hellforge`:

- `observations/frv-standard-confirm.png` at 03:59:35.777805Z shows **SUPPLY**
  category, **M-102 GUNNER FRV** focused. The scrolled four-column grid places it
  at visible row4/column4, center about267,498 in1280x720. Its icon has three white
  horizontal rounds over a cyan vehicle silhouette.
- `observations/frv-identification-third.png` shows **M-103 SUPPLY FRV** focused
  immediately left, visible row4/column3, center about210,498. The icon has a white
  stacked supply/ammo shape over cyan vehicle. These are relative icon hints for
  this saved scroll state, not fixed screen coordinates guaranteed in run57.
- Old `player-input.jsonl` records focus/point267,498 at21:59:35-06:00 and a click
  there at21:59:55-06:00. The first landed inspect at22:00:31-06:00 confirms
  `[118,10,115,105]`; Gunner105 selected, Supply26 only hovered in saved image.
- Supported `control-catalog-25480438.json` explicitly maps `M-102 Gunner FRV`
  to105 and `M-103 Supply FRV` to26 (Incinerator is135).

Use current ordinary keyboard focus and screenshot witnesses, then inspect the
applied IDs. Do not replay the old point/click coordinates as qualified focus:
run52 established that current Win32 cursor movement can leave virtual UI focus
unchanged. Current localization0.2.3 fixes the older screenshots' wrong native
citations; the desired final citations are Gunner and Supply respectively.
