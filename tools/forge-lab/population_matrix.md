# G04 population experiments

Use a fresh output directory outside the checkout for every run. The Windows tools require Python 3.11+, Zig, SDK 20 and the local Dec 6 archive for the historical comparison. From the checkout root run the following PowerShell commands, replacing the output path with an unused name.

~~~powershell
$out = 'D:\ClaudeWork\clonedivers-2.4-qa\persistent\simulation\new'
$src = 'C:\Users\goode\Clonedivers-QA\dec06-qual-harness\sim'
$zig = 'D:\HellForge\tools\zig\zig.exe'
$sdk = 'D:\HellForge\app\sdk'
python -B tools/forge-lab/population_legacy.py --archive $src --out "$out\legacy" --sdk $sdk --zig $zig
python -B tools/forge-lab/population_matrix.py --out "$out\current" --sdk $sdk --zig $zig
python -B tools/forge-lab/population_report.py "$out\current"
python -B tools/forge-lab/population_experiment.py --out "$out\paired" --exe "$out\current\population_matrix.exe"
~~~

Reserved seeds are consumed for the frozen 0.5.54 proposal. Preserve a fresh independent set for any further tuning. Reproduction of the locked run requires passing the identical executable and --locked-run pointing at the paired directory. The lock binds the executable, proposal, sources and approved criteria. An optional diagnostic run reads three previously reviewed Windows smokes with population_observed.py SESSION_ROOT OUT_JSON. Those logs cannot qualify a comparison.

## Scope

- population_legacy.py validates the original 900 missions, archived fixture digests, tuned constants, calibration, seeds 10000–10099 and old policy directly from git. Replaying modern headers changes only two queue API call shapes. The historic combined-foreign band stays 24–40%. A higher combined share at 50/25/25 still misses the old band.
- population_matrix.c includes the existing C test fixture and shipping translation unit. It calls the actual quota, adaptive admission, roster, TTL, queue, source and touchdown checks. Each paired episode begins after a clean synthetic teardown. Separate controls exercise real state carry, mixed roles, malformed and missing sources, pre/post touchdown loss, delayed NULL, duplicate completion, negative controls, terminal death and exhaustion. No mission-reset proof can be inferred from independent episodes.
- The model supplies motion, incoming native patrols, mortality, occupancy, scheduling and mocked source state. Players are stationary. The Clones cell reserves twelve allied slots. Input lifetimes have an eight-second minimum plus an exponential tail scaled by players and pack. Native additions use faction rates 0.48/0.52/0.58 per second plus a patrol every 48 seconds. A seeded 2% outdoor or 4% city placement block and 6% pre/6% post carrier loss test the accounting. These rates are assumptions. They cannot measure real placement success.
- A synthetic carrier represents one ship and escorts via the real landing predicate, with up to six seats in the solo ratio ledger, 7/13 second unload and 60 second solo cargo limits. An available native factory can serve a denied flight. Bug pulses use five units per second. The model omits simultaneous dual ships, portal reuse, terrain pathfinding, native manager timing, air events, remote replication and exact scripted or allied producers. Cooperative census keeps dead descriptors for a simulated 22 seconds. Split viewers test spatial separation only.
- D11 uses adaptive 80/10/10. Default D12 uses 50/25/25. The D12 80/10/10 alternate invokes compiled helper functions as a counterfactual. It is not established as a selectable combination in the current packs. The proposal flag --experiment exists only in the test executable. It tries up to six additional units in a solo Bug-native foreign wave within existing room and the 24-unit maximum. For the alternate only, an absent foreign Bug faction can use a four-unit breach after 15 seconds. No live setting changes.
- Seed, episode, second, event stream and actor/attempt index determine hazards. Current runs use 21000–21024 and the locked reserved run uses 31000–31024. The default grid has 1800 cases, plus 900 alternate cases and 1800 split repeats, all with two 900-second episodes after grace. Holdouts were evaluated once after freezing the proposal.

## Evidence

Each runs.jsonl row has a case key ordered by pack (0 commandos, 1 Empire), difficulty, native (0 Bots, 1 Squids, 2 Bugs), terrain (0 outdoor, 1 city), player count, seed, alternate, split, episode. Cell keys omit the seed. Summary keys retain pack, difficulty, alternate and split. Statistics are [minimum, median, nearest-rank p95, maximum]. Ratios and gap columns are native first, followed by the two foreign factions in numeric order. Raw counts remain Bots/Squids/Bugs. Roster columns are twelve rows per faction. Producer columns are carrier, portal and factory. Each player has compact 5 m nearest-actor bins (65 overflow, 66 no actor), roster arrivals, simulated enemy deaths, placement and denial counts (small, cooldown, full).

Only 300-second windows with at least 30 living actors in every sample enter share tests. A single faction outside tolerance fails that window. Report low windows separately. Raw gaps count absence with positive demand and free capacity, service gaps additionally require enough room for the batch minimum. Gaps do not excuse a permanently stranded subminimum. Contact means a walker within 60 m outdoors or 40 m in a city, with synthetic occlusion. Lulls exclude initial and censored tails. Dense proxy runs can have zero independent lulls. This cannot establish a real first contact, objective outcome, safety, p95 combat lull or player experience.

Validate requested = placement rejects + dispatched, dispatched = interrupted + arrived + in flight, arrived = owned survivors + deaths, including species and per-viewer reconciliation. Trace CSV uses episode, ticket, full synthetic source ID and passenger ordinal. Runtime callbacks lack parentage, so never infer every unobserved passenger match from aggregate logs. The report replays the worst seeds in reverse order and rejects tampered counts, source failures and threshold changes. The locked proposal delta columns are episode count, changed episodes, baseline and proposed outside windows, baseline and proposed raw starvation episodes, and additional cumulative arrivals. Matched results are synthetic. The required eight independent held-out sessions and 200 contact intervals per pack with session bootstrap and synchronized player video remain outstanding.
