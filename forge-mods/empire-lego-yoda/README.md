# Empire & Clone LEGO Yoda Death & Stormtrooper Salute (`clonedivers.empire-lego-yoda` `0.2.8`)

Version 0.2.8 clears death-cue eligibility when an intermediate lifecycle poll observes a different positive avatar mapped to the local network ID.

Version 0.2.7 requires a new living observation after a confirmed change of local player or avatar. If the same player’s network mapping is briefly unavailable while a death is confirmed, the cue can still retry inside its existing time limit.

Version 0.2.6 checks the current outfit again on death. It skips the cue if the entry was replaced, duplicated or removed. Offline packaging now checks the archive before replacing the last complete copy.

Offline native mod (`v0.2.8`) for HellForge `0.4.0-beta` / `0.5.0-beta` / SDK 16 / build `25480438`.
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

2. **Stormtrooper greeting (playback currently disabled):**
   - Vanilla Helldivers 2 Salute emotes (*Super Earth Salute* and *Casual Salute*) have no dedicated Wwise VO event.
   - Contains the requested short Robot Chicken excerpt (`audio/stormtrooper-salute.wav`,
     24 kHz 16-bit mono PCM, 1.2 seconds); source, trim and hashes are recorded beside it.
     Any valid replacement RIFF/WAVE file (`<= 4 MB`, 1-2 ch PCM or IEEE float, 8-96 kHz) placed at
     `<mod_folder>\audio\stormtrooper-salute.wav` automatically overrides the default clip, and removing the file
     gracefully disables Salute polling with zero per-tick overhead.
   - The previous detector monitored the **local** player's 107-node Helldiver avatar scene graph (`0x4D1C334D294DFA97`) read-only
     in both `HF_STATE_SHIP` (Star Destroyer bridge) and `HF_STATE_MISSION` (compatible with both 2,048-slot and
     relocated 4,096-slot `EntityManager` tables via `clonedivers_em_layout.h`), firing `PlaySoundW`
     (`SND_MEMORY | SND_ASYNC | SND_NODEFAULT | SND_NOSTOP`) once per rising edge after 3 consecutive stationary
     Salute samples (~200-300 ms) with hold-latch and 1.5 s re-trigger cooldown while rejecting two-handed emotes,
     weapon aiming/reloading, sprinting, grenade/stratagem throws, and remote co-op players.
     Live testing showed that a stim can match this pose. It also lacked mode and
     partner checks. This detector is now unreachable in production. Re-enabling
     greetings requires verified Empire Stormtrooper identities for both actors,
     a real reciprocal salute interaction, proximity/facing checks, and stim rejection.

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
