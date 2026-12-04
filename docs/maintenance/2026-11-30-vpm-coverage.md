# G42: VPM coverage expansion

No runtime action, staging, native hook, binary analysis or deployment was done
for this review. Root owns gameplay. These are recipes and saved-log evidence,
not accepted features. Co-op remains blocked by the canceled approval; no new
network or UAC prompt is authorized here.

## Provenance and enabled state

The candidate is `forge-mods/vpm-compat/dist/vpm-compat-0.2.1-clonedivers.1.zip`.
Archive SHA256:
`df3d643b9c4b97b3edeee6b349333405948163ac0eebb820b060a23100a299d9`.
Its bootstrap retains upstream0.2.1/6b59e34, vendor SHA256
`420d881fd496acbc6fa630b9d8af6b3e8ee1bc2d5f2c9ee7fab0066892024e1b`.
The available recipe source is
`D:/ClaudeWork/clonedivers-lab/vanilla-plus-megapack-qa`, commit
`ca03dca4116a87133bf949b1bdcff053ef29871c`, with preserved dirty layout work.
It is NOT the unavailable0.2.1 source. Its README, `docs/ALPHA_TESTING.md`,
`scripts/components.json`, and `src/components/<id>/` establish intent only;
they cannot establish binary equivalence or qualify its behavior. Component
names/versions in the25-row catalogue match the run50 startup summary.

Run50 log:
`D:/HellForge/logs/sessions/3b3e8e1552ac4d63942baa9a29a7cc34/mod-cowboybingus.vanilla-plus-megapack.log`.
It reports verified upstream identity,22/25 running, and at mission end zero
faults. The three overlap rows below explicitly stay off because HellForge's
own Vanilla Plus supplies their behavior. All other rows are enabled, but may
wait for mission/avatar/UI/equipment. The settings key for each row is exactly
`[components] <id> = on|off` in the pack's settings.ini; absent means default on
per available source documentation. The read-only run50 settings snapshot had
no `[components]` overrides. Startup logged all16 options at defaults, including
Shallow Water Diving max depth0.20. Do not edit that live settings file.

For each test save candidate identity, exact fixture/loadout/settings, ordinary
input receipts, before/during/after images (video for timing), relevant log
slice and outcome. Stop on unexpected transition/control loss. A feature is
accepted only after its positive AND negative observations; no input receipt,
startup count, resource name or zero-fault summary substitutes for observation.
Any on/off comparison needs a separately recorded condition; it is not already
authorized or scheduled by this matrix. Do not toggle unsupported live-unload.

## Component matrix

`E` means enabled in run50; `O` means overlap-disabled in VPM. Recipes use
ordinary game actions and current visible prompts/bindings, not memory writes.
Source versions in this table are also the versions reported by the pinned log.

| Exact component flag (version), state | Ordinary-input positive recipe and acceptance | Negative/boundary observation |
|---|---|---|
| `better_stratagem_bounce` (15.4.1), O | Throw an available hellpod stratagem onto reviewed solid terrain; mark throw/landing and observe beacon sticking. Attribute current result to HellForge provider. | Compare sloped vs flat solid ground; an explosive/offensive beacon is not evidence for hellpod-only behavior. VPM itself remains untested while off. |
| `hellpod_steering_unlocked` (7.5.1), O | During ordinary initial drop or reinforcement, steer across a visible terrain boundary; record pod path and landing. Current provider is HellForge. | Neutral input must not create steering; do not treat unrelated camera motion as pod displacement. VPM remains untested. |
| `reinforcement_beacons_fixed` (4.6.1), O | In already-authorized co-op, survivor throws reinforcement at marked terrain; compare revived player's actual landing. | Beacon versus landing must share coordinates/landmarks; initial drop is not reinforcement evidence. VPM remains untested. |
| `consistent_vaulting` (8.9.1), E | Approach one reviewed climbable ledge from same direction and use normal vault input several times; record successful climb consistency. | A clearly non-climbable wall must not become climbable; walking beside a ledge is not a vault trial. |
| `shallow_water_diving` (3.10.1), E | Find visibly shallow shoreline, record depth setting, then ordinary dive toward/through water; observe uninterrupted dive and recovery. Repeat on dry ground. | Deeper water must retain normal restriction; source threshold is0.20, not all water. Logs must show observed/protected/restored activity and no unsupported-avatar/self-disable. G42 is not passed by absence of errors alone. |
| `sentry_aim_retention` (1.1.1), E | Deploy Gatling sentry, record target acquisition then target loss; observe barrel direction retained during eligible pause. | New target must allow tracking again; disabled/destroyed turret must not remain falsely held. No targets means no test. |
| `enemy_collision_synchronized` (2.13.0), E | Authorized co-op only: both players record same large enemy death/corpse and walk adjacent to it; compare visible location and collision. | A solo corpse or zero units/realignments does not test synchronization; distinct entities must not be conflated. |
| `controllable_hover_pack` (1.8.1), E | Equip actual hover pack, activate normally, press jump again mid-hover; observe early descent and normal landing assistance. | A later fresh hover must regain its duration; ordinary jump pack/no pack must remain normal. Distinguish natural timeout from second-press cancellation. |
| `know_your_constellation` (4.1.1), E | Ordinary galaxy mission hover/selection then pod briefing; observe forecast panel for the exact fixture and readable composition, then close UI. | Panel hides outside supported view; changed mission updates panel rather than retaining stale seed/type. Startup 'panel off' can precede later Lua/Gui readiness. |
| `armory_preview_cache` (23.1), E | Open Armory normally; choose A, B, then A; record preview content and repeat latency. | A must never display B's cached image; rapid changes and close/reopen keep correct selection. Faster log timing alone is insufficient. |
| `arc_thrower_revamped` (1.7.1), E | Equip Arc Thrower, aim safely at actual hostile target and hold fire through multiple charge cycles; record repeated shots. | Releasing fire stops cycling; switching to a different weapon must preserve its normal trigger behavior. |
| `clickable_scrollbars` (2.15.1), E | Open a long equipment/Controls/Settings list and drag its visible thumb; observe matching list movement. | Click outside track must not change row selection/scroll unexpectedly; test top/bottom bounds. Use physical mouse input confirmed by before/after UI, not assumed pixel mapping. |
| `ship_station_hotkeys` (1.9.1), E | On ship, use displayed bindings Tab/F1/F5-F8 one at a time; verify each intended station and normal exit. For mission preview use actual ordinary selection. | Existing modal/menu and surface states must not open conflicting stations; a briefing overlay without terrain is failure, even when board fields match. |
| `flame_damage_fixed` (1.2), E | Equip normal flamethrower/Cremator and fire at reviewed hostile range; record emitter, target ignition/damage and player state. | Direct self-hit fix is distinct from standing in burning ground; environmental flames retain normal damage. Do not infer safety from unlimited health or empty terrain. |
| `mod_options_menu` (1.2.1), E | Escape→MODS; inspect all25 component switches and options; change a reversible noncritical option through normal Apply and inspect persistence in a later planned session. | Cancel leaves prior value; next-session-only rows say so. Do not turn this menu off during the test; restart behavior remains deferred. |
| `mod_bindings_menu` (2.3), E | Controls→MODS; verify named station bindings; rebind an unused key through UI and observe new/old key behavior, then restore. | Cancel preserves binding; conflict/duplicate binding remains intelligible. Source lists component as next-session-only; do not test by unloading it. |
| `better_lobby_management` (1.2.1), E | Already-authorized co-op: inspect host/client pause actions, deliberately test agreed promote/cancel-SOS/disband scenarios with both receipts. | Solo/client must not offer unauthorized host action; cancel dialog does nothing. These actions and co-op are deferred, not executed here. |
| `hellpod_drop_hold` (1.2.1), E | Record ordinary full deployment or authorized hotjoin from loading through visible pod descent; player gets visible normal descent/control rather than landing behind loading overlay. | Once loading/cutscene ends pod must release and land, with no permanent midair hold; subsequent reinforcement/ship transition must not inherit stale hold. |
| `laser_sentry_cooldown` (1.1.1), E | Deploy Laser Sentry into real sustained targets; record heat cessation, intact cooldown, resumed firing. Log says5heat/s,50s from250 at normal temperature. | Loss of targets is not overheat; actual destroyed turret must not revive. Temperature effects mean50s is not universal acceptance deadline. |
| `match_your_colors` (1.5), E | Wear mismatched helmet/armor; record active Keep Sets/material/cape/weapon options and actual ship avatar after Armory exit. | Complete sets under Keep Sets retain intended treatment; no unrelated equipment texture changes. Co-op color agreement and next-session restart require separate tests. |
| `sticky_grenade_handles` (1.0.1), E | Throw Thermite or sticky stun at reviewed target and record a clearly handle-first contact sticking. | Normal nonsticky grenade remains nonsticky; an unobserved orientation or head-first contact does not qualify handle fix. |
| `stratagem_hero_expanded` (1.0), E | Use ship's normal Stratagem Hero machine; record presented code/name for newly included categories and ordinary completion. | Incorrect arrow fails normally; menus outside machine unchanged. One common vanilla code does not demonstrate expanded108-entry catalogue. |
| `sound_systems_rebalanced` (1.0), E | Record system audio with fixed volume during ordinary deploy; planned paired starts from war-table versus other room/authorized hotjoin should avoid6dB music discrepancy. | Ship room ambience must resume normally after return; silence or different tracks alone cannot establish relative loudness correction. |
| `foliage_pass_through` (1.0), E | Fire eligible weapon through visible bush toward solid background/hostile; record projectile traversing foliage and impact beyond. | Solid wall/rock still collides; clear shot with no foliage is not evidence. Different projectile type needs its own attribution. |
| `holster_your_shield` (1.0), E | Equip supported shield, holster normally, switch weapons and record shield staying on back; redraw with normal action. | Active shield must still draw/function; no-shield loadout must not acquire attachment. Record actual model under Clonedivers asset swaps. |

## Concrete coverage gap and new offline helper

Run50's end summary has Shallow Water Diving `observed=0 protected=0 restored=0`
and Enemy Collision `units=0 realignments=0`; these scenarios did not run.
Know Your Constellation changed from startup `panel off (no engine Gui); ready`
to `visible map` and `visible briefing`, then hidden. A startup-only parser
would incorrectly report permanent panel unavailability. No regression in the
pinned VPM binary was established from the unmatched source, so none was patched.

New `hd2h/vpm_coverage.py` consumes a saved text log and25-row source catalogue,
retains chronological status/events, source/runtime versions and exact settings
keys, and outputs `acceptance: not_evaluated` for every row. Missing rows remain
unknown, overlaps remain explicit, later status supersedes startup state, and
unknown summary names remain visible. It records input hashes and refuses to
overwrite output. This is evidence indexing, not live telemetry or qualification.

Focused source tests in `tests/test_vpm_coverage.py` cover late panel readiness,
zero-activity/zero-fault false positives, overlap-disabled state, changed runtime
versions, unknown/missing rows, and incomplete/duplicate catalogues. Results and
the run50 inventory are saved under `D:/ClaudeWork/qa/v230-holistic/`:

- `vpm-coverage-tests.log`: **4/4 passed**.
- `vpm-run50-saved.log`: immutable working snapshot for this report.
- `vpm-run50-settings.ini`: read-only settings copy, no live modifications.
- `vpm-run50-inventory.json`: all25 source IDs mapped to reported runtime
  versions; complete catalogue,25 outcomes explicitly not evaluated.

Run the offline indexer from the harness root:

```powershell
uv run --no-project python -m hd2h.vpm_coverage SAVED_LOG COMPONENTS_JSON --output NEW_JSON
```

The parser intentionally preserves component-specific evidence verbatim rather
than interpreting every sentence as state. `latest_core_status` means the last
explicit core status, not a fresh process read. Retain the full event list when
checking later initialization, shutdown, faults or feature counters.

## Run62 saved UI supplement

Q/run62-saved-ui-supplement.json preserves one additional partial Know Your Constellation case without a new run: the same declared mission has readable forecast on the operation preview and briefing map, and no forecast on the sampled equipment card/returned ship. Exact log seed/type match the fixture. The log also retains a temporary native-panel-unavailable interval, so continuous visibility is not claimed. Changed-mission refresh, actual roster agreement and the other component positives/negatives remain open. The same preview supplies one G32 DS-1 DEATH STAR navigation label, not spoken-line or full naming acceptance.
