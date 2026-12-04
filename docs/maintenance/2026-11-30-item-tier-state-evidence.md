# Item × tier × state evidence

Scoped reconciliation of the full QA ledger, November30 gate audit/assets notes,
the saved dependency report and only the named runs' observation directories.
No broad QA enumeration, test rerun, build, staging or runtime action occurred.
Run53 failed G36 rendering; run54 established diagnostic preview geometry.
Subsequent v2 evidence supersedes invisibility as the current blocker: run55
shows black/red appearance but fails compact LEGO aiming contact; run56 shows
the weapon with B22 during draw, aim, fire and sampled reload poses [E6].
Those narrower observations do not qualify the compact interaction or all tiers.

**Legend:** `S` = observed ship stills/presence; `M` = observed ordinary movement;
`A` = appearance captured but intended identity unresolved; `F` = reproduced
render failure; `—` = no qualifying observed state in the scoped evidence.
These are state-specific observations, not complete item passes. `S` does not
establish reload, death, dismemberment, LOD, bright-light material fidelity or
another mode/tier. Previously user-accepted proportions/seat remain preserved.

## Armor and adjacent weapon regression

| Item / actual host / mode | full | lighter | reduced1024 | reduced512 | potato256 |
| --- | --- | --- | --- | --- | --- |
| Scorch / CE-35 Trench Engineer / Clones | S: front, side, back, close [E1] | — | — | — | — |
| Fixer / CM-10 Clinician / Clones | S: front, side, back [E1] | — | — | — | — |
| Sev / SC-30 Trailblazer Scout / Clones | S: front, side, back; M: ship walk, limbs present [E1] | —; final Sev selection noted, state not qualified [E2] | — | — | — |
| Boss-intended / DP-11 / Clones | A: front, side, back; different Clone style, attribution unresolved [E1] | — | — | — | — |
| Republic Commando counterparts / Commandos mode | — | — | — | — | — |
| Requested parade helmet / RE-1861 `677bee02`, current Empire ISB Tactical Officer label | — | — | — | — | — |
| K-2SO / B-27 Fortified Commando `d2c578e1` / Empire | — | —; source closure only [E3] | — | — | — |
| LEGO / DP-11 armor`e3aaa79d` + helmet`ef6d2ad3` / Empire | — | S: root-confirmed ship appearance, exact selected IDs and body0 preserved [E4] | — | — | — |
| Stud blaster / P-19`ed550938` / Empire | — | v1 F [E5]; v2 preview/world visibility, B22 sampled draw/aim/fire/reload; LEGO aiming contact F [E6] | — | — | — |

For Scorch/Fixer/Sev, the full-tier stills establish presence in dark ship lighting;
they do not close material/color acceptance. All unlisted state cells remain
missing at every tier: controlled reload/weapon swap, crouch/dive or other
representative motion, death/dismemberment, and deliberate near/far LOD views.
Sev's recorded ship walk alone fills one movement cell. Run17's four armor
changes and final outfit are not four qualified lighter-tier appearance cells.

K-2SO needs separate visible eyes/emission, arms/helmet/cape/seams and animation
cells. The22 garment identities and emissive source settings are not live
observations. The parade helmet's source/catalogue identity is reconciled in
`2026-11-30-empire-loadout-route-reference.md`; its runtime cells remain empty.

## Dedicated melee: all six classes, all five tiers

Each cell requires **outdoor equip + visible use** and **city equip + visible
use**, with actual class/item identity and geometry/material intact. The table
now includes the saved runs62–72. `P` records partial coverage, `V` records the
sampled visual pair, and `—` records no qualifying world sample. Neither `P` nor
`V` establishes hit/stun/damage, audio, all lighting/LODs or mission completion.
The observed tier is Empire/lighter, from the pinned `prepared-empire.json`;
no observation transfers to Clones, Commandos or another texture tier.

| Class | full | lighter | reduced1024 | reduced512 | potato256 |
| --- | --- | --- | --- | --- | --- |
| Machete | — | P: outdoor62; city63 draw only | — | — | — |
| Stun-lance | — | P: outdoor64; city65 draw/movement only | — | — | — |
| Saber | — | V: outdoor66 + city67 | — | — | — |
| Stun-baton | — | V: outdoor71 + city72 draw/move/sampled swing/ready/P19 return [E8] | — | — | — |
| Hatchet | — | — | — | — | — |
| Shovel | — | — | — | — | — |

Run62 used picker `.6`; runs63–72 used `.7`. Keep those candidate identities
separate. Run63 stopped when movement readiness failed, before movement input.
Run65's attack sample was interrupted by an enemy/injury, leaving city attack
and P19 return unqualified. Runs66/67 show Saber draw, short movement, sampled
swing/follow-through/ready and P19 return in their respective environments.
Run68 stopped on a fixture mismatch before picker/Ready. Run69 unexpectedly
closed before Baton selection/Ready; the user denied closing it, and the saved
posted-close/watchdog text does not identify the sender. Neither fills a Baton
world cell. Run70 was also unlaunched: Steam was absent before session start;
eight installation originals were restored and the prior69 preference baseline
remained exact, with no new70 preference snapshot. Exact historical outcome/cleanup
records remain under `D:/ClaudeWork/qa/v230-holistic` [E7].

Run71 `.7` supplies the first narrow Baton outdoor sample in Empire/lighter:
held shaft/blue tip, retained short W movement, sampled overhead swing and low
follow-through, settled ready and P19 return. Ten saved health readings were125;
no hit/stun/damage/audio acceptance follows. Backlighting limits fine material/grip
detail; that outdoor run does not transfer to other tiers/LODs [E8]. Root reported ordinary
return/menu Quit, eight installation originals and exact preference restoration
at00:53:27Z. `gate-audit-run71-cleanup.json` independently verifies the eight
installation originals and both exact preference states; cleanup is separate
from the narrow visual result.

Run72 `.7` separately supplies the city Baton sequence: ruined towers and
constructed surfaces, held shaft/blue tip through short movement, sampled raised
swing/blue arcs, low follow-through, settled ready and P19/HUD return. Ten saved
health samples were125. Orange haze/backlighting limits fine surface/grip detail;
this closes only the sampled Empire/lighter visual pair, not effects, audio,
all lighting/LODs or completion [E8]. Root reported eight installation originals
restored at01:13:34Z and exact preference restoration; independent run72 cleanup
audit is pending and remains separate from the visual result.

The historical “thin melee silhouette” selector observation does not identify
a class, tier and successful use together. “Fine in cities” is the historical
symptom comparison, not a complete per-class city pass. Do not fill these cells
from either description or from package presence. Each selected mode variant
must retain its own evidence; Clones and Commandos source counterparts are not
proof Empire shows the same appearance.

## Separate source/dependency coverage — not runtime cells

Existing [E3] examines22 K-2SO garment slots plus6 melee render UNITs,48 selected
MAIN archives per selection and default options. `C` means complete selected-MAIN
coverage, with no dangling declared dependencies in this audit. A number is the
count of unavailable selected MAIN inputs in its bounded caches, **not** the
count of missing release files or proof of a broken tier.

| Selected mode | full | lighter | reduced1024 | reduced512 | potato256 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Empire | 34 unavailable | C | 35 unavailable | 35 unavailable | 35 unavailable |
| Clones | C | C | 32 unavailable | 32 unavailable | 33 unavailable |
| Commandos | C | C | 32 unavailable | 32 unavailable | 33 unavailable |

These five complete selections do not establish live residency, eyes, skinning,
draw visibility or all option permutations. Their unchanged audit/tests need no
repeat. Missing source inputs can be reconciled offline when useful; runtime
cells require actual ordinary selections and observations.

## Evidence index

- **E1:** `D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261129-002758-mods-hellforge/observations/`:
  `full-scorch-{front,side,back,close}.png`, `full-fixer-{front,side,back}.png`,
  `full-sev-{front,side,back,lit-front,walk}.png`, `full-boss-{front,side,back}.png`,
  with same-stem JSON witnesses. Run16 full-tier qualification/lighting limits
  are recorded in `2026-11-28-full-qa.md`, “Sixteenth run”.
- **E2:** `D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261129-004217-mods-hellforge/observations/`;
  saved stills are `ship.png` and three city-map/loadout views. The “Seventeenth
  run” ledger records four changes and final Sev, not an accepted appearance sweep.
- **E3:** `D:/ClaudeWork/qa/v230-holistic/k2-melee-source-audit/report.json` and
  `k2-optical-settings.json` in that directory; scoped interpretation in
  `2026-11-30-assets-audio.md`, “G20 K-2SO / G22 melee”.
- **E4:** run53 `20261130-121815-mods-hellforge/observations/run53-lego-equipped-ship.png`,
  `run53-dp11-armor-focus.png`, `run53-dp11-helmet-focus.png`,
  `reviewed-empire53-actual-equipment.{json,png}` under the same QA harness root;
  exact final IDs/body also in `reviewed-empire53-trial.json` equipment witnesses.
  Root's18:30:42Z confirmation supersedes earlier human-Stormtrooper ship shots.
- **E5:** same run's `observations/run53-stud-blaster-preview.png` and
  `2026-11-30-g36-live-render-review.md`; the mission-render failure is attributed
  to root's run53 outcome, not independently inferred from a thumbnail/filename.
  Run54's separate native-material diagnostic has root-confirmed focused preview
  geometry at `20261130-124551-mods-hellforge/observations/run54-native-material-focused-preview.png`;
  final black/red colors and world states are not accepted by that observation.

- **E6:** `D:/ClaudeWork/qa/v230-holistic/g36-run55-world-source-review.json`
  records the compact aiming-contact failure. `g36-run56-world-independent-review.json`
  records six exact images under run `20261130-132745-mods-hellforge`,
  `observations/weapon56-019010d981/`, with B22 armor/helmet and native P19 identity.
  Gross visual muzzle alignment is one firing frame; exact finger contact,
  precision trajectory, all lighting and LODs remain unqualified.

- **E7:** `D:/ClaudeWork/qa/v230-holistic/melee62-final-outcome.json` through
  `melee70-final-outcome.json`, their linked peer/cleanup receipts, and
  `run69-unexpected-exit-source-review.json`. The prepared mode/tier source is
  `prepared-empire.json`, pinned individually by each reviewed fixture plan.

- **E8:** `D:/ClaudeWork/qa/v230-holistic/run71-stun-baton-outdoor-world-peer-review.json`
  (seven images/five phase receipts), plus
  `run71-picker-loadout-outdoor-map-peer-review.json`. Only the outdoor sampled
  visual sequence is qualified there. City counterpart:
  `run72-stun-baton-city-world-peer-review.json` and
  `run72-picker-loadout-city-map-peer-review.json`; each has its own identity and
  limitations. Cleanup is separate.

Next work: preserve the resolved v2 visibility finding and the open compact
contact defect; fill missing armor states when the exact outfit is selected.
For melee, fill Hatchet/Shovel pairs and the remaining city Machete/Lance
states after lifecycle review; preserve the accepted samples above. No
supported in-mission class-switch route has been established, so six classes
cannot be assumed testable in one deployment. Never generalize one tier or class
to all30 class×tier combinations. Track each new image/state before another launch.

