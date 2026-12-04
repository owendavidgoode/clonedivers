# G36 v2: native-compatible black/red material candidate

Run54's ordinary focused P-19 armory preview shows the authored tapered barrel,
cylindrical grip and stud in both the tile and large preview. The native-material
diagnostic therefore passes **armory mesh visibility only**. Its gray metallic
appearance is not final, and no world, grip, muzzle or reload acceptance follows.
The saved frame is `harness-home/runs/20261130-124551-mods-hellforge/observations/run54-native-material-focused-preview.png`.

The separate v2 candidate uses that exact visible diagnostic UNIT geometry,
normals, UVs, skin palettes, rig, controllers, bounds and GPU bytes. Only two
8-byte material-map values change. Native draw keys remain intact. It adds two
private clones of native material `ddaa95e612f4468f`; each clone changes only its
8-byte `material_lut` texture binding. Both retain native shader parent
`2659a0b89d51d5a8` and every other material field and texture reference. No opaque
shader GPU bytes are edited or duplicated. Native resources are not overwritten.

The simpler native material has no direct base-color/roughness/metallic uniform.
Its color settings live in a 23×8 RGBA16_FLOAT lookup texture. The pinned
[ARoese Blender LUT editor](https://github.com/ARoese/Helldivers-2-IDMask-Edit/blob/13c916e1c80d2aab31a3f62fe117c60874571291/ops/lut/ui.py)
documents primary/detail color columns, roughness, detail normals, metallic and
gloss masks, emission, tint and camo controls. Its
[mode enumeration](https://github.com/ARoese/Helldivers-2-IDMask-Edit/blob/13c916e1c80d2aab31a3f62fe117c60874571291/ops/lut/enums.py)
identifies the disable-emission mode. Cached files and SHA256s are recorded in
`lego-stud-blaster-source/idmask-lut-source-pins.json`.

Both private LUTs retain the exact native DDS wrapper/header, dimensions, format
and five-mip storage size. All eight material rows use authored linear RGB:
black `(0.018, 0.020, 0.026)` / roughness control `0.30`, and red
`(0.80, 0.015, 0.025)` / roughness control `0.12`. Recorded changes intentionally
disable emission, detail normals, metallic/gloss mask contributions, tint
override and camo. Other fields are preserved, including incompletely understood
column16. The lower mips are regenerated with area filtering, including odd
widths. Material appearance remains a live acceptance question, particularly
because the authored mesh retains zero UV coordinates.

`tools/build-lego-stud-blaster-v2.py` produced
`QA/lego-stud-blaster-candidate-v2/9ba626afa44a3aa3.patch_1102` containing exactly
one UNIT, two private MATERIALs and two private TEXTUREs. Native dependency
evidence includes the root shader's default textures as well as the child
bindings and retained native shadow/material map entries. Only the selected
Empire export's archive directories were read for collision/provider checks.

| Artifact | SHA256 |
| --- | --- |
| MAIN | `0e586986dabfee0723f7dbd250bfe5ed708bf30c9cd1eb61bf7a02184c6cc0c5` |
| GPU | `527a864a5a0204c559dfccc1e22ce3e406fbc75ebb72782b91cf3fd3e451d0a2` |
| Stream, empty | `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855` |
| Overlay manifest | `fbcbd9d9a7b7527f51642d0fdfe4b0a6488b96b36eb37fc99c2b7190a37275b9` |

Full archive payload roundtrip, exact inverse UNIT comparison, native UNIT
preservation and indexed dependency/collision checks pass. Three focused tests
in `tools/test_lego_stud_v2.py` pass: all authored rows/finite mip payloads and
untouched channels; rejection of wrong format, stream, length and nonfinite
color; actual packed candidate comparison against the successful diagnostic and
native material/texture templates. Results are in
`C:/Users/goode/Clonedivers-QA/g36-v2-focused-tests.log`.

Status: **awaiting live color and world acceptance**, not released. Root owns
run55 preview-first staging and observations. Any later world test must separately
show the held weapon, grip, ordinary muzzle/fire and reload. Existing body/seat
proportions, localization and gameplay remain unchanged. No staging or live input
was performed while preparing v2.
