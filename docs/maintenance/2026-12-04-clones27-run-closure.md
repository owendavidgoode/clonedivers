# Clones .27 D11 run closure

Active plan `C:/Users/goode/Clonedivers-QA/dec04-clones27-d11-06`; frozen pins SHA256 `da4c938fc5ebbbe27e0421ac4101cde1dc956d046aed3730651fabf9be467b68`, driver SHA256 `90a2c9e344a3d29be5228554f643c554decdfd45431d4490727c96e2fa801bde`. Preserved .05 was a failed metadata dry-run and was **not** the active plan. Run `20261204-030602-mods-hellforge`, HF `a75b5e7b55784661b7790a5d1f015911`, PID6524. Selected fixture D11 Teth216, op101/record113, mission416/type81, seed3556131609.

This run was stopped to fix a genuine native roster initialization bug. No completed mission, extraction, full composition acceptance or .28 runtime acceptance is claimed. No walker query was made: root canceled that pending read-only query when stopping. No gameplay inputs or live source changes were made by this auditor.

## Grace, pressure and heavy appearance

`CHAOS_LANDING`09:20:25.535Z, configured45-second grace; control receipt09:20:27.086693Z. First hostile Vulture09:21:12.703 is **+47.168s**, first HMP09:21:32.267 **+66.732s**. Friendly Eagle dispatch continued before grace as designed. This is positive actual .26/.27 initial hostile-air grace evidence; it does not imply reinforcement invulnerability or protection from already present enemies.

First ordinary deficit wave09:21:10.594 queues four Bots. Resource`bc242702fb46b7e7`, identified as **Vox Engine** by the existing owned `heavy-seaf-presence/src/seaf_squads/heavy_types.h`, deals63+4 damage to avatar1004 at09:21:17.524/19.657. A later projectile kill of avatar1313 explicitly has that Vox entity1086 as owner. This establishes requested heavy appearance and active damage, not species balance or safe difficulty. Four actual kills:

| Victim | UTC | Logged source |
|---:|---|---|
|1004|09:21:48.196|Entity1087/resource`356de4a7808ef3e3`, direct kind0 damage; exact species not asserted|
|1226|09:22:24.566|Bug1289/resource`672f7da17f3ba34a`, kind6|
|1313|09:22:43.767|Projectile`611ba777783b08a2`, owned by Vox1086/resource`bc242702fb46b7e7`|
|1366|09:23:11.981|Entity1087/resource`356de4a7808ef3e3`, kind0|

Post-kill HMP/other damage is not counted as another death. Mission entry09:20:10.693231 to last death is **3m01.288s wall time**; control to last death **2m44.894s wall time**. Root stopped the run deliberately; neither interval is a result-screen mission elapsed time or evidence the full operation failed naturally.

## Normal population initialization blocker

Only one census sample was emitted:09:21:10.593,8Bugs/0Bots/0Squids, no queued jobs and walkingAI10. All native curated species counts were0. In .27, native roster resolution occurs only under `ChaosIsUltrakillActiveInMission` in foreign preloading or inside `ServiceUltrakillTheater`; the new normal D1–D11 branch requires a loaded native roster but does not initialize it. It therefore cannot choose the native primary after a fresh normal mission. The pure deficit helper would prefer Bugs for eight Bugs and batch4 when all factions are ready; actual Bot selection is consistent with unavailable native readiness. This corrects the earlier incomplete peer review; root and air owner were notified and the earlier review document superseded.

Also, normal census logging is inside the selector called at the150-second wave cooldown. Its15-second throttle cannot manufacture15-second periodic samples. Thus the current single sample has **0s continuous census** and cannot satisfy the120-second mature composition criterion. D11 does not become D12 merely because its normal policy targets80/10/10. Root authorized a separate .28 native initialization correction and periodic normal census instrumentation with actual initialization regression coverage. No .27 artifact/pins were changed in this live run.

## Closed evidence and restoration

`dec04-clones27-d11-06/acceptance-audit-closed.json` records84payload rows, accepted profiles0,1,2,3,4,5,7; profile6/500kg remains unobserved. No DONE status, unresolved logged WAITING, refusal or expiry. API requests do not prove rendered effects. One LAAT cargo release/one shotdown; no extraction transport enrollment.33/33owned packages released, zero retained. Zero detected native crashes, game-clock stalls or unsupported-action warnings. Nearby disappearance and joiner notices remain unknown. The analyser's candidateVersion check still expects .25 and therefore fails for .27; this is an explicit analyser-version mismatch, not a runtime .27 crash.

HellForge exited naturally with exit0/gameExitCode0x00000000 at**09:23:33.098629Z**. `restored.json` at**09:24:28.282868Z** confirms **135/135 SHA PASS, allRestored=true**. No public deployment occurred. Air owns .28; reviewer will inspect its actual source/tests without altering it or rerunning the broad suite.
