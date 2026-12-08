# Clonedivers Forge Linux 0.12.4 — prerelease

Pairs with Windows 2.3.5 on gameplay `build25480438-r21` (Squad Match Code `r21-baf2`), Clones `2026.12.06-r29`, and Empire `2026.12.06-r58`. Packaging ships the complete `.deb` and `.tar.gz` with its Forge channel marker.

- **Chaos Invasions `0.5.52`:** Guards the 64-entry enemy archetype cache and adds a per-mission co-op latch for the Dec 7 host crash (`game.dll+0x9017eb`), plus a wound-decal GPU pool guard for the Linux/joiner crash (`game.dll+0x7a2dca`, Issue `#52`).
- **Star Wars Per-Attack Air Wing `0.4.3`:** Fixes sortie/beacon worker-thread races, moves status updates to the game thread, and hardens multi-mission `eagle_base` residency and beacon cleanup across all five texture tiers.
- **Squad Match Code Parity:** Normalizes bundled `skyeshade.vanilla-plus` so Squad Match Code (`r21-baf2`) matches cleanly across Windows, Linux, and ForgeBridge while preserving saved texture, enemy-skin, Covenant, and optional-mod choices.

See [Windows 2.3.5](v2.3.5.md) for the full shared payload notes. Native Linux/Proton gameplay, Proton audio, and live multi-PC co-op confirmation of both crash fixes remain open; `clean-exit` quit crashes (Issues `#50`/`#51`) and the ship-join freeze (Issues `#49`/`#52`) are not fixed in this build.
