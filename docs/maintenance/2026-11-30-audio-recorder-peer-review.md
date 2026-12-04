# Audio recorder evidence integrity review — 2026-11-30

Source-only review of `tools/forge-lab/record_game_audio.py`. All tests substitute
a fake PyAudio module and fake session/clock. No Windows audio device, game,
staging operation, output playback, or backup relocation was opened or invoked.

Four actual evidence-integrity problems were reproduced:

1. Periodic `qa.active()` calls discarded the returned identity, allowing a new
   active session's output to be attributed to the original session.
2. Session loss raised before sidecar saving, leaving the partial WAV without
   failure status or metadata.
3. An existing JSON sidecar was overwritten if its WAV was absent.
4. Callback frame counts were trusted independently of PCM bytes, permitting
   mismatched metadata and a shorter WAV to return as successful.

The recorder now checks session, PID, run and backend-run identity before opening
the stream, during recording, after WAV finalization and after device cleanup.
An exclusive sidecar reservation precedes device opening; WAV creation is also
exclusive. Existing evidence is refused rather than replaced. Finalization saves
`status=complete` only after session and frame checks pass; exceptions, including
interruption, preserve `status=failed`, the error and available partial counts.
An uncompleted/crashed reservation stays `recording`, never `complete`.

PCM callback payload length must exactly equal reported frames × channels × two
bytes. Callback errors are retained and abort the stream rather than disappearing
on its callback thread. After stream closure, the WAV frame count is compared to
the accepted callback total. Zero frames fail. The public Python `record()` entry
now enforces the existing CLI's label and 1–120-second constraints as well, and
rejects non-positive/fractional device rate/channel values before stream opening.
The preexisting loopback-only device requirement remains enforced.

Timestamp meanings remain explicit: `startedUtc` precedes device setup, preserving
compatibility with the existing phase analyzer and its approximation caveat.
`streamOpenRequestedUtc` narrows the setup window but is not a hardware timestamp
of the first sample. `finishedUtc` and `elapsedMonotonicSeconds` distinguish wall
time from the duration clock. `capturedSeconds` derives from accepted PCM frames,
not the wall-clock interval. No exact sample-to-screenshot synchronization is
claimed. Output is still the default Windows mix, not isolated game audio; a
complete recorder status does not accept sound identity, FRV behavior, or the
absence of dropouts. Callback status flags remain available for review.

Evidence on C: (chosen while D: was constrained):

- `C:/Users/goode/audio-recorder-peer-before.log`: original implementation,
  6 tests, 3 failed assertions and 2 errors. One error is the new expected status
  field absent on a normal recording; the other is the missing partial sidecar.
- `C:/Users/goode/audio-recorder-peer-after.log`: first fix run exposed one test
  sequencing assumption: the new pre-open session guard caused simulated loss
  before any samples. The loss fixture was moved to the next session read so it
  still tests preservation after actual simulated samples.
- `C:/Users/goode/audio-recorder-peer-final.log`: all 10 tests pass, including
  normal frame agreement, partial session-loss evidence, session replacement,
  final session change, invalid PCM, zero audio, orphan JSON/WAV preservation,
  invalid direct parameters/format, and refusal of a non-loopback device.
- `C:/Users/goode/audio-recorder-peer-review.json`: source hashes and counts.

Command from the development checkout:

```powershell
uv run --offline --no-project --python 3.13 --with pillow python -m unittest discover -s tools/forge-lab -p test_record_game_audio.py -v
```

The run53 armory route was also corrected in
`2026-11-30-run53-armory-audio-route.md`: root's actual run52 evidence shows
`point()` moving the Win32 cursor without game virtual focus. Prefer one short
arrow-key focus probe and screenshot; point-before-J is not a qualified selection
route without a current visible focus change. Existing recorded UI titles and
post-selection ID checks remain unchanged.

## Root peer review: early stream termination

Root independently identified an additional data-integrity gap: a stream could
stop after nonzero samples without callback errors, and the recorder would wait
the requested interval then mark the partial file complete. Two fake-device
controls reproduced this, including a stop in the final quarter-second polling
interval. The stream handle is now bound and `is_active()` checked during every
poll and once more immediately before leaving its context. Callback errors retain
their more specific error reason. Inactive streams fail with
`Loopback stream stopped before recording completed`, preserving finalized partial
WAV and failed sidecar. There is deliberately no activity check after context exit,
because normal cleanup stops the stream.

`C:/Users/goode/audio-recorder-early-stop-before.log` retains the two reproduced
false-success cases and the initially absent activity-check positive control.
`C:/Users/goode/audio-recorder-early-stop-after.log` records all **13 tests PASS**,
including normal context shutdown. `C:/Users/goode/audio-recorder-early-stop.json`
pins the updated source/tests. Earlier ten-test evidence remains unchanged.
No runtime stream was opened; D: QA/cache writes remained frozen.
