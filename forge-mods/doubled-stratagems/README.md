# Doubled Stratagems 0.1.2

D11 and D12 mission stratagem grants and two-column stratagem HUD for HellForge
SDK 20 and build 25480438. Enabled by default (`enabled=1` in `options.ini`);
set `enabled=0` in `options.ini` or disable the mod in HellForge and restart to
opt out. Difficulties 1–10 remain untouched.

On D11 and D12 the player keeps zero to four picks, including modded stratagem IDs.
Four deterministic bonuses follow the picks. The priority pool starts with Orbital
Precision Strike, Shield Generator Relay, Supply Pack and Machine Gun Sentry,
skipping types already present in the native list or chosen for another bonus.
Repeated native grants stay intact. Zero types, missing picks, a missing
Reinforce/SOS/Resupply prefix or fewer than four free HUD slots leave the native
list unchanged.

The first four builder calls log the input count, native output count, live
difficulty, native type IDs and grant or skip reason. An unreadable count logs
as -1. With zero picks, bonuses follow all existing native entries.

The HUD matches the granted type sequence against the last eight builds. With
Ctrl held, player picks stack in Column 1 beneath mission utilities/grants and
the four bonuses form Column 2 (`bonus_row0 = max(0, col1_rows - 4)` so partial
pick counts align flush with Column 1's bottom rather than dangling below). When
Ctrl is released, active or cooling-down bonuses hug the stock left HUD margin
whenever their paired Column-1 row is hidden, and shift smoothly to Column 2
while Ctrl opens or while the paired Column-1 row is also visible on cooldown.
The hook updates current widget positions only; the game owns animation
endpoints, labels, icons, arrow codes and timers.

Run `build-offline.ps1` with `-Cli`, `-Zig`, `-BuildRoot` and `-Out` to build
the source ZIP, compiled DLL and synthetic regression test suite.
