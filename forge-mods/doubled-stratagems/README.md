# Doubled Stratagems 0.2.0

On D11 and D12, pick up to eight unique stratagems in Drop Prep. Clonedivers
and EmpireDivers use the same code. Difficulties 1 through 10 keep their
stock loadout and HUD. Requires HellForge 0.5.0-beta, SDK 20 and Helldivers 2
build 25480438. Every player needs the same mod version. Restart after
changing the HellForge gameplay mod toggle.

## Drop Prep

The two rows of four sit above Ready Up. The lower row and booster stay
at the stock height. Mission Stratagems and Equipment move up by one
85-pixel row, which may overlap the portrait.

Click a slot or use directional controls and confirm. Up and down switch
rows in the same column. The picker closes when the current row fills.
Select the other row to continue, or back out of the picker to stop early.
Ready Up counts picks in either row. The normal minimum is four, reduced
by native slot restrictions and unlocks. The game still checks the lobby.

Slots pack in reading order, skipping gaps. Duplicate picks are rejected
across both rows. Native mutually exclusive groups share a selection.
The old automatic four bonuses are gone. Other players' preview strips
keep their native size. Both the full peer snapshot and the local loadout
use all selected records.

## Mission and Ctrl HUD

The game builds grants, dependencies and objectives on a temporary copy
of the loadout. Only 16 records can reach PlayerHistory. When they fit,
all native commands stay. On overflow, a redundant prefix grant goes
first, then a free M-102 Gunner FRV and Upload Discovery. Further overflow
uses remaining supplemental grants before trailing commands, keeping the
picks and the first three grants. The D12 Geological Survey regression
retains eight picks, Reinforce, SOS, Resupply, Eagle Rearm and four objectives.

Holding Ctrl shows one vertical column at the stock left margin. On
release, revealed cards close up in order. The game owns icons, text,
timers and animation endpoints. The HUD matches the longest recorded
sequence across up to eight peers and forgets the plans on mission exit.

## Verification

The mod checks the build ID, module size and exact instruction bytes
before installing hooks. A failed hook rolls back the chain. The log
records the local 2x4 bind, the first four mission builds and the first
vertical layout. `before` is the player count, `native` includes grants,
`after` is the published count and `first` is the zero-based pick offset.

Run `build-offline.ps1 -Cli <HellForge.Cli.exe> -Zig <zig folder> -BuildRoot <dir> -Out <dir>`.
Add `-GameText <capture-game.dll-00001000.bin>` to compare all pins
against a mapped build 25480438 code section starting at RVA 0x1000.
The script compiles the DLL, runs the C host and verifies each member
of the deterministic source ZIP. No captures or binaries ship in the ZIP.

Offline tests simulate native input, packing and mission providers. Live
QA must check both presets, mouse and controller, partial and full ready,
co-op launch, and Ctrl on a mixed-objective mission.
