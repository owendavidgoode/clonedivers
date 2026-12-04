# G36 weapon / compact LEGO contact boundary

Run55 armory preview passes black/red appearance. Its world samples provide a
different result: the red stud and black weapon body are visible beside the
helmet during reload, while the exposed forward LEGO hand remains visibly empty
in aim, burst and the subsequent bright-background sky view. This is an aiming
visibility/contact failure, not merely a dark screenshot. World grip, muzzle
origin and reload contact remain unaccepted. Exact frame hashes and static
measurements are in `QA/g36-run55-world-source-review.json`.

## What the existing source proves

The authored stud tip center is exactly the native weapon's `attach_muzzle`
position `(0, 0.2199694514, 0.1103506833)` metres. Grip center Y equals native
`IK_right` Y `-0.0776777044`. The hand anchor Z `0.0097751804` lies inside the
grip's Z extent `[-0.0896493167, 0.0903506833]`; the anchor's lateral distance
from the20mm-radius grip axis is27.1mm. These measurements do not reveal a
head-sized static weapon translation. All native weapon rig/controller/anchor
matrices remain unchanged; the authored mesh is rigidly bound to native boss6.

The actual compact pose owner is `clonedivers.lego-compact-leaf-writer`, not
`empire-lego-yoda`. The latter handles read-only identity detection and audio.
`vpm-compat` retains the existing vendor implementation; its source does not
establish a compact-weapon attachment correction.

`compact_math.c` uses native rotation deltas but measures native translation
differences as `ignored_native_translation_max`. It reconstructs positions using
the authored compact hierarchy. `arm_policy` then builds nodes14..49 from compact
rest offsets and torso-sagittal shoulder rotation. It has no weapon-target input
or hand-to-weapon IK solve. The resulting graph changes apply to registered
garment aliases. The registry's current source admits registered garments under
a107-node human parent; the P-19 UNIT is not in `lego-garments.json` or the baked
garment identifiers.

These source facts support a possible separation between native weapon pose and
independently compacted visible hands. They do **not** measure the weapon's
actual world transform in run55 or prove that it is inside the helmet. No exact
runtime cause is claimed before the non-LEGO comparison.

## Run56 discriminator using ordinary equipment

The strongest saved comparison outfit is the run14 pair:

- B-22 Model Citizen armor `0xCB7E9736` / decimal3414071094.
- B-22 Model Citizen helmet `0xEC49526F` / decimal3964228207.
- Body0, preserved rather than changed through a setter.

The supported harness control catalogue maps these IDs unambiguously. The first
run14 inspect at `2026-11-28T23:00:24-06:00` records that pair, and
`20261128-224930-mods-hellforge/observations/empire-ship-before-combat.png` shows
a human-proportioned articulated Stormtrooper torso and arms. The armor is absent
from both Yoda torso identity registries; this is auxiliary identity evidence,
not the mechanism controlling pose. Current ordinary selection must still show
the exact IDs and a noncompact silhouette. Current B-22 display-name composition
was not established from the saved TEXT tables.

`QA/g36-run56-outfit-source-plan.json` records the inspect, image/catalog pins and
limits. Keep the same v2 weapon and code fixture. If ordinary aim/reload with
this wearer succeeds, record that narrower weapon result and retain the LEGO
contact interaction as open. A failed comparison means the weapon's own world
render/animation path remains suspect. Neither outcome retrospectively accepts
run55 contact.

## Fix boundary

A possible mathematical visual correction would relate a compact hand frame to
the corresponding native hand frame, then apply that relation to the weapon's
existing visual frame. The current code does not provide a qualified weapon
target route or a demonstrated common coordinate frame for that operation.
Registering a weapon as a garment without those contracts is not justified.

Do not implement a new target route, new native hooks, binary/dump investigation,
raw runtime writes, guessed constant weapon offsets or changes to accepted body
proportions. Existing restrictions on the previously stopped activity remain in
force. This document is source analysis and a future mathematical outline only.

The original G36 request asks for the classic megaphone/gem-stud weapon; it does
not explicitly require a compact LEGO wearer. A demonstrated normal-wearer pass
can therefore qualify a useful part of G36 while the compact interaction stays
open. G37 body/animation work must preserve the user's accepted proportions;
neither gate should be declared fully complete from the other one's evidence.
