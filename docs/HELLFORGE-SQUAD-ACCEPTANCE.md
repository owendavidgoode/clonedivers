# HellForge Squad Acceptance Checklist

**Multi-PC co-op and native Linux/Proton gameplay were not run.** The 2.9.0 gameplay checks were limited to single-PC Windows Direct3D 12. Record each squad size and platform mix separately.

Before joining, follow the [setup guide](FORGE-MIGRATION.md) on every PC.

- Use Clonedivers `2.9.0`, HellForge `0.5.0-beta`, engine `0.1.58`, SDK `20` and game build `25480438`. Each player uses their own Steam account and separate Forge copy. Keep the network block and sandbox enabled.
- Prepare `build25480438-r34` on each PC. It has 8 required downloads, 11 optional defaults and 3 bundled mods. Automatic host sharing stays off. Compare the Squad Match Code (default **`r34-2142`**), enabled gameplay mods, order and host options, or paste a `cd29:...` Squad Loadout Code. Restart the game after changing Doubled Stratagems.
- For a controlled comparison use the same mode and enemy skins. Clones uses `2026.12.27-r56` and Empire uses `2026.12.27-r75`. Texture quality can vary by GPU.
- Each player keeps their own profile, saves, account captures and keys private. Record outcomes without account data. Progress imports one way into Forge.

| Step | Evidence to record | Pass condition |
| --- | --- | --- |
| Two PCs | Versions, preset/options, host/guest run IDs | Steam friends/in-game invite reaches the same ship with both sandboxed |
| Third and fourth joins | Join order, each client's co-op log and disconnect messages | Existing players remain connected and every intended player joins |
| Mission drop | Planet, mission, difficulty, each loadout | All players finish loading the same mission without a crash |
| Chaos readiness | Join order and ready signals | The host waits for a complete roster and receives readiness from joining players |
| Heavy SEAF | Beacon owner, current count and deliveries | Joining players get only the first squad. Hosts and solo players can get up to two more when space and capacity allow. With Smarter Allies on, admissions stop at 64 |
| SEAF and AI | Squad call-in type, count and sentry behavior | One delivery per Squad call-in, passengers function and Heavy waves continue |
| Extraction | Objective result and every client's debrief | Intended players extract and see a coherent mission result |
| Local persistence | XP/currency before and after, legitimate spend, next launch | Earned rewards and a chosen spend persist on each player's own Forge character without another account import |
| Rejoin and host change | Disconnect/rejoin order, second host's run IDs | Rejoin works; repeat a short mission with a different host |
| Shutdown | End session and `result.json` on each PC | Runner/backend/broker stop and copy cleanup completes; next launch succeeds |

Record how far each run got, including joins, play, extraction, persistence and shutdown. Two-player success covers that pair only. Keep supported isolation in place if a join fails.
