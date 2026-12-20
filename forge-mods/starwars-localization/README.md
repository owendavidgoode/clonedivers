# Star Wars Localization Bridge 0.2.25

Per-player runtime localization bridge `clonedivers.starwars-localization` (`gameplay: false`,
`coop: per-player`, SDK 20, build `25480438`) for Clonedivers, Commandos and EmpireDivers.
It installs no hooks in Regular Helldivers 2.

The ship permit joins the model code and uppercase tray title. World prompts use a separate
cased string. Keep the model out of the tray title so the permit prints it once.

| Original | Empire permit | Republic permit |
| --- | --- | --- |
| EXO-45 Patriot | AT-ST Scout Walker | AT-TE Scout Walker |
| EXO-49 Emancipator | AT-ST Assault Walker | AT-TE Heavy Walker |
| EXO-51 Lumberer | AT-ST Flame Walker | AT-TE Flame Walker |
| EXO-55 Breakthrough | AT-ST Breacher Walker | AT-TE Breacher Walker |

## What it does

1. **Forge Credits restoration.** Restores the 14 US English `TEXT` tables (20,306 strings) in
   memory when HellForge's generated `forge-credits` patch stages last in `9ba626afa44a3aa3`. Pure
   Forge Credits currency labels and `WARBOND LOCKED` (`0xF8AD8A16`) stay with HellForge, while
   mixed store prose (`0xA37CF22C`) is localized with `"Forge Credits"` preserved.
2. **Counterpart citations.** Adds `(Replaces <Vanilla Name>)` or `[Vanilla: <Vanilla Name>]` to
   renamed gear, capes, boosters, vehicles and stratagems. The FRV model codes and names
   are separate strings. Empire uses TX-225 variants and Clones uses TX-130 variants.
   Both sets of descriptions retain the original vehicle name for reference.
3. **Overloaded Gonk Droid.** Names the mission `NUX-223 Hellbomb` in both packs
   (`0x0772BEDB`, `0xEDC80AFC`, `0xEF0D2866`), updates the non-voiced call-in prompts and appends
   `[Vanilla: NUX-223 Hellbomb]` to its descriptions.
4. **Fleet support.** Empire uses the DS-1 Death Star and TIE pilots. The Republic uses a
   mobile starbase, ARC-170 fighters and LAAT gunships. The same names appear in dispatches,
   station actions, ship upgrades and HoloNet broadcasts.
5. **Armory.** A-9 and AC-2 share the Imperial Biker Scout name. B-27 is the sole KX-Series
   Security Droid kit and RE-824 is the Imperial Shadow Guard. The original kit name appears in
   each description.
6. **Missing fields.** The bridge supplies absent title and description keys in both load
   orders. Scrambler uses its uppercase label as its description on this build. Its neutral
   name stays intact so no citation appears in the HUD.
7. **Captions.** The bridge preserves valid subtitle intervals, including the selected
   Imperial voice takes. It repairs 11 zero-length sound cues and three overlapping lines.
   Clones extraction captions use the short LAAT call sign only for verified native pilot
   banks without replacement streams. Audio files are unchanged.
8. **Intro.** The original recruitment film gets 22 localized cues. Only a verified
   matching Venator or Empire replacement film suppresses them.
9. **Empire voice picker.** Shows Imperial Voice 4 for the clean Imperial slot.

## Fail-safe behaviour

- Two custom files offering conflicting `TEXT` at the same highest patch priority leave existing
  captions alone.
- An unreadable newer provider under Forge Credits, a scan error, or a damaged, unknown or
  wrong-mode intro movie leaves the game's own text in place. Repair the pack and restart.

## Offline build and tests

`build-offline.ps1 [-CliPath <HellForge.Cli.exe>] [-ZigRoot <zig folder>] [-SdkRoot <sdk headers>]`
builds the DLL with strict warnings, runs `tests/starwars_localization_test.c` and writes
`dist/starwars-localization-<version>.zip`.

Set `SW_LOC_CLONES_TEXT` to patch 38 and `SW_LOC_EMPIRE_TEXT` to patch 1042 to test
the effective text of both full packs. Set `SW_LOC_EMPIRE_PICKER_TEXT` to patch 1063 to
repeat the Empire audit with its newer primary table. The checks cover subtitle timing,
named substitutions, permit headers, stock phrases and adjacent doubled words.

Optional full launcher checks accept
`SW_LOC_CLONES_EXPORT`, `SW_LOC_CLONES_OLD_EXPORT` and `SW_LOC_EMPIRE_EXPORT`.
Set `SW_LOC_NATIVE_DEPARTURE=1` for the r50 native pilot departure route.
The tests read these inputs without installing anything.

In-game subtitle and UI acceptance is separate from the offline tests.
