# Doubled Stratagems 0.1.6

D11 and D12 mission stratagem bonuses and a single-column vertical stratagem HUD for HellForge
SDK 20 and build 25480438. Difficulties 1-10 are untouched.

This is a gameplay mod: every player in the lobby needs the same version. Turn it
on or off with the HellForge mod toggle and restart. There is no per-machine
option file, so two players with the mod loaded always build the same slot list.

## Bonuses

On D11 and D12 the player keeps zero to four picks, including modded stratagem IDs.
Four bonuses follow the picks. The fixed priority pool starts with Orbital Precision
Strike, Shield Generator Relay, Supply Pack and Machine Gun Sentry and skips types
already in the native list. Native grants stay intact. Zero types, missing picks, a
missing Reinforce/SOS/Resupply prefix or fewer than four free HUD slots leave the
native list unchanged.

## HUD

The HUD matches its type sequence against one remembered grant per peer (eight
peers at most) and takes the longest match, so a teammate whose shorter list is a
prefix of yours cannot change your layout. With Ctrl held, mission grants, player picks, the four bonuses and any dependent
or objective grants stack vertically in a single column at the stock left margin.
With Ctrl released, revealed grants, picks and bonuses stack
continuously at the stock left margin in loadout order. The hook moves current
widget positions only; the game owns animation endpoints, labels, icons and timers.

## Logs

The first four builder calls log the input count, native count, live difficulty,
native type IDs and the grant or skip reason. An unreadable count logs as -1.

## Build

`build-offline.ps1 -Cli <HellForge.Cli.exe> -Zig <zig folder> -BuildRoot <dir> -Out <dir>`
compiles the DLL, runs `tests/doubled_test.c` and writes the source ZIP.
In-game proof for 0.1.4: played through on D12 mixed-objective and Automaton missions (two-column HUD and 12-slot `BUILD_LIST` headroom verified live).
