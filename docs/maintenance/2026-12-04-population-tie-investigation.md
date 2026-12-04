# Equal-deficit foreign variety investigation

Read-only source and live-log investigation. No candidate, cap, selector or test changes made. .08 continues independently for sustained .28 criteria; this issue does not invalidate its native initialization or initial air-grace observations.

## Observed/source mechanism

Fresh Bugs-primary D11 .08 logs first Bot wave10:15:24.453 and another Bot wave10:17:59.881. In intervening censuses recognized Bot count returned to0 and Squids stayed0. Count returning to0 is not by itself proof of disappearance: deaths, retirement and tracking/resource visibility are not distinguished by the census.

`ChaosChoosePopulationTarget` computes projected positive deficits from live+deferred/reserved/virtual population, scans faction indices0,1,2, and replaces `chosen` only when `deficit > best`. Equal maximum deficits therefore always prefer the lower index. With both foreign counts equal, they have equal10% weights, so this biases Bots for Bugs/Squids primary and Squids for Bots primary. If the chosen faction dies before the next150-second wave, the same tie repeats indefinitely. This is mathematically valid deficit maximization but can starve the requested second foreign variety.

Normal D7+ `population_ground_queue` increments `g_wave_seq` after a successful enqueue but does not update existing `g_last_foreign_faction`. Legacy `DispatchChaosWave` does set that state; D12 successful surge enqueues also set it. Existing periodic census calls only select/log and must remain free of history/RNG mutations.

## Minimal proposed correction (not implemented)

Reuse `g_last_foreign_faction` to prefer the **other eligible foreign only when both foreign candidates share the same positive maximum deficit**. Keep a strictly larger deficit decisive; preserve native choices, weights, readiness, package eligibility, accounting, caps, placement and cadence. An optional pure wrapper around the current helper can retain its existing API/default choice when history is absent. If the old best is foreign and equals the last foreign, compare the other foreign's readiness and exact deficit and switch only for that exact tie. No random draw, population floor, extra wave, global counter, native removal or new engine API is needed.

Record history on positive normal ground enqueue, not speculative selection/refusal or read-only census. For D12 consistency, successful enemy virtual promotion should record its foreign faction too; the existing surge path already does. Native waves should not erase foreign history. Reset uses the existing mission reset behavior. No share-wire/network protocol change is proposed; a newly migrated host may begin with default local tie history, but must retain normal authority/cap rules and subsequent fair behavior.

Using `g_wave_seq % 3` directly is inferior: skipping the native index gives unequal foreign tie frequency; intervening native waves can also keep one foreign parity favored. Existing last-successful-foreign history directly represents the desired alternation.

## Regression that exercises the real lifecycle

Start the existing mock fresh normal mission with explicit Clone Wars, native roster unloaded, real preloader initialization and live native descriptor baseline. Keep both foreign factions ready and leave normal caps/cooldown/budget unchanged; disable unrelated air in the fixture if necessary to isolate wave selection. Advance actual Tick to the first due normal wave, drain its queue and assert faction/count/tracker/budget. Mark only those foreign IDs dead using existing `g_mock_dead_entities`, clear their corresponding mock EM descriptors, and allow normal prune/snapshot refresh. Retain native actors/player and native count. Advance to the next due wave and require the other foreign faction, without manually seeding `g_last_foreign_faction` or preloading the selector's answer.

Also require: a larger deficit beats history; unavailable alternate is not selected; refused/empty enqueue does not rotate; census repetitions change no history/RNG/cooldown; native choice remains available and dominant when larger; all three primary factions behave symmetrically; total/faction/mission/queue limits remain; reset and host/joiner/migration ownership remain bounded. D12 tests should cover equal empty foreign ties in surge and virtual promotion without enabling theater behavior belowD12.

D12 often fills queued/virtual shares before the next selection, naturally breaking a tie, so this does not imply its whole theater is already one-sided. The same deterministic helper bias exists there when foreign deficits are exactly equal and previous groups have died. Any implementation needs a new immutable candidate identity and fresh runtime plan; do not edit current .28 source pins, artifact or active session.
