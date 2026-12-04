# D11 lethal-pressure audit

Read-only current-run review, session `903b88e57080427993a39ba7c649dc3d`, harness `20261204-014641-mods-hellforge`, planet216/D11/op103/record117. No live probes, inputs, source edits or guard bypasses. This distinguishes observed causes from candidate tuning.

## Timing and damage attribution

`CHAOS_LANDING` is08:15:43.787Z with configured45-second grace. `landing.json` records control returned08:15:45.217Z; landed screenshot08:15:45.331 shows avatar1226,125HP at `[204.686,-473.868,8.289]`. The Patriot-call screenshot08:16:48.155 still shows125HP, approximately63seconds later. Thus the initial lethal sequence was not an immediate death on acquiring control and the landing timer was not consumed by loading in this run.

- Avatar1226:08:16:57.620 projectile23pre-armour owned by Bot1503/resource`b4ed319b39f5457b`;08:16:59.833 two28-point kind5 entries attributed to the avatar itself;08:17:02.572 projectile24 from the same Bot. The approach snapshot08:17:09 shows21HP and a fall from z7.92 to-0.83. Kind5/self attribution is compatible with fall/environment damage but does not prove a particular animation or terrain collision.08:17:13.679 kill is by projectile`c3c1bba1f445a81e` owned by **HMP gunship1476**, resource`282eb766c1ffa6a1`. Follow-up low/zero damage rows after kill are not additional deaths.
- Reinforced avatar1624:08:17:43.686 snapshot90HP, Bot1503 only**1.01m** away.08:17:45.051 Bot1503 deals35 (kind6);08:17:47.653/.753 projectile33+33;08:17:52.932 projectile32 and kill. Exact damage values are pre-armour, not an additive model of UI HP.
- Avatar1699:08:18:09.264 through08:18:13.018 four31/32/31/30 projectile hits, owned by Bots1503/1492; killed08:18:13.019.
- Avatar1733:08:18:36.656/.781/37.033 three43/42/42 projectile hits owned by HMP1476; killed08:18:37.034.

Policy recognizes resource`b4ed319b39f5457b` as Bots. No species label is asserted for it. The four-unit Chaos Bot transport arrived08:16:29.568, wave completed08:16:36.634; the Bot1492/1503 attackers appear afterward. This is consistent with that cargo but exact passenger birth IDs are not logged, so ownership by that specific wave is not proven. HMP1476 **is** explicitly logged as Chaos-created08:16:31.596 at`[303,-514.8,80]`; it later approached/attacked autonomously. This is stronger evidence than spatially correlating a Vulture pass.

No examined kill is directly attributed to the periodic synthetic Vulture payload or a friendly Eagle explosion. Actual native Bot/gunship weapons are the established damage sources. This does not prove all friendly/ambient payloads harmless.

## Counts and limits

The existing tactical helper reports health-component census, not a total enemy/faction census. Health counts rise56→118→128→144 and later124; these include actors beyond native Bugs and must not be labelled Bug counts. Hostile living targets **within60m** by observed faction mask:

| Snapshot | Bugs mask2 | Bots mask8 | Squids mask4 |
|---|---:|---:|---:|
| Landed08:15:45 |0|0|0|
| Patriot call08:16:48 |0|2|0|
| Approach08:17:09 |3|2|0|
| Reinforced08:17:43 |4|2|0|
| Status2 08:19:08 |2|0|0|

Bot1492 closes45.48m→15.98m between the call/approach samples. Bot1503 is already1.01m from reinforced avatar1624. These are native AI pressure/proximity witnesses, not a proof that enemies were spawned at those close ranges. D11 has no logged D12 population census, so full native Bug count and80/10/10 equilibrium are unknown.

## Concrete grace discrepancy and scoped candidate

**Air bypasses configured landing grace.** `OnUpdate` invokes `ServiceTacticalAirRuns` before `ChaosDue`, which contains ordinary-wave grace. The air service checks host/landed/living/difficulty/config, but not elapsed landing grace. First friendly/enemy air dispatch08:15:45.395/.396 is only1.6s after`CHAOS_LANDING`; first HMP08:15:58.841 is15.1s after landing. Ordinary Bot transport08:16:29.568 correctly follows the45-second grace. This is a real subsystem inconsistency; it does not establish that early-air caused the first injury, which occurred72seconds after control.

Proposed separate candidate, pending root/source-owner coordination: gate **new hostile air/HMP dispatch** against the existing post-control landing grace, preserving requested cadence after expiry. Existing `CollectLivingPlayers` already excludes unfinished-spawning avatars via `AvatarFinishedSpawning`, and optionally returns avatar IDs. A bounded per-avatar identity/lifecycle tracker could pause new hostile dispatch briefly after a genuinely new reinforced avatar becomes controllable, with explicit reset/migration handling and synthetic coverage. Do not reset the whole mission director on every temporary missing sample or implement invulnerability.

This dispatch grace alone cannot prevent an already active HMP or existing ground Bots attacking a reinforcement. Do not claim it guarantees safe gear call-in, remove existing attackers silently, or bypass the health guard. Reinforcement landing next to Bot1503 is a separate observed danger that needs ordinary in-game repositioning/cover or a supported game mechanic; no new native hook or spawn-director patch is proposed here. Avoid a blanket10x cadence nerf based on these four deaths: the killer sources and initial63-second exposed tool interval must remain explicit.

## Final deaths and closure

Two later deaths bring the actual SDK-attributed count to six. Avatar1765 took repeated55-point kind6 hits from Bug1711/resource`b2a6fa1e4284c7e6`, killed08:19:42.257Z. Avatar1971 took55+55 from Bug1569/resource`32541fc4ec7c9cdc`, then40 from Bug1530/resource`9a8a3aae287b230c`, killed08:19:58.169Z. Resource factions are verified against the owned policy catalogue; species names are not guessed.

Closed analyser report is `C:/Users/goode/Clonedivers-QA/dec04-armored07-d12-03/acceptance-audit-closed.json`. No native crash or unsupported warning detected; retain the exact08:21:11.382 shutdown clock-stall diagnostic (quit requested08:21:08, clean exit08:21:13.577). Final installation restoration receipt08:22:58.938Z confirms141/141SHA PASS. Main playtest ledger now records this as failed D11, not long D12 or objective completion. Air's scoped0.5.26 fix was independently source-reviewed after the run and remains runtime-unqualified.
