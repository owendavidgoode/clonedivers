# Offline operation receipts

Run `python -B operation_receipt.py <archive>/hellforge-session/backend > receipt.json` from this directory. Use one completed session per capture with its original requests.jsonl and mission-bodies. No account, profile, game or network access is needed. Run `python -B -m unittest test_operation_receipt` for synthetic regression cases.

Each operation POST must have one matching UTC body within five seconds before its accepted local response. HellForge stores the UTC clock without date in filenames, so the request trace sets the order, including midnight crossings. Missing, rejected, conflicting or ambiguous evidence fails the command. The start response is unavailable. The first SetMaxRewards request supplies the mission UUID for a pending start. A missing cap prevents verifying an end. A start or abandonment without that UUID remains an operation-level observation. Even a complete capture sets qualified=false.

For HellForge 0.1.58 at 2436b974, LocalBackend/MissionService.cs Create retains operation difficulty. End uses reported missionSuccess separately from each participant's extracted flag. Preserve repeated objective IDs and their order. They can represent distinct sites. The receipt projects only the base XP, requisition and medal calculation, including the current D11 ceiling for D12. It does not infer payment from the cap, response status or projections. Loot, mastery, storage limits and pickups are separate. ProfileStore.ApplyMissionRewards keeps 64 paid mission IDs across restarts. A same-ID retry yields zero new XP and an empty reward list. The receipt retains exact repeats and rejects changed retries. Missing IDs are unsafe to credit. A later abandon cannot undo a recorded end.

## Observations from local archives

- 20261130-104636-mods-hellforge recorded D1 success with one extraction, followed by D12 failure with no extraction. The three 1204907413 entries were true, false and false. See [the paired review](../../docs/maintenance/2026-11-30-chaos-0519-release-blockers.md).
- 20261205-165529-mods-hellforge recorded a D12 end twice across the UTC date boundary from start. Both bodies hash to 2985c874dea2f892de3a4bc32b7cf48f20911e7bbcbe914c8d8a0d0dabf6711c. Two accepted requests yield one report, one retry and no evidence of the currency delta.
- The ten matched r22-24 D12 starts from Dec 11 ended in abandonment. None establishes extraction or payment. The archived [withdrawal review](../../docs/maintenance/2026-11-30-withdrawal-lifecycle.md) identifies a frozen visual timer after Commando abandonment. Backend events do not own this widget.

## Remaining ordinary QA

1. Record clean baselines and restart unlocks in Regular, Clones and Empire. Select D11 and D12 through the carousel. Compare one number and the localized title at each step. Chaos Invasions' chaos_invasions.c supplies the name alone. Its d12_native_slot.h keeps partner mixing at D11, while D12 retains the base sites, one secondary and five optional draws.
2. Capture city and open layouts, with repeated required sites. Match each distinct marker, briefing, map, HUD, terminal and end entry by occurrence and site. Operation/Create does not list site coordinates or objective roles. End alone cannot establish this mapping.
3. Abandon Commando, start a standard mission in the same session and review elapsed frames across 00:27. Check a real withdrawal counts down. Verify independent mission identities and never suppress legitimate withdrawal text.
4. Record both success and failure, extraction and statistics, a natural repeated debrief, and reviewed before/after currency and XP displays. Account for pickups, loot and caps. Verify one applied result, no second delta and retained unlocks after restart. Do not replay requests into a real profile.
