# Source follow-up after the run62 melee observation

G40 has no newly identified owned reset source. The existing `2026-11-30-withdrawal-lifecycle.md` already rules out an evidenced localization countdown cache or owned mod withdrawal-widget state machine. Its saved run1 failure used harness host-abandon and inherited stress settings. `2026-11-30-g40-ordinary-transition-plan.md` records the still-missing ordinary same-process commando-warning → abandon → standard-mission discriminator; run57's available city105 was Restore Air Quality, not a commando. Repeating those searches or hiding the warning would not produce a justified fix.

The run56 blank armor item2775896893 is also bounded by `run56-unlabeled-armor-source-review.json`: the candidate name ID has no supported native/selected/curated value, and no exact description ID was found. No source evidence shows the mod erased its label. A replacement name cannot be invented from that record.

## Concrete next owned-source candidate

`forge-mods/dedicated-melee-slot/picker/src/melee_picker.lua`, `write_to`/`write_choice`, ignores the return values of `file:write` and `file:close`. The function returns true whenever open succeeded. A source-executing Lua5.1 counterexample injects either disk-full write failure or close/flush failure at both locations while the prior retained choice is already Machete. Both paths return success and emit `pick saved: machete`, even though neither write succeeded. Open failure already correctly refuses.

Smallest proposed correction: retain write and close results, always close the file, and return success only when both are non-nil. The existing caller then reports both locations unwritable rather than a successful save. Executing that replacement against the same extracted source yields four expected outcomes: real fake success passes; open, write and close failures refuse. This does not solve atomic two-file updates or imply any error occurred in run62.

Evidence: `C:/Users/goode/Clonedivers-QA/melee-picker-write-error-review.py` and `.json`. Only fake Lua I/O was used. No source/package, real preference, process, pin or run62 helper was changed. Frozen `.6` source remains SHA256 `bdb33f19a833e46af70d830b4f4571c5a0d97f97269a27cd27f486694d370075`. The fix is a separate future reviewed candidate, not applied to the just-qualified run62 artifact. Root's reported visible picker selection and outdoor drawn/attack evidence remain intact; this synthetic error-path finding does not invalidate them.
