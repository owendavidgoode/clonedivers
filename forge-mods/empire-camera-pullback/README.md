# Empire & Clone Camera Pullback (`0.1.16`)

Per-player third-person follow-camera framing mod for **Helldivers 2** (Steam build `25480438`, **HellForge Mod SDK 20**).

The camera clears the hull of a Clonedivers AT-TE or an EmpireDivers film-scale AT-ST and offers an optional third-person preset for Compact LEGO kits.

## Walker aim & thread-CPU watchdog in 0.1.15–0.1.16

Frame telemetry and the `1000 µs` fail-closed safety watchdog charge actual render-thread CPU execution time via `QueryThreadCycleTime` (clamped to wall QPC) so OS scheduler preemptions and `PEB` loader-lock waits during heavy Direct3D 12 asset streaming cannot falsely disarm walker weapon convergence or Lambda crash-dive tracking.

When the spawn cache misses a mount, the camera checks the rider's direct parent and the linked pose buffer, then continues a bounded search even beside a parked walker. A high pelvis only selects the legacy scaled profile when the Empire writer is loaded. The 106-node AT-ST keeps its own profile. A linked 198-node AT-TE with a verified local pilot keeps third-person aim down to 0.45 rad. First-person optics still take priority.

The EXO-45, EXO-49 and alternate Patriot require a full 198-node rig for AT-TE aim. The AT-ST uses 106 nodes. A lower `walker_fov_min` in `options.ini` cannot override the 0.45 rad floor. After the aim ray returns, the mod rechecks the camera, local pilot, mount and rig buffers before writing. A dismount during the ray releases the still-owned camera and gun poses on that frame. Child pose and dirty-word buffers must be separate from the chassis buffers.

For live QA, match the delivered walker’s UnitRef to `ECP_CAMERA AT-TE convergence` and `ECP_CAMERA AT-TE shots` during the trigger hold. Convergence refreshes once per second and includes vertical FOV in radians. Compare `qpc_ns` with the input timestamps and check the FOV before zoom, during fire and after release. The shots line reports a positive local shot delta and the source resource.

The local AT-TE pilot's mounted guns now converge on the final third-person crosshair after blending and wall clearance. One ray starts 6 m past the projected hull center (2.5 m above the root) and uses a 120 m target on a miss. The mod rotates the EXO-45, 49, 51 and 55 weapons around their native muzzle centers, including custom entities based on those weapons. It leaves the pilot and walker bones alone. The first successful update logs `ECP_CAMERA AT-TE convergence`.

Each frame, weapon aim requires a fresh match between the local pilot and the avatar in EntityManager. A cached or nearby avatar can still guide the camera. Dismount, loss of that match, first-person handoff, camera bypass and mission disarm release the weapon poses. The mod preserves weapon scale and restores a pose only if its rotation, position and scale still match the last write on the same unit and pose buffer.

With `empire-atst-writer` 0.2.13, the occupied Empire AT-ST shares its camera ray after wall clamping, zoom, shoulder offset and pitch. The ray starts 5 m beyond the projected cab center to clear the hull. Only the current local pilot can use the result. The cockpit HUD keeps its original camera data.

The displaced view belongs to one camera unit, scene graph and pose buffer. When the game replaces any of them, the new view keeps its own base pose even if it starts at the same coordinates. The cockpit HUD can only request data from the current mission.

## Empire personnel Lambda

Use the matching `patch_1038` MAIN and GPU files from `tools/empire-forge/build_lambda_wings.py`. The camera hotkey leaves the shuttle animation enabled. The first successful hinge update logs `ECP_LAMBDA wing pair active`. Pelican-1 uses its own keyed motion from `patch_1036`.

- **Cruise.** The wings stay at 123° during lateral flight. Above 11.5 m/s or beyond 30 m from the drop anchor, folding waits for slowdown to 9 m/s or return within 24 m, respectively.
- **Landing.** Once both cruise limits clear, a descending or nearly level shuttle can start folding at 34 m above the pad. The wings ease closed from 33 m to 6.5 m. If Heavy SEAF diverts the shuttle before touchdown, the wings reopen for flight and fold again on the new approach.
- **Departure.** After reaching the pad, a climb of more than 1.2 m at 2.5 m/s or faster opens the wings along the 6.5–26 m curve. If the shuttle resumes descent over the pad, the wings close again by 6.5 m.
- **Shootdown.** The wings stay at 123° as the hull pitches down by up to 58° and rolls at 210°/s. Heavy SEAF supplies the crash duration, up to 12 seconds. Without a report, including on co-op clients, two steep descent samples at 16 m/s or faster above 6 m can trigger a two-second dive. When Heavy SEAF withdraws a report and the plunge stops, the mod releases the hull rotation. The engine controls position. Look for `ECP_LAMBDA crash dive` and its source in the log.

## Key Features

- **Per-Frame Active-Viewport Camera Re-Validation & Wide Film-Scale AT-ST Rig (`0.1.8`):**
  - Checks the current engine pose, raw pose and previous displacement for the same camera and world. This keeps the camera attached across fresh engine frames while allowing immediate handoff when the Hellpod viewport changes.
  - Frames the full `9.04 m` tall `2.28x` AT-ST (`12.50 m` pullback, `+6.80 m` Z lift, `+1.15 m` right-shoulder offset, `-5.50 deg` downward pitch, `0.45 rad` min FOV with `0.82x` zoom tighten, and a hull cylinder of radius `3.20 m` and height `9.50 m`). Rays skip hits inside that cylinder in `0.35 m` steps. Without a walker root, the fallback skip is limited to `1.00 m`.

- **Linux / Proton Fallback Hook & Hot-Prefix Camera Acquisition (`0.1.3`–`0.1.4`):**
  - Automatically falls back to `helldivers2.exe+0x1c6900` with a single-apply per-frame guard when `MinHook` returns `MH_ERROR_MEMORY_ALLOC (9)` at `+0x689bc0` under Proton, probes `units[0..7]` first with a local `250 µs` discovery budget for immediate post-Hellpod acquisition, and pins all `79` Empire & Clone Compact LEGO garments.
- **O(1) Subject Resolution & `< 50 µs` Render-Thread Budget:**
  - Checks all four player slots, including sparse co-op rosters and network ID zero. Resolves the local player's Helldiver `Unit*` via `LocalUser -> PlayerManager -> EntityManager` descriptor `unit_ref -> LOOKUP_UNIT` without a full world scan.
  - Tracks spawned combat walkers in **O(1)** via `HF_ON_SPAWN` + `EntityManager` descriptors, with a strictly QPC-bounded (`<= 16` units/frame, `< 35 µs`) micro-sliced fallback for live-reload scenes.
  - Emits 30-second QPC health telemetry (`tick_us_avg`, `tick_us_max`, `profile`, `cam_ok`, `avatar_ok`, `walker_ok`, `applied_frames`, `raycast_hits`, `bypass_reason`) and enforces a hard `1000 µs` safety watchdog that fails closed if frame budget is ever exceeded repeatedly.
- **Occupied Walker Dorsal-Hull Clearance (`AT-TE` & Film-Scale `AT-ST`):**
  - Detects when the local player is actively piloting an `EXO-45 Patriot`, `EXO-49 Emancipator`, `EXO-51 Lumberer`, or `EXO-55 Breakthrough` walker (`+4.80 m` pullback, `+2.40 m` Z lift over the `3.90 m` AT-TE dorsal hull).
  - Recognizes the 106-node film-scale AT-ST even when the shared skeleton uses the original height. The raised cab view is capped at 12.40 m above the walker root.
  - Uses the local rider link first. Without a link, only a film-scale AT-ST qualifies. The camera must face the walker or cab. The rider must be outside sights mode, within 1.75 m horizontally, and above the root by more than 4.80 m and at most 7.50 m. Walking under a parked walker or stepping downhill on exit no longer engages the walker view.
- **Compact LEGO 3P Framing Preset:**
  - Checks up to 32 direct children of the local avatar for one of 20 compact torso variants and its exact scene graph node count. Independent helmets and full-size Empire hips that reuse Clone garment identifiers leave the camera unchanged.
- **Havok Wall, Ceiling & Bulkhead Collision Clamping:**
  - Every frame's camera offset is cast through the engine's synchronous Havok physics raycast (`helldivers2.exe+0x77DEC0`, `damage_los_query` `0x80000004`) with a configurable `wall_safety_margin` (`0.28 m` default). If the physics raycast cannot be verified at runtime, the mod fails closed (`0.0 m` offset).
- **Fail-Closed Guards, Pause Drift Guard & Instant Bypass:**
  - Active **only** in `HF_STATE_MISSION` (and optionally `HF_STATE_SHIP` if `ship_walk_enabled = true` in `options.ini`) while the HellForge terminal camera is idle (`HfBrowseState.camera <= HF_BROWSE_CAMERA_IDLE`) and the local player (`LocalUser` across co-op slots `0..3`) is spawned and alive (`lifecycle == 3`, `health_life == 0`).
  - Instant `0.0f` bypass and frame-exact pose restoration on ADS / iron sights / scopes (`dist_to_head < 0.55 m` or `fov < 0.85 rad`), FirstPersonVR, stratagem/map zoom, Hellpod drop, vehicle/Pelican passenger seats, death/spectator camera, and extraction cutscenes, with unoverwritten-pose tracking so pause menus and high-refresh sub-ticks never accumulate camera drift.
  - Atomic `InterlockedExchange` teardown disarm on `HF_EVENT_SESSION_END`, `HF_ON_MISSION_END`, and `4 -> 5` mission-exit transitions (`helldivers2.exe+0x1E6B3E` race guard), plus full `GetLastError()` and SSE `MXCSR` preservation inside `StepDetour`.

## Configuration (`options.ini`)

Edit `options.ini` in the mod folder before launching:

- `walker_pullback_distance` / `walker_lift_z` — Pullback and vertical lift (metres) for standard walkers / AT-TE.
- `atst_scaled_pullback_distance` / `atst_scaled_lift_z` — Pullback and vertical lift (metres) for `2.28x` film-scale AT-ST.
- `lego_enabled` / `lego_pullback_distance` / `lego_lift_z` — Subtle framing preset for Compact LEGO kits (`0.00` for neutral).
- `wall_safety_margin` — Clearance (metres) maintained from walls and bulkheads (`0.28` default).
- `toggle_vk` — Optional Windows virtual-key code (e.g. `0x78` for `F9`) to toggle pullback on/off in mission.

## Building & Testing Offline

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-offline.ps1 -SdkRoot $sdkRoot -ZigRoot $zigRoot -PythonPath $python
```

Use the SDK 20 and Zig directories and the Python executable. Optional `-WorkRoot` redirects `build` and `dist` to an isolated directory. The ZIP contains sources for HellForge to compile. The offline build also compiles a DLL and runs the C suite. Pass `-CliPath` to cross-check the package content hash with HellForge.Cli.
