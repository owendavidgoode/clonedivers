# Empire AT-ST Film-Scale Leaf Writer (`clonedivers.empire-atst-writer` v0.2.11)

## Pilot pose recovery and rider visibility

A transient invalid parent transform on a paused, still-attached walker pilot preserves the verified base pose so subsequent valid frames and clean dismounts restore cab masks and zero residual Z offset. The pilot's lower body is hidden only while the same walker still owns the seat. Dismount, retirement and a replacement reusing a handle now discard stale hide decisions without changing a second rider.

`clonedivers.empire-atst-writer` (`0.2.11`) is a visual-only HellForge SDK-16+ native C leaf writer, digitigrade leg joint solver, chin/cheek ordnance mount & cab pilot seat controller for Helldivers 2 build `25480438` (`gameplay: false`, `coop: per-player`).

## Changes in 0.2.9

When a foot swings level with the hip and crosses the sideways axis, the projected axle can reverse between two nearly identical poses. The solver now carries the last matching axle direction through that crossing. The first frame uses the supplied previous pose. Each walker has separate history, cleared on retirement. Repeated draws of the same pose keep the same correction.

Only thigh and shin render transforms receive this adjustment. The correction ends as the leg moves back toward its usual alignment. A sudden change of direction or a missing previous pose can still interrupt continuity. The regression test sweeps both legs through the crossing and back to a downward stance, then checks repeat draws, failed draws and slot reuse. Destruction after the walker leaves the render graph remains a separate visual check.

## Overview

Pairs with the S2c rig-collapsed `9.04 m` film-scale AT-ST chassis `UNIT`s across all 4 Combat Walker variants:
- `0x79E4B3D2DA5E45E3` (`EXO-45` Patriot)
- `0xC2D449ECF7FACAB1` (`EXO-49` Emancipator)
- `0x7B2326F6FD9C8069` (`EXO-51` Lumberer)
- `0x35DBF54F016F3624` (`EXO-55` Breakthrough)

(`106` nodes `<= 128`, `8` skin bones `<= 64`, `[8, 1, 1]` palettes `<= 64`, stock `25480438` `BONES`/`STATE_MACHINE`/`PHYSICS` pinned, and `8` child weapon `UNIT`s aligned or hidden onto S2c sockets):

- **4-Walker Co-op Registry:** Tracks up to `4` concurrent walkers of any `EXO-45` / `EXO-49` / `EXO-51` / `EXO-55` mix across `4`-player co-op sessions, retiring destroyed walkers cleanly on `RenderHandle` `helldivers2.exe+0x1E7CD0` removal with monotonic generation epochs + `resource_id` ABA checks and fail-closed passthrough for any `5`th concurrent walker.
- **Chained SDK-16 Detours:** Hooks `helldivers2.exe+0x512B80`, `+0x5B2990`, and `+0x1E7CD0` via `hf->hook_ex` chaining (`priority=-10`), coexisting cleanly alongside `clonedivers.lego-compact-leaf-writer` (`priority=0`) while preserving MXCSR rounding state and Win32 `LastError`.
- **Fail-Closed Code & Asset Pinning:** Validates build `25480438` code byte pins (`hf->read_code`) and exact S2c bind/palette metadata before substituting private joint-aware temporal graph matrices; any mismatch (such as Clonedivers AT-TE `198`-node / `88`-bone walkers) delegates unmodified to the native renderer.
- **Armored Cab Pilot Seat Lift & Lower-Body Hide (`0.2.7`):** Lifts mounted Helldiver pilots (`0x4D1C334D294DFA97`) from native `attach_driver` (`s2c=39`, `Z=2.68 m`) into the retargeted `2.28x` armored AT-ST head cab (`s2c=32`, `Z=6.52 m`, pelvis `Z=7.49 m`, head `Z=8.07 m`) with pure proper rotation (`det=+1.0`, unit scale `{1,1,1}`) compatible with `lego-compact-leaf-writer`, while collapsing lower-body (`hips`/`legs`/`feet`) and `cape` skinning outputs in `5B2990` to zero triangle area inside the cab.
- **Digitigrade Leg Joint Lock & Child-Weapon Chin/Cheek Convergence (`0.2.8`):** Uses a shared axle for the two rigid leg links and lifts all 8 child weapon `Unit` resources (`EXO-45` / `EXO-49` / `EXO-51` / `EXO-55`) onto the `s2c=32` (`cockpit`) chin/cheek ordnance mounts (`Z=6.45–7.26 m`) at camera step, with an additional update at `WriterTick` when both callbacks share a thread. Buried EXO-51 and EXO-55 meshes are suppressed.
- **Mount lifetime** — Each visual mount uses its first attached translation as the reference for subsequent animation. On unlink the writer restores only poses it still owns on live, detached units. A world change or mission exit clears cached mounts and visibility overrides. Health logs include both callback thread IDs.

## Leg calibration

The four r59 models share the same leg geometry in patch 1038. Each leg rotates about the inner hip pin, with the knee and ankle axes between their opposing drum centers. The solver preserves the authored rest pose and the lateral offset of each link. The drum centers already differ slightly at rest. The offline test measures their separation through the packed transforms against the fitted rim coordinates, including full extension, lateral steps, a folded leg and foot rotation. The knee centers stay within their rest separations of 0.267 m right and 0.088 m left, inside the 0.464 m drum radius.

## Build & Offline Tests

- Build & package (isolated stage): `powershell -NoProfile -ExecutionPolicy Bypass -File build-offline.ps1`
- Offline C11 test suite (`zig cc -Wall -Werror`): `powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_c_tests.ps1`
