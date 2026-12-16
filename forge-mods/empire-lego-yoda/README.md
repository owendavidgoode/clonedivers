# Empire & Clone LEGO Yoda Death & Stormtrooper Salute (`clonedivers.empire-lego-yoda` `0.3.0`)

Version 0.2.8 clears death-cue eligibility when an intermediate lifecycle poll observes a different positive avatar mapped to the local network ID.

Version 0.2.7 requires a new living observation after a confirmed change of local player or avatar. If the same player’s network mapping is briefly unavailable while a death is confirmed, the cue can still retry inside its existing time limit.

Version 0.2.6 checks the current outfit again on death. It skips the cue if the entry was replaced, duplicated or removed. Offline packaging now checks the archive before replacing the last complete copy.

Offline native mod (`v0.3.0`) for HellForge `0.4.0-beta` / `0.5.0-beta` / SDK 16 / build `25480438`.
Client only (`gameplay: false`, `coop: per-player`); no Lua loader, engine audio hooks, or memory writes.

## Features

1. **LEGO Yoda Death (`audio/classic-lego-yoda-death.wav`):**
   - Reads applied category-0 armor, never menu selection or helmet. Built-in and `yoda-torsos.json` pairs cover
     14 Empire and 12 Clone compact LEGO body bindings across the supplied five tiers.
     Version 0.2.5 retires Clone DP-40 and AF-02 on both body types. The r31 models use
     ordinary Clone geometry. Empire keeps its compact models. The four unused slots
     preserve historical visual indices. The active total in new logs is 26.
   - Supports 1-4 player co-op by resolving the local peer across `PlayerManager` slots `0..3`, surviving
     mid-mission slot compaction on peer disconnects, caching a fresh local avatar with native health `life < 2`
     and the exact applied record, and sharing an 8-slot consumed `(peer, avatar, network)` deduplication ring
     across `HF_ON_PLAYER_DOWN` and the 100 ms poll route. Remote player deaths remain silent.

2. **Reciprocal Stormtrooper salute in 0.3.0**
   - Each client listens for its own pair on the ship or in a mission. The reviewed registry must resolve all
     14 Empire bindings, both r58 Storm chest assets and zero Clone bindings. B-01 brawny qualifies only
     for greetings. Custom torso registries remain usable for deaths and disable greetings.
   - Both peers must have distinct living avatars, unique applied category-0 armor, current unit generations
     and the 107-node Helldiver skeleton. The detector uses a 400 ms stationary hold, right hand height and
     speed relative to the head, lowered left hand, inventory in missions and a three-second veto after a heal.
     Pose recognition is heuristic. Validate stims, reloading and both salute animations on two clients.
   - Face each other within 8.5 m. Hold together or reply within three seconds. Both must release before
     another exchange. Each machine enforces an eight-second cooldown per pair. No cue is broadcast.
   - Removing `audio/stormtrooper-salute.wav` disables greeting polling. The supplied 1.2 s clip and its
     source receipt ship together. Playback is local and may be refused while another cue plays.

## Playback & Operational Notes

Playback uses Windows `winmm` `PlaySoundW` with in-memory WAV buffers. Local, non-positional, additive; does not
modify Wwise soundbanks or game state. Logs `yoda attempt ...` and `salute attempt ... result=started/refused`.
Restart the game after changing staged packs or drop-in `audio/` files.

## Private offline build

Supply the authorized original `classic-lego-yoda-death.wav` from the existing local preview library. Its SHA256 is listed in `CREDITS.md`. Keep it outside source control. A clean build requires this input, local Forge CLI with adjacent SDK headers, Zig and one or more staged launcher selections. Use PowerShell from this folder.

```powershell
.\build-offline.ps1 -Cli $cli -Zig $zigFolder -Candidate $empireExport,$clonesExport `
  -DeathWave $privatePreview -BuildRoot $privateBuild -Out $privateOutput
```

Version 0.2.3 could package without the death recording, leaving the cue silent. Version 0.2.4 checks the original input, verifies the exact staged recording with the runtime loader and verifies the finished ZIP. The offline host rejects a missing or altered recording and tests local death, duplicate, remote, stale, non-LEGO and unqualified pose cases using a playback stub. These checks do not establish audible playback in a live client. Keep all generated workspaces and ZIPs private.
