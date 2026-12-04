# Assets/audio source and saved-evidence review — November 30

Scope: read-only saved gameplay/asset evidence and new offline audit tools. No
game launch, input, staging, deployment, native hook, disassembly or dump analysis.
Existing dirty files were preserved. The initial audio/visual review justified
no product correction. The subsequent localization audit below found and fixed
specific source-data errors; its new source has not been packaged or live-tested.
Root owns the live game and continuation ledger.

Evidence root: `D:/ClaudeWork/qa/v230-holistic` (called QA below).

## Follow-up: failed audio capture status survives analysis

After run58 ended without a vehicle call or WAV, an independent source review
found `analyze-frv-audio-capture.py` discarded recorder status/error/callbackErrors.
A synthetic0.1-second PCM WAV with matching frame metadata produced exactly the
same report under `status=failed` (premature stream stop) and `status=complete`.
That erased useful failure evidence even though runtimeAudioAccepted stayedfalse.

The analyzer now retains recorderStatus, recorderError, callbackErrors, requested
seconds and monotonic elapsed duration. Its CLI summary includes status and
failure details. Missing legacy status becomes `unknown`, never implied complete.
`recorderReportedComplete` is explicitly just the sidecar declaration, not
independent duration, sound identity or listening acceptance; useful partial WAVs
remain analyzable. No captured audio, asset bank, recorder, staging or live input
changed. Two focused tests in `tools/test_frv_capture_status.py` reproduce the
failure before the fix and pass after it. Evidence:
`C:/Users/goode/Clonedivers-QA/frv-capture-status-before.log` and
`frv-capture-status-after.log`. No old gameplay validation was repeated.

## FRV: package integrity passes; phase labels needed correction

`tools/audit-frv-hover-audio.py` independently compares the pinned native bank
with the saved hover candidate. It checks wrapper identity, media inventory,
every unchanged sample/chunk, and the entire HIRC after applying only the
declared codec and embedded-media-size changes. Result:

- Native SHA256 `08c06c943f52aa1c956027ebaab22ed0c5fc3602a201426a2622ed5c4b495954`.
- Candidate bank SHA256 `af338263f2e1638a954db097bb2f3e36b29b098a01d0ddaaa50e6e0b77cf0802`.
- Exactly 12 propulsion media replaced; 1,254 media preserved byte for byte.
- Native routing, properties and other chunks preserved. No runtime acceptance.
- Nine positive/negative controls pass: original candidate; mutated unrelated
  media, HIRC property, bank header, wrapper identity; removed media; truncated
  bank; unmodified native rejection; normalized parser-input provenance.

Reports: `frv-offline-revalidation-20261130.json` and
`frv-audit-negative-controls-20261130.json`. Prior independent PCM decode and
bundle SHA evidence remains in `frv-hover-v1/independent-decode.json` and
`bundle-report.json`; no costly rebuild was needed.

The first attempted audit input, `frv-audio/vehicle.bnk`, correctly failed with
`ValueError: Native bank pin mismatch`. It is the parser input, not the original:
it strips the 16-byte wrapper and normalizes BKHD version to 154. Its exact
relationship to the pinned original was subsequently verified. Use the original
below; do not weaken the pin to accept normalized data as original evidence.

```powershell
uv run --no-project tools/audit-frv-hover-audio.py --native-bank D:/ClaudeWork/qa/v230-resume/live-feedback/frv-audio/7eddc17721735229.native.bank --candidate-bank D:/ClaudeWork/qa/v230-holistic/frv-hover-v1/7eddc17721735229.wwise_bank.main --native-xml D:/ClaudeWork/qa/v230-holistic/frv-audio/vehicle.xml --out D:/ClaudeWork/qa/v230-holistic/frv-offline-revalidation-20261130.json
```

The saved event graph reaches these changed loops through events 1718039478,
2072127986 and 3179475626. Those events also reach 92, 67 and 67 untouched media,
respectively. `frv-propulsion-event-branches-20261130.json` lists the exact media
sets from the saved `event-media.json`. Neither the graph nor hash preservation
classifies those samples as startup/shutdown/horn/impact. Replacing more media
without that classification would be unjustified.

### Saved recording review

Run `20261128-214608-mods-hellforge`, session `55afd702dafa`:
`audio/frv-idle-throttle-coast-reverse.wav` is 49.969342 seconds, stereo 44,100Hz,
SHA256 `f0855cbb6bcd3e23fb6b2f0a53c82677aa183276bf449d7fcf2b1799b3e1248f`.
It has no recorded callback status, no PCM rail samples, peak -3.082 dBFS and
RMS -34.057 dBFS. These are capture-quality facts, not proof that propulsion was
audible. The default output mix includes dialogue/other actors.

Read-only visual review of all six `observations/frv-audio-*.png` found:

| Filename suffix | HUD observation | Correct interpretation |
| --- | --- | --- |
| idle | 650 RPM, 0 km/h | Stationary engine idle observed |
| throttle | 3,646 RPM, 0 km/h, vehicle against rock | Throttle under obstruction; forward acceleration unqualified |
| coast | 650 RPM, 0 km/h, same obstruction | Stationary after throttle release; moving coast unqualified |
| brake | 4,328 RPM, 33 km/h after S | Movement during S phase; does not establish braking to rest |
| reverse | 5,000 RPM, 41 km/h after continued S | Reverse-input driving observed |
| idle-return | 1,659 RPM, 13 km/h | Still moving after release; stationary idle return unqualified |

Boarding E was sent at 04:06:09Z; recording metadata starts 04:06:36.689Z.
Therefore this WAV cannot qualify the boarding/startup transition. It also has
no matching recorded exit action in the capture interval. Do not infer shutdown
from the unused final part of the file. The earlier offset-only correlation
result remains inconclusive, not evidence of absent hover audio.

`tools/analyze-frv-audio-capture.py` now indexes the WAV against physical input
receipts and timestamped screenshots, reporting short PCM windows without
automatically accepting filename labels. Saved result:
`frv-capture-phase-review-20261130.json` (five input receipts, six observations).
Four focused checks pass in `frv-capture-analyzer-tests-20261130.json`: signed
rails/zeros, timezone alignment and exclusion outside capture, metadata mismatch
refusal, and missing timezone refusal.

```powershell
uv run --no-project tools/analyze-frv-audio-capture.py --wav D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261128-214608-mods-hellforge/audio/frv-idle-throttle-coast-reverse.wav --metadata D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261128-214608-mods-hellforge/audio/frv-idle-throttle-coast-reverse.json --inputs D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261128-214608-mods-hellforge/player-input.jsonl --observations D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261128-214608-mods-hellforge/observations --out D:/ClaudeWork/qa/v230-holistic/frv-capture-phase-review-20261130.json
```

Offsets are approximate: recorder `startedUtc` precedes opening the audio
device, and physical input receipts have whole-second timestamps. These files
support broad phase review, not sample-exact onset attribution.

## Reusable ordinary-input FRV live procedure

This is a prepared procedure, not an executed or accepted test. Run only under
the root's existing isolated-session ownership/cleanup. Keep native-bank and
hover-bank trials separate; pin their actual staged hashes. Compare equivalent
vehicle states, camera distance, settings and audio mix. Do not alter the
installation while another session is active.

Preconditions: observed actual FRV delivered on accessible flat ground; reviewed
clear forward and reverse corridors; no nearby combat/voice dominating the mix;
ordinary driver-seat prompt and visible vehicle HUD. Existing `Controls.tactical`
does not provide qualified FRV seat, RPM or gear telemetry. Use screenshots for
these states; a sent E input is not boarding proof. No guessed horn/brake bindings.

Use existing `record_game_audio.record(label, seconds)` on the established QA
Python environment in a separate recording worker. It has a 120-second CLI
limit and records default output mix. Wait for its `Recording output loopback`
line before the first action, then retain a three-second pre-roll. Only one
input/control coordinator owns the game. Record `qa.observe()` snapshots and
input receipts at each boundary; use a unique `frv-audio-...` label.

Qualified ordinary input API: `PlayerInput(manifest).perform(keys=(...),
seconds=...)`, duration .03–15 seconds per call, releases held inputs on failure.
E boarding and W/S/no-input phases are evidenced by the old session. Short
calls and observation between them are essential because S crossed into reverse
before the old nominal brake screenshot.

| Separate gate | Ordinary action and evidence | Acceptance boundary |
| --- | --- | --- |
| Startup/boarding | Start recording while outside, pre-roll, E at visible driver prompt, screenshot after entry | Confirm driver HUD and isolate audible transition; retain before/after samples. Native and modified classified separately |
| Stationary idle | No input for 3–4s after HUD reaches 0 km/h | Stable idle while stationary; no claim from moving low RPM |
| Acceleration | W in short intervals on clear path, screenshots at increasing speed | Actual positive speed change and RPM response; stop if blocked instead of extending throttle |
| Moving coast | Release all movement keys at visible nonzero speed | Speed decreases with no held input; endpoint still distinguished from stopped idle |
| Brake | From forward movement, brief S pulses with screenshot after each; stop at 0 km/h | Capture actual reduction to rest before reverse. If already reversing, classify that segment as reverse and leave brake gate open |
| Reverse | After stationary state, short S input with clear rear corridor | Observed reverse motion/RPM; no assertion based on S alone |
| Stop/idle return | Release input and observe until 0 km/h | Confirm stationary state before labeling idle; use short recording extension only if needed within bound |
| Exit/shutdown | At 0 km/h, ordinary visible exit action, screenshot on foot, several seconds post-roll | Exit is not automatically engine shutdown. Classify whether propulsion ceases/persists; compare native behavior before treating persistence as a defect |

Keep the first recording focused on these eight gates (typically 45–90 seconds).
Horn, vehicle gun, impacts, destruction and a second driven FRV are separate
short clips with the actual binding/seat/state observed first. Hash preservation
does not close their live playback gates. The second vehicle must actually be
driven. Never count a second delivered vehicle as that acceptance.

Stop on player death, loss of control, obstruction, unrelated combat masking the
audio, native fault, or unexpected UI; save partial evidence and restore through
the root owner. Do not repeat the identical sweep. Review each phase's visible
state and audio before choosing a missing-state follow-up. Native/modified audio
identity requires actual listening or appropriately validated per-state matching;
PCM statistics and whole-file offset correlation are insufficient.

## Rover G18 and CIS G13

Run46 proves delivery/approach/pickup only. Its post-pickup timing gap prevented
beam capture; run47 died before pickup. Old run11 `rover-contact/005.png` and
`015.png` show the drone but no accepted muzzle-to-target beam. Its sample000
targets are empty, and a friendly trooper enters later. Do not infer damage from
targets disappearing or native asset/package closure.

Root's bounded Rover observation should retain pickup confirmation, then without
analysis delay capture drone/muzzle and one eligible target in line of sight
alongside repeated signed-health/entity observations. No player fire; record
other actors rather than silently treating them as absent. An actual connected
beam and correlated health loss on the same surviving entity are separate
acceptance requirements. Death, missing target or drone returning to pack leaves
the gate partial. No new live action was made by this review.

CIS source SHA matches the complete v7 package report:
`781733ff11467c3b95350ebd9916e3adf4b5cf101dc96e85f194e6e06f41845e`.
Current source retains per-frame IDs, root index1, safe world existence checks,
scene transition cleanup and existing callback error propagation. No new source
fault was established.

Run `20261128-223247-mods-hellforge/observations/cis-v7-surface-providence.png`
visibly shows Providence hull silhouettes. `cis-v7-vulture-view.png` shows tiny
airborne silhouettes, insufficient for unambiguous Vulture identity. Recorded
surface positions prove nine scene units were positioned, not their identities,
texturing, full composition or every tier/option.

Next CIS view: ordinary camera framing of the closest current fighter with enough
pixels to distinguish its wings/body; retain timestamp and the existing scene
unit position/resource observation. Review bridge and surface separately, both
droid appearance options, and relevant tiers. Do not reposition scene units for
release acceptance or change ship sizes/flight paths merely to force a pass.

## Localization and other residuals

Source/test review and saved `localization-021-build.log` support the 734-check
result, all14 Clones US tables/20,306 strings, no standalone SEAF leaks, and
curated Clones/Empire caption and specific-description assertions. The real
archive helper is optional and currently audits Clones; it is not an exhaustive
Empire archive or per-item original-name coverage proof. No new incorrect string
was established. Do not translate the README's 100% counterpart claim into G23
acceptance without a catalogue mapping and UI samples.

Required remaining localization evidence: current candidate both modes;
representative primary/secondary/grenade/booster/vehicle/stratagem descriptions
show their original HD2 names; Gonk name/model/explosion agree; Regular remains
unaltered. The saved run13 caption suppression observation remains valid.

Other full asset gates (armor motion/death/LOD, melee outdoors, attack-run visual
payloads, two FRVs and destruction/audio) have specific live gaps in the primary
ledger. This review neither reruns their passed offline checks nor closes them.

## Continued catalogue audit and source corrections

After the initial review, actual current Clones/Commando/Empire TEXT archives
were reconciled with the supported-build data and SDK20 source catalogue.
Authoritative final report:
`localization-supported-catalogue-audit-final-20261130.json`.
`localization-manifest-bindings-final-20261130.json` verifies these exact hashes
are selected by the current repository manifests:

| Variant | TEXT archive SHA256 | Selection |
| --- | --- | --- |
| Clones | `135a14a1b299d41f82ce39aca966851bdcd39470f2f6ffb9f76ee17ec207c581` | current clones-full-v7 export, patch38; Clones mode without commandos |
| Commandos | `4f7952b7cb1fbd9dd5887415bf76d4d51ad77436586f0f7a4e32da37f7968377` | old staged all-droids/full patch38; Commando option/mode |
| Empire | `35d7228f554b1df462971ef5408090e1a580bd960355f0f0956a4f92714c709c` | current prepared Empire export, patch1042 |

Each contains all14 supported US English tables and all20,306 native string IDs.
**Zero supported-build native keys are missing.** TEXT bindings are shared across
texture profiles (the entries have no texture-profile restriction), not separately
rendered/accepted on every profile.

Provenance correction: the initial exploration used Steam data because existing
asset tools default there. Its `bundles.nxa` hash differs from the supported
isolated build and its TEXT contains 104 additional IDs. That apparent gap was
rejected, not "fixed". The final audit pins
`D:/HellForge/game/data/bundles.nxa` to
`6e3a4e8c89be8d376f34b8118fafe3048756b96b7bdf3f3110306193b7b0945f`.
Also, the old staged patch38 is the Commando variant, not the current standard
Clones variant. Exploratory `localization-catalogue-tables-20261130.json`,
`localization-*-missing-native-20261130.json`, and reports lacking `final` are
retained as investigation evidence, not the authoritative coverage result.

### Corrections with reproduced tests

SDK source `D:/ClaudeWork/hellforge-engine-0158/native/mod-sdk/hellforge_content.h`
defines stratagem105 M-102 Gunner FRV,26 M-103 Supply FRV,135 M-104 Incinerator FRV.
Native TEXT differentiates their machinegun, supply rack and flamethrower
descriptions. Curated Clones text had cited Gunner for the latter two variants
and used the older Fast Recon Vehicle designation for the first. Empire had no
counterpart citations for the three FRV descriptions.

`forge-mods/starwars-localization/src/sw_curated_overrides.h` now fixes the three
Clones citations and adds the three correct Empire citations, preserving each
description's wording. Six new C assertions failed before the source correction
(`localization-frv-before.log`,6/740 failures) and passed afterward
(`localization-frv-after.log`,755 checks).

The full placeholder comparison then found three clear Clones/Commando
supported-build template mismatches, now restored by curated source:

- `01B7B0B4`: ammo pickup modifier must substitute `#V_ONE`; the pack used
  `#AMOUNT` instead.
- `511801EF`: faction-qualified Operation order dropped
  `#LOCATION_PRE#LOCATION#LOCATION_POST`.
- `9101EF05`: generic Operation order dropped the same location qualification.

The corresponding Empire templates already match native. Three added assertions
failed before repair (`localization-format-before.log`,3/758 failures). Final
isolated C suite passes **770 checks**, including actual fourteen-table archive
audit (`localization-format-after.log`). Source counts are now28 Clones/Commando
curated entries and115 Empire entries. DLL,0.2.1 ZIP, manifest version, release
pins and staged game files were not changed; new source needs a distinct rebuilt
candidate and targeted UI qualification through the release owner.

### Finite catalogue coverage and remaining unknowns

`tools/audit-localization-catalogue.py` checks source/asset provenance and indexes
337 SDK entries (168 items,149 stratagems,20 boosters) against native title labels
and explicit `(Replaces ...)`/`[Vanilla: ...]` citations in effective text.

| Variant | Renamed title with explicit counterpart citation | Unchanged mapped title | Unmapped catalogue title |
| --- | ---: | ---: | ---: |
| Clones | 73 | 220 | 44 |
| Commandos | 73 | 220 | 44 |
| Empire | 81 | 212 | 44 |

No mapped renamed title lacks a matching explicit citation. Clones/Commandos
have186 citation-bearing strings; Empire226 after the FRV repair. Matching is a
conservative name index, **not proof that every description ID is wired to the
right item in the UI**. Generic/duplicate short labels also need UI association.
The44 unknowns include three StA weapon names with mixed-case designations and41
internal/deployment stratagem labels; the exact rows are retained. Do not silently
count these as coverage or mislabel them missing strings. Armor/cosmetic catalogue
mapping and all live description/UI checks remain outside this index.

Seven meaningful auditor controls pass in
`localization-catalogue-auditor-tests-20261130.json`: valid bounded table,
out-of-range offset, wrong language, truncated header, conflicting table keys,
explicit citation matching and refusing an untagged body mention as a citation.
Python compilation and source diff whitespace checks pass.

`localization-mode-contracts-20261130.json` additionally finds zero SEAF leaks
outside original-name citations in all three variants, and zero DSS/Democracy
Space Station leaks outside citations in Empire. Clones/Commandos resolve
Overloaded Gonk Droid; Empire deliberately retains Proton Bomb. All three
curated intro captions are empty. These validate G23/G24/G32/G44 text, not model,
explosion, spoken audio, actual UI lookup, or Regular-mode runtime behavior.

Three other Clones/Commando placeholder differences remain explicit review
candidates: resistance title adds `#GRADE/#PERCENT`, invasion title adds `#LEVEL`,
and DSS cooldown text uses `#AMOUNT` where supported native says fixed -35%.
No current source consumer or historical intent was established for these added
values; no speculative rename/removal was performed. The final audit preserves
both native and effective strings under `placeholderDifferencesForReview`.
PAGE_2/PAGE_3 remain unchanged as requested native styling.

Reproduction (read-only except output report):

```powershell
uv run --no-project tools/audit-localization-catalogue.py --clones-archive C:/Users/goode/Clonedivers-QA/exports/clones-full-v7/9ba626afa44a3aa3.patch_38 --empire-archive D:/Clonedivers-HellForge-cache/exports/attachment-fix-1e65a9494efa4755bf674bf13dab7868/9ba626afa44a3aa3.patch_1042 --commandos-archive D:/ClaudeWork/swarm-packs/clones-r26/staged/all-droids/full/9ba626afa44a3aa3.patch_38 --native-data D:/HellForge/game/data --catalog D:/ClaudeWork/hellforge-engine-0158/mappings/catalog.json --curated forge-mods/starwars-localization/src/sw_curated_overrides.h --out D:/ClaudeWork/qa/v230-holistic/localization-supported-catalogue-audit-final-20261130.json
```

The independent all44G/13L map in `2026-11-30-gate-audit.md` was cross-checked.
G27 green clouds, G28–31 walker/Lambda visuals, G33–34 voices/weapon audio,
G36 LEGO stud blaster, and G37 motion/death remain genuine observation gaps;
static names or asset closure cannot close them. In particular G36 lacks a
verified replacement/slot acceptance; protected LEGO assets were not altered
to guess at the recovered request. No additional source defect in those gates
was established during this localized audit.

## Distinct 0.2.2 candidate and resistance-label proof

Root subsequently authorized building a distinct localization candidate. Source
manifest/README are now0.2.2; installed/public pins remain unchanged. The existing
build workflow ran in an isolated QA copy to preserve the old repository DLL,
old0.2.1 ZIP and active installation. The final candidate is:

- ZIP `D:/ClaudeWork/clonedivers-dev/forge-mods/starwars-localization/dist/starwars-localization-0.2.2.zip`;
  21,559 bytes; SHA256 `65be5e8da7b21294bb08c423b892d67de426e3d580b43e4bc3ddae4c6d2885a3`.
- Separately compiled DLL at
  `D:/ClaudeWork/qa/v230-holistic/localization-022-build-v2/starwars_localization.dll`;
  SHA256 `f8edb04e7ee856c6ba36790f82edfd196b4895be6f98c3da160b883b3264c417`.
- Mod content hash `a4b7ccb0a1960bfc5371d5946a7398a1932bd8c8745e9933fd591b82e4def353`.
- Strict build and **775 C checks pass**, logged in `localization-022-build-v2.log`.
  The standard source-only package format is preserved; HellForge compiles the
  packaged source. Every package entry matches current source.
- Only README, manifest version and curated string header differ from0.2.1 ZIP.
  `loc_table.h` and `starwars_localization.c` are byte-identical to that package;
  no localization hook/runtime mechanism changed.
- Old repository DLL SHA remains
  `9d3610b08237bc943d3fcfc6b060c9e9abdb19774f57229a929d1274eda620d2`;
  old0.2.1 ZIP SHA remains
  `9569887edccf7801004b5b87abfdb5077074f0b9ade6cbc0d91e92ab4faf4ba7`.
  Preservation and package checks: `localization-022-candidate-review.json`.

During the source/UI-contract review, saved run50 frames provided direct proof
for one previously deferred placeholder issue:
`20261130-101525-mods-hellforge/observations/reviewed-rover50-planet-left.png`
and `reviewed-rover50-sten-planets.png` render `ENEMY RESISTANCE: (%)` in the
label column, while a separate value column correctly renders `AVERAGE (2.00%)`
and `AVERAGE (1.54%)`. Thus `#GRADE/#PERCENT` are not populated in that label.
0.2.2 now overrides key`4A6BFA7D` with `ENEMY RESISTANCE`, preserving its wording
and leaving the native value column alone. One new assertion fails before repair
(`localization-resistance-before.log`,1/771), then passes in the775-check build.
This increases Clones/Commando curated count to29; Empire remains115.

The first copied build, `localization-022-build/dist/starwars-localization-0.2.2.zip`
(SHA `f257a332bff180c1a6016b18bbbdde1c3556f1330bfe7f16dad70991c0675627`),
predates that resistance repair. It is preserved as superseded evidence and was
never copied to source dist or staged. Do not select it for live testing.

Latest catalogue/source receipt is now `localization-022-catalogue-audit.json`,
which supersedes the earlier28-entry source audit. String inventory and finite
catalogue coverage counts are unchanged. Two added-placeholder candidates remain:
invasion label`8D7B8ABC` (`#LEVEL`) and Clones DSS cooldown`BF0A3EA6` (`#AMOUNT`).
The supported SDK exposes no documented localization substitution contract for
these keys; the existing bridge returns the selected raw string, and current
source searches found no custom binding for them. The reviewed screenshots do
not expose either rendered state. Their minimal next evidence is a defense-planet
invasion panel and the DSS exosuit cooldown effect description. Similarity to the
resistance bug alone is not proof, so neither was changed.

No live0.2.2 acceptance is claimed. Root owns any staging and needs targeted
ordinary UI checks for the corrected resistance label, three FRV descriptions,
ammo modifier and location-qualified Operation orders, with unaffected-mode
regression. No deployment, release pins, new hooks or binary/dump investigation
occurred in this build task.

## Metadata correction and supported-build VFX guard (November 30)

The package manifest and README inherited an unsupported “100%” counterpart
coverage claim. Version 0.2.3 corrects that wording to curated coverage and
records the 44 unmapped SDK labels. Only README.md and hellforge-mod.json differ
from 0.2.2; all three C/header sources remain byte-identical. The existing
775-check strict build evidence therefore applies to the unchanged code without
repeating it. Packaging uses the same five sorted source entries, compression,
and fixed timestamp as build-offline.ps1's source-package step.

- Distinct archive: forge-mods/starwars-localization/dist/starwars-localization-0.2.3.zip
- ZIP SHA-256: d63708fd9ffa62e0fd819ba82e3d7c7e9697b1cb78b042a7d3b5c76e5033389b
- Size: 21,601 bytes; content hash: 7e18ac2e1663d8729fdb42b4a503fa922a9cdbadd63919e3d5df300a1fc88d69
- Evidence: D:/ClaudeWork/qa/v230-holistic/localization-023-metadata-review.json
- 0.2.2 ZIP independently remains SHA 65be5e8da7b21294bb08c423b892d67de426e3d580b43e4bc3ddae4c6d2885a3.
- No live/staged installation, release pin, or published package changed.

A separate concrete G27 reproducibility defect was found in
`tools/empire-forge/build_turbolaser_vfx_r55.py`: its default stock source was
current Steam data while its resource index targeted build 25480438. The actual
Steam bundles catalogue differs from the supported HellForge catalogue. The
builder now defaults to D:/HellForge/game/data, checks its supported bundles
SHA before importing readers or creating output, and records that input pin in
its output summary. `--native-data` is the descriptive option; `--steam-data`
remains a compatible alias, with the same enforced build check.

Four focused controls pass: supported real catalogue accepted, actual different
Steam catalogue rejected, synthetic mismatch rejected before missing-tool load
or output creation, and missing catalogue refused. CLI help shows both options.
Evidence: D:/ClaudeWork/qa/v230-holistic/turbolaser-supported-build-guard.json.
This fixes future input selection; it does not establish that previously built
r55 particles are wrong or accept their in-cloud appearance. Other historical
build scripts retain separate defaults and were not executed or changed here.

## G36: recovered request, selected host and authored source geometry

The preserved AGY steps export at
D:/ClaudeWork/qa/v230-resume/agy-c76ace00-7c9c-4495-a9b1-33c668c0ab20.json
contains the user's step 3773, 2026-11-28T19:45:40.479467Z:
“need the old lego star wars blaster (like the megaphone + gem stud) for like
some mid weapon”. Its snapshot reports stable copy, quick_check=ok and zero
decode errors. No exact weapon slot or donor was specified. That permits a
reasonable compatible host choice; it is not a missing-approval gate.

Selected proposed host: P-19 Redeemer, item **0xED550938**, entity and UNIT
**3575aabc5f1f9326**, state machine of the same identity, native archive
**99f20df1c4cf885a**. The stronger saved supported-build route is
D:/ClaudeWork/empire-forge/weapons-round2-astra/item-routes.json. It identifies
one snapshot consumer and no separate default attachment references. It does
not prove every customization variant is attachment-free. Do not use the older
weapons-audit.csv family guesses for selection: for example its Defender
9571ca51f0daf35b association was corrected by this later audit to
4e4a613eb9bf5c24, with another unnamed consumer. Redeemer's route agrees.

Read-only extraction of the selected native UNIT matches both saved pins:
MAIN 33dd97e509e0351ca74789efb932e94bff0af74ec4c1cab9a7094f5e93f4abd3,
GPU 86ba76c8cdd5ebe1444c978ce192451ba1170c24172b1c76ec5b518d2baef56d;
STREAM is empty. Assets and structural layout receipt are saved under
D:/ClaudeWork/qa/v230-holistic/lego-stud-blaster-source. The UNIT has 35 joints,
9 mesh descriptors and two layouts (36-byte and 28-byte strides), using packed
normal format 30, half UV format 33, scalar weight format 0 and bone format 28.
Its named BONES resource contains five animation-channel names, not a complete
muzzle/grip joint-name map. A convenient-looking joint position is not accepted
as the muzzle anchor.

No named megaphone/stud donor was found in the inspected local filename
inventories. Existing authoring precedents are real: build-aim-markers.mts
creates procedural geometry, packs normals using Filediver's retained
packed_normal.go algorithm, and appends qualified skinned draw groups;
build_clones_r26.py packs layouts, skins, material maps and preserved-rig
asset grafts. These are useful primitives, not a generic OBJ-to-game importer.
Neither Blender nor filediver.exe was located on PATH/default Blender install
or in the scoped ClaudeWork/Downloads executable inventory; the validator's
historical filediver.exe path also does not exist.

Created tools/build-lego-stud-blaster-source.py. It authors original procedural
geometry rather than extracting a third-party model: cylindrical grip, tapered
black megaphone, collar, red faceted gem, and raised stud. Its isolated output is
D:/ClaudeWork/qa/v230-holistic/lego-stud-blaster-source/authored-v1:

- stud-blaster.obj + stud-blaster.mtl, and stud-blaster.mesh.json for packer input;
- 1,568 flat-shaded vertices, 872 triangles, six closed outward-wound components;
- dimensions 0.100 × 0.315 × 0.250 m, axes x-right/y-forward/z-up;
- source-preview.png visually reviewed in perspective and side views: complete
  recognizable megaphone/gem/stud silhouette, with no cropped geometry;
- source-receipt.json pins geometry and explicitly says gameAssetBuilt=false;
- source-checks.json passes valid topology, deterministic generation, and
  rejection of a missing triangle, reversed triangle and nonfinite coordinate.

OBJ SHA: 6ad280fb74dcee4ca2941062a26fd1984e123b06f61b231a9a5465f428b9b57e.
JSON mesh SHA: e8f4cbe6781cf1ba83a7d9fc42a351c91b629c17466e63f2eae2c3deb0696f0b.
MTL SHA: 6e6d503d3ea78b1d4309c652df2a98e419fda06f3a2a2caa340c603aa5695f36.

G36 remains open. The source mesh is concrete progress, not a loadable game
replacement. Remaining integration is specific: qualify root/grip and muzzle
anchor binding against the native weapon; implement the target layout's skin
encoding (do not blindly reuse the Eagle's half4 weights); create or qualify
black-plastic and red-gem engine material/UV/texture providers; preserve native
controller/gameplay bytes and all LOD selectors; round-trip the isolated archive
through an independent asset reader; then capture selector, grip/holster,
reload, muzzle and firing behavior. No game archive, accepted LEGO body asset,
live install, staging directory or release manifest was changed for G36.

## G36 follow-up: supported rig/material integration and packed v1 candidate

This supersedes the earlier source-only boundary: a small isolated game asset
candidate now exists. Nothing has been installed or deployed.

**Candidate:** D:/ClaudeWork/qa/v230-holistic/lego-stud-blaster-candidate-v1.
Three resources only: P-19 UNIT 3575aabc5f1f9326 and two private MATERIALs.
Archive triplet:

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| 9ba626afa44a3aa3.patch_1100 | 15,584 | b3340da871d9471130799907d53c00ae87bacb1188b6dcaa4a1aac374897b1b5 |
| 9ba626afa44a3aa3.patch_1100.gpu_resources | 3,047,040 | 248729cd989bfe44854e99a2c7cd70a7fbf1b55d612ad0bb64cc506d734522df |
| 9ba626afa44a3aa3.patch_1100.stream | 0 | e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855 |

The supported-native name contracts were resolved against Filediver v0.7.53's
retained primary-source hash catalogue: boss=joint6, attach_muzzle=joint18,
IK_right=joint7, IK_left=joint10. Their hashes independently match the native
UNIT. Its muzzle is exactly (0, 0.2199694514, 0.1103506833) metres. The mesh's
front-stud center is aligned there; grip y is aligned with the retained right
hand IK position. No IK, muzzle, rig, animation controller or gameplay data
changed. The actual hand grip/aim pose remains a live check.

The body is rigid to the native boss, retaining each original inverse-bind
matrix and mesh transform. Vertex positions are transformed into the existing
mesh frame. Native scalar-float weights (format0) and byte4 selectors (format28)
are preserved, with weight1 and a one-bone palette, rather than substituting the
Eagle's unrelated half4 format. All nine mesh descriptors (four shadow, five
visible) and every native LOD selection are retained. Native prefix bytes are
identical except the five append-rebased visual table pointers (48/88/92/100/112).
The new mesh and LOD culling bounds contain the complete geometry.

The supported build's base_placeholder MATERIAL 70cd11d0bb7dbd9e is an
untextured PBR shader with explicit typed base_color, metallic and roughness
settings. Two private copies use black (.025,.028,.035), roughness .30 and red
(.8,.025,.035), roughness .12, both nonmetallic. Only those settings differ;
shader GPU bytes are exact copies. No texture provider or shared shader override
is introduced. Private names are checked against the native catalogue for
collisions. The gem is opaque glossy red, not a claimed transparent material.

Primary schema references are pinned by Git blob and SHA-256 in
lego-stud-blaster-source/primary-source-pins.json. Only six small source/name
files were downloaded from https://github.com/xypwn/filediver/tree/v0.7.53:
asset vertex/geometry/material extraction code and name catalogues. This did not
inspect a game executable, native crash dump, hook or shader instruction stream.
The first exploratory material report mislabelled offset8 as parent; the
corrected report uses offset24, consistent with the maintained verifier. The
candidate and final checks always use offset24.

Reusable tools:

- tools/build-lego-stud-blaster-candidate.py --out FRESH_DIRECTORY
- tools/validate-lego-stud-blaster-candidate.py ARCHIVE --out FRESH_DIRECTORY --preview
  (the optional PNG preview needs Pillow; run with `uv run --no-project --with pillow`).

The builder uses existing empire_port archive writing and unit_safe checks,
plus maintained LOD and material parsing. It refuses unsupported catalogue,
source pins, changed rig/layout/bind contracts, native name collisions and an
existing output directory. It emits only a fresh QA directory. The readback
validator independently decodes actual archive GPU bytes, all nine skins and
material fields, compares against fresh supported native assets, and checks
complete original-prefix preservation. All nine descriptors decode to 872
triangles/1,568 vertices and identical model-space positions. The decoded stud
center differs from the native muzzle by only 1.9e-11 m (float readback error).
Four corruption controls are rejected: controller change, invalid index,
missing private material, and out-of-palette bone selector.

Evidence: lego-stud-blaster-candidate-v1/candidate-report.json and
lego-stud-blaster-candidate-v1-readback/{readback.json,decoded-mesh.json,
packed-preview.png}. The PNG was inspected in perspective and side views; it
is generated from packed GPU data and material uniforms, not merely the source
OBJ. It shows intact black megaphone, faceted red gem and stud after binding.
It is a software geometry preview, not an engine shader/render qualification.

**Remaining G36 acceptance:** independent source/candidate review when the
release-review agent is available; isolated root-owned installation with normal
backup/restore; select P-19 via its existing qualified item route; capture
selector, third/first-person equipped aim, native muzzle while firing, reload,
swap/holster, and a LEGO wearer without altering body proportions. Check actual
shader visibility/color, hand intersection, culling, and reload behavior. The
geometry intentionally stays rigid while native reload animations continue.
Current P-19 mode text remains its existing pack label until this visual
candidate is accepted. Patch_1100 is a QA filename, not a reserved release slot;
root must check collision/backup handling before any isolated test. G36 is not
closed by these offline results.

## G30 AT-ST muzzle/debris: source and selected-asset reconciliation

The historical request is explicit: "AT-ST seat postion fixed, lasers still
coming from too low, need to be higher, debris doesn't look right on destruction"
(AGY c76ace00-7c9c-4495-a9b1-33c668c0ab20, saved export record 92 / step 3773,
2026-11-28T19:45:40.479467Z). This is independent of the accepted seat correction.
No walker asset, pilot seat source, runtime pin or LEGO body proportion was changed.

Bounded MAIN resource readback from the existing full Empire export selected
four bodies and eight weapon children. All five contributing archive MAINs
(patches 1002, 1017, 1021, 1027, 1038) SHA-match the current Empire manifest;
this is not a comparison against an abandoned candidate. Reports are in
`D:/ClaudeWork/qa/v230-holistic/atst-g30-source-audit/`:
`selected-asset-directory.json`, `selected-manifest-binding.json`,
`native-joint-comparison.json`, and small selected/native MAIN payloads.

- S2c bodies preserve functional attach_turret_r/l model-space Z = 3.2761848 m.
  The saved authored retarget target is Z = 7.4698 m. Protected attach_driver
  remains native while the separate accepted seat implementation compensates
  its visual pilot. The pure source `at_init_s2c_plan` explicitly protects
  nonweighted functional sockets; `at_evaluate_s2c_pair` scatters skin bones.
- All eight selected child UNITs have exactly native model-space joint matrices
  against supported 25480438 assets: turret 08f6089289c83d22; autocannon left
  e5f64dcc3bfe9dd1/right ff9878576a4c543b; missile launcher 824b7e0c4c879eb5;
  flamethrower 0736bee2d6328726; anti-tank cannon 17c5d12d8d5dee2c;
  shield 65489809a8181b96; flak cannon df51fe8d62f294be. Geometry changes in
  these resources do not establish changes to their functional muzzle frames.
- Native wreck UNIT 8cc7dc99dd5c9a87 (27 nodes, native provider
  03fbef05fbf99b12) has no override in the selected export. This identifies a
  concrete destruction asset to trace; it does not prove that every observed
  flying debris piece comes from that unit. Body debris nodes and their
  destruction spawning/attachment routes remain separate possibilities.
- Three alternate body identities are absent from the saved native index;
  they were marked unknown rather than silently mapped to Patriot. The first
  exploratory comparison stopped on that absence; its error is retained in
  initial-audit-error.txt. No comparison result was accepted for those identities.

**Decision:** the native functional frames are a supported explanation to test
for the low beam, not sufficient justification to apply a guessed +4.19 m
muzzle offset. A safe authored repair needs the active walker variant and weapon
child, its actual parent attachment and aim transform, and a visible muzzle-tip
reference at neutral and elevated aim. Destruction needs the spawned wreck/debris
identity and a before/after view. Root can collect these with existing supported
QA surfaces; no new hook or native binary investigation is requested. If a child
muzzle compensator is selected, it must preserve seat/physics and demonstrate
both aim positions. G30 remains open; no speculative candidate was produced.

## G31 Lambda source reproducibility correction

The existing Lambda builder documents real source repairs: +2.68 m hull/wing
placement, coherent hinge/bind/animation changes, finite additive clips,
19/5-bone compact skins, and bounds corrections. Its default native input still
pointed at the moving Steam install while using the fixed 25480438 index. That
is a concrete rebuild hazard: current Steam bundles hash differs from supported
HellForge data. `tools/empire-forge/build_lambda_r55.py` now shares the existing
supported catalogue guard, defaults to D:/HellForge/game/data, accepts
`--native-data` with the legacy `--steam-data` alias, verifies before importing
legacy readers or writing files, and includes the input hash in build reports.

Four focused checks pass in `lambda-supported-build-guard.json`: actual supported
catalogue reaches the reader boundary, current Steam catalogue rejects before
that boundary, missing catalogue rejects, and the default is the supported path.
The sentinel output directory remains absent. Saved reproducer:
`test-lambda-supported-build-guard.py` in the same QA root. No Lambda asset was
rebuilt; this does not establish engine animation or geometry acceptance.

G20 and G31 visual gates remain as recorded by the independent gate audit:
K-2SO eyes/arms/helmets/capes/seams need specific final visual evidence; Empire
run14 proves boarding/extraction functionality, not recognizable Lambda middle,
wing/ramp motion or pad alignment. No precise new K-2SO asset defect was identified
from the scoped historical notes, so no appearance edits were guessed.

## Next isolated Empire LEGO / G36 fixture (offline preparation only)

Root requested a concrete next-run plan. No game action or installed file was
changed. `empire-lego-g36-fixture-plan.json` under the QA root now records the
existing prepared Empire export, verified source choices, resource winners,
triplet mapping and LEGO garment proofs. Source is the existing
attachment-fix-1e65a9494efa4755bf674bf13dab7868 export, **lighter** profile r55,
not a newly copied full export. All144 selected files exist at expected sizes;
all48 MAIN archive hashes match prepared selection. The normal stage still
verifies every payload hash before staging. Current selected maximum patch is1047.

Candidate1100 contributes only P-19 UNIT3575aabc5f1f9326 and its two private
materials; it supersedes the P-19 UNIT in Empire patch1006. It changes no body,
seat, rig, controller, weapon damage or firing route. All three candidate files
are SHA-verified, total3,062,624 bytes. There is no installed1100 filename
collision. Other installed P-19 providers are the Clones/Commandos patch6 copies;
the existing prepared mode policy disables those overhaul packs when Empire
is selected. Mode companions, including the accepted AT-ST and LEGO writers,
must remain enabled by that policy. Recheck installed settings/collisions after
run52 cleanup because this is a read-only preparation snapshot.

The exact overlay manifest is
`D:/ClaudeWork/qa/v230-holistic/empire-lego-g36-overlay.json`, SHA256
`30ae627e473b4afbe0e508ff8070557533290b5697002021026757ebd01873b7`.
Use `holistic_qa.stage` with the existing `prepared-empire.json`,
`asset_overlay_directory=QA/lego-stud-blaster-candidate-v1`, that manifest path,
and its explicit hash. Root separately supplies its reviewed Chaos/localization
candidates. Do not pass this through the FRV1048-only argument or stage
mesh-world.json. The manifest records all three destination preimages as absent;
if that changes, preflight refuses and a new reviewed manifest is needed.

The new `asset_overlay.py` checks mode/build/base-manifest agreement, exact
triplet membership, each source hash/size, resource allowlist, order after all
selected patches, installed later patches, cross-mod filename collisions,
destination containment/duplicates and exact destination preimages **before any
backup/settings/output write**. It repeats source/preimage checks immediately
before the existing staging loop. That loop records a durable restoration
receipt after preserving any original and before copying each overlay file.
No new restoration mechanism was introduced. Five new focused tests plus
17 existing stage/evidence/backup checks pass (g36-overlay-tests.log), including
a temporary qa.stage/restore integration that observes receipt and backup before
copy and proves existing GPU restoration plus absent MAIN/stream removal.
Independent release-agent review is pending at this writing.

### Explicit LEGO selection, not an assumption

The selected export contains all18 Empire dynamic Compact LEGO garments with
expected scene-node counts. Every selected torso MAIN and GPU matches the
existing `yoda-torsos.json` asset pins. This is recorded per resource in the
fixture plan. A concrete ordinary armory choice is **DP-11 Champion of the People**,
kit0xE3AAA79D, with the matching helmet UNIT48e63f84996be394. Its LEGO torso is
A4443F91278A5C5F for brawny or088772986FCA2B13 for lean, both selected from1039.
Preserve the current body-type setting and accepted proportions. No new export
is needed. Select the armor/helmet normally and record actual kit/body/resource
and a close ship image before accepting a LEGO wearer. The old run14 terminal
frame shows a human-shaped Stormtrooper and is **not** proof of this LEGO choice.

### Small live acceptance sequence for root

1. After verified run52 cleanup, recheck preflight and required companion versions;
   stage with existing rollback handling. On ship, select the DP-11 LEGO kit and
   helmet, preserve body type, and capture recognizable minifigure proportions.
   If actual wearer is not LEGO, stop the LEGO acceptance branch there.
2. Select P-19 Redeemer through ordinary equipment UI. Supported route is item
   ED550938 (decimal3981773112), armoryType3, entity3575aabc5f1f9326. Record the
   selected item and ordinary Ready; verify actual secondary after landing.
   Its existing localized label may differ; identity takes precedence. Default
   route has no attachment references; avoid unreviewed customization variants.
3. In a quiet D1 location capture third-person idle/aim and near first-person aim:
   black megaphone silhouette, opaque glossy red gem and stud, both hands/grip,
   no intersections or disappearing geometry. Move/turn/aim up and down to check
   transitions and conservative culling in engine.
4. Fire a short burst at a visible surface, retaining a clip or consecutive
   frames around the shot. Require origin at the visible stud/muzzle, plausible
   hit placement, intact recoil and HUD ammo decrement. Native muzzle anchor is
   attach_muzzle at(0,0.2199694514,0.1103506833); offline packed tip agrees, but
   that is not live acceptance. Fire at least one partial-magazine reload, then
   empty/reload if safe; require no stuck animation or lost/floating geometry.
5. Swap primary/secondary and holster, then confirm the same LEGO body/weapon
   remains intact. Record PASS/FAIL/NOT_OBSERVED separately for selector, shader,
   silhouette, grip, muzzle, reload, swap and culling. A failed life or interrupted
   capture does not imply an asset defect. Stop when these observations are
   complete; avoid repeated mission loops to fill absent evidence.

G30 is compatible with the same Empire assets but **secondary** to G36; do not
expand the fixture before that acceptance. If time and ordinary gameplay permit,
call one named EXO-45/EXO-49 through its normal stratagem, record the actual unit
variant and existing child-resource observations, then capture neutral/elevated
aim with separate left/right firing windows and visible gun tips. Preserve and
recheck the raised pilot seat. For destruction, dismount and move clear before
ordinary gameplay destroys the empty walker; record a pre-destruction frame,
transition and aftermath with timestamps. Do not synthesize native destruction.
Standard host settings currently enable zero-delay corpse cleanup, so disappearance
is confounded unless root explicitly chooses a reversible cleanup-off fixture
and records those settings. Identify actual wreck/debris routes using existing
qualified observations only. If not available, save the visuals and mark that
identity unknown; no new hook or guessed corrective offset is proposed.

Overlay review follow-up: the independent reviewer reproduced a hash/parse race
in the first helper version. It now reads manifest bytes once and hashes/parses
those same bytes. Stage now uses the manifest's pinned candidate/preimage hashes
and revalidates source plus destination after the durable backup/receipt and
immediately before copy; final verification compares against the reviewed hash.
All28 combined overlay/independent-review/existing staging tests pass in the
updated g36-overlay-tests.log. Initial reviewer failure is retained in
gate-audit-asset-overlay-before.log. The source candidate and overlay manifest
hashes are unchanged. Current supported native bundles and P-19 MAIN/GPU were
also freshly read and verified against candidate pins; receipt is included in
the fixture plan. No native executable, new hook, live action or installed write
was involved.

Final overlay review passed: **24 unique tests** (5 overlay, 2 independent review,
12 backup reuse, 5 baseline). The earlier28 count included5 repeated imported
base tests and preceded the final additional review test; it is superseded.
The reviewer independently reproduced post-receipt source and target-preimage
mutations; both now refuse before copy, retaining originals/the external changed
preimage. Evidence: gate-audit-asset-overlay-final.log and the refreshed
g36-overlay-tests.log. Fixture plan marks independent staging review passed.
No real installation or gameplay action occurred.

## G20 K-2SO / G22 melee: scoped selected-dependency crosscheck

This pass follows the named historical symptoms, not a generic pack rescan.
The saved supported catalogue identifies K-2SO's B-27 Fortified Commando kit
as d2c578e1 with22 garment UNIT identities. The current dedicated-melee source
has six classes and explicit package lists: machete, stun-lance, saber,
stun-baton, hatchet and shovel. The audit follows those22 garment slots plus
six actual render UNITs through the current Empire r55 / Clones r26 manifests.
It reads bounded archive directories and only relevant UNIT/MATERIAL MAINs;
no shader instruction stream, runtime memory, hook or native executable is read.

Evidence/reproducer under D:/ClaudeWork/qa/v230-holistic:
`audit-k2-melee-dependencies.py`, `k2-melee-source-audit.log`,
`k2-melee-source-audit/report.json`, and `k2-optical-settings.json` in that
report directory. Existing manifest hashes and effective archive winners are
recorded. No game or source assets were modified.

**Complete selected MAIN coverage:** Empire lighter; Clonedivers full/lighter;
Commandos full/lighter. Each has48 selected MAIN archives available and verified
against its manifest SHA. All28 target UNITs resolve in these selections, with
zero missing draw thin-material mappings and zero dangling declared material,
texture, shader-parent, BONES, STATE_MACHINE or geometry-group references.
Clones/Commandos counterparts are checked as their selected variants; this is
not a claim that those modes should visually display K-2SO. The dependency
probe detects both deliberate in-memory removal controls (private material and
private texture), and restores its local selection map afterward.

**Explicit coverage gaps:** Empire full lacks34 selected MAIN sources in the
bounded existing caches; Empire reduced1024/reduced512/potato256 each lack35.
Clones/Commandos reduced1024 and reduced512 each lack32, and potato256 each
lacks33. Exact names/hashes are recorded. These are unavailable audit inputs,
not missing release files. Effective-winner closure is not claimed for them.
Default option sets were checked; all option permutations were not enumerated.
No multi-gigabyte export, download or broad disk scan was performed to fill gaps.

### K-2SO optics and rig evidence

Current Empire lighter selects the B-27 draw assets from the existing archive
set, including patch1039. Optical-bearing units8e6194f5100219c1 and
ca0c5a7994e97dac draw material602931f75369a56e from1039. It references the
character-emissive parent87da288c087e87e2 from1002; emissive_color (usage
c985395a) is texturefc6b5d1edcf6db47 from1039. All four bound textures are
selected. The authored child and parent both declare emissive_power,
basecoloremissive_intensity, emissive_color_contrast and emissive_color_power
as1.0, with resolution_setting3.0. These typed material declarations rule out
a missing parent/texture or zero emission multiplier in this selected variant.
They do not establish live brightness, eye geometry visibility or animated
body integrity. No missing external rig resource was reproduced. The older
96e81fc26d6d5e04 glow material from historical source tooling is not the current
selected eye draw, so changing that old identity would not be a justified fix.

### Melee residency distinction

All six classes' requested package identities exist in the supported catalogue,
and each actual native render UNIT provider is included in that class's explicit
request list. Stun-baton illustrates why entity and visual identity must remain
separate: source gameplay entity52cdbfbaca3cb397 correctly maps through the
saved supported CQC-30 item route (BE998808) to render UNITc5793b23852109f0 in
packagef3c65eaab75f1fc2. The first exploratory audit mistakenly treated the
entity as a UNIT; its error is retained in k2-melee-source-audit-initial-error.log.
The auditor was corrected to use the actual item route, not the product source.

Native material/texture dependencies outside the per-weapon explicit request
lists all have providers in18235e0c9ec0e636, named
packages/content/global_resources.package in the supported named catalogue.
Thus this pass finds no missing dedicated per-weapon archive. Actual global
and weapon package residency during outdoor spawn remains a live condition;
existence does not prove it. The prior early-preload/deferred-spawn fix is
unchanged. G22 still needs each class equipped and used outdoors and in a city,
with actual geometry/material visible. G20 still needs the named body/eyes,
limbs, seams and animation captures. No evidence-backed asset edit arose from
this source crosscheck, so accepted variants remain intact.

## Run52 D12 resistance label: narrow visual acceptance

Reviewed the saved17:25:41Z sector frame at
`harness-home/runs/20261130-104636-mods-hellforge/observations/run52-d12-sector.png`.
It displays **ENEMY RESISTANCE** beside **LOW (1.05%)**, with no empty `(%)`,
repeated grade or unexpanded placeholder. The selected Nar Haaska panel and
`12 - CLONE WARS` footer are visible. The run receipt pins localization0.2.3
SHA d63708fd9ffa62e0fd819ba82e3d7c7e9697b1cb78b042a7d3b5c76e5033389b.
Saved visual review: `run52-d12-resistance-visual-review.json`, image SHA
 d43c229a3996fa6d431190f2f888e7030746229522f326dedbe8a7e0fea854c2.
This accepts the repaired label/value presentation in this one Clones D12 panel;
it does not close other resistance grades, Empire strings, catalogue coverage
or D12 mission completion. No live action was taken for this review.

## FRV packager source fix and next live evidence card

`build-frv-hover-audio.py:package()` previously instantiated the shared
ClonesR26Builder with no native-source override. That builder defaults to the
moving Steam installation, while this audio candidate and index are pinned to
25480438. Its later bank-pin check would reject changed data, but the packaging
operation selected an inappropriate source and could fail needlessly.

The wrapper now defaults explicitly to D:/HellForge/game/data, verifies the
supported bundles catalogue before importing/constructing the shared builder,
and passes that directory explicitly. It accepts an explicit native_data
argument for a caller-owned equivalent pinned source. The shared Clones builder,
audio synthesis, sample set, routing and existing candidate remain unchanged.
Three test methods/four cases pass: supported source reaches the builder with
the exact explicit directory; missing and altered catalogue stop before the
builder/output; current newer Steam catalogue is rejected. All tests avoid a
real rebuild or installation. `frv-package-source-guard-tests.log` and
`frv-package-source-guard-review.json` retain results; the latter freshly verifies
all three existing bundle files against their original hashes.

`next-asset-live-evidence-card.json` is a blank, root-owned review card for the
already documented procedures. It separates native/hover audio across eight
states and reserves file/window/state-image/listening fields per state. Horn,
weapon, impact, destruction and an actually driven second vehicle are separate.
It also lists G36 LEGO/P-19 selector, grip, muzzle, both reloads, swap and culling
checks, plus optional G30 neutral/elevated aim, seat and destruction evidence.
Every entry is NOT_OBSERVED. No input automation or implied acceptance is added.
Reviewers must link actual artifacts and distinguish startup/exit events from
engine state; obstruction, death or masked audio ends that phase instead of
triggering repeated identical sweeps.

## G30 run59: static correction feasibility after observed low rocket effect

Run59's saved Patriot frame `observations/exosuits59-fire-right-d5d62c30/during-right.png` shows the rocket HUD at 13 and a bright white effect below the cabin near the lower-left leg. The side view `manual-qa/20261130T205710-f2a7b40ab31b/002.png` shows the full cabin and an upper forward barrel. These support the low-origin symptom, but the rear effect alone does not identify its exact attachment. The seven-frame early review is pinned in `Q/exosuits59-early-independent-review.json`, where Q is `D:/ClaudeWork/qa/v230-holistic`.

New offline evidence `Q/g30-static-transform-feasibility.json` and reproducible script `C:/Users/goode/Clonedivers-QA/g30_static_transform_feasibility.py` use only saved selected UNIT assets and existing source math. Seven native body matrices match the compiled source rig within 2e-6; 31 emitter/socket chains were read from the selected asset hierarchy. The body turret sockets are S2c slots 42/43, original joints 82/83, children of cockpit joint 66. Native Z is 3.2761848 m; authored Z is 7.469751838 m. The authored lateral position also changes from approximately +/-1.048 m to +/-2.389 m, so a Z-only lift is not a full rest correction. Patriot turret muzzle chain is 21→18→17→16→14→11→10→9→3→1→0 in UNIT 08f6089289c83d22. Missile muzzle_14 is 13→12→11→9→8→2→1→0 in UNIT 824b7e0c4c879eb5; the other missile sockets share the corresponding ancestry. These internal chains do not independently establish the game's active cross-UNIT attachment binding.

The exact rest-only socket local transform solves both authored positions at rest. It does not remain aligned under articulation: synthetic 10-degree X rotation of original boss joint 13 leaves a 0.4756 m discrepancy, and synthetic 20-degree rotation of cockpit-rotator joint 65 leaves 1.1834 m. These are analytical counterexamples using the actual source retarget formula, not claims that those exact poses occurred in the live session. Moving only a child emitter has the same unresolved parent-frame dependence; no arbitrary +4.19 m patch was produced.

The writer constraint is narrower than an overwrite claim: `at_evaluate_s2c_pair` copies the incoming graph and `at_scatter` updates only eight skin bones. Nonweighted turret socket inputs are preserved, not forcibly replaced with native constants. Therefore static asset edits are not proven to be overwritten. However the existing accepted body uses the retargeted cockpit while static socket inputs inherit the native articulated parent chain. A general correction requires an evidenced attachment/animation contract that follows that chain without altering the accepted seat, camera, geometry or proportions. The existing rig generator's external `delta/atst-pins.json` fallback path is absent; the checked-in generated header supplies the source math used here.

No packed candidate, runtime hook change, executable inspection, staging, or publication was performed. The simple static-rest correction is rejected by the offline transform checks; other static designs are not declared impossible, but their required cross-UNIT and animation contract remains unproved.

### G30 cross-UNIT follow-up: Patriot aliases and remaining animation contract

Retained authored-source metadata was found in `D:/ClaudeWork/workstreams-20261110/at-st-all-eight-cli-r4/results/retained-assembly-obligations.json`, carried from the earlier `film-scale-boundary-v1.json` entity-component audit. The original boundary JSON is absent from its named checkout/backup paths. This is historical component evidence, not a fresh active entity query. New `Q/g30-cross-unit-contract-review.json` pins that source and reconciles four mount records with the selected S2c body: 16 checks pass across node hash, parent, rest position and supported-native child MAIN hash.

| Variant / weapon | Child UNIT | Body original joint → S2c slot | Parent |
|---|---|---|---|
| Patriot right gun | `08f6089289c83d22` | 171 (`c3a75d38`) → 85 | turret_r 82 → slot42 |
| Patriot left rocket | `824b7e0c4c879eb5` | 190 (`43cd136d`) → 100 | turret_l 83 → slot43 |
| Emancipator left cannon | `e5f64dcc3bfe9dd1` | 83 (`200271aa`) → 43 | cockpit66 → slot32 |
| Emancipator right cannon | `ff9878576a4c543b` | 82 (`61d3e610`) → 42 | cockpit66 → slot32 |

All four selected attachment nodes are protected nonweighted slots. The Patriot aliases are 5 cm inward of their native turret parents, so directly treating its weapons as mounted to original82/83 loses a real attachment step. The retained child AttachableComponent has AffectScale=0, which does not alone establish composition order or inherited frame behavior. Current native child MAIN hashes match the historical native references for all four children; historical effective r46 rigs/physics differ from the current selection and are not used as current defect evidence.

The exact unresolved static contract is now: current entity mount component identity and child attachment offset/composition; animation-channel ownership for original171/190, their parent chain and each child aim/recoil/muzzle joint; and a supported asset representation that lets emitters follow the retargeted articulated visual socket while leaving accepted seat/camera, physics and body skin/bind data unchanged. Retained walking-clip JSON exists, but its 92-channel order depends on a separately named BONES source that is absent from the historical checkout path; three clips alone would not qualify current blend/additive/IK or child aim ownership anyway. No channel order was guessed.

Next discriminating static evidence is a supported current entity-component decode that verifies the four recorded component hashes and node bindings, followed by exact BONES/state/animation ownership for those alias/child chains. A candidate must then prove full parent→mount→child→muzzle transform agreement in articulated poses, not merely alter stored rest positions. No asset builder fix is justified by the currently retained contract, and no new hook, native executable inspection, runtime write or packed candidate was attempted.

### G30 metadata recovery and final static-route conclusion

The earlier missing-file limitation is partially resolved. A bounded search of known project/workstream/backup roots recovered the official Filediver component snapshot under `D:/ClaudeWork/empire-forge/weapons-round2-astra/inputs/snapshot/` and its existing typed `Components` reader under that workstream's `tooling/audit-weapon-audio.py`. The two gzip payloads match the original boundary SHA256 pins exactly. The original `walker-next-film-boundary.py` source was recovered in `D:/ClaudeWork/backups/c-checkout-20261109-172437/files/tools/`; it was read, not executed. Its provenance explicitly distinguishes official decoded snapshots from encrypted installed globals. Reconstructing Unit/Attachable/Mount tables reproduces all four retained weapon mount/component hashes. No current encrypted-global or effective entity-delta decode is claimed.

The existing supported `tools/hd2-native-archives.py` reader recovered five small BONES resources directly from the build25480438 asset catalogue, whose bundles SHA256 was verified. These are preserved in `Q/g30-contract-recovery/`, with source/provider/payload pins in `report.json`; `C:/Users/goode/Clonedivers-QA/recover_g30_contract.py` is the read-only extraction provenance. Body BONES contains92 named channels; Patriot MG/rocket and Emancipator left/right children contain13/5/14/22. All four child BONES hashes match retained supported-native references. Three current native walking ANIMATION payload hashes exactly match the previously saved supported decoder output, so no additional decoder run was necessary.

The direct turret sockets original82/83 are current body animation channels88/87. All three verified decoded walking clips provide initial transforms for these channels, even when no changing keys are present. Thus changing only stored UNIT rest values cannot establish the evaluated socket result. Patriot alias joints171/190 are absent from the92-channel BONES order, but inherit those animated socket parents and the moving cockpit/boss chain. Their lack of a named channel does not prove freedom from procedural control, nor does it make a constant local correction follow the separately retargeted visual body. The earlier articulated counterexamples continue to reject the simple rest-only correction; no stronger model-to-runtime equivalence is asserted.

**Final conclusion:** metadata and channel ownership are now substantially recovered, but no safe asset-only correction is established. The remaining contract is current entity/delta semantics and evaluated attachment/animation composition, plus a documented asset representation that lets corrected emitters follow the articulated visual socket while preserving the accepted seat/camera, body geometry/proportions, skin/binds and unrelated controls. The recovered readers establish data fields and channel orders, not that production/evaluation contract. No speculative patch, new asset candidate, runtime writer/hook change, executable inspection, staging or input occurred. Run59's observed Patriot low flash remains a G30 failure; run60's daylight geometry and failed boarding add no Emancipator mounted muzzle acceptance. G30 remains open.

## Saved FRV capture timeline correction (2026-12-01)

Synthetic one-second PCM with a three-second device setup reproduced a false phase association: the analyzer included an image taken before the stream-open request and excluded the actual post-request image. `analyze-frv-audio-capture.py` now uses recorded `streamOpenRequestedUtc` when available and exposes the chosen anchor and measured setup interval. Legacy recordings retain the earlier anchor explicitly. Request time is not first-sample time: buffering latency and wall-clock drift remain unmeasured, and no listening or vehicle-state acceptance is inferred. Five focused tests passed (three new timeline methods and two affected recorder-status checks). Before/after/source hashes: `Q/frv-timeline-anchor-source-review.json`. No device or game was opened.

## Saved FRV audio hash/PCM consistency (2026-12-01)

A second synthetic test reproduced a distinct provenance defect: replacing a same-sized WAV during phase analysis left statistics from the old PCM paired with the new file hash. The analyzer now hashes and decodes the same captured byte buffer. Its SHA identifies those analyzed bytes, not a promise that the source path stays unchanged. One additional encoded WAV snapshot is retained in memory; recorder status and approximate timing semantics are unchanged. Six focused tests passed (one new replacement control plus five affected timeline/status controls). Evidence: `Q/frv-capture-snapshot-source-review.json`; no recording, listening, device or game action occurred.

Independent source review passed: `Q/frv-capture-snapshot-independent-peer-review.json` (SHA256 `a2b0eaf5b23f40c2be162821a7936562edf27bca87451f7cdfd8cb743d57db73`). It qualifies the saved-byte hash/statistics consistency correction only; no runtime audio acceptance. The original source review and before/after evidence remain unchanged.
