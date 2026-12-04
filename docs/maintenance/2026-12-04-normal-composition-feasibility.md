# Normal Clone Wars composition feasibility

Read-only policy and evaluator assessment before interpreting .28. No candidate, cap, telemetry, test or evaluator changes were made.

## Owned caps versus the observed census

Normal D1–D11 Clone Wars retains45-second initial grace,150-second wave cooldown, squad4, total owned cap12, per-faction owned cap6 and cumulative mission budget36. These are mod-owned limits, not limits on the native director's whole population. Queued normal jobs and reserved arrivals consume admission headroom. Primary-faction units spawned by Chaos also consume that same total/per-faction capacity; foreign factions are not guaranteed six free slots each.

Let N be recognized primary ground descriptors, and F1/F2 the recognized foreign counts. Under the explicit simplifying assumption **all foreign census units are Chaos-owned**, F1≤6, F2≤6 and F1+F2≤12. The upper bound12 is optimistic because owned primary units/reservations may consume part of the total cap.

- Exact80/10/10 requires F1=F2=N/8. Therefore N≤48 and total≤60; integer counts further restrict exact attainable points.
- To satisfy primary80±5percentage points, even maximum foreign capacity requires `N/(N+12)≤0.85`, hence **N≤68**. At the boundary,68+6+6=80 total gives85%/7.5%/7.5%, inside all three tolerance bands.
- At a minimum mature census of100, capped foreign capacity forces N≥88 and primary share≥88%. Thus **the evaluator's >=100-descriptor mature floor and80±5% primary gate cannot both pass under these assumptions**. A .28 normal run cannot be rejected as a broken selector solely because this D12-sized acceptance regime is unattainable.

| Primary N | Example foreign counts | Total | Observed shares | Interpretation |
|---:|---|---:|---|---|
|32|4+4|40|80/10/10|Exact target possible, below mature100 floor|
|48|6+6|60|80/10/10|Largest exact target under six-per-foreign cap|
|68|6+6|80|85/7.5/7.5|Largest tolerance-bound total under assumptions|
|88|6+6|100|88/6/6|Cannot satisfy primary tolerance despite saturated foreign caps|
|100|6+6|112|89.286/5.357/5.357|Foreign minimum5% can pass while primary still cannot|

At total100, primary≤85% needs at least15 foreign units, three beyond combined Chaos capacity. Exact80/10/10 at total100 requires ten of each foreign, four beyond each per-faction cap. These extra units would have to come from independently established sources, not an assumption or permission to relax caps.

## Sources and accounting to establish from evidence

`ChooseTheaterPopulationFaction` scans the shared EM descriptor snapshot, classifies resource hashes through `ChaosEnemyFamilyEx`, and excludes proven non-walking resources. This is not a Chaos ownership-only census and not an exhaustive visual count of the planet. Native director/mission-script actors and independently spawning gameplay mods can count if their resources are recognized. Conversely unknown resources do not become primary merely by proximity. The sample does not identify the owner/source of every counted actor or independently prove allegiance/health from its resource classification.

Do not assume other sources supply foreign units on a native Bugs mission. The .27 normal path does not create D12 virtual battalions; those are not an implicit escape from normal caps. Air/HMP/transport silhouettes also cannot simply be added to the ground ratio: proven non-walking resource exclusions remain. Friendly virtual groups are excluded from the selector's deferred enemy accounting. Any claimed additional foreign contribution needs actual recognized-resource and source evidence.

The emitted population line reports the sampled ground descriptors **before** `ChaosAddDeferredPopulation`; selector decisions additionally account for queued jobs, reserved arrivals and existing active enemy virtual counts. A correct selection can therefore differ from a calculation using just the printed live counts. Deferred counts are planning evidence, not already rendered enemies. Historical native-roster initialization failure in .27 is independently proven and not excused by these feasibility bounds; .28 addresses that actual defect.

## Interpreting .28 without changing its policy

Evaluate native readiness, correct deficit choice with observed readiness/deferred state, refusal rather than inappropriate fallback, caps/budget preservation, actual eligible species appearance and periodic census continuity as separate questions. Record the actual three shares and whether foreign headroom/budget is saturated. A sample outside target while capacity-constrained is **target unmet under retained caps**, not proof of an unsafe spawn or failed selector. Fixed four-unit squads, native autonomous arrivals/deaths and150-second scheduling also preclude exact instantaneous ratios at small counts.

Keep the current evaluator's `primaryComposition=insufficient` honest; its mature100/tolerance criteria are an analysis regime, not a newly authorized normal-mode requirement. Do not turn an impossible normal equilibrium into a false pass, hide the measured ratio, raise caps or remove native enemies to make the gate green. User-requested80/10/10 remains the target; longer measured evidence and an explicit design decision are required before changing capacity, unit weighting or acceptance thresholds. Release qualification remains separate and false in the offline analyser.

## Product assessment after .13; no midrun change

This is a **structural product gap at larger ordinary native populations**, not merely missing long-run evidence. Deficit selection can choose correctly while the allowed foreign capacity cannot reach the requested whole-population ratio. Even below48native, attainability is conditional: discrete squads4,150s cadence, eligibility/loading, existing owned primary actors, deaths and mission budget can prevent or delay equilibrium. The normal selector is an approximation controller; its correctness is not a guarantee of80/10/10 observed ground population. Native director populations evolve independently.

| Native population held constant | Exact foreign requirement per faction | Combined foreign slots required | Current optimistic combined foreign cap |
|---:|---:|---:|---:|
|32|4|8|12|
|48|6|12|12|
|80|10|20|12|
|100|12.5 (integer approximation needed)|25|12|
|200|25|50|12|

At100native, current saturated counts100/6/6 are89.29/5.36/5.36, not80/10/10. At200native they are94.34/2.83/2.83. Mission lifetime budget36 is another independent constraint: sustaining25foreign per faction at200native is impossible even once under that total budget, and earlier primary waves/foreign casualties reduce remaining capacity. No independently proven foreign source fills this gap on every ordinary native mission.

Grounded design options for a separately authorized candidate, preserving existing global walking-AI/descriptor/reservation safety limits:

1. **Adaptive foreign admission within global headroom.** Derive desired each-foreign count from observed native/8, account for queue/reserved/current actors, then allow only capacity beneath unchanged global AI/descriptor/network reserves. This necessarily revises the *normal owned* total/per-faction/lifetime budget policy; it cannot honestly promise whole-population80/10/10 while retaining12/6/36. Stop at safety saturation and report target-unmet/capacity-constrained rather than deleting native/nearby actors. Performance, encounter pressure and lower-difficulty lethality need separate measured qualification before adopting any numeric caps. More foreign actors can worsen already difficult equipment/controller QA; ratio correctness alone is insufficient justification.
2. **Keep the conservative owned limits and explicitly expose a best-effort mix target.** This preserves present pressure but knowingly leaves the user's requested observed ratio unmet above the bounds. Treat that as an explicit product tradeoff requiring agreement, not a renamed ratio pass or a hidden reinterpretation as80/10/10 of injected waves. Spawn-decision composition and whole native population are different products.
3. **Coordinate a native population budget only through an existing supported director mechanism, if one is actually established.** To retain foreign12 and exact80%, native population must remain<=48. No reviewed current API/path is established to safely enforce that whole-world native cap. Do not implement native actor deletion, guessed hooks or a director override based on this arithmetic. This is not presently a minimal grounded implementation option.

Recommendation: retain current runtime thresholds/caps midrun and record the gap explicitly. After current stability/equipment evidence is closed, decide between adaptive normal owned headroom with separate pressure qualification and an openly accepted best-effort product limitation. No source/test/acceptance change was made for this assessment; existing global limits must remain hard stops under either option.
