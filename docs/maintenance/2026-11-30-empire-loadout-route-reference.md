# Ordinary loadout reference and shared source contracts

Source-only reconciliation for build25480438, Empire r55 and Clones r26. No
downloads, cache changes, staging, input or runtime calls. These identities
guide ordinary selection; they do not establish UI ordering or runtime passes.

| Target | Native host and selected item ID | Current Empire label / selection check |
| --- | --- | --- |
| K-2SO torso | B-27 Fortified Commando, `d2c578e1` | K-2SO; confirm actual armor ID after ordinary selection |
| K-2SO helmet | B-27 Fortified Commando, `d11da85b` | Confirm actual helmet ID separately |
| Requested parade helmet | RE-1861 Parade Commander, `677bee02` | ISB Tactical Officer; native citation identifies RE-1861 |
| Parade torso counterpart | RE-1861 Parade Commander, `c71dbba4` | ISB Tactical Officer; not a substitute for selecting the helmet category |

Use the ordinary armory armor/helmet category, inspect the visible title and
native citation, then record actual equipped IDs and a screenshot. Catalogue
position is not a reliable arrow count. The parade display name resolves through
TEXT key `a270ca6e`; its current description explicitly cites RE-1861. Older
inventory labels saying the native name is unchanged are superseded by the
selected Empire TEXT plus curated localization.

| Dedicated class | Exact picker label | Native item ID | Render UNIT |
| --- | --- | --- | --- |
| machete | CQC-42 MACHETE | `e604030b` | `792d5d2a340fd6e6` |
| stun-lance | CQC-19 STUN LANCE | `96162f54` | `e3b6aedd07fcb464` |
| saber | CQC-2 SABER | `f4f0eb9b` | `fcd8a6e67eac635a` |
| stun-baton | CQC-30 STUN BATON | `be998808` | `c5793b23852109f0` |
| hatchet | CQC-5 COMBAT HATCHET | `57282cec` | `75816077c139c850` |
| shovel | CQC-72 ENTRENCHMENT TOOL | `f662d295` | `e85e623f93f96fb3` |

The ordinary premission player-card **MELEE:** box opens the dedicated picker.
Click that visible box, use W/S to move its highlight and Space to select the
visible label. Source list order is the table above followed by none, but the
initial highlight follows the existing selection/mouse: do not send a blind
fixed count. In mission, the bound secondary key (default2) draws the secondary;
tap it again while drawn to toggle pistol/extra melee. Record actual class and
visible use. No configuration-file edits are needed for this route.

The picker deliberately uses native CQC labels; no verified replacement label
is assigned to these six here. The baton entity `52cdbfbaca3cb397` is distinct
from its render UNIT. Shovel is armoryType2 in the saved route with no retained
backend item row; the other five are type3. Do not assume all six appear in the
ordinary secondary armory category merely because the dedicated picker supports
them.

## What can share source verification

The saved dependency audit has complete selected-MAIN inputs only for
Empire/lighter, Clones/full+lighter and Commandos/full+lighter. The focused
readback in `2026-11-30-item-tier-contract-readback.json` establishes:

- Clones full versus lighter: all28 checked UNIT identities have identical
  MAIN/STREAM/GPU payloads for selected resources, or the exact same native
  provider identity for native resources; all10 unique draw MATERIAL MAIN
  identities likewise match by bytes or exact native provider.
- Commandos full versus lighter: the same28 UNIT/10 MATERIAL result.
- All six melee UNIT MAIN hashes and recorded material/binding contracts match
  across the five complete selections. Their UNIT and draw materials resolve
  to native fallback, not replacement geometry in those selections.

These28 UNITs are the existing22 garment identities plus six melee hosts; they
are not every armor in the game. Texture payloads were not all compared in the
UNIT/MATERIAL check. Thus it supports reusing source geometry/material review,
not calling the complete archives identical or all tier changes texture-only.
The selected patch1039 (Empire) and patch47 (Clones) archive MAIN hashes vary by
tier; each has equal reduced1024/reduced512 GPU archive hashes, but that alone
does not prove per-item effective geometry or residency. Reduced-tier selected
MAIN inputs remain incomplete in this scoped cache audit. No five-tier byte
identity assertion is warranted. Runtime item×tier×state cells stay separate.

## G22 thin/blank melee and the G36 material lead

Root observed lower melee tiles thin/blank in run54's focused preview. The source
comparison does **not** show the failed G36 v1 untextured base_placeholder
`70cd11d0bb7dbd9e` contract on these six melee hosts:

| Host body material | Parent | Texture bindings |
| --- | --- | ---: |
| Machete `499c9273ce496cdd` | `2659a0b89d51d5a8` | 10 |
| Lance `237e3c9619ed4f21` | `6b9f33361b025760` | 13 |
| Saber `63c2ccfbd0eb1a18` | `6b9f33361b025760` | 13 |
| Baton `afcfcf62f79c87a3` | `6b9f33361b025760` | 13 |
| Hatchet `5b28986490765a79` | `6b9f33361b025760` | 13 |
| Shovel `f14680c0d17a349a` | `6b9f33361b025760` | 13 |

The five13-binding materials share usage `05a27dd5` referencing
`content/art_shared/textures/black_all_channels_dummy.texture`, identity
`f37a4e756300ab32`. Empire/lighter resolves this texture from patch1018. Bounded
readback against its supported native provider found **no changed fields or
payload bytes**: MAIN340 bytes, STREAM0, GPU4, all identical. Exact SHA evidence
is in `2026-11-30-melee-shared-texture-readback.json`. This excludes an altered
payload at that shared binding as the demonstrated explanation. Packaging or
residency is still a hypothesis, not an established defect. No material fix is
justified from these observations alone; capture one exact class's ordinary
equip/use and current scene before multiplying tests across all30 tier cells.

## Scoped evidence

- `D:/ClaudeWork/empire-forge/clones/inventory.json` and harness
  `agent/control-catalog-25480438.json`: armor/helmet identity and category.
- `D:/ClaudeWork/empire-forge/weapons-round2-astra/item-routes.json`: six native
  item/entity/render routes; its `inputs/snapshot/all-native.txt` names textures.
- `forge-mods/dedicated-melee-slot/picker/src/melee_picker.lua` and README:
  exact visible labels, ordinary picker controls and secondary toggle.
- Selected Empire TEXT patch1042 in canonical export
  `C:/Users/goode/Clonedivers-QA/export-cache/exports/attachment-fix-1e65a9494efa4755bf674bf13dab7868`,
  merged with `forge-mods/starwars-localization/src/sw_curated_overrides.h`.
- `D:/ClaudeWork/qa/v230-holistic/k2-melee-source-audit/report.json`: scoped
  effective providers, native material parents and binding contracts.
- Run54 root witness:
  `harness-home/runs/20261130-124551-mods-hellforge/observations/run54-native-material-focused-preview.png`.
  G36 native-material geometry preview was positive; no world/grip/reload or
  final-color acceptance is transferred from that diagnostic.
