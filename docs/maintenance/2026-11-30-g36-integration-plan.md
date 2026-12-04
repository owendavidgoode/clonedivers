# G36 local assembly and remaining runtime gates

2026-12-01 source integration update: the new local JSON assembler preserves
all678 baseline r55 rows and all other metadata/policy/version, adding only six
rows for two mutually exclusive filenames of the same reviewed v2 triplet.
Independent receipt: `C:/Users/goode/Clonedivers-QA/g36-local-assembly-independent-peer-review.json`,
SHA `830372c9c90d931e29760d02876ebf8e52b245992de7f6afb543ba0b3197d283`.
The saved11 focused controls and180 selection smoke passed; the peer read their
results and independently compared actual JSON/payload hashes without rebuilding
or repeating those tests. This is local assembly evidence, not runtime approval.

Run55's P-19 tile/large preview passed black body/red-stud appearance, but its
LEGO world grip failed: the forward hand was empty while aiming, and the weapon
appeared near the helmet during reload. Run56's B22/body0 comparison narrowly
passed world visibility, gross hand association, front firing effect, partial
and empty reload visibility and swap redraw. Fine hand contact, actual-distance
LOD/culling and LEGO contact remain unaccepted. These distinctions are preserved
in Q/g36-run55-world-source-review.json and Q/g36-run56-world-independent-review.json.
No staging, upload, localization edit, historical manifest change or release-pin
promotion occurred during this source assembly/review.

## Production asset placement

The approved payload, if the remaining world checks pass, is the five-resource
triplet in `QA/lego-stud-blaster-candidate-v2`. Preserve its resource bytes and
private identifiers. Do not ship failed v1/patch1100 or gray diagnostic1101.

QA slot1102 is deliberately isolated. The historical validator in
`tools/empire-forge/stage_and_verify_r55.py` remains unchanged and pinned. Its
contiguity rule exposed a real limitation of the earlier proposed global1048
append: no-droids selections end1043, while droids/mixed-droids end1047.
The first actual global-slot smoke refused before output; its failed record is
retained. A global maximum+1 is therefore not valid for every selection.

NEW `tools/empire-forge/assemble_stud_blaster_candidate.py` derives the next slot
from the pinned validator's actual option enumeration. The reviewed r55 local
candidate uses1044 with `unlessOption:droids` and1048 with `option:droids`.
Both branches reference identical MAIN/stream/GPU hashes. They are complementary,
so each selection receives exactly one triplet. Mixed-droids includes droids
and selects1048. This intentionally allows filenames also used by inactive
baseline variants; duplicate **active** names still fail the validator.
Recompute bindings against any later combined accepted asset set, including
FRV additions, rather than carrying these slots forward without verification.

Each branch has `modes:["empire"]` and no texture-tier restriction; the only new
option predicate selects its correct contiguous filename. The empty stream has
size0, empty URL and SHA256 of empty bytes (`e3b0c442...b855`), not an absent hash.
The local candidate uses deliberately unuploaded `example.invalid` URLs for the
two nonempty payloads. It is not an installable published catalog.
The saved validator checks five texture profiles x36 option sets =180 selections.
Resource override/dependency closure remains separate; these checks do not
qualify tier-specific visuals or other game modes.

Actual local artifacts: `C:/Users/goode/Clonedivers-QA/g36-local-json-candidate-20261201/candidate.json`
SHA `8f3ea74d90df99704ecf7b8f8d2e05a8c766d968a6eba63627ae82c48f3437c4`,
report SHA `7de6c59113c51f06c5a5a821a5bb722b2f160ced8542470a66cb369d1141bdc8`.
Assembler SHA `de96f2f9fc24b3fcefc24d45e2f4ea613c8e0b3400a7443d6d71c3a85eed1f38`;
historical validator SHA `4e0d88aa71421efb0c0146e9917ffc60970511af7e297a8a49dcdb8e11df7064`.
The baseline remains SHA `c39cde4845eab07be5c0c952ed080bba0b601e8780efe2f6d7290c81815483ae`.

The release build should consume native supported-build inputs and authored
source directly, rather than depending on a QA directory or the failed v1
archive. Reuse the existing mesh generator and `build_unit`, restore native
draw keys, then apply the accepted two material-map replacements and private
native-compatible LUTs. Verify the resulting UNIT/MATERIAL/TEXTURE payloads
against the accepted v2 hashes before packaging. Retain the native bundle guard,
private-ID collision checks, geometry/rig inverse comparison, texture-format
guard, finite half-float/mip tests and dependency reports. No new shader path
or geometry change is needed for integration.

## Paired display-name mapping

The supported native/Empire/Clones TEXT snapshots identify four relevant IDs:

| String ID | Native | Current Empire | Proposed Empire |
| --- | --- | --- | --- |
| `0x80472E0C` | P-19 | DC-17 | LEGO |
| `0x0902C3F5` | Redeemer | Rapid Blaster Pistol | Stud Blaster |
| `0x54714B74` | REDEEMER | RAPID BLASTER PISTOL | STUD BLASTER |
| `0xAA49229B` | Fully automatic pistol description | Native description plus citation | A classic megaphone blaster with a red gem stud. Fully automatic, with an extremely high fire rate. (Replaces P-19 Redeemer) |

The current observed UI joins the designation and title into
`DC-17 RAPID BLASTER PISTOL`; the proposed paired text should read
`LEGO STUD BLASTER`. Keep the native citation in the description. Do not change
other DC-17 identifiers: those belong to other weapons. Preserve Clones'
`Auto Hand Blaster` strings because this mesh is currently Empire-only.

After asset acceptance, add these four IDs to the sorted
`kSwEmpireCuratedOverrides` in
`forge-mods/starwars-localization/src/sw_curated_overrides.h`, update its count,
and add focused topmost/merged-mode checks in
`tests/starwars_localization_test.c`. Preserve all existing formatting fixes.
Build a distinct0.2.4 candidate, retaining0.2.3. Do not pair the new names with
the older appearance pack: the final local release candidate must update its
asset catalog and required localization version together, then verify ordinary
focused UI title/citation and a Clones-mode unchanged-name control.

Evidence for the four string IDs is the saved supported-build tables at
`QA/localization-catalogue-supported-tables-20261130.json`; the preview provides
the current rendered composition. No hover-ID or new native introspection is
assumed.

## Remaining gates before release integration

Do not repeat the already accepted B22 gross visibility/reload/swap checks merely
because a local JSON candidate now exists. Remaining concrete observations are
fine hand contact, actual-distance LOD/culling and the still-failed LEGO hand fit;
death/breakup remains separate. No static bone offset or geometry correction is
justified by this assembly change. Preserve accepted LEGO proportions and native
weapon mechanics. Final resource/provider closure, paired localization, release
catalog/pin updates and deployment remain separate and unaccepted.
