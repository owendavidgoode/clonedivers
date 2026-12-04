# Ordinary objective and extraction recipe from saved successful runs

Read-only review of saved screenshots, physical-input receipts, backend bodies
and the full-QA ledger. No runtime actions or new mission generation occurred.
Coordinates and terminal codes from old missions are not current fixtures.

## Current run52 declared family83

Root reports planet100/D1/operation index1/record index1/territory71/type83,
seed2178253767/tags[1]/race2, awaiting normal UI selection. Saved run3
territory11/type83 was **Eliminate Brood Commanders**. Confirm the current HUD
name, target count and map markers after ordinary selection and landing.
Approach a current target marker in short reviewed legs and complete it through
ordinary combat. No flag call or upload terminal belongs to this family.
Run3's objective completed during world combat; no player-kill attribution was
captured. Do not attribute an objective kill to player fire or Rover without
separate evidence. Proceed to extraction only when the current HUD unlocks it.

Run3 had visible completion but no accepted backend Mission/Start/end because
of its native launch path. Run4's ordinary-launch Brood Commander completion
does have accepted backend start/end and extracted-player evidence. Preserve
that distinction when evaluating run52.

## Flag family85, for a separately declared available fixture

1. Reach the current flag objective zone and inspect the displayed mission
   stratagem. Run14/15 screenshots and input receipts show **down/up/down/up**,
   `SWSW`, labeled Empire Flag / Republic Flag respectively.
2. Hold CTRL, tap each displayed direction through ordinary input, release CTRL,
   then throw with the ordinary fire/throw action. The existing PlayerInput
   stratagem helper uses0.09s direction holds with release between inputs;
   the lab's J alternative is the ordinary throw binding. The manual step CLI
   intentionally does not dial/throw automatically or accept fire key J.
3. Confirm visible beacon/delivery and move close to the actual flag. Run15's
   `vpm-flag-redial.png` shows **Inbound T−00:07**; run14's
   `empire-flag-request.png` shows **Inbound T−00:05**. These are observed
   remaining delivery times, NOT a proven cooldown duration. No fixed flag
   cooldown was established; inspect the actual ready/inbound HUD before retry.
4. Remain within the objective's actual proximity requirement and defend until
   progress completes. The `Move closer to objective` HUD after a successful
   call proves that a call alone is insufficient. Run15 successful redial at
   06:00:58Z preceded completion by06:03:31Z; that includes movement/combat and
   is not a universal raising timer. Run14 `empire-flag-defense-two.png`
   explicitly shows **Extraction available**. Higher difficulties may have
   additional flags and D11 mixed objectives; complete every required HUD item.

Evidence roots:
`D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261128-224930-mods-hellforge`
and `.../20261128-232846-mods-hellforge`, `player-input.jsonl` and `observations/`.

## Extraction, shared across these successful D1 families

1. After the HUD unlocks extraction, locate the current extraction marker.
   Existing read-only landmarks identify landingzone beacon UNIT
   `acc611541cd839db`. `mission_driver.terminal_approach` uses a stand-off of
   about2m along its observed horizontal forward vector. Review current terrain
   and navigate to the console face; do not reuse previous world coordinates.
2. Face the actual console and press E. Run15 successful physical input held E
   for0.8s at06:11:01Z. A nearby weapon/item prompt is not the terminal: its
   `vpm-extraction-terminal-near.png` instead says Retrieve WEAPON. Reposition
   based on the visible screen/prompt before sending a code.
3. Once the keypad is visible, enter its displayed arrows using ordinary
   W/A/S/D taps, **without CTRL**. Run15 used0.12s holds and the sequence
   `DADWDSAA` at06:11:22–24Z. Run7 used `AWASDSAD`; its upload terminal used
   `ADWWW`. These different codes demonstrate why the current display must be
   read anew rather than treating a saved sequence as a universal code.
4. Confirm the extraction timer and acknowledgement. Run15
   `vpm-extraction-code-entered.png` visibly shows01:59.5 and
   “Extraction Request confirmed. Shuttle inbound.” Defend within the actual
   radius; run3's first timer aborted after death outside the zone. Two minutes
   is observed for these D1 runs, not a guaranteed difficulty/condition value.
5. Wait outside the shuttle landing footprint while remaining in the extraction
   zone. A prior arrival killed the player near the terminal. Once landed,
   inspect the real rear ramp and walk into boarding space. No interaction-key
   shortcut was required in saved successful boarding. The shuttle body and
   chin turret are distinct; do not target an arbitrary nearby transport part.
6. Stop gameplay input on backend Mission/end and record debrief/statistics,
   rewards, return to ship and restoration. Abandon/ship return is not extraction.

## Completion acceptance fields

Require accepted HTTP200 `/Operation/Mission/Start` and
`/Operation/Mission/end` for the same mission, with end body:
`missionSuccess:true`, required `objectives[].succeeded:true`, and at least one
actual `participants[].extracted:true`. Preserve visible completion, statistics,
reward and boarding evidence; a request body alone is not an accepted request.

| Accepted D1 run | Mission UUID | Successful objective ID | Additional evidence |
|---|---|---|---|
| 4, Brood Commander | `4dcab9d2-01f2-42e0-bf77-342622d881cd` | 199153955 | planet100/territory50; one extracted player; normal start01:10:09Z/end01:29:20Z |
| 7, Upload Data | `58f07774-350a-4ee4-8e92-cd2754e10688` | 4255863235 | planet100/territory43; one extracted player/common sample; end02:30:13Z |
| 14, Empire Flag | `fd295536-995d-41b2-9daa-f8335d364542` | 1204907413 | normal start04:59:27Z/end05:14:24Z; extracted player/statistics/rewards |
| 15, Clones Flag | `c1d9ca5f-8439-46d8-b270-404912b6700d` | 1204907413 | planet100/territory15; one extracted player; start05:46:22Z/end06:15:04Z |

Dates in this table are2026-11-29 UTC. Raw run4/7/15 Mission_end bodies were
re-read in their saved HellForge sessions; run14 report and ledger agree.

## D11/D12 next feasible family, without assuming a reroll

Prefer an explicitly declared **currently available type85 flag** over an
unreviewed city ICBM route: the D1 flag interaction is demonstrated, while city
ICBM has three silos plus launch-code/power/fuel prerequisites. This is a
planning inference, not a higher-difficulty completion qualification.

Historical catalogue evidence rechecked:

- `bounded-second-deployment-0.5.19.json` (run44): D12 type85 at territory351,
  seed354600584/op91 in deployment0; territory136/seed158531808/op91 and
  territory396/seed243535513/op92 in deployment1.
- `rover-current-map-trial.json` (run45), observedOptions entry8: D11 type85,
  territory111/seed2049248405/op102, tags[1,4]. The region tuple differs from
  the helper's default[1]; explicitly declare accepted tags rather than silently
  broadening the fixture selection.

These records prove past availability only. Revalidate current catalogue,
planet/difficulty/operation/seed/tags and the ordinary UI; do not manufacture a
matching mission. No source-supported Eradicate shortcut exists under the
reviewed NO_ERADICATE/NO_BLITZ/NO_RAPID_ACQUISITION extension settings. D11's
mixed partner and high-difficulty flag count must be read from the actual HUD.
