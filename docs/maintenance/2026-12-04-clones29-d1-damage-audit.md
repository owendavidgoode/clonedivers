# .10 D1 passive damage and closure audit

Plan `dec04-clones29-d1-10`, PID265636, harness`e55036ac4c0e`, run`20261204-051820-mods-hellforge`, HF`7ff24585cf3b44dd9a01f7e94d66d71e`. Actual fixture Kubindi213/D1/op0/record0/mission135/type86/seed131928373/tags[1]/Bugs, Start Fuel Pumps. Root verified the separately staged existing passive SDK recorder and its spawn/damage/kill subscriptions before mission. It is separate from shipped gameplay mods. No exports, game queries, input or source changes by this auditor.

Machine-readable exact events and saved controls: `C:/Users/goode/Clonedivers-QA/dec04-clones29-d1-10/passive-damage-audit-closed.json`. New event tails were read incrementally by byte offset during play; the final file was parsed once for this durable record. **Amounts are pre-armour, not observed UI HP deltas.** Logged`at=` is damage location; attacker positions below come only from existing saved controls.

## First death: enemy damage followed by Patriot-attributed fatal event

Avatar463 remains125HP at essentially `[38.071,0.409,10.185]` across the short-aim, Patriot-called and shield-called captures11:26:38.626/58.261 and11:27:16.562Z. The final screenshot file/capture completed around11:27:16.643, showing the avatar on an open pod on a rocky/ridged slope, Bug Breach Detected and a mostly transparent walker silhouette to the right. No attack mechanism is visible in that single frame.

| UTC | Event |
|---|---|
|11:27:21.376|Projectile31, owned by Bot503/resource`a71aafd82c6ebc92`|
|11:27:25.819|Kind6 damage80 from Bot500/resource`a6a68d8af177f3a1`|
|11:27:26.807|Another80 from the same Bot500|
|11:27:26.858|Kind4 damage9 and kill, direct dealer **Patriot497/resource`79e4b3d2da5e45e3`**|
|11:27:26.882|Further Patriot36 after the kill; not another death|

At the shield-call controls sample Bot503 was20.40m away and Bot50024.40m away, before closing to hit range. Substantial enemy pressure preceded the Patriot-attributed fatal event. This establishes neither a pure friendly-fire death nor a landing crush/vehicle destruction/automatic firing bug. HUD log has initialization only; no actual occupancy/later vehicle-health/despawn witness exists here. Current walker survival/destruction mechanism remains unknown; no live lifecycle query was made.

## Subsequent attributed deaths and observed intervals

| Avatar | Kill UTC | Established source | Saved context |
|---:|---|---|---|
|597|11:28:11.516|Same Bot500; three80-point kind6 hits11:28:09.479/10.471/11.515|125HP11:28:03.026, Bot50023.66m away; first hit+6.453s, kill+8.490s|
|643|11:28:34.826|Bot510/resource`ae63e525853d7044`;100 at32.585/34.826|Capture32.952 already40HP with Bot5102.27m away; kill+1.875s|
|658|11:29:03.606|Same Bot510;100 at57.519/59.643/01.462/03.606|125HP11:28:54.915, Bot5104.35m away; first hit+2.604s, kill+8.692s|
|673|11:29:46.661|Bug682/resource`51eea86bf6997e4e`, with additional Bug684 hits|125HP11:29:27.930; Bug68247.90m away. First40 at41.669, kill+18.731s after snapshot|

Avatar700 later takes Bug682 damage40 at11:30:07.556 with no further kill recorded before stop. There are **five actual kill records**. Post-kill hits are not extra deaths. The repeated Bot sources are surviving actors, not a new wave spawned for each reinforcement. No invisible damage or unsupported attacker explanation is needed for these examined events. Healthy snapshots seconds before attacks do not establish continuous safety until the next tool command.

Source positions already captured include Bot500`[40.983,-7.573,10.246]` at11:28:03, Bot510`[37.200,-2.637,10.070]` at11:28:32.952 and`[47.177,12.786,10.232]` at11:28:54.915; these support close enemy exposure. They are not extrapolated to later frames.

## Population, outcome and safe closure

First Chaos Bot transport commits11:26:51.648, completes4/4 at11:26:58.693. Actual sampled roster contains one Commissar, two Berserkers and one Devastator: the original six-row “infantry” pool is not exclusively light troops. Exact resource-to-species identity of each fatal Bot is not inferred solely from those counts. At11:29:22.911 the second actual normal wave chooses **native Bugs**, four breach units; complete11:29:26.408, cumulative expenditure8. This is actual lower-difficulty native-primary selection. Subsequent Bug682/684 attacks are consistent with that cohort, but birth IDs are not logged, so exact cohort ownership remains unproven.

Final `runtime-audit-closed.json`:17census samples/241.334seconds continuous, zero mature100 samples. Duration/ratio remain insufficient under the unchanged600-second floor; D1 heavy/air-profile gates are not applicable. One LAAT cargo release/one shotdown, no extraction enrollment.32/32owned packages released, zero retained. No detected native crash, exact clock stall, unsupported action or reclamation event. Counts dropping do not prove nearby disappearance; no such cause is established.

Root authorized stop after the next recurrence; a combined movement/fire action was refused at initial health admission before sending. This was **QA stopped without completed objective/extraction**, not an invented mission-result pass/failure. Gear activations and passive attribution are useful partial evidence, but no successful walker boarding or sustained gameplay qualification follows.

HellForge exited naturally at**11:30:26.500555Z**, exit0/gameExitCode0x00000000. `restored.json` at**11:31:18.701875Z** confirms **135/135 SHA PASS, allRestored=true**. No public deployment or release qualification. Root owns the finalized phase-aware memory review and any future policy decision.

## Normal-wave pressure versus exact actor birth ownership

The measured .29 scheduler admitted exactly two ordinary four-unit waves, not a spawn burst for every death. First Bot transport484/resource`db90077e76faa025` commits11:26:51.648 at anchor`[-8.0,-3.8,6.1]`, approximately46m horizontally from the original player. It reports four unloaded, tracker live4 and cumulative expenditure4 at11:26:58.693. Normal initial45-second grace/cooldown150/squad4/total12/faction6/budget36 remain; no D12 surge, virtual theater or autonomous air was enabled at D1.

Initial foreign choice is consistent with exact deficit arithmetic: ten primary Bugs, no foreigners, proposed batch4 gives primary deficit`80*14-100*10=120` versus each foreign`10*14=140`; first default Bot choice is valid. Before the second actual wave, nearest emitted census has three Bugs/one Bot/no Squids. For batch4, projected total8 gives primary deficit340 versus Squids80/Bots-20, so native Bugs is correctly stronger. Four-native completion raises cumulative expenditure8, while current tracked live is only3 (arrival history is not current living population). Observed actors dying between these events do not increase the scheduled wave count.

Bot500/507/510 remain in saved controls across deaths and share the same generation-bearing IDs in passive damage events. That establishes **surviving hostile actors attacking multiple avatars**, not fresh actors each reinforcement. The passive recorder's SDK Spawned listener caches entity+resource by generation for later attribution; it does **not** persist birth timestamps or creator/mod provenance. Damage`owner` identifies the attack/projectile owner, not the code mod that originally spawned that actor. Its inactive birth-watch path was not invoked; no per-actor birth log is available for these IDs.

Chaos source also intentionally aggregates wave spawns instead of logging every passenger ID. It associates recognized matching-family OnSpawn events during a pending wave, and tracks observed foreign births outside pending waves as late events; a tracker count therefore is not universal proof of exclusive Chaos ownership. The four Bot arrivals, zero initial foreign census, matching later species and actor IDs are strongly consistent with the first transport cohort, but exact Bot500/510 birth ownership remains **unproven**. The same applies to Bug682/684 after the native wave. No missing process/cache data or guessed source attribution is substituted for that limit. No new test or instrumentation was introduced for this source review.

## Finalized .10 memory phases

`process-memory-review.json` contains61exact-PID samples:36ship,23mission and2cleanup. Boundaries use actual saved context11:25:47.738Z and package cleanup11:30:09.604Z; mission includes loading/death transitions, cleanup is not independently settled-bridge proof. All four separate views include count/first/last/min/max; zero missing GPU/error records.

Private bytes: ship first28,720,226,304→last/peak29,493,440,512; mission first30,297,026,560→last30,775,173,120/peak30,821,036,032; cleanup29,948,022,784→25,082,503,168 (only two samples). Working set and GPU dedicated/shared values are independently recorded in the JSON and must not be added into a physical-total estimate. This short phase-changing run establishes neither a memory leak nor absence of leaks. Earlier run reports remain intact.
