# G22 remaining melee observations and smallest solo fixture

Current through stopped/restored run72: Machete has a sampled outdoor draw/movement/swing pass in run62 (`.6`) and actual city draw/model presence only in run63 (`.7`). Stun Lance has sampled outdoor draw/movement/attack-pose/swap-back evidence in run64 (`.7`), plus city draw/glow/short movement in run65 (`.7`). City Machete movement/attack and a clean city Lance attack cycle/swap-back remain open; Saber has sampled draw/movement/swing/ready/P19 swap-back evidence outdoors in run66 and city in run67 (`.7`). Run71 adds sampled outdoor Stun Baton draw/short movement/swing/blue arcs/follow-through/settled-ready/P19 return; Run72 adds the same narrow sampled Baton city sequence; both Hatchet/Shovel terrains remain unobserved. Run68 stopped before pod/picker/Ready on catalogue/board mismatch; run69 city exited unexpectedly before Baton choice/Ready. Run70 never launched because Steam was absent; staged files restored. Runs68–70 added no Baton world observation; run71 provides the first narrow outdoor sample. The existing source audit is retained; no asset validation was repeated.

| Class / picker title | Item ID (hex / decimal) | Outdoor | City |
|---|---|---|---|
| CQC-42 MACHETE | 0xE604030B / 3859022603 | Run62 `.6` sampled draw/move/swing pass | Run63 `.7` draw/model presence only; movement refused before input after avatar loss; attack unattempted |
| CQC-19 STUN LANCE | 0x96162F54 / 2518036308 | Run64 `.7` draw/tip glow, short movement, sampled thrust/ready pose and P19 swap-back | Run65 `.7` draw/glow/short movement; attack input amid enemy/injury, no clean cycle or swap-back qualification |
| CQC-2 SABER | 0xF4F0EB9B / 4109429659 | Run66 `.7` draw/short movement/sampled swing, follow-through, settled-ready/P19 swap-back | Run67 `.7` city draw/short movement/sampled swing, follow-through, settled-ready/P19 swap-back |
| CQC-30 STUN BATON | 0xBE998808 / 3197732872 | Run71 `.7` sampled draw/short movement/swing/blue arcs/follow-through/settled-ready/P19 return | Run72 `.7` sampled city draw/blue tip, short movement, swing/arcs/follow-through/settled-ready/P19 return |
| CQC-5 COMBAT HATCHET | 0x57282CEC / 1462250732 | Not observed | Not observed |
| CQC-72 ENTRENCHMENT TOOL | 0xF662D295 / 4133671573 | Not observed | Not observed |

All six use native render UNITs in the audited Empire/Clones/Commandos lighter selections. The shared Dedicated Melee Slot addon supplies the extra-slot behavior and picker patch920, not six custom models. Stun-baton entity52cdbfbaca3cb397 maps to renderUNITc5793b23852109f0; keep entity and item IDs distinct. Other modes/tiers and full live class coverage are not inferred.

## Current ordinary route and candidate boundary

Run62 positively exercised `1.5.2-clonedivers.6`: hover the actual closed MELEE box and observe its `[SPACE]` hint; with Space released, press once to open the custom list. Review that the stock stratagem UI did not open. W/S moves the observed highlight; release then a distinct Space chooses. Require the selected label, a new successful pick-saved line and effective choice proof. Run61's failed physical-click path remains historical and unresolved; it is not the current prescribed route.

Positive current-session registry and loaded-log proof are required because Dedicated Melee Slot is not in the prepared pack's generic requiredCompanions list. Preserve P19 as the actual secondary; the extra melee entity is separate. Ordinary 2 draws P19, another 2 toggles the extra melee. No supported active in-mission class replacement was established, so one selected class per declared drop remains the supported plan.

The `.6` route passed sampled Machete outdoor draw/movement/swing. The separate `.7` Lua-only candidate reports write/flush failures honestly; sixteen source controls and independent22-check archive/source review passed. Its live acceptance is limited to run63's picker/save and city Machete draw, plus run64/65's Stun Lance and run66/67's Saber outdoor/city observations listed above. These do not qualify all `.7` classes/terrains or transfer `.6` outdoor Machete acceptance to `.7`. Preserve each package/run identity; do not rewrite frozen pins.

## Current next gaps and historical Baton attempts

Historical failed attempts before the accepted run71 outdoor sample: Run68 is closed unlaunched: initial colony tags[2] rejected before pod; ordinary reselection showed operation2/mission37 while the single saved catalogue expected mission3. No picker, Ready or second catalogue was used. The later source-only precommit review established a separately reviewed selection protocol; run71 used that protocol. Preserve frozen68 evidence; do not substitute a seed or infer a weapon defect. Run69 separately used the reviewed precommit/no-operation-replacement protocol but exited unexpectedly during picker navigation, before Baton choice/Ready. Its natural exit0 cause is unknown; do not infer a weapon defect or Quit success. A future case needs its own reviewed current catalogue/map identity, the latest completed eight-file cleanup and exact preference snapshots, B22/body0/P19, lighter Empire, existing exclusions/no overlays and one Ready/900-second landing window.

Machete city movement/attack and Lance city clean attack/swap-back remain separate partial cases. Run72 adds the same narrow sampled Baton city sequence; both Hatchet/Shovel terrains remain unobserved. Of twelve class/terrain cells, six have sampled draw/movement/attack observations, one has draw only, one has draw/movement with an interrupted attack, and four have no world observation. No cell qualifies damage, hit/stun, audio, every animation/LOD, all lighting, other modes/tiers or mission completion.

## Verified current cleanup and result evidence

Run72 independent cleanup Q/gate-audit-run72-cleanup.json verifies eight original files and both exact preference states, no process/active candidate/native fault. Actual ship Quit highlight/dialog reviewed; backend natural exit0 at01:13:17.5137988Z, jobActiveAtStop1/jobEmptytrue. Narrow city Baton sequence per run72-stun-baton-city-world-peer-review.json; no completion, hit/stun/damage/audio or all-animation/lighting/LOD transfer.

Run71 independent cleanup Q/gate-audit-run71-cleanup.json verifies eight originals and both exact original preference states, no game/active candidate and no recorded native fault. Actual Quit highlight/dialog independently reviewed; backend natural exit0 at00:53:14.2838797Z, jobActiveAtStop0/jobEmptytrue. Ordinary Abandon was acknowledged; no Mission/End or earned statistics were recorded. World peer run71-stun-baton-outdoor-world-peer-review.json qualifies only the sampled outdoor sequence above. Initial preference-restore wrong trial filename failed before mutation, then corrected caller succeeded.

Run70 independent cleanup Q/gate-audit-run70-cleanup.json verifies8 original installation files and both unchanged preferences against the prior69 original snapshot bound by70 plan. No PID/run/Forge session was created; launch refused with Steam pid0/no steam.exe. No new snapshot/choice/Ready/gameplay/Quit evidence. This startup blocker does not establish the initiating cause of run69 WM_CLOSE.

Run69 independent cleanup verifies8 originals restored and both preferences unchanged exactly, no game/active candidate/native fault and zero Mission/Start requests. Backend natural exit0 at2026-12-01T00:07:06.7599430Z is not a menu-Quit acceptance or proven exit cause. Clean-exit module text has startup only; saved engine-log/network-census sharing violations remain unattributed. Q/gate-audit-run69-cleanup.json preserves details. No Baton choice/save/world observation.

Run68 independent cleanup verifies eight installation originals and both unchanged original preference states, no process/active candidate/native fault and zero Mission/Start requests. Actual ship Quit reviewed; backend natural exit0 at23:55:51.2906760Z. Evidence: gate-audit-run68-cleanup.json and melee68-final-outcome.json. No Stun Baton selection/save/draw/gameplay acceptance; class/terrain counts remain unchanged.

Run67 independent cleanup verifies eight originals and both exact preference states, no process/active candidate/native fault, and backend natural exit0 at23:48:37.9152059Z. Evidence: gate-audit-run67-cleanup.json and run67-saber-city-world-peer-review.json. Sampled city Saber draw/move/swing-follow-through/settled-ready/P19 return pass, saved health125 throughout. No hit/damage/audio/completion/all-LOD transfer; discrete frames do not establish all animation phases/contact.

Run66 independent cleanup verifies eight originals and both exact preference states, no process/active candidate/native fault, and backend natural exit0 at23:37:12.3115820Z. Evidence: gate-audit-run66-cleanup.json and run66-saber-outdoor-world-peer-review.json. Sampled outdoor Saber draw/move/swing-follow-through/settled-ready/P19 return pass; dark-scene grip/material and discrete-frame limits remain. No mission completed.

`gate-audit-run65-cleanup.json` independently verifies eight installation originals and both exact preference states, no game process/active candidate and no recorded native fault. Actual Quit highlight/dialog were reviewed; backend natural exit0 at23:20:00.8870305Z retains `jobActiveAtStop=1` alongside `jobEmpty=true`. `run65-lance-city-world-peer-review.json` accepts actual urban draw/tip glow and short movement (~0.934m). Enemy proximity and health125→91 accompany attack input; no clean attack cycle, damage-source attribution or swap-back is accepted. No mission completed.

`gate-audit-run64-cleanup.json` independently verifies eight installation originals and both preference states (Documents absent; Logs exact original bytes/mtime), with no active game/candidate or recorded native fault. Actual ship-menu Quit after return was reviewed; backend records natural exit0 at23:07:47.0869221Z. `jobActiveAtStop=1` is preserved alongside `jobEmpty=true` and independent current process absence. Run63 has equivalent eight-file/preference cleanup evidence in `gate-audit-run63-cleanup.json`.

`run64-lance-outdoor-world-peer-review.json` records draw/glow, short movement, sampled thrust/ready pose and P19 swap-back, not hit/stun/damage/audio. `run63-machete-city-world-peer-review.json` records actual urban draw only: movement refused before any input at22:48:06.461941Z; later reinforcement5→4/respawn is observed without cause attribution. Neither run completed a mission. These are narrow G22 observations and individual Quit paths, not full G22/G38 closure.

## Historical next-case plan after run62, before run63 execution

The following plan described the then-missing Machete city case. Run63's partial result above supersedes its unexecuted status and historical remaining-cell count.

Keep the same B22/body0/P19, lighter Empire selection, Chaos/heavy-SEAF exclusions and no FRV/G36 overlay. Fill the missing Machete-city cell with one fresh current planet100/D1 catalogue and actual reviewed urban map/landing. Historical run58 type105/tags[3] is only a candidate-search lead, not reusable mission identity or proof of current city terrain. If no actual city fixture is available, stop city preparation rather than rerun the accepted outdoor case.

Use one 900-second landed window, short separate draw/move/attack actions and the existing stop conditions. City acceptance requires a visible urban environment as well as in-hand weapon/motion evidence. No damage, audio, completion or other class/mode/tier claim. New run63 filenames, prior run62 restoration and original preference snapshots must be explicit; the reviewed `.7` artifact is now pinned in the unexecuted run63 plan.

After the city control, the remaining five classes each need their own outdoor/city pair: Stun Lance96162F54 (`stun-lance`), SaberF4F0EB9B (`saber`), Stun BatonBE998808 (`stun-baton`), Hatchet57282CEC (`hatchet`), ShovelF662D295 (`shovel`). Do not reuse Machete-only proof/rollback validation unchanged for another class. Pairing each class's two environments reuses that class's reviewed declaration once; it does not authorize in-mission swaps or reset an expired budget. Eleven class/environment cells remain after run62; this count is not all-mode/tier completion.

## Verified run62 cleanup

`gate-audit-run62-cleanup.json` independently verifies eight installation originals, both preference states (Documents absent; Logs exact prior `none` bytes/mtime), no active process/candidate, and no recorded native fault. Actual post-gameplay ship-menu Quit/confirmation was reviewed; backend records natural exit0 at22:27:42.3384157Z. This closes that observed post-gameplay exit path only, not every G38 lifecycle/recovery route.

## Historical evidence before run62

A bounded read of59 current saved MeleePicker logs found no pick-saved line. Missing logs are not proof that no action ever occurred. The saved melee-guard.png at00:06:09 shows a pistol outdoors; its matching addon log says no melee set at00:05:56 and throughout that mission. It is not G22 acceptance. The old thin-selector silhouette and historical “fine in cities” description also lack complete class/tier/use identity.

Machine-readable matrix, source pins and UI checklist: `D:/ClaudeWork/qa/v230-holistic/g22-missing-observation-matrix.json`. Log inventory: `g22-saved-choice-log-inventory.json` beside it. No catalogue query, stage, input or new hook was performed.

## Historical run61 offline preparation

The frozen plan is `D:/ClaudeWork/qa/v230-holistic/reviewed-melee61-fixture-plan.json`, SHA256 `a52597457f3ff87d29f52d81df4dc5057cc60779cd3dfcbd22f2348f6c5f5b33`. `run61-prepared-files.json` pins the nine plan/helper files. Start stops on ship; ordinary picker, a root-reviewed current catalogue/drop/four-slot declaration and separate Ready are required. No vehicle slot or boarding deadline applies. Only one 900-second landed window is permitted.

Focused offline controls passed: five staging/previous-restoration checks, six melee/input/deadline/cleanup checks, and seven picker/UI proof tests. The current driver `5c9236dd88a14a3de1614a81d29fe2974e2761b4173ef408f106bc58a349e5ba` is pinned. No game action was performed during preparation.

The UI helper uses a local physical-mouse input adapter solely for the custom picker, whose source explicitly samples the OS cursor. Actual hover, list and selected label still require review. A successful proof requires a newly appended `pick saved: machete` line and both native and Lua effective file choices resolving to Machete. Both original preference-file states are retained as evidence; ordinary preference restoration remains explicitly pending.

Cleanup distinguishes an already-exited owned process from a stale manifest with another live game PID. Actual menu Quit confirmation plus observed process absence and no native crash record qualifies only the observed UI exit path; it does not assert exit code zero. A session-stop fallback or successful restoration alone cannot qualify that observation.

## Historical run61 picker failure before mission

Independent review of the saved hover, .1-second physical-click and later bounded .4-second-click aftermath frames confirms the same closed yellow-outlined `MELEE: NONE` box throughout. The custom box and hover response are visible. No list, Machete selection or drawn model is visible; no outdoor case was reached. Input helper completion is not UI activation acceptance. The images alone do not establish whether button transport or picker edge handling caused the failure.

Evidence and exact image hashes: `D:/ClaudeWork/qa/v230-holistic/run61-picker-visual-peer-review.json`. No additional live input or configuration write was performed by this review. A source-owned correction must be reviewed before proposing another fixture.

## Run62 sampled outdoor Machete result

The independent picker review confirms the readable Space hint, custom list opening, Machete highlight, selected label and saved-choice proof. The outdoor review compares the pistol control with a distinct upright in-hand blade, retained blade during short movement, and an overhead attack frame followed by lowered follow-through. No missing-mesh marker or bright placeholder material appears in those sampled views. Low light limits fine surface/color and precise grip-contact assessment.

Evidence: `run62-picker-visual-config-peer-review.json` and `run62-machete-world-visual-peer-review.json` under the QA root, with exact image/receipt hashes. This is one sampled outdoor case only. It does not qualify damage, audio, mission completion, every animation/LOD, city or other-class/mode/tier behavior. Preference restoration and actual post-gameplay Quit subsequently passed as recorded in gate-audit-run62-cleanup.json; broader lifecycle cases remain separate.

## Historical run63 prepared city control

`D:/ClaudeWork/qa/v230-holistic/reviewed-melee63-fixture-plan.json` SHA256 `122b433d1c6017bbbe1d7bf56dbc8ac81d30dd6cc930ca008ec5e361a5db7b46` binds the `.7` candidate and new63 helpers. `run63-prepared-files.json` records nine files and the separately imported preference helper. Four changed-contract controls passed; the final independent peer reviewed41 hashes and all eight prior current originals. No staging, catalogue query or input occurred during preparation.

That prepared declaration required a fresh exact catalogue row with region_tags[3], a current-run urban map image/SHA/rationale, and actual urban landing review before any physical phase. It subsequently executed with only the partial city-draw result stated in the current section above. No automatic scene detector is claimed. Historical operator steps remain in `run63-operator-notes.md`; `.6` outdoor evidence and all frozen run62 receipts remain unchanged.
