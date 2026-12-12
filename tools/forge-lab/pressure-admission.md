# Reading D12 admission measurements

Use a reviewed copy of a finished diagnostic log with the corresponding source package, session receipt and mission epochs. Preserve the original, the activation order and the process result. The reader operates offline and does not control the game. It requires a batch footer for every report, all indicated lanes, a complete journal and a final boundary for each requested epoch. An inactive mission with no eligible observation cannot count as a positive result. An ownership change or interrupted run needs a separate review.

From `tools/forge-lab`, run the following with the SHA-256 from the closed receipt and the actual ordered epoch list. The four example values are illustrative.

```powershell
python -B pressure_admission.py $closedLog --sha256 $expected --epochs 7 10 13 16 --out $newReport
```

## Reading a result

The D12 selector checks whether each eligible faction has room for one additional obligation. A later carrier decision needs room for three units per estimated passenger, two per hull and the separate escort demand. Ordinarily a full single carrier requires 20 and a pair requires 40. The transport counters begin after the batch preview. An exhausted flight allowance while cooldown is clear counts as a hull exclusion. When the cooldown is still active the earlier check takes precedence. A zero batch, a wait before that preview or a later queue drain can escape this measurement. An open selector and a rejected carrier can both be correct. Never interpret every missing arrival as a refusal.

Both channels report decision counts and the first and last capacity denials in a period. Interpret them separately for each faction and active mission. Observed ages are simulation milliseconds in the JSON. They cannot be joined directly to wall-clock frame times.

| Metric | Interpretation |
|---|---|
| upstream | A previous condition excluded this option. A readiness scan still performs the original checks. |
| reserve | The existing reservation predicate did not grant permission. No global room decision was taken. |
| hull | No ship allowance remained. |
| unknown | A precondition, incomplete input or inconsistent calculation prevents capacity attribution. |
| denied | The recorded headroom was below the request. |
| sufficient | The available room met the actual demand at that point. Later work can still fail. |
| minimum | The smallest margin among walking AI, descriptors, roster, lifetime and family capacity. Ties contribute once to each minimum. |
| positive | A denial with room for at least one unit. |
| noCargo | A denial while both outstanding ship and passenger counts were zero. |
| exposure | Counts of denials with unseen aliases, denials that the unseen contribution alone could account for, and denials that the common passenger contribution alone could account for. The last two can overlap. Both keep lifetime and faction limits fixed. |
| demand | Counts of checks requiring exactly 20, exactly 40 and other amounts. |
| cargo | Potential hulls at sufficient headroom, actual hull obligations and actual passenger obligations. |
| receipts | Counts of T events and their seats, reconciled against issued obligations. A gap or repeated zone needs review. It cannot establish that passengers arrived, survived or were visible. |

A matching aggregate is reported separately as `amountsMatch`. `balanced` also requires distinct zones and unique, nonzero, nonsentinel, bound actor references within that mission. Empty groups can match with zero evidence. Check actual receipts and unresolved counts before drawing any conclusion. The reader validates version 2 pages, increasing or equal mission ages, declared record types and ordered closed epochs. It does not reconstruct individual job lifecycles. A separate delivery review is still required.

For the private 0.5.74 policy, earlier known identities remain counted after a mission boundary. Under the same process with unchanged ownership, let K be the previous closing count of known identities, V the visible alias descriptors, U the current unseen contribution and N the current pending plus known count. The part of U attributable to those earlier identities lies between max(0, K − V, U − (N − K)) and min(K, U). At most N − K unseen obligations can come from the other identities or pending work. For example, with eight earlier identities, ten current known identities, zero pending, 100 visible and seven unseen, the earlier contribution is between five and seven. Unknown pending requests are excluded from K. Only the actual first and last rejection examples in each channel have these details. The report compares both bounds with the gap in the three common margins while holding lifetime and family limits fixed. If either other limit already blocks a request, the common contribution cannot explain it alone. Missing boundaries or an unknown previous observation leave the comparison open.

Use the counters to distinguish observed capacity limits from interruptions, scheduling, missing definitions, acceptance without issuance and later transport loss. A contribution is an arithmetic sensitivity. It cannot authorize removal of outstanding work. The reader always returns a hold for review. A complete measurement does not qualify the pressure, multiplayer or release gates.

Run `python -B -m unittest test_pressure_admission` for the reader fixtures. Run the offline Chaos build for the instrumented policy and independent margin tests.
