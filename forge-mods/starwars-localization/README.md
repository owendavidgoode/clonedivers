# Star Wars Localization Bridge 0.2.19

Per-player runtime localization bridge `clonedivers.starwars-localization` (`gameplay: false`,
`coop: per-player`, SDK 16-20, build `25480438`) for Clonedivers, Commandos and EmpireDivers.
It installs no hooks in Regular Helldivers 2.

## What it does

1. **Forge Credits restoration.** Restores the 14 US English `TEXT` tables (20,306 strings) in
   memory when HellForge's generated `forge-credits` patch stages last in `9ba626afa44a3aa3`. Every
   Forge Credits string and `WARBOND LOCKED` (`0xF8AD8A16`) is left to HellForge.
2. **Counterpart citations.** Adds `(Replaces <Vanilla Name>)` or `[Vanilla: <Vanilla Name>]` to
   renamed weapons, boosters, vehicles and stratagems. A description never cites a name that its own
   table already shows as the title: 0.2.19 drops 12 such citations per mode, for example
   `(Replaces Nuke)` under the title `Nuke`. Citations of renamed counterparts are unchanged (56 in
   Empire, 20 in Clones). The supported-build audit maps 301 of 337 named SDK entries; this is not
   complete catalogue or in-game UI coverage.
3. **Overloaded Gonk Droid.** Names the mission `NUX-223 Hellbomb` in both packs
   (`0x0772BEDB`, `0xEDC80AFC`, `0xEF0D2866`), updates the non-voiced call-in prompts and appends
   `[Vanilla: NUX-223 Hellbomb]` to its descriptions.
4. **EmpireDivers DSS = DS-1 Death Star.** Replaces Democracy Space Station titles, tactical
   actions, bombardment timers, Galactic Map banners, construction phases and crew subtitles with
   Death Star, TIE Squadron and Imperial Fleet equivalents.
5. **Missing rows.** Supplies titles and descriptions for 29 stratagem rows the packs leave empty,
   and serves the curated rows even when the pack's own `TEXT` archive is already topmost.
6. **Captions matched to recordings.** Empire and Republic mission, ship and extraction captions
   follow the selected voice takes; timings are unchanged. The Clones extraction abort and departure
   captions change only when the approved native pilot banks are present and the custom stream
   overrides are absent.
7. **Intro caption.** Suppresses the vanilla recruitment caption (`0xE7E443A0`) only when the
   highest-priority startup movie is the verified Venator or Empire film for the current mode.
8. **Empire voice picker.** Shows Imperial Voice 4 for the clean Imperial slot.

## Fail-safe behaviour

- Two custom files offering conflicting `TEXT` at the same highest patch priority leave existing
  captions alone.
- An unreadable newer provider under Forge Credits, a scan error, or a damaged, unknown or
  wrong-mode intro movie leaves the game's own text in place. Repair the pack and restart.

## Offline build and tests

`build-offline.ps1 [-CliPath <HellForge.Cli.exe>] [-ZigRoot <zig folder>] [-SdkRoot <sdk headers>]`
builds the DLL with strict warnings, runs `tests/starwars_localization_test.c` and writes
`dist/starwars-localization-<version>.zip`.

Optional read-only inputs for the test: `SW_LOC_CLONES_TEXT` (a Clones `TEXT` patch),
`SW_LOC_CLONES_EXPORT`, `SW_LOC_CLONES_OLD_EXPORT` and `SW_LOC_EMPIRE_EXPORT` (full launcher
exports). The tests read them without installing anything.

Proof for 0.2.19: offline tests only. In-game subtitle and UI acceptance is separate.
