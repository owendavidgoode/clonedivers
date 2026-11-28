# November 28 live feedback: staged repairs and remaining acceptance

Unreleased development work. These changes have not been installed into the
player's running session or published. The earlier startup observation proved
that a custom movie played, but it was the wrong movie.

## Repairs staged for the next controlled launch

- **Difficulty 12 locked:** the HF 0.5 backend rejected ID `3440558350` because
  it did not match the registered name's item hash. Both definitions now use
  `2686115976` (`0xa01ae088`), the upper 32 bits of Murmur64A with seed zero of
  `clonedivers.chaos-invasions:clone_wars#item`. The level remains 12 and copies
  native Super Helldive (`2695783738`). The native loader's contract, rather
  than only the client-visible label, is covered by a regression. Ordinary
  Galactic War selection still needs live acceptance; direct harness deployment
  bypasses this gate and cannot prove the fix.
- **Wrong startup intro:** restored Coastlake's [Venator hyperspace arrival](https://www.youtube.com/watch?v=hkVDSAyDkhE)
  from the SHA-verified assets published in `pack-2026.09.24-r12-files`.
  Both clone/commando patch-32 variants now contain the original 76-second,
  1920x1080, 24-fps, 1,824-frame Bink2 movie and its matching English audio.
  Other bundle resources and intro event IDs are retained. Source pins live in
  `build-inputs/venator-intro-r26.json`; rebuilding r26 requires these recovered
  blobs. Archive/header checks pass, but Bink2 playback and sync need an
  untouched startup capture, without `navigate.to_ship` skipping the movie.
- **Tiny reskinned weapon previews:** r26's generic character culling repair
  expanded weapons to humanoid bounds. The Liberator radius changed from about
  0.43 m to 3.28 m, making the selector camera zoom out. Restored r25 bounds
  for 66 weapon UNITs across all tiers/variants. Only the 28-byte bounds records
  change; geometry, skeletons, sidecar offsets, and runtime-protected assets
  remain exact. The builder now excludes the known weapon inventory from
  character-sized bounds repairs. Selector screenshots still need acceptance.
- **Greeting on Clones and stims:** disabled the unqualified pose-only trigger.
  It had no mode, armor, or second-actor qualification and could match an
  unrelated action. Production does not arm it. Replaced the synthesized WAV
  with a short excerpt from the actual [Adult Swim UK Robot Chicken video](https://www.youtube.com/watch?v=rxzXL3hwUp8),
  retaining a source receipt beside the WAV. This is containment, not a finished
  greeting feature: require Empire mode, two confirmed Stormtrooper actors,
  an actual greeting interaction, proximity/facing, cooldown, and negative
  stim/reload/death tests before enabling playback. Confirm clip trimming by
  listening before acceptance. LEGO Yoda death audio remains independent.
- **Offline preparation deleted its own inputs:** exercising the actual launcher
  exporter found that completed downloads became `Plan.Local` sources and then
  cache pruning deleted them because they were absent from `Plan.Missing`.
  Pruning now preserves every planned source by absolute path, including a
  hash-verified file with a stale cache filename. The regression exports and
  verifies a pack with only cached inputs while still removing unrelated stale
  downloads. This is shared Windows/Linux export code.

The combined appearance manifest SHA-256 is
`5dc6c35ea1d5f4c82fafda56b9df2ca9ee282b290cecd897c959566546c469b1`.
Local artifacts are under `D:/ClaudeWork/qa/v230-resume/venator-restored-v3`,
`weapons-restored-v1`, and `live-feedback`. New blob URLs are not published.
Use verified local cache inputs when preparing a test installation.
The actual launcher exporter subsequently prepared and verified all 144 selected
files (10,943,642,286 bytes) entirely offline. The receipt is
`D:/ClaudeWork/qa/v230-resume/live-feedback/prepared.json`; the installed pack
is unchanged. The ordinary gameplay planner offers the Yoda update, but skips
Chaos because its optional-default marker was already applied. The next local
deployment must explicitly replace and verify the rebuilt Chaos archive as well;
do not assume running the ordinary planner installs the D12 repair.

## Validation

- Windows suite: all checks pass, including the export-cache regression.
  Linux: 245 cross-platform checks pass. Bridge: 331 fixture checks pass.
- Windows Release publish with warnings as errors passes.
- Chaos: 8,294 native checks, 69 Lua checks, 19 delivery checks pass.
- Greeting/Yoda: 221 native checks pass, including the disabled production gate.
- Python: 3 live-feedback regressions and 7 r26 builder checks pass.
- Combined asset audit: 180 selections, 134 changed blobs, 132 archive
  preflights; 66 repaired weapon UNITs; geometry/rig/protected-resource
  preservation checked. This is structural evidence, not visual acceptance.

Native package SHA-256 / content hashes:

| Package | Bytes | ZIP SHA-256 | Content hash |
| --- | ---: | --- | --- |
| chaos-invasions 0.5.2 | 99931 | `6114c6d314a0e2adca51acd9126e9874c4ed4c00a510e045b913fa035f333adb` | `e0d69d737e9603a1a1dac99c165630b5fc6edd115223cebc0e5676ddc0599c2f` |
| empire-lego-yoda 0.2.3 | 79875 | `aec700db78d0fb10a2e08528bdfe2761242b6f33c7e4050ee67df0df036b6249` | `ca18d80c92893b2abdadbc9180876e4f07b9eec8e000f79b49dbe4e8476457f4` |

## Remaining reports

- **FRV engine audio:** user still hears a combustion engine on the hover tank.
  Read-only inspection of the native normal, Super Earth, Supply, and Flamer
  FRV loadout packages identifies their shared bank `7eddc17721735229`
  (17,870,964 bytes). The installed Clones pack provides no override for this
  bank. It does replace the normal FRV's heavy-machine-gun bank
  `9fbb55f24f28ca7b` in patch 27; weapon audio does not replace propulsion.
  Do not overwrite the whole shared bank indiscriminately. Resolve engine
  start/idle/throttle/stop media, preserve native events/RTPCs and unrelated
  collisions/seats/horn/weapons, then author and test repulsorlift audio.
  Native package/bank evidence is in `live-feedback/frv-audio`.
- **Enemy ships missing from destroyer skybox:** user screenshot shows Venators
  only. r26's Providence/Vulture resources and expanded bounds do not prove
  that a bridge scene actually spawns them. Trace the scene's live resource
  instances and package references; require clearly framed bridge captures
  over a CIS planet. The earlier distant skybox image is insufficient.
- **AT-ST muzzle too low and destruction debris:** carried over from AGY
  Clonedivers 2.1; not fixed by this batch. Preserve runtime-pinned walker
  assets until the muzzle/debris child identities are verified.
- **Classic LEGO megaphone/stud blaster:** recovered request remains open.
- **Video memory failure:** user reported exhaustion during session
  `7ff0f3add16d46f5a7458c14c4bc7b9f`. Relaunched raw HellForge, avoiding the
  GitHub-backed launcher, as session `e6bddcde4c744b3eb707dfd7352ae790`.
  The latter exited at about 15:40 Chicago with code 0. That exit alone does
  not establish whether the user quit or another error occurred. Read-only
  samples are in `live-feedback/memory-e6bddcde.jsonl`; no leak cause is
  established. Compare dedicated/shared GPU memory across repeated mission
  boundaries and record the actual allocation failure before claiming a fix.
- **Future request, recorded verbatim:** double-strategem counts for lvl 11
  and lvl 12. Do not silently interpret this as extra slots or extra uses.

## Full-mission automation acceptance

Carbon/Bingus currently qualifies deploy/leave and selected lab controls, not
objective completion followed by extraction. Leaving a mission is not a pass.
Extend the isolated `clonedivers-armory` profile, Invite Only, one local player;
never run a writing fixture against the user's `default` live session.

1. Capture untouched intro and bridge, verify the loaded pack/package hashes,
   owned Warbonds, selector framing, and normal D12 operation selection.
2. Deploy a deterministic supported mission and identify its real objective
   states. Qualify navigation and terminal/interact inputs independently.
   Mark unknown objectives unsupported instead of forcing their completion.
3. Exercise primary/secondary/reload/stim, a real stratagem delivery, enemy
   pressure, and death/reinforcement. Assert negative greeting events.
4. Add FRV delivery, boarding, idle, acceleration, coasting, reverse, stopping,
   exiting, reboarding, destruction, and a second FRV. Record audio to verify
   the engine responds to throttle and no loop survives exit/destruction.
5. Complete the actual mission objectives; request extraction, wait for the
   real transport, board it, and assert debrief/reward/ship transitions.
   Do not substitute leave/abort or memory writes to objective flags.
6. Run a second mission and compare GPU/private-memory baselines at equivalent
   ship and mission states. Save phase-tagged logs, screenshots and failures.

Each new control needs a bounded timeout and cleanup. A run is accepted only
when every required phase passes; unsupported phases remain explicit gaps.
