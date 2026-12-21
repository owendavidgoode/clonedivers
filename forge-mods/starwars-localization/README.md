# Star Wars Localization Bridge 0.2.26

`clonedivers.starwars-localization` supplies US English text for EmpireDivers, Clonedivers
and Commandos on build `25480438` with HellForge SDK 20. The bridge runs per player.
It installs no hooks in Regular mode.

## Text and load order

The native archive has 18 US English TEXT tables and 24,735 distinct keys. The
visual packs replace 14 tables. The bridge looks up each string by ID, so entries
in `src/sw_curated_overrides.h` also reach the four remaining native tables.
The 80 supplemental fields bring each mode to 24,815 effective strings.
When Forge Credits wins, the bridge restores the pack's
text and leaves the currency labels and Warbond lock to HellForge. The offer at
`0xA37CF22C` and the armor description at `0x176BA008` keep the provider's currency
name in localized prose.

Both difficulty keys show COMBAT DROP. The native weapon labels use blaster,
missile and electrostaff names. All 4,320 lip-sync tracks and 86 formatting
strings stay byte-identical. The audit lists store, payment, legal, privacy and
platform account keys under `protectedFields`. The 17 store keys include two
spoken purchase tutorials that name Super Credits. Two PlayStation commercial
notices (`0xA7D3757B`, `0xD2E741A5`) retain their original product URL fragment
only when the entire notice matches the native bytes. All keys still pass
through the leak, citation, formatting and repeated-word checks.

IE-57 armor and helmet share the Imperial Inquisitorius Cultist title and
description. The picker calls this kit a Zealot, also a native enemy name.
`modes.empire.armoryAlignment` lists curated differences from patches 1063 and
1075 and checks all 26 r72 fields against the source edits. Legacy citations in
older inputs must have matching reference labels and clean replacements.
Patch 1075 must also be free of citations in unused string data.

The ship prefix is ISD in Empire and RSD in Clones and Commandos. The outpost
caption names a Droid or Separatist Outpost. The B2 Super Battle Droid has
matching objective, unit and tactical labels. System captions follow the map.

Permit headers join the model code and uppercase name. Interaction prompts use a
separate cased name. Keep the model out of both name fields.

| Original model | Empire permit | Republic permit |
| --- | --- | --- |
| EXO-45 | AT-ST Scout Walker | AT-TE Scout Walker |
| EXO-49 | AT-ST Assault Walker | AT-TE Heavy Walker |
| EXO-51 | AT-ST Flame Walker | AT-TE Flame Walker |
| EXO-55 | AT-ST Breacher Walker | AT-TE Breacher Walker |

`src/loc_counterparts.h` is an offline reference. The tests read it, and the bridge
never includes it. Look up a binding by SDK kind, numeric ID and exact SDK name, or
by Armory slot and kit ID. The description key identifies the original label. Some
kits and variants share fields. Scrambler uses one key for its uppercase title and
description. The 33 Armory probe rows with no native or pack text have explicit
`missing_` records. The audit verifies their absence.

The bridge preserves subtitle timings, including the existing repairs to 11 empty
intervals and three overlaps and the five selected Imperial voice takes. Clones use
the short LAAT call sign only with verified native pilot banks and no overriding
streams. Audio files stay untouched. A matching replacement intro suppresses the
22 recruitment cues. Conflicting top-priority providers, incomplete scans and
unrecognized replacement movies retain the game's own text for the affected path.

## Offline verification

Run `build-offline.ps1 -CliPath <HellForge.Cli.exe> -ZigRoot <zig folder>` to compile
the bridge and C tests with strict warnings, run the tests, and verify the deterministic
source ZIP in `dist` against the CLI content hash. Set the following inputs before the
build to run the real archive tests.

| Environment variable | Archive or directory | Python audit option |
| --- | --- | --- |
| `SW_LOC_NATIVE_DATA` | Supported `game/data` containing `bundles.nxa` | `--native-data` |
| `SW_LOC_CLONES_TEXT` | Clones patch 38 | `--clones-archive` |
| `SW_LOC_COMMANDOS_TEXT` | Commandos patch 38 | `--commandos-archive` |
| `SW_LOC_EMPIRE_TEXT` | Empire patch 1042 | `--empire-archive` |
| `SW_LOC_EMPIRE_PICKER_TEXT` | Empire patch 1063 | `--empire-picker-archive` |
| `SW_LOC_EMPIRE_ARMORY_TEXT` | Empire patch 1075 | `--empire-armory-archive` |
| `SW_LOC_FORGE_CREDITS_PATCH` | Three US tables in patch 69 | `--forge-credits-archive` |
| `SW_LOC_PILOT_TEXT` | A file next to patches 9 and 19 if the Clones archive is elsewhere | C only |
| `SW_LOC_DUMP_DIR` | New empty directory for loader exports | `--loader-dumps` |

For real pack tests the build uses `uv` offline to unpack the original logical
`9ba626afa44a3aa3` MAIN into a temporary fixture. C and Python independently
walk its resource directory and select language `0x03F97B57`. If the native path
is omitted, the build uses the directory containing the Forge Credits patch.

Run `tools/audit-localization-catalogue.py` with the options above plus
`--catalog <catalogue> --curated <mod/src/sw_curated_overrides.h> --strict --out <receipt.json>`.
The catalogue can be the pinned SDK export or the build's original W2 receipt.
The audit independently decodes the C strings, joins each field to the original
catalogue and compares every loader key and value. The separate
`--require-complete-fields` diagnostic requires distinct fields in the native game
itself. Build 25480438 has absent fields and a shared Scrambler key.

Optional launcher-export tests use `SW_LOC_CLONES_EXPORT`, `SW_LOC_CLONES_OLD_EXPORT`
and `SW_LOC_EMPIRE_EXPORT`. Set `SW_LOC_NATIVE_DEPARTURE=1` for the r50 native pilot
departure route. Rendering and spoken audio require separate in-game qualification.
