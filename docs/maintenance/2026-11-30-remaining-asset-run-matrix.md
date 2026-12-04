# Remaining asset QA: shared-fixture matrix

## Current checkpoint - 2026-12-01: stopped for Carbon handoff after run74

Run74 passed only the sampled city Hatchet sequence: draw, short movement,
swing/follow-through, settled ready pose and return to P19. All 10 recorded tactical
samples showed 125 HP; this is not continuous safety, hit/damage, audio, fine grip,
all-LOD or mission-completion acceptance. Outdoor Hatchet run73 remains draw-only;
Machete/Lance city gaps and both Shovel terrain cases remain open.

Ordinary ship-menu Quit was observed. Forge recorded natural exit 0; eight original
installation files and both exact preference states were independently verified.
Historical harness `exit={}` / `clean:false` remains unchanged, so do not turn this
into a blanket clean classification. Cleanup: Q/gate-audit-run74-cleanup.json,
SHA3981d88969fc54785cc8487af47eb8280b94c0e878e3f4d51f7d619cdeb6614f.
World peer: Q/run74-hatchet-city-world-peer-review.json,
SHA082be932a25d4ee7550d1c425a564055c266a12299e82e510458f1fb3bbb0732.

After cleanup, rejected-tactical diagnostics and same-session final-result exit-code
collection were integrated. The 51 targeted canonical checks passed (6 manual,
40 lifecycle, 5 final-result); independent integration review is COMPLETE:
CQA/qa-reporting-source-update-independent-review.json,
SHAc09f5d877834bc289e94b70070209ac2d905ea4d329461805116b8dd851ba14e.
New manual source SHA6daa5d10a5f6b5d2ba88b483691736983a7913a83b56f769748af0b82e946245;
new session source SHA12dcb67f032c1379b0e89ae76d81ececba4ebdb87bfe8ae651939fadec515ed7.
These fixes do not infer the cause of exit or rewrite run73/74 historical receipts.

G36 shared view now exists locally: 144 baseline hardlinks plus three distinct v2
copies, 147 selected rows. Actual identity peer:
CQA/g36-shared-view-actual-independent-review.json,
SHAe7f217b68d1fd8d5c43d668f0cbd26abe53e7f396c757787da4ef1e634a6acf8.
The two whole dependency-pair overlays also exist locally at slot1049: six files,
6,536 bytes, exact two-resource allowlist and absent installed targets at this review.
Actual pair peer: CQA/g36-pair-overlay-actual-independent-review.json,
SHA9324a54891ebd48fde92e1ac32485668a9107f1f51f59fe931bc6de9fbe14e18.
Pair completion SHAdc29da4d522719348e59aa5d51f63fe991c9eecefc6e445146d9be7fafa9d2ce.
Neither view nor pairs have been staged or runtime-qualified. The draft runtime
adapters retain unset final bindings and require completed source/control-flow peer
review before any new case. No new runtime is authorized by this checkpoint.

User requested stopping here and handing off to Carbon. No deployment, release-pin
promotion or commit occurred. Native Linux remains Ethan's explicitly deferred
post-shipping validation with detailed same-run logs; it is not a passed gate.
CQA means C:/Users/goode/Clonedivers-QA; Q means CQA/qa/v230-holistic.
The dated sections below are historical and are superseded by this checkpoint.

## December 1, 18:02 UTC evidence update

Run73 Hatchet outdoor adds only visible P19 baseline and Hatchet draw. Movement
was refused before input while the saved tactical read reported the avatar still
spawning. Attack and swap-back remain unobserved; the respawn cause is unproved.
Independent cleanup verified all8 original installation files and both preference
states, with no game process remaining. The final natural exit0 is recorded by
Forge; the harness omitted its exit fields, so retain that reporting limitation.

Root outcome: CQA/qa/v230-holistic/run73-root-outcome.json,
SHA077f6a1bd505bbab6568951f62e0e971735f8f40b52d4fb40e3b0fb235001423.
Cleanup peer: Q/gate-audit-run73-cleanup.json,
SHAe21e1aea56bb224dfba9fbb46c8ae03bd1a64e836303947aa955dcf42c8cf1b0.
City74 is a separately prepared future case; no runtime acceptance is inherited.
Native Linux moves to Ethan's post-shipping validation with detailed logs per the
user's explicit plan; it remains unqualified until those results arrive.


Planning only; no staging, launch, input or live state writes by this review.
The full QA ledger remains authoritative. This matrix narrows the next observations;
it does not close gates or authorize running every row in one session.

Latest melee observations through run72: Machete outdoors (run62 `.6`),
Stun Lance outdoors (run64 `.7`) and Saber outdoors (run66 `.7`) have sampled
in-hand draw, short movement and attack-pose evidence. Lance and Saber also
returned to P19. City Machete run63 has draw only; movement refused before input.
City Lance run65 has draw/glow and short movement, with enemy/injury interrupting
attack qualification and no swap-back. Saber city run67 sampled daylit draw,
short movement, overhead swing/follow-through, settled ready and P19 return;
Run71 `.7` now supplies Baton outdoor shaft/blue-tip draw, retained short movement,
sampled overhead swing/low follow-through/ready and P19 return. Run72 `.7`
separately supplies the same narrow city sequence under orange haze/backlighting.
Hatchet and Shovel terrain pairs remain, along with Machete/Lance city gaps. Do not repeat accepted
outdoor samples or transfer them to other modes/tiers/lighting/LODs.
Run67 independent cleanup verifies8/8 installation originals and both exact
preference states; actual post-gameplay ship-menu Quit and backend natural exit0
are recorded in `gate-audit-run67-cleanup.json`. Run68 stopped unlaunched on
catalogue/committed-fixture mismatch; run69 received an unexpected posted WM_CLOSE
before Baton selection or Ready. Neither supplies Baton gameplay. Both restored
eight installation originals; preference files remained unchanged, with no
preference restoration action required. Run69 exit0 is not requested menu-Quit
acceptance, and its close sender remains unresolved. Run70 was unlaunched because
Steam was absent, then restored8; no new preference snapshot or choice occurred.
Run71 added a fresh supported startup-facts check before staging and completed
the narrow outdoor sequence. Root reported ordinary return/menu Quit and8/exact
preference restoration at00:53:27Z; `gate-audit-run71-cleanup.json` independently
verifies both the eight installation originals and exact preference states.
World evidence: `run71-stun-baton-outdoor-world-peer-review.json` and
`run72-stun-baton-city-world-peer-review.json`. Root reported eight installation
originals restored at01:13:34Z and exact preference restoration; independent run72
cleanup audit is pending and remains separate from visual acceptance.
G22/G38 remain open.

The G35 saved-audio analyzer now removes recorded device-setup delay using
stream-open-request time where present; synthetic checks only. Request time is
not first-sample time, and no FRV listening or vehicle-state gate is closed.
See `frv-timeline-anchor-source-review.json` for the before/after evidence.

Historical limits retained: run61 showed hover but neither physical click opened
the picker; no choice or mission Start occurred. Runs59/60 were restored7/7.
Run59 supplies Patriot delivery/boarding/movement and low rocket-flash evidence;
its machine-gun fire remains unestablished. Run60 supplies daylight Emancipator
body/two-leg views but missed the300-second first-board limit. Mounted Emancipator,
destruction/debris, fine seat/camera and full-tier gates remain open.

G36 has advanced since the historical run53 preview failure: the native-material
diagnostic restored visibility, and the v2 candidate rendered the intended black/red
selector and world appearance. Run55 still failed LEGO hand contact; run56 supplied
narrow B22 held/aim/fire/reload/swap evidence. The reproducible production builder is
prepared, not integrated or release-qualified. Do not repeat the old invisibility
diagnostic unchanged. Historical catalogue misses and failed fixtures remain failures.

| Priority / shared fixture | Gates and remaining observation | Pass / fail / stop boundary |
| --- | --- | --- |
| **G36 follow-up requires a justified grip correction** | G36/G03: LEGO hand contact/reload remains failed; B22 evidence is separate. G37 accepted proportions must be preserved. | Repeat the failed grip case only after a concrete scoped correction. Do not treat B22 success, selector visibility or production-byte reproducibility as LEGO grip acceptance. Current source investigation identifies the compact arm policy; no speculative body/weapon offset or new hook is approved by this matrix. |
| **G36 integration after qualification** | Preserve v2 black/red appearance and exact validated resources when assigning a production patch slot. | Existing reproducible builder checks remain saved. No integration, pin promotion or deployment before outstanding runtime qualification; historical run53/54 diagnostic states are superseded only for the visibility question. |
| **Empire D1 vehicle fixture: same armor, both exosuits** | G28/G29/G30: ordinary call/entry, front/side view, neutral/elevated aim, short fire, exit/re-entry; later actual destruction view. G17/G34 can share separately timed gun observations. | Both walkers have complete limbs/body; preserve the user-accepted raised seat/camera; muzzle effect and emitted rounds originate at the visible barrels through aim; wreck pieces remain coherent. Sent fire/counter increments alone fail to establish visible firing. Death/destruction can be NOT_OBSERVED, never fabricated. Repeat only unqualified tiers/states. |
| **Empire extraction opportunity, same vehicle mission** | G31: actual Lambda approach, complete center section, pad alignment, wings/ramp, boarding. G13/G14: opportunistic clearly identifiable sky/aircraft views. | Identity and animation need visible evidence. Prior Empire run14 proves boarding/extraction functionality, not complete Lambda appearance. If pursuing completion, require accepted Start/end, objective success, extracted participant and debrief; a pickup animation alone is insufficient. |
| **Dedicated FRV/audio fixture** | G35: stage the reviewed hover bank only while stopped. Same vehicle: startup, stationary idle, acceleration, moving coast, brake-to-zero, reverse, stationary return, exit/shutdown; second actually driven vehicle. Gun/horn/impact and destruction are separate preservation checks. | Timestamped ordinary input + visible state + completed WAV/metadata + actual listening must agree. Stop/review on obstruction, masking combat, death, control loss or incomplete recording. Nonzero PCM, low whole-mix correlation or a merely delivered second vehicle is not acceptance. Run53's native FRV baseline cannot qualify hover audio. |
| **Clones outdoor D1 support fixture** | G18: actual Rover pickup, close unobscured muzzle-to-hostile beam, signed target-health evidence with no player fire. G15/G17: AT-TE terrain contact/support, HMG/sentry/SEAF visible fire. G14/G34: separately timed actual aircraft/payload and weapon/orbital audio phases. | Identify target and support source; distinguish competing support damage. Root run52 pickup, kills and successful extraction do not prove beam damage. If no valid nearby target exists, record NOT_OBSERVED, rather than traverse indefinitely or infer absent enemies were killed. Schedule different audio/fire sources separately to avoid confounding. |
| **Remaining melee city gaps and Hatchet/Shovel pairs** | G22: sampled outdoor Machete62, Lance64 and Saber66 evidence retained. City Machete63 draw only; city Lance65 draw/move with interrupted attack. Saber city67 sampled draw/move/swing/ready/P19 return passes; Baton71/72 supply the sampled outdoor/city draw/move/swing/ready/P19 pair. Hatchet/Shovel each need outdoor and city; runs68–70 supplied no Baton world evidence. | Exact selected label/new pick-saved proof, in-hand model and short movement/attack with current terrain review. `.7` Space picker has sampled live acceptance; no active in-mission class switching. Preserve partial city limits and each run/package identity; no hit/stun/damage/audio/completion or cross-tier inference. |
| **Clones/Commandos armory + short outdoor/city pair** | G19/G20/G22/G03: Scorch/Fixer/Sev, parade helmet, K-2SO and remaining detached weapon details; ordinary move/reload, cape/seams/eyes, near/far/death where observed. Remaining melee cells are tracked separately above; avoid repeating the accepted run62 Machete outdoor sample. | Exact selected item and clear front/side/back evidence; no missing/popping/elongated parts or purple placeholder. Existing run16 full-tier stills/Sev motion are retained. They do not qualify every armor, death state or five tiers. Use an item×tier×state checklist and fill only missing cells. |
| **Encounter-dependent Empire/Clones outdoor fixture** | G21/G24/G27: identified MagnaGuard/Cyborg living→death transition, Gonk name/model/explosion, green turbolaser before/inside/after real bug cloud. G26 observed mixed enemy identities. | Visible identity before and after each event; coherent severed pieces/collision, no disappearing living unit; matching Gonk text/model/blast; beam stays green and visible. Do not count scheduled spawns, log counters or a scene without the required cloud/enemy. Source defaults do not establish runtime80:20 composition from a tiny sample. |
| **Ship/menu/audio pass after next necessary restart** | G01/G02/G05/G23/G32/G33/G44: final-mode ownership preservation, correct76s Venator movie/audio and skip/persistence, native-name descriptions, Death Star text/VO, removed obsolete picker, representative radio/proper-name/RC preview audio. | Correct actual mode and items; no lost owned tokens/unowned unlocks; no vanilla recruitment caption in Star Wars movie; other subtitles/Regular preserved. Reuse accepted intro/audio/caption/ownership evidence; repeat only final-candidate/mode gaps. G43 native page styling stays closed. |
| **LEGO death/audio and negative controls** | G37: actual death/breakup and Yoda-only cue, keeping body setting/proportions unchanged. G33 representative voice playback can share recorder setup. | Visible breakup state and audible cue tied to the correct wearer/event; no cue on unrelated character or ordinary movement/reload. Ship LEGO visibility alone does not qualify these. |
| **Real two-peer Empire greeting fixture — blocked** | G25 positive reciprocal greeting of two confirmed Stormtroopers, proximity/facing/cooldown; stim/reload/death/nonreciprocal/Clones negatives. | Correct Robot Chicken clip only for the qualified greeting. The disabled unqualified trigger is containment, not completion. Requires the missing response concerning canceled peer WFP/UAC setup; do not reopen it. |
| **Final transition/platform regression, not an asset microtest** | G06–G12/G38/G40/G41/G42: successful D11/D12 objectives/extraction; long/repeated sessions and native Linux/peer behavior; ordinary quit/relaunch; commando abandon→standard banner reset; remaining25-component VPM positive/negative cases. | Preserve all action and exact actual HUD stages; no successful D12 claim from run52's failed1-of3 flags. Native Linux/host migration needs its actual environment. Normal menu Quit, no stale runner/hidden fault and next launch are distinct from harness cleanup. No old long blind loop. |

Use PASS, FAIL and NOT_OBSERVED per subcase, with exact candidate/loadout/fixture,
image/audio timestamps and input receipts. A crash, accepted Mission/end, lost
control or trial budget stops further input; preserve partial evidence. Stage
changes only after ordinary stop and verified restoration, with a fresh receipt.

## Work that needs no new gameplay run

Already completed bank/resource/rig/readback checks should not be rerun unchanged.
Offline work can index saved audio by real state and listen, audit remaining
catalogue/localization coverage, compare existing asset/dependency contracts,
complete the item×tier×state evidence table, and prepare one isolated diagnostic
for an evidenced defect. Existing source tests, scheduling counters and software
renders cannot replace missing runtime observations.

User-dependent blockers are the unanswered canceled co-op setup question and
access to an actual native Linux/second-peer test environment if unavailable.
G39 doubled stratagems remains explicitly deferred; no clarification is needed
to finish the presently authorized asset work. No new approval question is
needed for ordinary local source review or the already authorized solo QA.

Sources: `2026-11-28-full-qa.md` gatesG01–G44;
`2026-11-30-gate-audit.md` per-gate evidence and run52 Start/end results;
`2026-11-30-assets-audio.md`; `2026-11-30-g36-live-render-review.md`;
`2026-11-30-vpm-coverage.md`; run53 equipment/mission amendment receipts.
This matrix preserves five accepted D1 completions and the failed D12 outcome;
it does not reinterpret objective-step counts as a difficulty-design change.
