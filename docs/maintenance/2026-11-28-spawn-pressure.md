# November 28: v2.3 spawn-pressure recovery

Resumed `Clonedivers 2.1 Build Resumption` (AGY session
`c76ace00-7c9c-4495-a9b1-33c668c0ab20`) in the existing `dev` worktree at
`D:\ClaudeWork\clonedivers-dev`. Public v2.2.2/main is separate. These changes
belong to the unreleased HF 0.5 / SDK 20 / gameplay r17 candidate.

## Fixes

- Chaos and Heavy SEAF count known enemies and SEAF soldiers independently from
  occupied EntityManager records. Static props no longer exhaust the walking-AI
  allowance. The base SEAF soldier is no longer classified as transport cargo.
- Keep 256 EntityManager records free on both 2,048- and 4,096-record layouts.
  Chaos uses the larger of its entity census and conservative perception census;
  partial reads cannot publish a false pressure drop, and zero perceptions clear
  stale pressure. Queued spawns reserve space until the next census.
- Native patrol admission uses 480/430 walking-AI hysteresis and independent
  EntityManager headroom. Heavy SEAF retains in-flight cargo reservations.
- A live Terminid test exposed a second, independent limit: the director's
  **512 roster records**, including delayed/retiring entries. `SpawnRosterRow`
  searches records at `director+0x6c0`, stride 24, occupied byte `+0x12`.
  Exhaustion leaves `r13=0`, then `game.dll+0x953e44` writes through it.
  Native `HasHeadroom` checks another pool and does not prevent this crash.
  Every Chaos roster spawn now checks this table and reserves 32 slots; an
  unreadable table refuses admission. The theater queue waits at this limit.
- Theater telemetry no longer labels static map props as theater combat units.
- Offline builders remove their game junction without recursive traversal and
  reject a reparse point as the mod staging directory.

## Validation

All local evidence is under `D:\ClaudeWork\qa\v230-resume`:

- Strict SDK 20 native builds: **8,294 Chaos**, **89 Heavy SEAF**, **69 LuaJIT**,
  and **19 delivery** checks pass. Regression cases cover static prop pressure,
  real AI pressure, perception failures, roster exhaustion and reserved slots.
- Windows launcher suite: `windows-tests-final.log`, 2,775 PASS lines. Linux suite:
  245 checks pass. Bridge: 331 assertions pass. These are local/fixture tests,
  not Linux gameplay or multiplayer qualification.
- Self-contained Windows launcher publishes with warnings treated as errors.
- All 284 staged release assets pass size/SHA checks in the publication script's
  dry run. Nothing was uploaded or publicly released.
- Carbon/Bingus harness, Clones r26 Lighter, separate `clonedivers-armory`
  profile: Automaton D12 completed a 150-second hold and clean ship/exit cycle
  (`aaf052f9344643fd996b5bd827c7f025`). Roughly 400–475 walking AI remained active,
  more than 1,100 enemies spawned cumulatively, and no emergency purge occurred.
  This run predates the director-roster guard.
- Terminid D12 `fb05682079a645df9677fc7d4dd3e3ab` failed at the null roster write
  56 seconds after landing. Retained as negative evidence, never counted as a
  pass. A second pre-guard Terminid mission completed 150 seconds, confirming
  that the failure is workload-dependent.
- Final guarded-build Terminid D12 `a2234aaed01c4e87b071adbcae0461eb` completed
  a 180-second hold, returned to ship, and exited naturally with code zero.
  External read-only samples reached exactly 480/512 roster records and then
  showed reuse as entries retired. Peak measured walking AI was 487; 769 Bots
  and 667 Squids spawned cumulatively alongside native Terminids. No crash or
  emergency shed was logged. All 21 owned package references were released.
- Final guarded-build Automaton D12 `5e70338cf456464fb9a3b4103124c856` completed
  a 150-second hold and clean ship/exit cycle (code zero). Peak measured walking
  AI was 462; 383 Bugs and 574 Squids spawned cumulatively alongside native Bots.
  No crash was logged and all 20 owned package references were released.

The harness backs up/restores installed archives around each test and never
changes the player's default account. No computer-use automation was used.

## Final package pins

| Package | Bytes | SHA-256 |
| --- | ---: | --- |
| `chaos-invasions-0.5.2.zip` | 99,934 | `da2e2d7a11fff10c49d51290a0095ca9b8f4188889a5656e633ad6272fc1c861` |
| `Clonedivers-Heavy-SEAF-1.2.0-clonedivers.8.zip` | 123,155 | `d982403ceb86156d0827143e5ec0f8e7007abab7a24f9a1bc6a3e70a23912489` |

The unreleased r17 catalogue and its launcher assertions match these packages;
total catalogue size is 8,724,280 bytes. Corresponding copies and publication
pins are refreshed in the existing local v2.3 release staging area.

Both tested archives are now installed in `D:\HellForge\mods` and cached under
their immutable archive hashes. The rebuilt launcher is at
`D:\ClaudeWork\hellforge-0.5-probe\published-win-v23\Clonedivers.exe`
(76,563,572 bytes, SHA-256
`78ec08b778ec7cde57ce803a53e87af118b25a3e11412890883d5bbd2a4a1b09`).
Original files and rollback targets are recorded in
`D:\ClaudeWork\qa\v230-resume\deployment-backup\receipt.json`.
The launcher's real-install verifier reports **Missing or changed artifacts: 0**.
The game is closed; no public release or push was performed.

## Warbonds and startup intro

**Intro correction:** the observation below captured the wrong custom movie.
The user wanted the Venator hyperspace arrival. It has now been recovered and
staged; see the [live-feedback record](2026-11-28-live-feedback.md). Seeing a
custom crawl was not sufficient acceptance of the intended intro.

**Follow-up resolved:** a fresh official capture is now verified and imported,
and direct account sync is integrated into the Windows launcher. See the
[account sync record](2026-11-28-account-sync.md) for evidence and the updated
launcher hash. The findings below describe the original diagnosis.

The user confirmed **owned Warbonds visible but locked**. All 16 owned tokens
remain present. Official backend `profile import-preview` rejects the account
snapshot: `This snapshot was sealed by an older HellForge. Sync again.`
HF 0.5 logs the same rejection before unlocking premium items. A fresh official
account sync is required; changing tokens or bypassing the seal is not a repair.
The launcher already surfaces a failed review; earlier direct CLI test launches
bypassed that review. No account/profile edits were made.

The missing cutscene is the **startup intro**. The installed and staged Clones
patch 32 both contain Bink resource `c4038098ec6384ab`, a valid KB2n header and
164,735,688 bytes at stream offset 213,468,480. No later staged patch overrides
this resource. **Untouched startup playback was observed**, including the custom
Star Wars opening crawl, in
`D:\ClaudeWork\qa\v230-resume\20261128T203746Z\startup-2.png`.
The engine reports `state=2` (title) during the movie, so Carbon's usual
`navigate.to_ship` continue call skips it. Do not use that auto-navigation path
to qualify intro playback. The observation captured 50 seconds before navigating;
complete film playback and audio were not qualified. No intro asset change was
needed for the observed opening to play.

AT-ST laser origins/debris and the LEGO stud-blaster request remain separate
backlog items from the recovered chat.
