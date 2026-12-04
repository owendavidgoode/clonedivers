# Launcher checks and co-op notice candidate

## Full Windows launcher suite

Ran `dotnet run --project Clonedivers.Tests -c Release` using `D:/ClaudeWork/empire-forge/tie-prerequisites-astra/dotnet-10.0.403/dotnet.exe` with `DOTNET_ROLL_FORWARD=Major`. This SDK installation has .NET/WindowsDesktop 10.0.14, not the target net8 runtime. This is source/fixture evidence under major roll-forward, not a production net8 runtime qualification.

Saved output: `docs/maintenance/dec03-windows-launcher-tests.log`: **3,007 PASS lines, 5 FAIL lines**, process exit 1. All five failures are deliberate integration gaps between changed local source manifests and the still-released r17 pins:

- Chaos source version guard still expects the released staged version.
- r17 camera 0.1.6, HUD 0.1.0, SEAF 1.2.0-clonedivers.8 and Chaos 0.5.22 no longer match local candidate manifests.

Do not describe the full suite as green until final verified candidate URLs, sizes, ZIP hashes and ContentHashes are integrated and the corresponding release guards are updated and rerun.

The new issue-49 diagnostics cases pass: game exit 1 remains abnormal despite sandbox exit 0 and gameCrashed=false; the game-clock freeze survives in the summary/relevant evidence; freeze alone does not suggest stepping down for GPU memory. A recovered stall followed by game exit 0 remains clean. Existing documented quit/stop, real native-crash priority, rollback, installer, mode-selection, cache and UI guards also ran; no additional failing assertion was recorded.

## Full Linux launcher suite

Ran `dotnet run --project Clonedivers.Linux.Tests -c Release -p:ForgeEdition=true` with the same SDK and roll-forward setting: **all 290 cross-platform checks passed**, process exit 0. Saved output: `docs/maintenance/dec03-linux-launcher-tests.log`.

This executed Linux launcher source/fixtures on Windows, including Forge channel boundaries and both appearance selections. It does not establish native Linux gameplay, packaging, or multiplayer acceptance. Root owns issue 49's actual Linux logs and CI Linux package checks.

## Supported co-op notice route

Installed SDK `hellforge_mod.h` / `hellforge_net.h` document `send` + `HF_ON_MESSAGE`: reliable, in-order per sender while in the lobby; at most 1,024 bytes/message and 64 messages/second/mod. `HF_TO_ALL` broadcasts to the same mod on other machines. `HfLocalUser.host_peer` is a named SDK global and follows host migration. No native RPC, hook, process probe, firewall or network-isolation change is required.

The .23 notice calls were host-local and the existing OnMessage listener accepted only host-side peer status. Root explicitly authorized a separate **Chaos 0.5.24 candidate**; the running QA .23 package/pins remain unchanged.

Implemented in `air_notifications.h` and existing Chaos OnMessage integration:

- Hosts broadcast only a 20-byte fixed-schema notice: magic/version, mission epoch, sequence, TTL, side and enumerated profile/fighter/orbital kind. No arbitrary remote text or gameplay action.
- Receivers must be mission joiners. Sender must exactly equal the current named `LocalUser.host_peer`; missing SDK/global/read/session support fails closed.
- Exact packet length, known version/kind, reserved-zero bytes, side, positive sequence and TTL 1..2,500 ms are required. Mission epoch must equal current shared/local mission epoch. Duplicate/older sequence numbers are discarded per host/epoch.
- Peer review caught divergent joiner-local counters after migration: the old shared-state application only accepted larger epochs, so a joiner counter ahead of a new host could reject every notice. Shared-state wire version 4 now carries the publishing host peer (48 bytes, within the SDK's 64-byte row). A joiner adopts the stamped authoritative host epoch even when its local counter is larger, after matching the stamp against named `LocalUser.host_peer`. Previous-host rows and decreasing epochs from the same authoritative host are rejected. Notices additionally require an authenticated shared epoch before display. The standalone fixture proves local 999 -> host 77 and migrated local 1,000 -> new-host 2, rejecting old-host and stale same-host state.
- Local display lifetime is capped at 2.5 seconds after receipt. This is an honest receiver-local TTL; no comparison of unsynchronized machine clocks is attempted. Reliable channel latency is not an absolute send-time expiration guarantee.
- At most 16 notices/second are emitted by the host, below SDK channel capacity. Joiners never forward received notices. Mission reset and role migration clear visible notices, rate state and sequence history. A changed authoritative host/epoch starts a new receive sequence.
- The eight existing payload names plus fighter and orbital notices use the same replicated route. Aircraft spline visuals themselves remain host-local; this change synchronizes only the bounded text notification.

Strict .24 native DLL compilation passed using installed SDK and Zig `-Wall -Werror`. Standalone notice fixture passed all profile/overlay checks plus host broadcast, authoritative sender, forged sender, duplicate, stale mission, invalid TTL/kind, migration, sender rate cap, joiner no-forward, reset and close checks. Receipt: `forge-mods/chaos-invasions/build/air-notifications-024-tests.log`.

Root began live gameplay after the launcher suites. No broad Chaos/full build suite was run during that gameplay. The separate package workspace is `forge-mods/chaos-invasions/build/coop-notices-024`; its CLI source build succeeded, but package generation attempted a new base-game fingerprint. That one owned package process (PID 262468, command filtered to package-mod + coop-notices-024) was stopped immediately to avoid competing with gameplay. **Final .24 ZIP/ContentHash and full regression remain pending after gameplay.** This is a packaging scheduling limit, not a policy rejection or gameplay failure.

The preserved .23 ZIP SHA-256 was rechecked unchanged: `f4419779cd4c4456af893165980174e2b3c20e2cb9ae114bff8c7abccd20edbf`.

## Integration and live acceptance still required

Final both-mode gameplay catalog/preset changes need all qualified module pins, the new catalog identity guard, embedded resource paths in Windows/Linux/tests, release/workflow versions and recomputed squad fingerprint. Keep both Clones and Empire payload names and camera/HUD applicability checked. A .24 gameplay mod requires matching squad code/content on host and joiners; do not silently mix the current .23 live candidate with .24 clients.

After gameplay ends, root can run the regular Chaos offline builder for .24, retain .23 as rollback, collect ZIP/ContentHash and run combined regression. Then Ethan or another actual joiner must observe the same inbound name/side as host, mission reset, late join, host migration and no duplicated/stale overlay. Synthetic receipt proves supported handler behavior, not an observed co-op session. No co-op isolation approval was reopened.

## Final .24 offline package

After root confirmed game stop and 135/135 original-installation SHA restoration at 05:59:40Z, the existing scoped build workspace/cache was reused. No new base-game fingerprint was needed. Final `build-offline.ps1` completed strict native build, **34,622 combined C checks**, **1,339 LuaJIT menu checks**, and **29 ZIP delivery verification checks**. The standalone notice/migration fixture was rebuilt and passed again.

- ZIP: `forge-mods/chaos-invasions/dist/chaos-invasions-0.5.24.zip`
- Bytes: **148,377**
- SHA-256: `30de9efb847f719aac46e01d50da0bb4734238ff3175eb80d56a88b53287fb9a`
- ContentHash: `d63d06a91077d7c275e185f3a7823395c5dce5d18e68576e1b976eba8fb766ba`
- Receipt: `forge-mods/chaos-invasions/build/dec03-coop024-final-build.log`
- Standalone receipt: `forge-mods/chaos-invasions/build/air-notifications-024-tests.log`
- .23 ZIP remains unchanged at the SHA recorded above. No installed files, live QA pins or public release pins were changed by this packaging task. Root owns next-candidate staging and actual co-op acceptance.
