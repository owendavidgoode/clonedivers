# Dedicated Melee Slot (`1.5.2-clonedivers.17` candidate)

Selecting another slot cancels pending holster and draw requests.

Changing cards or leaving the menu cancels a pending picker action. If the game temporarily cannot list worlds, the picker keeps one surface until cleanup is safe. If the game rejects a cleanup with an error, the picker stops for the session.

A delayed selection now checks for a missing package at the next half-second deadline. Cancelling one request allows another from the same source to start its own check. Existing package references stay in place. With custom selections, the current stream owner can hold up to 64 distinct packages. When all holds are in use, the picker skips further new requests until a slot becomes available or the stream owner changes. Existing selections can still be reused.

The .13 candidate cancels a pending selection when the local player disappears before the roster updates. A newer player or confirmed roster takes precedence. Releasing an item keeps the current selection.

The .12 picker restores the same DiverKit panel it hid when the card disappears,
the UI stops, or a new panel replaces it. A panel that was already hidden stays
hidden. Leaving the box normally still waits three idle frames before release.

The .11 candidate ignores late events from the last retired local avatar.
A held-item release on the same avatar cannot establish a new owner.
During a roster gap, changing owners cancels the old pending selection.
An authoritative roster or mission reset allows genuine ID reuse.

The .10 update retires cached local equipment events after a roster
resolution or local down. A temporary loss of roster data no longer selects
a previous avatar after reinforcement. Fresh local events still work while
the roster is unavailable.

The .9 update preserves registrations between the paired mission callbacks.
A pending slot change cancels on timeout, loss of the local avatar, or a change
to either item. Only a matching selection readback counts as complete.
The six offline slot round trips exercise simulated records, without real inputs.

A change of streaming owner during a level transition now invalidates the
previous package request state, even if the selection stays the same. Offline
fixtures cover all six choices. City and outdoor rendering still require live
checks, including return to the original secondary.

The picker supports keyboard opening. To use it, hover the actual `MELEE:` box,
release Space, then press Space to open it. Release again before W/S navigation
and a fresh Space press to choose. The existing mouse route remains available.
It also compares both FILETIME halves exactly and prefers Documents on ties,
matching the native choice reader. No native C behavior changed.

The `.7` candidate checks open, write and close/flush results before reporting
a successful save. On failure the box says `MELEE: SAVE FAILED`, keeps the list
available for a fresh retry, and does not claim a new selection. Success requires
at least one completed write/close and matching effective-choice readback. The
two preference writes are not transactional; this does not guarantee recovery
from every partial write, disk failure or concurrent writer.

These changes have source-only offline controls; `.7` awaits live acceptance.
The prior `.6` has one observed ordinary picker/Machete outdoor case. Full co-op
and outdoor coverage for every melee class remain unqualified. Historical
descriptions below are provenance, not new `.7` runtime test claims.

Carry a secondary firearm **and** an extra melee weapon at the same time on **Helldivers 2** build `25480438` (**HellForge Mod SDK 16**).

This `1.5.2-clonedivers.2` release is a Clonedivers 4-player co-op hardened build of [`vibeslacker/melee-weapon-slot-test`](https://github.com/vibeslacker/melee-weapon-slot-test) `v1.5.2` under the **MIT License**.

## Features & Co-op Hardening (`1.5.2-clonedivers.2`)

- **Unified HellForge Package (`patch_920`):** Ships both the native SDK-16 C11 DLL (`melee_weapon_slot.dll`) and the loadout-card Melee Picker Lua addon (`data/9ba626afa44a3aa3.patch_920`) in one mod archive, avoiding `.patch_*` collisions with Bingus Shared Loader (`patch_0`), Clonedivers (`patch_0..37`), Heavy SEAF (`patch_900`), Chaos Invasions (`patch_910`), and EmpireDivers (`patch_1000..1036`).
- **4-Player Co-op & Mid-Mission Hot-Join Safe (`slots 0..3`, Host & Joiner):**
  - Resolves the local Helldiver avatar across player slots `0..3` via `LocalUser` (`+0xB398`) + `PlayerManager` (`lifecycle == 3`) + `EntityManager`.
  - Matches local-authority (`spawnData[0] != 0`) secondary weapon spawns across all `25` build-`25480438` secondary firearms/melees and `HfContent` modded secondaries—removing the `seq == 2` / `< 2000 ms` mission-start race so late co-op hot-joins and reinforcements work reliably.
  - Marks the local extra melee entity with non-networked sentinel `network_id = 0x7FFF` (`game.dll+0xFDC263`), keeping your real secondary pistol's `network_id` intact in `EntityManager`'s network map.
  - Preserves all 4 player slots' `+0x2E8` renderer words across `game.dll+0x8BF870` (`AttachCopy`).
- **Custom Keybind & Foreground Window Safety:**
  - Reads rebound primary/secondary keys from `input_settings.config` (falling back to `1` and `2`) and gates key polling and `SendInput` on `helldivers2.exe` owning the foreground window.

## Usage

1. Install **Dedicated Melee Slot (`1.5.2-clonedivers.2`)** in HellForge (and **Bingus Shared Loader v15+** if you want the clickable `MELEE:` picker box on the pre-mission player card; otherwise write `machete`, `stun-lance`, `saber`, `stun-baton`, `hatchet`, `shovel`, or `none` to `Documents\HellForge\melee-slot-weapon.txt`).
2. In a mission, press your secondary weapon key (`2` by default) to draw your secondary, then **tap `2` again while drawn** to toggle between your pistol and your extra melee weapon.

## Building & Testing Offline

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build-offline.ps1
```
