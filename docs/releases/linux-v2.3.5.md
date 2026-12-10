# Clonedivers Forge Linux 2.3.5 — prerelease

Starting with this release, Linux version numbers match Windows (`2.3.5`, upgrading cleanly from `0.12.3` via both `.deb` and portable `.tar.gz`). Pairs with Windows 2.3.5 on gameplay `build25480438-r21` (Squad Match Code `r21-baf2`), Clones `2026.12.06-r29`, and Empire `2026.12.06-r58`. Packaging ships the complete `.deb` and `.tar.gz` with its Forge channel marker.

- **Chaos Invasions `0.5.52`:** Guards the 64-entry enemy archetype cache (with 2.5 s in-flight tracking, 44/56 caps across all Chaos spawn paths, and a per-mission co-op latch for the Dec 7 host crash at `game.dll+0x9017eb`), plus a wound-decal GPU pool guard (`game.dll+0x7A2A20`) for the Linux/joiner crash (`game.dll+0x7a2dca`, Issue `#52`).
- **Star Wars Per-Attack Air Wing `0.4.3`:** Fixes sortie/beacon worker-thread races, moves status updates to the game thread, and holds a dedicated `+1` `eagle_base` refcount with safe multi-mission residency re-checks across all five texture tiers.
- **Unified Versioning & Squad Match Code Parity:** Unifies Linux to `2.3.5` (and teaches the Forge Linux updater to also accept future combined `vX.Y.Z` releases carrying Linux Forge assets), and normalizes bundled `skyeshade.vanilla-plus` so Squad Match Code (`r21-baf2`) matches across Windows, Linux, and ForgeBridge.

See [Windows 2.3.5](v2.3.5.md) for the full shared payload notes. Native Linux/Proton gameplay, Proton audio, and live multi-PC co-op confirmation of both crash fixes remain open; `clean-exit` quit crashes (Issues `#50`/`#51`) and the ship-join freeze (Issues `#49`/`#52`) are not fixed in this build.
