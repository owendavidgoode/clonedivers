# Empire equipment .11 read-only audit

Closed after explicit QA stop and verified restoration. Chaos was intentionally inactive, Heavy SEAF enabled. This is not Chaos composition/profile qualification. Exact HF session `297faf0b609048519b143bc9782e34c2`, PID268004, plan `C:/Users/goode/Clonedivers-QA/dec04-empire-equipment-11`. The pilot/root controlled input during the run; this audit used saved logs/frames only.

## Passive damage attribution

Recorder initialized11:41:10.108Z. First actual kill11:59:50.156, victim431, dealer465/resource `51eea86bf6997e4e` (Scavenger). Repeated40-point kind6 events from actors465/468/469/470 begin11:59:42.176. Amounts are pre-armour, not UI HP deltas; post-kill11:59:52.255 is not another death.

Avatar545 receives Scavenger465 damage40 at12:00:09.800. At12:00:10.533 projectile523/resource `9f80d67a12a7e40f` deals22 kind4, owner517/resource `75f7e96af7dcd303`. At12:00:13.141/13.327 projectile521/resource `b6aff2195568767f` deals9 kind4 and108 kind0, owner519/resource `a00331f24deef2ee`. Two self-owned kind5 damage10 events at12:00:10.786/10.793 are separately retained; their mechanism is not inferred.

Exact source lookup: `forge-mods/chaos-invasions/src/policy.h` identifies owner resources as `cha_battlefront_seaf` and `cha_battlefront_seaf_3`; Heavy `src/seaf_squads/seaf_squads.cpp` recognizes the same SEAF family, and `delivery.h` uses the first as cargo. This establishes SEAF-owned projectile damage, not intended target, trajectory, exact spawning module, hostile targeting or a friendly-fire defect. Chaos source is a static identity reference, not evidence that Chaos was active.

Saved frames around these events: `empire11-healthrefusal.png`12:00:06 shows healthy respawn on open pod; `empire11-respawnmove.png`12:00:27 shows critical blood overlay/stim prompt and a close Bug to the right. Neither frame captures the12:00:10–13 projectile trajectory or SEAF intended target. Crossfire is a possible context, not established mechanism. No new live query was requested.

Raw event source: `C:/Users/goode/Clonedivers-QA/project/HellForge/logs/sessions/297faf0b609048519b143bc9782e34c2/mod-harness.lab-controls.log`. Closed exact35event rows are preserved in plan `passive-damage-events-closed.log`:32damage events (28positive/four zero) and three kills.

## Later deaths and equipment evidence limits

Avatar545 survives the earlier SEAF projectile sequence until12:08:35.110, when Scavenger660 kills it after four40-point hits from actors656/657/658/660 at12:08:32.386–35.110. Three earlier40-point Scavenger630 hits occur12:06:21.356–26.355. The first two actual kills are native Bug resources, not Chaos pressure.

Avatar684 has zero-amount self/unknown event12:08:53.268 and zero-amount Patriot460 event12:16:55.334; neither establishes health loss. Scavenger949 deals40 at12:31:11.467. At12:34:12.667/14.498, projectile616/resource `3357eebb0184fdee`, owner615/resource `548136f66f5c9b5c` (`cha_battlefront_seaf_4`) deals63 kind0 twice. At12:34:15.987 the same projectile resource from owner749/resource `78dabc7344e50234` (`cha_battlefront_seaf_leader_2`) deals63 and kills avatar684 at15.988. This is an actual **SEAF-owned projectile fatal event**; intended target/trajectory and accidental crossfire versus targeting defect remain unknown. Identity references are policy.h and faster-corpse-cleanup targets.h; no guessed native offsets or live queries were used.

Root visually reviewed `root11-defense.png`12:29:05 showing completed objective and Extraction available after ordinary primary fire. Kill credit is not established by that temporal association. Extraction pad/terminal reached; no activation/boarding success witnessed. Subsequent exact `equipment-acceptance-receipt.json` records root acceptance plus assets peer review of ten PNGs: ordinary AT-ST mount, mounted movement, both J+K weapons, dismount and remount. Walker boarding is accepted; extraction-shuttle boarding remains unestablished. This visual acceptance is independent of damage attribution and does not qualify Chaos or the full mission.

## Explicit stop, restoration and memory closure

Root requested owned stop12:36:11Z. This is an explicit QA stop, not a witnessed mission-result screen. Last gameplay input12:34:35 precedes12:35:56.767 deadline. Natural exit0/gameExitCode `0x00000000` at12:36:28, no recorded dumps, no fatal/access-violation/unhandled-exception matches in modloader log. `restored.json`12:36:32.968137Z confirms **8/8 SHA PASS, allRestored=true**. No release qualification or public deployment follows.

Plan `process-memory-review.json` contains296exact-PID samples:75ship,219mission,2cleanup. Mission boundary uses the owned Ready reservation11:55:42.285704Z (includes loading), landed control receipt11:56:16.759423Z; cleanup begins explicit stop12:36:11Z. All four views contain separate first/last/min/max/net change; zero error records. Private bytes: ship18,742,591,488→19,046,957,056/peak19,351,871,488; mission18,705,727,488→20,548,059,136/peak20,766,191,616; cleanup20,214,870,016→13,538,828,288. Working set and dedicated/shared GPU values remain separate, not a sum of physical usage. This single phase-changing run proves neither a memory leak nor absence of leaks. Chaos was intentionally inactive throughout: no Chaos ratio/profile acceptance analyzer was run.
