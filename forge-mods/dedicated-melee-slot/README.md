# Dedicated Melee Slot 1.5.2-clonedivers.18

Carry a pistol and a separate melee weapon in Clonedivers or EmpireDivers.
Requires Helldivers 2 build 25480438 and HellForge 0.5.0-beta with engine
0.1.58 and Mod SDK 20. The Drop Prep picker uses Bingus Shared Loader v15+
and ships in `data/9ba626afa44a3aa3.patch_920`.

## Choose a melee weapon

Click **MELEE** below Ready Up, then click a weapon. For keyboard control,
press **F6**, move with **I** and **K**, then press **F6** again to save.
No hover is required. Click outside the list to dismiss it. Space and
directional controls remain available to the game's own menus.

Choose Machete, Stun Lance, Saber, Stun Baton, Combat Hatchet, Entrenchment
Tool or No Extra Melee. The badge shows the saved choice. If it says
`SAVE FAILED`, the list stays open for a retry. Changing player cards,
opening a native picker or losing focus cancels an unfinished selection.

The badge follows Ready Up on both equipment pages, including the D11/D12
expanded grid. Legacy position, drag and input-blocking settings are
ignored. Existing `MeleePicker.cfg` appearance and DiverKit settings are
read without rewriting the file.

## In a mission

- **F6** equips the chosen melee weapon from primary or pistol. It leaves
  support and carried items alone. Rebinding primary or secondary to F6
  gives that binding priority.
- Use the game's normal attack input to swing. Tap the secondary key again
  while drawn to return to the original pistol. The same key toggles back
  to melee. Its default is **2**.
- The extra weapon is local to your player. Streaming can delay attachment
  after a drop or reinforcement. A selection takes effect on the next
  qualifying secondary spawn. Choosing the same weapon as the normal
  secondary skips the duplicate.

## Preferences and diagnostics

The picker tries both `Documents\HellForge\melee-slot-weapon.txt` and
`%LOCALAPPDATA%\CowboyBingus\Helldivers2\Logs\melee-slot-weapon.txt` in
the game's environment. The newest readable file wins, with Documents
winning ties. The two writes are independent. The picker checks the
effective choice before reporting success.

Without the picker, the preference accepts `machete`, `stun-lance`,
`saber`, `stun-baton`, `hatchet`, `shovel` or `none`. The CQC-72 choice
uses the secondary Entrenchment Tool. A hexadecimal entity ID and the
optional `melee-slot-package.txt` override remain available for custom
content.

Check `MeleePicker.log` for `pick saved` and the mod log for the spawn,
attachment and `HF_ON_WEAPON confirms melee equipped`. A saved preference
alone does not prove the player holds the weapon.

## Offline verification for pack maintainers

Use Windows PowerShell, uv, Python 3.13 with `lupa.lua51` available, an
offline Lua 5.1 DLL, the HellForge SDK and Zig. Supply mapped game.dll
code beginning at RVA 0x1000. After editing the Lua source, regenerate the
tracked patch with `uv run --offline --no-project --python 3.13 python -B picker/build.py`.

```powershell
.\build-offline.ps1 -CliPath $cli -ZigRoot $zigFolder -SdkRoot $sdk -BuildRoot $build -Out $out -GameText @($captureA, $captureB) -Lua51 $luaDll
```

The isolated build checks the patch bytes, picker behavior, C11 weapon
discovery and swaps, mapped code and source ZIP contents. Live verification
still needs actual equipment, mesh rendering, swings and co-op respawns.

Original mod by vibeslacker under the MIT License. See `CREDITS.md` and `LICENSE`.
