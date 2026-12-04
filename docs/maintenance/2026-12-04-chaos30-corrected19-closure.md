# Corrected-bank Chaos .30 D1 full19 closure

The run naturally returned to ship/results as observed by root at18:06:38Z. No extraction activation, boarding or extraction success was established. Primary-objective completion is visually confirmed: v19-pilot-036-reinforcement.png at17:33:36.809112Z explicitly shows MISSION COMPLETED / ELIMINATE BROOD COMMANDER and Extraction available. Root071/072 independently preserve the grey completed objective and Extraction available. Exact image hashes/times are in objective-witness-receipt.json. Player kill credit remains unknown; the passive player-only damage log cannot assign objective kill credit. This does not establish a completed full mission or perceptual FX12 audio fix.

Owned run20261204-111832-mods-hellforge, HF31b2d2d0bbe44b98ad2d36b532be4d63, PID273016, harness76a680513cdf. Fixture: ordinary native Bugs D1, planet76/op1/record1/mission44/type83/seed730256493/tags1. Landing receipt17:32:59.896708Z; native CHAOS_LANDING17:32:58.372Z. Fixed5400s mission-state budget remained unchanged. Chaos.30/Heavy.10 active, corrected Full144 bankF2 metadata candidate used, fresh visual slot proof retained.

Runner exit0 completed18:06:57.5406912Z. Actual restoration receipt is verified:135/135 targets allSHApass, allRestored=true, exit0;53133bytes SHA256 `0d6b7b30d3602bb2c4e78967be66e1eb3eec1d462b7a79082204646bd3768e90`, saved18:07:58.8857248Z. Root exclusively performed game control and stop; this auditor made no game calls.

## Logged population and stability

Version-matched runtime-audit-closed.json:112 census samples,1672.684s continuous, passing unchanged600s check. No mature>=100 sample; observed composition is insufficient for the mature80/10/10 acceptance gate. Recognized descriptor peaks Bots4/Squids4/Bugs41 are not independently health-confirmed living enemy counts or every enemy on the map.

Eight legacy transports logged23 total unloaded callbacks: Bots4, Squids4, Bots2, Squids3, Bots3, Squids2, Bots2, Squids3. All eight completion receipts are complete, including six partial2–3-unit cohorts. These are callback/transport evidence, not universal rendered survival proof. Logged admission bounds show no violation; no lifetime>36 or beyond-old-cap admission was exercised. Both foreign factions are genuinely represented: recorded Illuminate damage plus contemporaneous Squids4 census resolve any earlier inference from zero first/last samples. Exact timing is saved in illuminate-census-timing-review-01.json; no census omission source defect was established.

Five LAAT cargo releases and three shotdowns; extraction-not-enrolled check passed. No D11 tactical payload profile qualification applies to this D1 run (zero air payload rows). Packages32owned/32released, zero retained/skipped. No native fault, unsupported-action warning or game-clock freeze detected. Near-player disappearance remains unqualified: absence of aggregate removal logs does not prove absence of engine removal or visible disappearance.

## Death evidence and controller limits

Seven fatal player callbacks are preserved in passive-damage-closed.json. Event amounts are pre-armour values, not direct UI HP loss.

|Avatar|Fatal UTC|Recorded source|
|---|---|---|
|438|17:33:27.985|Bug-family447/be39e313a1e46bb9, kind6|
|548|17:35:05.300|Bug-family600/be39e313a1e46bb9, kind6|
|643|17:37:06.242|dealer668/9c7ef47a463d5327, owner666/da40bb347c7447f2 Illuminate staff; preceded100+34 from jet_champion owner663/604a794ec45bb820|
|686|17:37:42.626|Scavenger451/51eea86bf6997e4e, kind6|
|777|17:41:27.047|Scavenger871/51eea86bf6997e4e, kind6|
|993|17:59:09.845|Scavenger4194583/51eea86bf6997e4e, kind6|
|4194390|18:00:24.059|Scavenger4194417/51eea86bf6997e4e, kind6|

Six fatal sources are Bug-family; one is Illuminate-owned. Native-versus-mod exact actor creation is not proven by resource family alone. No friendly air fatality is established. A nonfatal87 nativeMG43-source hit at17:41:02.641 has owner716/a6dcc225e1263606; actor allegiance/intent/trajectory are not established here.

Avatar993 took55+55 Bug hits17:58:51.376/52.659, then fatal40Scavenger17:59:09.845. Root reported reaching mast/platform17:58:55 with13HP and the next stim failing as dead. Final avatar4194390 took five40Scavenger events18:00:19.100–24.059 and died18:00:24.059. Root's later next-command guard rejected a stale review image; no hidden input was sent. Native mission reset/package release18:00:52.545 precedes the later18:06 results review. These gaps show delayed observation/control exposure, not a demonstrated software freeze, targeting defect or permission to bypass health admission.

## Memory

memory-review.json preserves first/last/min/max and missing counters for private bytes, working set, dedicated GPU and shared GPU separately.255samples17:19:53.024–18:06:49.221Z; boundaries use actual CHAOS_LANDING and mission reset rather than delayed outcome review. Do not sum the four views as physical memory; this finite phase-changing run does not establish a leak.

|Phase|Samples|Private first→last GB|Working first→last GB|GPU dedicated first→last GB|GPU shared first→last GB|
|---|---|---|---|---|---|
|preMission|71|28.479→30.354|13.015→14.464|16.490→16.878|5.714→5.761|
|mission|151|30.538→31.132|14.516→5.896|16.976→17.068|5.763→5.769|
|postMission|33|29.801→29.711|4.850→4.913|16.888→16.714|5.903→5.903|

Current evidence qualifies sustained D1 census continuity and actual partial transport arrivals. It does not qualify mature composition, D11/D12, successful extraction/full mission outcome, FX12 perceived audio, co-op or native Linux. ReleaseQualified remains false.
