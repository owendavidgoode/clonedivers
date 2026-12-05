# December 5 live playtest follow-up

The public release remains Windows 2.3.2 / Chaos 0.5.42 / Clones r27. The isolated Clones gameplay trials have ended with the original installation SHA-restored. Chaos 0.5.44 and Heavy SEAF 1.2.0-clonedivers.12 source fixes are now integrated locally and have passed their full official builds and independent archive/checkout checks. Their combined gameplay acceptance and publication remain pending.

Evidence root: `C:/Users/goode/Clonedivers-QA/dec05-user-drop-crash-investigation-01`.

## Drop crashes

Two ended sessions were copied once and verified file by file. Both failed on planet index 205, but on different generated operations/missions. The earlier planet 262 mission loaded and was playable, then ended unsuccessfully. The user reports that the subsequent planet 114 drop worked; its saved logs show active gameplay. This is not a completed D12 mission or proof that every seed on a particular planet has the same outcome.

- First dump: intentional null-write capacity trap when attempting destructible descriptor 1,025 against a 1,024-entry manager. The incoming descriptor maps to Explosive Gas Chimney; the prior 1,024 entries are absent from the dump, so their composition is unknown.
- Second dump: a null insertion result during terrain-stamp generation. The already-expanded index header has 16,383 usable slots and a sentinel free head. This strongly supports capacity exhaustion, but missing insertion code/node coverage prevents an independent free-list invariant check or exclusion of corruption.
- No causal claim is made for heap trimming, network stack values, fleet art, or system-wide memory exhaustion. There was no system commit time series for these launches.
- Existing street-prop density controls may mitigate generation pressure; they do not guarantee either capacity. The read-only destructible poller bound is not an allocation setting, and the existing stamp-index expansion is already active. Blindly increasing those constants is not a fix.

See `mission-comparison.json`, `crash-review/REPORT.txt`, `crash-review/COVERAGE-ADDENDUM.txt`, and `transition-review/REPORT.md` under the evidence root.

## Latest user decisions

- Keep the camera angle shown in the third supplied screenshot; **restore an opaque AT-TE**. This explicitly supersedes full-body transparency.
- **Keep the current LAAT shootdown rate.** The user accepted it after more play. The completed 12%/single-active-scripted-shootdown candidate is deferred and must not be integrated by default.
- **More rockets on both sides.** Preserve the accepted fighter cadence. Actual fire frequency still needs rendered gameplay verification.
- Prefer droid gunship factories over random gunship arrivals. The desired behavior is a destroyable reinforcement source. Factory identity, lifecycle and spawn admission need validation; do not add unbounded map dressing while the generation-capacity failures remain open.
- Automated collateral damage was reported as player-owned and accompanied by a traitor flag; automated kills were also credited to the player. Existing SDK explosion/projectile helpers explicitly use the local avatar. This proves the attribution route, not the cause of the traitor flag. A dropped stratagem is not automatically unowned.
- Ships intersect/shake visually in the sky. This is not a report of player/vehicle physical collisions.
- The user clarified that the rough triangular ships should be improved or removed. Clones r28 removes the authored Acclamators. Source review found no Empire overlay among the active session's selected providers; the screenshot identity remains an inference. Empire retains its own Imperial fleet.

Original screenshots and a checksum receipt are preserved in `playtest-feedback-02`. The initial feedback receipt predates the later acceptance of LAAT losses and opaque-walker clarification; the decisions above supersede those pending/earlier fields.

## Prepared candidates and limits

- `atte-opaque-candidate-01`: the original textured material is integrated into normal Clones r28 assets across all five texture tiers; the other 308 resources, camera, geometry and physics are unchanged. The Q2 Potato256 trial confirmed opaque exterior views of two delivered walkers, opaque occupied rendering, native boarding and 3.320 m horizontal movement. Full custom HUD appeared 1.071 seconds after the walker camera profile. Later hull loss visibly coincided with damage breakup; broader driving/aiming/clipping and the exact native damage threshold remain unqualified.
- `fleet-candidate-01`: removes discrete capital recoil, separates two authored Lucrehulk anchors, and synchronizes the Chaos fallback origin. Existing Lua lifecycle/pool checks plus 6,000 varied-frame updates and all 10 origin checks pass. Swept clearance covers authored Acclamator/Lucrehulk geometry; native transformed hulls remain unqualified. No universal collision or Acclamator-art fix is claimed.
- `laat-candidate-01`: 280 offline checks passed, but **deferred by the user's later feedback**. Preserve as evidence only.
- Chaos 0.5.44 / Heavy .12 use SDK20 actor-root ownership for automatic payloads and preserve actual player-called/native weapon paths. The current-living D12 quota is rechecked when queued work drains; only provably surplus unsent work is canceled to avoid reservation deadlock. Original recovery assertions remain intact (41 seconds in the cargo scenario). Voteless receive two selection tickets against one per Overseer. Separate bounded removal diagnostics support disappearing-enemy investigation. Clones D11 Clone Wars and active D12 disable supplemental random HMP arrivals, retaining native factory behavior. Additional factory density is not implemented or qualified.
- Both sides' rocket changes from Chaos .43 / Heavy .11 are retained in .44 / .12. Accepted fighter cadence and LAAT shootdown rate are unchanged. Runtime ownership throughput, actual player credit retention, sustained living composition, heavy diversity, factory lifecycle and firing frequency still require the combined candidate run. The traitor warning's cause is unproven; a receiver-only named desertion observer is prepared for that run.
- Exact source integration: `combined-gameplay-candidate-02/root-integration-01/receipt.json`, SHA `69038636f96f452f59415a6d795fc3acb7d1bfecb52f736f8db672b01dddb378`. Thirty explicit paths were applied after every preimage matched, with backups; other dirty files were preserved. Full fresh-checkout proof covers 89 source pins and all 67 package members. Runtime qualification is separate from these build results.

Q2 recorded the corrected FX-12 through startup, intact shield and visible natural collapse while the same listener remained alive. It did not establish a real shield-hit sound or perceived Windows/Linux audibility. Raw unmodified PCM phase excerpts are saved under `C:/Users/goode/Clonedivers-QA/dec05-clones-quiet-functional-d1-02/final-video-review/raw-phase-excerpts`.

Q2 closed-trial receipt: `C:/Users/goode/Clonedivers-QA/dec05-clones-quiet-functional-d1-02/closed-trial-receipt.json`, SHA `e10eb28a17bce278a9a78001f91f61bf5bc78828db3cd7d27c35765e15407f60`. Clean quit, 134 staged targets and seven preferences restored; no objectives/extraction claimed. The complete 21-item acceptance ledger is `C:/Users/goode/Clonedivers-QA/dec05-full-list-acceptance-01/status.json`. Ethan's issue49 remains unchanged with no comments on the latest recheck. Native Linux follow-up and co-op acceptance remain open.
