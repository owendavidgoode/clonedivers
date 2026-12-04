# Current briefing loadout review

Run55 demonstrated that `inspect.stratagems` can retain four saved values while the actual briefing shows four empty slots. The initial Ready was not accepted; root populated and visually reviewed the slots through ordinary input before a later qualified launch. Run58 also required ordinary slot reconciliation. These observations do not prove a specific animation delay or justify guessing a longer wait.

The existing `combat_soak.select_combat_loadout` entered the menu with a fixed half-second wait, ran a fixed keyboard route, saved a screenshot, then returned success solely from the saved four IDs. An offline fake reproduces that false-positive contract. The screenshot was recorded but never reviewed by that function.

The selector now requires an explicit review callback receiving `(stage, fresh_snapshot, expected_ids)` and returning exactly `True`. The first checkpoint must confirm the actual loadout menu is open; the second must confirm all four visible slots are populated with the requested OPS/MG/Rover/Patriot items. The final `inspect` remains a supplemental consistency check. It does not identify visible UI contents. The helper sends no Ready.

Missing review refuses before any input. Wrong menu stops before the selection route; empty final slots stop before return to the Ready caller. A 120-second overall bound and same-session checks apply before/after each screenshot and review, and after focus before physical key presses. No keys remain held while screenshots or review run. A blocking reviewer cannot be interrupted, but an expired bound prevents further input afterward.

`run()` also refuses missing review before any session or mission work. The unattended legacy CLI therefore refuses until supplied through a reviewed driver; it cannot silently use a callback that merely returns true. Existing run-specific Ready scripts and completed runtime evidence were not edited. There is no automated visual classifier, new native hook, arbitrary gameplay edit, or new live qualification.

Seven fake-only controls pass in `C:/Users/goode/Clonedivers-QA/combat-loadout-review-final.log`: no-review refusal, wrong entry menu, empty final slots despite matching saved IDs, explicit positive review, changed session during review, review deadline, and soak refusal before session access. `combat-loadout-review-before.log` preserves the original false positive. Historical accepted mission starts and completions remain accepted; this change limits future unsupported inference.
