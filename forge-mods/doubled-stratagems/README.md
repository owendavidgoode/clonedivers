# Doubled Stratagems 0.1.1

Private QA experiment for HellForge SDK 20 and build 25480438. Set `enabled=1` in
`options.ini` on matching gameplay installs before starting a session. Default off.
Remove this mod or restore `enabled=0` and restart to roll back.

On D11 and D12 the player keeps zero to four picks, including custom IDs.
Four automatic bonuses follow the picks. The first choices are Precision Strike,
Shield Generator Relay, Supply Pack and Machine Gun Sentry. The mod skips types
already in the native list or selected for another bonus. Repeated native grants
stay intact. Zero types, missing picks, a missing Reinforce/SOS/Resupply prefix
or fewer than four free HUD slots leave the native result unchanged.

The first four builder calls log the input count, native output count, live
difficulty, native type IDs and grant or skip reason. An unreadable count logs
as -1. With zero picks, bonuses follow all existing native entries.

The HUD matches the granted type sequence against the last eight builds.
With Ctrl held, picks sit under the utilities and bonuses form a second
column using the native vertical spacing and widest measured card. On release,
each card slides back to its own native tucked X unless its individual animation
keeps it visible. The hook changes current positions only. The game owns the
animation endpoints, labels, icons, arrow codes and timers.

Run `build-offline.ps1` with `-Cli`, `-Zig`, `-BuildRoot` and `-Out` for a private
source ZIP, DLL and synthetic regression host. The build copies the shared
difficulty reader from Chaos when building in the repo.

QA must check the runtime pin log, incoming slot ordering, grant and HUD log lines,
viewport fit at different HUD scales, arrow input, uses, cooldowns, death/rejoin,
peer agreement, loadout persistence and rollback. Static fixtures cannot prove these.
Keep out of stable distribution until validated.
