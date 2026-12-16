# LEGO Compact Leaf Writer 0.2.13-experiment.1

This Batch C candidate defaults to the 0.2.12 neck and shoulder policy. Set the single line in the mod folder's options.ini to experimental_arm_crouch=1 before startup to try bilateral leg compression compensation and a gentler shoulder swing. Look for experimental_arm_crouch=1 in the startup log. Restore 0 and restart to return to the baseline. Visual transforms only.

## 0.2.12 baseline

The compact garment fit now follows a changed local avatar even when the previous one is still visible. The existing quarter-second metadata check refreshes the list of current owners.

When a solo session provides no local peer ID, the helmet fit now follows a change to the player’s local flag. It stops when the flag clears and resumes when the owner is confirmed again. A known peer ID still takes precedence.

Visual-only per-player mod for HellForge SDK 16 or later and game build 25480438. The original 79 compact garment routes, Brawny and Lean body variants and wielded P-19 hand placement remain supported. No change to equipment selection, game stats, profiles or shared animation poses.

## Mixed helmet fit

This update seats one native BFM-220 Ironclad shell on the two Empire DP-11 compact torso variants. It requires an exact pinned shell and torso pair on the same resolved owner, world, generation and skeleton. Only the private helmet matrices change. The first sample warms the skin cache and retains native rendering. A missing or changed pair, unsupported pose or inconsistent temporal sample also retains native rendering.

A confirmed local avatar can qualify in a fully resolved squad of one to four players. A remote avatar never qualifies for this additional correction. The local roster sample expires after 375 ms. A long frame, unresolved player, respawn or change of owner can temporarily return a helmet to its original placement.

The first solo ship visit also permits one inferred loadout duplicate. The SDK groups previews and corpses together, so the evidence is indirect. It requires two consecutive SHIP observations, a state sample at most 125 ms old, exactly one local player and two complete matching sets of seven pieces at four ordinals each. No retirement or generation rebind may have occurred. Any observed additional player closes this preview path for the process, including after a leave. A mission, its preparation, an unknown phase or departure from SHIP also closes it. PREPARE_SHIP is accepted only before the first SHIP sample. A later ship visit or co-op menu can retain the original gap.

The correction preserves the existing neck post and cape. The cape can still sit high. Extreme tilt may produce shallow clipping, and armory previews outside these conditions have no coverage. Remote mixed armor, cloth anchors, breakup meshes, contact with other equipment and animated culling need separate review.

## Verification

Use the source build script with a local SDK, compiler and retained test frames. The mixed-owner tests exercise general geometry pairing separately from the stricter live eligibility checks in mixed_scope.c. Verify ordinary compact movement and equipment as controls. Compare a native helmet on a noncompact torso, a matching compact helmet, the supported mixed kit, a different mixed kit, a squad join and leave, deployment and reinforcement.

The existing health line private_bfm reports candidate plans. A ship_gate of 2 permits evaluation, 3 is permanently closed. During the first eligible solo loadout, ship_mirror can increase and mirror_lod_bits records the ordinals seen. mirror_last_mm is the last first-sample translation along the helmet axis. Once sealed, the mirror count must remain constant. These counters cannot establish what the player saw. Check screenshots at the same loadout position.

## Existing diagnostics

Boot activates the dynamic co-op writer. The optional compact-leaf-writer.arm marker enables diagnostic capture. Respect the existing compact-leaf-writer.stop and teardown protocol. See PROTOCOL.md, FAULT-PROTOCOL.md, QUEUE-POLICY.md and SAMPLER-PROTOCOL.md for route checks, fault evidence and recovery limitations.
