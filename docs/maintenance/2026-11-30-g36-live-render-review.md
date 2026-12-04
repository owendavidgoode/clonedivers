# G36 run53 live render failure — source review

Root's ordinary armory screenshot
`D:/ClaudeWork/qa/v230-holistic/harness-home/runs/20261130-121815-mods-hellforge/observations/run53-stud-blaster-preview.png`
was viewed. Selected secondary title is **DC-17 RAPID BLASTER PISTOL**, with
`(Replaces P-19 Redeemer)` in its description. Both the selected grid tile and
large weapon preview lack a recognizable weapon; a thin vertical line is visible
near the upper-right preview area. This is a failed preview gate. Prior software
mesh rendering and structural readback do not qualify the engine result.

The existing v1 artifact remains unchanged. Root separately owns equip/world
visibility checks to distinguish armory-specific from general rendering failure.
No stage, runtime read/write, native hook, executable inspection or shader
instruction analysis was performed for this source review.

## Retained-asset comparison

`C:/Users/goode/Clonedivers-QA/g36-render-contract-review.py` reads the cached
supported native UNIT/material assets and the existing v1 patch with the established
asset schema. Its JSON/log output is adjacent on C:. It records complete native
mesh headers/groups, candidate headers/groups, changed layout words, and named
material uniform declarations.

- Native P-19 has no external geometry group (header hash zero). Both original
  and candidate use the UNIT GPU geometry path; no external geometry-group
  override is missing from the candidate.
- Vertex declarations/strides are retained: position float3, packed normal,
  half UV channels, float rigid weight and four byte bone selectors. Updated
  layout words are only vertex/index counts, buffer lengths and GPU offsets.
  Native and candidate both use two-byte indices.
- Candidate local coordinates remain finite and small:
  minimum approximately `(-.050, -.187, -.134)`, maximum `(.050, .131, .116)` metres.
  Native mesh4 box is approximately `(-.028, -.166, -.103)` to
  `(.028, .166, .105)`. This comparison does not indicate an offscreen-scale
  authoring error. The unchanged shared mesh frame translates by approximately
  `(-.000003, .089250, .044145)` metres.
- Joint tables/controllers and original boss bind remain exact; the skin palette
  remap structure agrees with retained Filediver source and the established
  Lambda compact-skin builder. Rigid float weight=1 is a documented decoder
  format, not a four-float field accidentally packed short.
- Mesh render fields, transform/AABB transform index28, layout indices and native
  LOD selections remain retained. Earlier readback independently confirms full
  draw spans, finite expanded culling boxes and identical LOD topology. These
  structural checks do not prove shader compatibility.
- Native P-19 materials use its existing textured weapon shader parent
  `2659a0b89d51d5a8`. Candidate visible draws instead use two private clones of
  `content/art_shared/base_shaders/base_placeholder` (`70cd11d0bb7dbd9e`). That
  material has no textures/parent and named metallic, roughness, resolution,
  base_color and prevent_terrain_deformation variables. Candidate edits only
  the intended PBR factors. Native shader bytes were copied opaquely, not
  interpreted. A skinned game rendering/residency contract for this substitution
  has not been established by the software preview.

No single correction is validated yet. Root has been offered a controlled
diagnostic variant preserving the authored geometry/rig while restoring native
P-19 material IDs. Such a variant would isolate the material path at a later
authorized observation; it would not establish final black/red appearance or
count as a fixed candidate without live evidence. No speculative material/rig
change was staged during the active run.

## Separate native-material diagnostic prepared

Root authorized the controlled material experiment. Builder:
`tools/build-lego-stud-blaster-material-diagnostic.py`. Output:
`D:/ClaudeWork/qa/v230-holistic/lego-stud-blaster-native-material-diagnostic-v1`
(the QA path now resolves to C:).

This is **DIAGNOSTIC_ONLY_NOT_ACCEPTED**, not a corrected final asset. It restores
the original native material-map pointer and native material keys on the five
visible meshes: exactly six UNIT MAIN edit spans, saved with before/after bytes
in `diagnostic-report.json`. Native material slot order is retained. All other
UNIT MAIN bytes, authored geometry GPU bytes, skin palettes and rig are exact v1.
The archive contains only the P-19 UNIT, so the private placeholder shaders are
not included; native materials remain supplied by normal game dependencies.
Unused old map bytes remain unreferenced in the retained UNIT suffix to keep the
diff minimal. No geometry, UV, transform, culling or material-color changes are
mixed into this experiment.

| File | Bytes | SHA256 |
| --- | ---: | --- |
| `9ba626afa44a3aa3.patch_1101` | 14780 | `af202130b6ac3c5482ed3790db6014dcd9eee73f6529e523973f4f519beda861` |
| `9ba626afa44a3aa3.patch_1101.gpu_resources` | 110832 | `2782a4e315d83d5ef8fce8504fd2187031acb9ef408d1adc683883462d1ed9ae` |
| `9ba626afa44a3aa3.patch_1101.stream` | 0 | `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855` |

`overlay.json` SHA256:
`b10738e1a9fb7596e55c0f6270a9217bc70695b2c6ecec1e02262d5526b069ea`.
It pins Empire/lighter r55's manifest and the one-UNIT resource allowlist. Expected
preimages are absent; root must recheck those through ordinary staging preflight
after cleanup. The new filename does not overwrite current staged patch1100.

Offline checks passed: pinned v1/native inputs, existing independent v1 geometry
readback, exact inverse of all six edits recovering v1 UNIT bytes, native material
map equality, `unit_safe`, archive directory and full resource roundtrip. The
generic overlay planner also passed against an empty temporary mode directory;
it did not inspect or mutate the installed mode. Logs:
`C:/Users/goode/Clonedivers-QA/g36-material-diagnostic-build.log` and
`g36-material-diagnostic-preflight.log`.

Interpretation must remain narrow: visible geometry with this diagnostic would
implicate the substituted material/shader/dependency path, but would not establish
which mechanism failed or accept final black/red styling. Continued invisibility
would leave the cause unresolved. A native material's color/opacity on the
authored surfaces is not an authored final appearance. Root owns any later live
staging, observation and rollback; the active candidate was left unchanged.

## Run53 world evidence: rendering failed

Independently viewed `weapon53-175e4ae6ce/aimed-after-fire.png` and `reload.png` in the same run observations. Both show the LEGO wearer with empty hands and no recognizable authored stud-blaster mesh. Root reports ordinary 0.5-second firing and reload before these captures. This corroborates the blank selected P-19 tile/large preview: candidate v1 **fails live rendering**, despite passing offline structural checks.

These frames do not accept grip alignment, muzzle origin, reload geometry, final color, or mission completion. The precise cause remains unresolved. Frame SHA256s and narrow findings are saved in `QA/g36-run53-world-render-review.json`. Run54 remains a separate native-material diagnostic, with preview-first ship review and no automatic mission selection or launch.
