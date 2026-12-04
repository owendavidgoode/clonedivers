# Native Illuminate .12 diagnostic closure

**Inconclusive/excluded diagnostic**, not a model failure or Chaos qualification. Whole Chaos module OFF; root exclusively controlled input/cleanup. Plan `C:/Users/goode/Clonedivers-QA/dec04-clones-vulture-diagnostic-12`, PID243872, HF `5e277480820746b4b7cdbab9316284e0`, harness4d2b84e6fa31. Passive helper startup receipt verifies existing recorder, no new exports/probes. Native Illuminate race4/D10/Sharlissia181/op28/rec66/mission99/type119/seed3475879018/regiontag2, Launch ICBM40min; forecast explicitly listed Stingrays.

## Actual timing and attribution

Ready reservation13:05:00.747664Z. Exact `landing-budget.json` starts13:05:16.539808Z and expires13:15:16.539808Z. Control-return receipt13:05:35.791022Z is19.251s after budget start; do not shift the actual deadline by adding600s to the later control receipt. Root stopped13:08:49Z before the search window completed because consecutive deaths prevented useful movement. Both LAS98 and SH32 calls were made, neither pickup established. Only camera aim succeeded after landing; movement/control attempts met two saved health-admission refusals. No confirmed flier encounter or nearby entity query occurred. In particular, no observation within80m or lack of damage identity could establish global flier absence.

Closed `passive-damage-events-closed.log` preserves45events:41damage and four actual kills. First kills13:07:07.746 (avatar871) and13:07:45.037 (avatar1076) share dealer970/projectile `c6a5bb8b319217ac`, owner969/resource `965eae5a51acdd4a`. Existing Heavy `src/seaf_squads/heavy_types.h` names this Harvester; cleanup targets identifies tripod. Subsequent kills13:08:12.742 avatar1183/resource `78e1497571012c47` and13:08:34.585 avatar1251/resource `0adc9f9173ad8e1d` are corrupted/Voteless-family melee actors (cleanup targets.h). Staff-owner resource `da40bb347c7447f2` also has projectile damage. All amounts are pre-armour, post-kill events are not extra deaths. No `19e18b46ec55d94a` Vulture/Stingray damage identity in the captured events; absence from damage logs is not absence from mission/world.

## Safe closure and memory

Natural exit0 at13:09:06Z, no recorded dumps. `restored.json`13:10:03.605948Z: **138/138 allRestored=true**. No objective/extraction/result or visual-flier acceptance claimed. No Chaos analyzer was run.

`process-memory-review.json` has96exact-PID samples:74ship,20mission/loading,2cleanup, zero error records. Phase boundaries use Ready reservation and root explicit stop, with exact landing/control timestamps retained. All four views have count/first/last/min/max/net change separately. Private bytes: ship24,739,487,744→28,826,836,992/peak29,007,990,784; mission28,762,710,016→31,511,330,816 (peak); cleanup29,958,438,912→26,379,415,552. Dedicated/shared GPU and working set are not additive physical usage; this short phase-changing run proves neither a leak nor absence of leaks.
