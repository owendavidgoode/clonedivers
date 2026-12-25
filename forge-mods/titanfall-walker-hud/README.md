# AT-TE & AT-ST Tactical Walker Visor HUD (`clonedivers.titanfall-walker-hud` `0.2.0`)

Version 0.2.0 enables `enable_on_atst = true` by default and adds a dedicated **Imperial AT-ST Targeting Computer Visor** (`KUAT DRIVE YARDS // AT-ST TACTICAL OPTICS`) for `106`-node Empire `2.28x` film-scale AT-ST walkers while preserving the **Republic Rothana AT-TE Tactical OS** (`ROTHANA HEAVY ENG. // AT-TE TACTICAL OS v2.3`) unchanged on `198`-node Clonedivers AT-TE walkers:
- **Imperial AT-ST Targeting Computer Visor (`106`-node `2.28x` AT-ST):**
  - Distinct Imperial emerald/amber vector CRT palette, angular dual-slit AT-ST armored viewport brow with nose-bridge septum & chamfered cheek bulkheads, and `0.15 s` Imperial boot-up (`ONLINE`) / power-down (`POWER DOWN`) shutter headers.
  - Lower-left 2-leg digitigrade bipedal scout-walker schematic with live chassis pitch/roll gyro angles, bipedal foot-plant stance stability (`LEVEL` / `STRIDE` / `GRADE` / `TILT WARN`), and ground speed (`M/S`).
  - Lower-right chin twin-blaster & cheek pod ordnance counters and segmented ammo bars (`CHIN TWIN-BLASTER`, `CHEEK POD // ORD`), segmented hull integrity bar + `< 30%` critical hull alert, bearing compass tape (`000..359` + leg-vs-cab azimuth chevron), and stepped targeting pitch ladder keeping the `96`-unit center reticle deadzone clear.
  - Calibrated `F7` `1P CANOPY` / `3P TACTICAL` dual-view viewport offset for the `2.28x` `9.04 m` AT-ST armored cab (`atst_fp_up_offset = 7.85 m`, `atst_fp_forward_offset = 2.10 m`), with vertical overhead Havok riser clearance above the `1.0x` physics hull and cab-faceplate collapse rejection (`>= 1.45 m` forward clearance), while keeping FRVs (`M-102`/`M-103`/`M-104`), tanks, and extraction/dropship craft excluded.

Version 0.1.12 clears cockpit readings when a rider changes or a mission ends during a telemetry update. A different rider reusing the same entity number starts with fresh readings.

Version 0.1.10 stops tracking a departed walker even if the HUD was hidden or disabled before the camera became available. Leaving for another vehicle also clears the pending cockpit readouts.

Version 0.1.9 shows the optics sync indicator if the view temporarily becomes unreadable. A rider leaving canopy view can recover the original third-person pose after a missed frame. Recovery requires the same world, camera, graph, pose storage and matching canopy transform. A changed native view takes precedence.

Version 0.1.8 returns to the third-person view if the game reports a collision without a usable position. The requested canopy view resumes when the next camera check succeeds.

Version 0.1.7 binds displayed readings to the current rider and chassis. A delayed spawn event can now supply readings after the optics connect. Dashes indicate an unavailable value. Ground speed uses horizontal motion.

Version 0.1.6 rechecks local rider and vehicle identities on the mounted path. Invalid graphs, recycled units and unrecognized rigs close the overlay and release the view. The HUD waits for matching telemetry before showing vehicle readings after a seat change.

Client-side faction-authentic walker cockpit visor HUD and optional `F7` first-person forward-canopy / third-person tactical dual-view toggle for Clonedivers `198`-node AT-TE and EmpireDivers `106`-node `2.28x` AT-ST combat walkers (`EXO-45` `0x79E4B3D2DA5E45E3`, `EXO-49` `0xC2D449ECF7FACAB1`, `EXO-51` `0x7B2326F6FD9C8069`, `EXO-55` `0x35DBF54F016F3624`, plus modded walker copies).

- **Purely visual & co-op safe:** `"gameplay": false`, `"coop": "per-player"`, `"sdk": 17` (compiled against HellForge SDK v20 for Helldivers 2 build `25480438`). Zero archive asset overrides and zero projectile/aim/network mutations.
- **AT-TE vs AT-ST smart faction dispatch:** Automatically renders the Republic Rothana 6-leg hexapod visor on `198`-node Clonedivers AT-TE walkers and the Imperial Kuat Drive Yards 2-leg bipedal targeting visor on `106`-node Empire `2.28x` AT-ST walkers (`enable_on_atst = true` by default in `options.ini`; set `false` to opt out on AT-ST).
- **Optional `F7` Dual-View (`1P CANOPY` / `3P TACTICAL`):**
  - Toggles between standard 3P tactical walker follow camera (compatible with `empire-camera-pullback`) and a Havok-raycast-clamped 1P forward-canopy viewport (`+2.35 m` fwd / `+2.85 m` up on AT-TE; `+2.10 m` fwd / `+7.85 m` up with overhead riser & cab-faceplate clearance guards on `2.28x` AT-ST), restoring unmodified base poses immediately on toggle, disembark, or mission exit.
