# Capital-art / neutral02 review and deferred tier builds

## Independent packed-resource review

Reviewed the actual `clones-full-dec04-textured06-neutral02-view`, without building or staging. Metadata pins match its `view-receipt.json`; 150 files remain selected. All seven armor materials use the detailed hull shader `c6042e3403385d40`. Neutral material readback confirms equal RGB 0.42 in normal/damaged colors, opacity 0.15, and contact intensity 1. All five cross-triplet resource overlaps among patch_35 / patch_1102 / patch_1103 have byte-exact payloads. No structural closure blocker was found. Saved review: `C:/Users/goode/Clonedivers-QA/exports/dec04-art-closure-review.json`.

This is not visual acceptance. Full candidate view/pins were sent to the air owner for `dec04-visuals-02`; no live action occurred here.

## Actual visual gates before propagation

- Compare the new capitals with adjacent native textured ships in the same bridge lighting. Armor must retain gray/red/navy paint rather than the rejected solid-white clipping, show readable panel detail at ordinary viewing distance, and have believable shaded curvature. Reject obvious texture stretching, repeated checker-like artifacts, broken normals, black missing surfaces or oversized bloom. Small engine/window/VFX lights do not qualify broad self-emitting armor.
- View neutral02 outside and while mounted in third person. The structure must remain visible and mostly transparent, with neutral gray rather than a gold tint and without the previous bright foot/contact glow. This effects material does not restore the original armor paint texture. Confirm the changed material has not harmed the previously observed third-person aim sightline.
- HUD `.2` blocked-first-person fallback is a separate functional gate; a fallback to a clear third-person camera must not be reported as successful first-person cockpit placement.
- Vulture native flight, orientation, firing and death remain separate from these ship/material gates. It retains Illuminate AI/faction. A D1 run with no native flier does not qualify that trial.

## Exact five-tier commands — do not run before root's Full visual pass

**Not executed.** After root records a real Full Armored07 visual pass, reproduce Full into a fresh directory and require exact equality with the reviewed artifact before building the other four tiers. No existing candidate, baseline, installed pack, release manifest or blob is overwritten. Each source tier already exists under `clones-r26-v8/built`; streamed tiers use 64-byte alignment. These commands build only patch_35 triplets and receipts, not a deployment or a published catalog.

```powershell
Set-Location -LiteralPath D:/ClaudeWork/clonedivers-dev
$tierOutput = 'D:/ClaudeWork/swarm-packs/dec04-armored07-after-visual-pass-v1'
uv run tools/clonewars_v23/refine_skybox_candidate.py --source D:/ClaudeWork/swarm-packs/clones-r26-v8/built/full --stream-alignment 16 --textured-hull --output "$tierOutput/full"
if ($LASTEXITCODE -ne 0) { throw 'Full reproduction failed' }
$fullPins = @{
    '9ba626afa44a3aa3.patch_35' = '40a8ae7f5e42ebc0eb9b71224312228f374de00ca4e880a137eb250277618ecf'
    '9ba626afa44a3aa3.patch_35.stream' = '208a69a8312fcff1e3b9222707d75706624ada3b4c572f215f14f46c21abcddb'
    '9ba626afa44a3aa3.patch_35.gpu_resources' = '361d2370fc4e27fcd45289ad59fae16bd855844e23abd38358b0a588719a32d7'
}
foreach ($name in $fullPins.Keys) {
    $actual = (Get-FileHash -LiteralPath "$tierOutput/full/$name" -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $fullPins[$name]) { throw "Reviewed Full bytes differ: $name" }
}
foreach ($tier in @('lighter', 'reduced1024', 'reduced512', 'potato256')) {
    uv run tools/clonewars_v23/refine_skybox_candidate.py --source "D:/ClaudeWork/swarm-packs/clones-r26-v8/built/$tier" --stream-alignment 64 --textured-hull --output "$tierOutput/$tier"
    if ($LASTEXITCODE -ne 0) { throw "Tier build failed: $tier" }
}
```

An existing output directory is refused by the builder. If Full differs or any check fails, stop and investigate; do not replace the reviewed pins. The panel textures are authored at 256×256 in every tier, within the smallest profile's size. Existing source texture payloads are inherited from the corresponding tier. Neutral02 uses the native transparent donor, but its eventual inclusion and cross-tier validation are separate from the ship-only commands. No unqualified diagnostic is automatically folded into a release.

## Existing Empire QA view

Usable existing prepared view: `C:/Users/goode/Clonedivers-QA/g36-shared-view-20261201/prepared.json`, SHA `f996f722a87ffb6d8a8d7c5bc1d1cd0cc620fcceb77d815aeedd95f772c09184`; output is its sibling `view` directory. It is **Empire / Lighter**, 147 files, including the unpublished local G36 patch_1048 triplet. All original 144 selection size/SHA pins exactly match `qa/v230-holistic/prepared-empire.json`; only 1048 is additional, and all selected files exist at their recorded sizes. This metadata/source-presence check did not rehash the whole baseline. Do not silently call it clean published r55 or Full.

The old prepared Empire file points to a missing `D:/Clonedivers-HellForge-cache/exports/attachment-fix-1e65...` output, so it is not directly stageable without a deliberate fresh view/path correction. The existing shared view preserves the detailed Imperial fleet and mode-specific friendly TIE assignments. Do not transplant Clone patch_35 or AT-TE material patch_1102 into Empire; Empire retains its AT-ST. Root should select whether the intentional local G36 overlay belongs in later Empire QA and use a mode-correct staging path; the Clones-only `stage_phase2` mode guard must remain intact.

## Actual textured06 bridge frame: material improvement, art gate still open

Inspected root's `.../harness-home/runs/20261204-010641-mods-hellforge/observations/visuals-window-forward.png`. The rejected broad solid-white armor is visibly reduced: the new capital masses now read as shaded gray/navy. Strong depth-of-field blur still obscures actual panel detail and curvature, so this is not a pass for material polish or ship art.

Several bright circular/oval blobs are consistent with defocused moving bolts and impact effects; this frame cannot identify every blob as a bridge/globe or fixed light. Source VFX remain unusually broad: bolt spindle length 96 m, diameter up to 11.6 m, emissive intensity 230; hull flash mesh spans 44 m. These can dominate the window as white bokeh even after hull emission is corrected. A sharp ordinary DOF-off view, preferably paired with one nearby-time frame, can distinguish moving effects from fixed ship lights without another game launch.

The toy-like silhouette concern has specific source support independent of blur: Lucrehulk uses a smooth radius-130 m sphere with complete circumferential blue/black paint bands; its annulus has a uniform elliptical tube profile with repeated blue bands wrapping the whole cross section. The command citadel is a ten-sided stacked lathe from Z 116 to 174 m plus two spires reaching Z 204 m. That combination can read as a pawn/lighthouse atop a toy ring. The textured hull shader is now the same family as the detailed ships, but its normal/AO/roughness texture is flat and fully rough; RGB panel paint alone provides no fine plate relief or roughness variation.

If those defects remain in the sharp frame, prioritize a lower structured command deck, localized naval paint panels, articulated deck/bevel masses around the annulus, and actual panel normal/roughness detail. Preserve the intended central core volume while improving its surrounding industrial structure. Fixed lights and VFX should be judged for smaller colored sources with less window-dominating bloom. No geometry/material changes, builds, inputs, or live calls were made for this assessment. The five-tier build gate remains closed.


## Actual Armored07 bridge frames — independent asset-owner review

Read-only inspection of both actual renderer screenshots in `C:/Users/goode/Clonedivers-QA/qa/v230-holistic/harness-home/runs/20261204-014641-mods-hellforge/observations/`: `armored-window-forward.png` and `armored-fleet-sharp.png`.

The distinct Armored07 authored features are visible: low nearly flush core caps rather than tall stacked citadels/spires, unbanded dark shaded central spheres, broad flattened plated annuli, short dark docking mouths rather than whole luminous caps, and smaller lights. This is consistent with the07 geometry; installed SHA identity must come from the staging receipt, not image inference. The previous striped chess-piece silhouette and broad glowing docking-mouth pills are visibly resolved in these views.

Remaining polish limitations visible here: the central spheres still have rather smooth/simple surfaces, ring deck segmentation is regular, and the nearby left Acclamator has paler/cleaner armor than the weathered native capital hulls. Its wedge and bridge silhouette are coherent, and some nearby native ships are also pale in this lighting; this is not sufficient to attribute all pale ships to the custom material. No obvious broad self-emission clipping, missing surfaces, inverted dark facets or oversized white docking lamps are visible. Native engine disks remain intentionally bright. This assessment does not qualify unseen rear views, all tiers, transit, other modes, or flight behavior.

Root owns final visual acceptance. **No tier build or installed write was performed for this review.** The command block above now targets07's exact Full pins; it is still gated on root's explicit recorded visual pass. The actual tested Full source view remains `C:/Users/goode/Clonedivers-QA/exports/clones-full-dec04-armored07-neutral02-view` with prepared SHA19169c2e1568da25a28cb58e032ccc1f7bbe688914095f786ac1bda47b95b295. Neutral02/Vulture/HUD behavior remains separate from capital-art acceptance. Clean released Empire144 view construction belongs to the air agent; no duplicate view was created here.

## Completed after root's Armored07 acceptance

The command gate above was satisfied by root's actual07 visual pass. Full exact reproduction and all5 tier candidate builds are now saved at `D:/ClaudeWork/swarm-packs/clones-r27-armored07`. Final contiguous144-file release views are in `release-contiguous/<tier>/prepared.json`; neutral02 is folded into original16 with exact material/shader/texture payloads and unchanged UNITs. Do not publish the earlier diagnostic147-file views or their1102 slot. Vulture1103 remains excluded.

Existing.NET10 now ran the native texture checker:12 strict exit0 streamed-tier checks;3 Full checks have only64-byte alignment warnings under the established16-byte Full convention, with no DDS/payload issues. Exact commands, original-baseline comparisons and results are saved in `native-texture-qualification.json`. Unpublished assets-only release manifest/upload templates live under `release-template/`; its receipt verifies all180 option/mode/tier combinations. Complete gameplay/release QA remains pending; no upload, install or publication was performed.
