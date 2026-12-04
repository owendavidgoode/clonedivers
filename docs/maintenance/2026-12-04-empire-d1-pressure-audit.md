# Empire D1 pressure and delivered walker

Run `20261204-022832-mods-hellforge`, HF session `94824e85b185480ebba0b6114394bb59`, plan `dec04-empire-functional-04`. Saved-log review plus one explicitly root-authorized owned read-only existing SDK/Lua query; no input, mount request, transforms, new hooks or native offsets.

Landed avatar438 is125HP at08:43:41.813Z, position `[1.108,3.847,-4.643]`. At08:45:02.313 it remains125HP at essentially the same horizontal location (z-4.866). Four hostile mask8 Bots are27–34m away, including572 at32.29m. Avatar438 takes two80-point pre-armour kind6 hits from Bot572/resource`a6a68d8af177f3a1` at08:45:19.482 and08:45:20.469, the second a kill. The initial stationary interval and wall movement are not a newly spawned player's immediate death.

Reinforced avatar628 is125HP at08:45:42.187, position `[36.624,-16.312,0.231]`; Bot575 is40.99m away. At08:46:04.548/07.147/14.462/18.554, projectile`bcb3210cf8ef49d3`, owned by Bot575/resource`4019623142351cb6`, deals31/31/32/32 and kills at18.554. The08:46:13.387 call snapshot shows51HP and Bot575 only5.22m away. Later avatar667 is125HP at08:46:52.641 near `[58.726,32.911,0.007]`, confirming a respawn/position change rather than successful movement of the same avatar through that whole interval. Damage values are pre-armour.

Both owner resources are Bots in the existing policy catalogue. Neither examined death is attributed to spores/environment, allied SEAF, synthetic Vulture or friendly Eagle payload. Cosmetic Stormtrooper identity is not allegiance: saved mask8 hostile classification and actual owner attribution are the evidence. D1 does not run the D11/D12 autonomous air subsystem. Chaos .26 logs four Bot transport passengers08:44:25–32, then four Illuminate passengers08:46:55–08:47:08. Attackers are consistent with the Bot cohort, but exact passenger birth IDs are not logged. This preserves the rationale for separately testing .27 normal-difficulty composition without claiming that candidate is already accepted.

Root authorized a single location query for the delivered Patriot. `walker_entry_owned.py` reused the current owned plan driver validators and original `walker_entry_probe.lua` (SHA256 `6480ecf74887c43088b74a068acb806128c6412d5d08c64d63552a23f5f33110`) through bounded8-second `Mailbox.send`; response matched the current session. Evidence: `C:/Users/goode/Clonedivers-QA/dec04-empire-functional-04/walker-entry-current-01.json`.

Actual Empire walker resource`79e4b3d2da5e45e3` has**106nodes**, and named API lookup resolves `interact_enter` to39, cockpit33 and cockpit_rotator32. Root is `[34.588,6.468,-0.008]`; entry anchor `[33.505,8.060,2.473]`. Current player at query was `[59.245,61.644,0.007]`, giving entry delta `[-25.739,-53.584,+2.466]`,59.445m horizontal distance. The walker is south/southwest of that respawn location, not north. Named anchors adapt to this skeleton; no hardcoded198-node AT-TE indices were used. The probe does not establish a clear route, collision-free approach or ordinary interaction eligibility.

## Final mission-end sequence

Seven actual SDK kill records cover this run; post-kill damage rows are not counted as further deaths:

| Victim | Kill UTC | Attributed source |
|---:|---|---|
|438|08:45:20.469|Bot572 `a6a68d8af177f3a1`, two80-point kind6 hits|
|628|08:46:18.554|Projectile owned by Bot575 `4019623142351cb6`|
|667|08:49:56.171|Bug721 `51eea86bf6997e4e`, four40-point kind6 hits|
|774|08:53:29.887|Bug845 `51eea86bf6997e4e`, following earlier Bot projectile damage and four40-point Bug hits|
|872|08:55:03.572|Illuminate912 `da40bb347c7447f2`, two75-point kind6 hits|
|934|08:57:40.726|Bot958 `a6a68d8af177f3a1`, two80-point kind6 hits|
|1037|08:58:11.735|Bot956 `ae63e525853d7044`, following three31–33-point projectile hits and two100-point melee hits|

Avatar872 also had eleven1-point kind2/element3 rows08:53:50–53, with invalid direct dealer and avatar owner. These show an environmental/status-like effect but do not identify spores or the specific source; its fatal hit is separately attributed to Illuminate912. Thus no blanket claim that all mission damage came from ordinary Bot/Bug attacks is made. Four kills are Bots, two Bugs and one Illuminate. No direct kill attribution to allied SEAF or synthetic air appears.

Mission-budget entry08:43:21.976422Z to last kill08:58:11.735 is**14m49.759s wall time**. Control return08:43:41.747310Z to last kill is**14m29.988s wall time**. Pauses, menu review and tool delays mean neither interval is a verified result-screen mission clock. `empire-resumed-status.json` at08:58:54.505758Z reports state3/ship, not in mission. Root reports results/return; no mission objective completion, successful extraction or AT-ST boarding was observed. Delivered walker existence and named entry location remain accepted read-only findings, not interaction/cockpit acceptance.

Saved audit `dec04-empire-functional-04/acceptance-audit-closed-01.json` is a mission-end snapshot taken while launcher result still said`observing`: zero detected native crashes, game-clock stalls or unsupported-action warnings; two LAAT cargo releases/two shotdowns, no extraction transport enrollment;32owned packages released/zero retained. No air payload logs is expected for this D1, so .26's new D11/D12 hostile-air initial grace was **not exercised** here. The analyser currently expects version0.5.25, so its candidateVersion gate fails against actual0.5.26; this is an analyser qualification mismatch, not a runtime .26 fault. D12 population/species/eight-profile gates are not applicable, nearby deletion and co-op notices unknown. .27 was not installed. Process exit and full restoration require the root's later separate receipt; no restoration claim is inferred from package release.

Final receipt supersedes that pending state: launcher completed **08:59:48.184444Z**, exited naturally with exit0/gameExitCode0x00000000. `restored.json` at**08:59:52.134681Z** confirms **8/8 targets SHA PASS, allRestored=true**. Final `acceptance-audit-closed-02.json` retains zero detected native faults/clock stalls/unsupported actions and the same qualification limits. AT-ST not boarded; no objective completion observed. Nothing published.

## .27 low-difficulty pressure recommendation

Read-only review of .27 confirms it preserves normal45-second grace,150-second wave cooldown, squad4, owned total12/faction6 and mission budget36. The .26 Empire D1 actually dispatched six four-unit foreign waves at08:44:25,46:55,49:25,51:55,54:25 and56:55,24foreign arrivals total. .27 changes which faction is chosen; it does not lower those limits or guarantee survival during tool/UI handling. Its shared native census can redirect priority toward Bugs on this planet and avoid legacy foreign redirection, but it may add primary-faction enemies that the old ordinary path never added.

Small populations make fixed squads coarse: with ten recognized native enemies and zero foreign, a selected four-unit foreign squad produces4/14foreign rather than10%. Subsequent deficit choices can correct over time, but150seconds between waves and native deaths mean80/10/10 is not an instantaneous D1 promise. Existing owned caps can prevent perfect equilibrium without deleting native enemies; that safety behavior should remain.

The first six Bot rows are0Trooper,3Brawler,8Rocket Raider,14Commissar,19Berserker and20Devastator. Therefore the source's “infantry-only belowD7” label does **not** mean exclusively light riflemen. Existing `PickRoleArrayAndRowsEx` treats positive native difficulty weights as eligibility, then samples uniformly; if none are positive, it falls back to all valid rows. .27 retains that algorithm. Its new fixtures use synthetic positive weights and prove scope/heavy bounds, not real D1 unit weighting. No exact species identity is inferred for the resource-only fatal Bot records above.

Recommendation before describing D1 pressure as fixed: verify actual D1 positive-weight eligibility and proportional selection using the owned roster data, and add a narrow fixture proving zero-weight/excluded difficult rows cannot re-enter through the all-zero fallback. If the user expects low-difficulty foreign contacts to remain near10% even with small counts, consider a separately reviewed deficit-limited squad-size rule rather than always adding four. Those are proposals, not changes made or requirements to disable the user's requested variety. Preserve native pressure, caps, package ownership, normal mission mechanics and the health guard. The accepted source-safety review of .27 is not a claim that its normal D1 gameplay pressure is qualified.
