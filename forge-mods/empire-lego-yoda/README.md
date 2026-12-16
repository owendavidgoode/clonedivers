# Empire LEGO Yoda Death & Stormtrooper Salute 0.3.1

Client-only native mod `clonedivers.empire-lego-yoda` (`gameplay: false`, `coop: per-player`) for
HellForge SDK 16 or later and build `25480438`. It reads game memory and plays two local sounds.
No Lua loader, hooks, engine audio calls or memory writes.

## LEGO Yoda death

- Plays `audio/classic-lego-yoda-death.wav` once when the local player dies in a compact LEGO body.
  Remote deaths stay silent.
- Reads applied category-0 armor, never the menu selection or helmet. The built-in list and
  `yoda-torsos.json` cover 14 Empire and 12 Clone compact LEGO bindings (26 active). Four retired
  slots keep older visual indices stable.
- Works in 1-4 player co-op. The local peer is found across player slots 0-3 and followed when slots
  compact after a disconnect. A death needs a fresh living observation, native health confirming
  death, the same applied armor record and unchanged staged archives.
- The SDK down event and the 100 ms poll share an eight-entry `(peer, avatar, network)` ring, so one
  death requests one cue.

## Reciprocal Stormtrooper salute

- Each client listens for its own pair, on the ship or in a mission. Nothing is broadcast.
- The reviewed registry must resolve all 14 Empire bindings, both r58 Storm chest assets and zero
  Clone bindings. B-01 brawny qualifies for greetings only. A custom torso registry still works for
  deaths and turns greetings off.
- Both players must be alive in reviewed Empire armor with a current 107-node Helldiver skeleton,
  face each other within 8.5 m and salute: hold together, or reply within three seconds. Both must
  lower the arm before the next exchange. Each machine applies an eight-second cooldown per pair.
- The pose check is heuristic: 400 ms stationary hold, right hand height and speed relative to the
  head, lowered left hand, free hands in missions, and a three-second pause after any heal.
- Removing `audio/stormtrooper-salute.wav` turns greeting polling off. The clip and its source
  receipt ship together.
- Proof for the salute: offline host tests only. Validate stims, reloads and both salute emotes on
  two clients before relying on it.

## Cost per 100 ms sample

- The entity table layout is resolved once when the game loads.
- Health lookups use a four-entry cache, one per polled avatar.
- The poll reads each player's applied armor record only. The full kit-table uniqueness scan and
  the staged-archive check run once, when a salute cue is due.
- Startup scans the staged patch directory once, with one row-table read per archive.

## Playback and logs

Playback uses `winmm` `PlaySoundW` from memory: local, non-positional and additive. A request can be
refused while another cue plays. Logs `armed: version=0.3.1 ...`, `yoda attempt ...` and
`salute attempt ... result=started/refused`. Restart the game after changing staged packs or
`audio/` files. A salute WAV whose RIFF size runs past the file is rejected.

## Private offline build

Supply the authorized `classic-lego-yoda-death.wav` (SHA256 in `CREDITS.md`) from outside source
control, the local Forge CLI with its SDK headers, Zig and one or more staged launcher exports.

```powershell
.\build-offline.ps1 -Cli $cli -Zig $zigFolder -Candidate $empireExport,$clonesExport `
  -DeathWave $privatePreview -BuildRoot $privateBuild -Out $privateOutput
```

The script checks the death recording, builds the DLL, runs `tests/yoda_test.c` against each export
and verifies the finished ZIP. The host uses a playback stub: it does not establish audible playback
in a live client. Keep generated workspaces and ZIPs private.
