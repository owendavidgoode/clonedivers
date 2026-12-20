# Doubled Stratagems 0.2.1

Pick up to **nine unique stratagems and one booster** on D11 and D12 in
Clonedivers or EmpireDivers. D1 through D10 keep four squares, one booster
and the stock HUD. Everyone in the squad needs the same gameplay mod.
Restart after changing it.

Requires Helldivers 2 build 25480438 and HellForge 0.5.0-beta with engine
0.1.58 and Mod SDK 20.

## Drop Prep

The upper row has five squares. The lower row has four squares and the
native booster. The game stores and sends a single booster ID per player.

Click a square or use the directional controls and confirm. Up and Down
move between rows in the same column, including the fifth square and the
booster. When the current row fills, choose a square on the other row to
continue. Back out of the picker to stop early. Ready Up counts both rows.
Its usual four-pick minimum follows the game's restrictions and unlocks.

Selections pack in reading order and skip empty squares. A duplicate
cannot occupy a second square. Mutually exclusive choices replace each
other. Peer preview strips retain the native four-square layout. The
local selection and full peer update carry the whole list.

## Mission and Ctrl HUD

The game assembles grants, dependencies and objective commands on a
temporary copy. The final list holds 16 entries. Nine picks leave room
for Reinforce, SOS, Resupply and four other commands.

On overflow, a redundant bonus goes first, then the free M-102 Gunner FRV,
Upload Discovery and remaining supplemental grants. In the 19-entry
Geological Survey test, the last cut is manual Eagle Rearm so all four
objectives fit. With eight picks that test keeps Rearm.

Hold Ctrl for one vertical column at the stock left margin. Release Ctrl
to collapse the list in order. The game supplies the icons, text, timers
and animation endpoints. Inactive mission commands stay hidden.

## Offline verification for pack maintainers

Pass a mapped game.dll code section beginning at RVA 0x1000. Multiple
captures can be supplied in one PowerShell invocation.

```powershell
.\build-offline.ps1 -Cli $cli -Zig $zigFolder -BuildRoot $build -Out $out -GameText @($captureA, $captureB)
```

The script compiles with HellForge, runs the C11 tests, checks each source
ZIP entry and records the content hash in `mod-hash.json` under the build
root. Runtime pin or hook failure leaves the mod off. The log identifies
the 5+4 bind, initial mission builds and the first fully open HUD per
mission. In the build log `before` counts picks, `native` includes grants,
`after` counts published records and `first` is the zero-based pick offset.

Live QA still needs both presets, co-op synchronization, actual picker
input, partial and full Ready Up and the Ctrl list on a mixed mission.
