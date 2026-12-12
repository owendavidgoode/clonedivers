# C06 offline garment checks

Run on a supplied local MAIN/GPU/stream cache with Python 3.11+ and NumPy. No game, account or installed profile is needed. The index maps lowercase SHA-256 to an absolute cache file path. The source directory is the retained Empire Forge project evidence tree containing clones/inventory.json, clones/verification/native-index-25480438.json and triage-r45/cape-contracts.json. Those three inputs are hash-pinned. The lab directory is the supplied clonedivers-lab project with results/lab-20261109-r2/full-kit-map.json and kit-probe.json. Keep reports in a private output directory.

~~~powershell
python -B tools/forge-lab/garment_tests.py
$catalogs = @('--clones','Clonedivers/Resources/hellforge-clones-r31.json',
              '--empire','Clonedivers/Resources/hellforge-empire-r60.json',
              '--index',"$out/index.json")
python -B tools/forge-lab/garment_audit.py @catalogs --source $source --lab $lab --out "$out/checks.json"
python -B tools/forge-lab/garment_geometry.py @catalogs --receipt "$out/checks.json" --out "$out/geometry.json"
# Use the staged camera 0.1.10 directory or later.
python -B tools/forge-lab/garment_camera.py "$out/checks.json" --header "$camera/src/pullback_pins.h" --out "$out/camera-cases.json"
~~~

## Scope and readback for build 25480438

| Check | r31 / r60 result | Boundary |
| --- | --- | --- |
| 488 unique MAINs, Clones, Commandos and Empire across five tiers | 15 selections. Each has 1,941 target UNIT identities. All nine stock, replacement and mixed enemy roster combinations per selection kept the same garment providers and Parade text. | Checks effective archive selection. Saved preferences and upgrade behavior need launcher tests. |
| 79 compact garments | 54 Clones and 25 Empire. Camera counts and writer IDs agree. All 316 mesh ordinals resolve their actual skin with the expected mesh node, map, inverse bind bits and palettes. Maximum source-rest times inverse-bind identity error 4.11e-8. | Current and previous render transforms during animation still need live review. |
| Geometry | 161 distinct verified GPU/stream companions. 850 mode/tier/UNIT combinations across 79 compact, four Commando, RE-1861, BFM-220 and 23 B-27 targets, each with four LOD descriptors. 27,919,296 index references including repeated selections. Maximum positive-weight sum error 0.000367. | Checks indexed position, palette, range and weight integrity. Does not simulate clipping, panning, cloth or dismemberment. |
| Named menu alternatives | In both Clone modes compare CE-35 affb955b, CM-10 b18b6c66 and SC-30 5aaf5d66 with their donors on each tier. The SC-30 alias 7fa29b61 resolves to the same UNIT. | Check GPU, named skin palettes, binds and material dependencies. Whole skeletons can differ. The separate DP-11 helmet ef6d2ad3 stays distinct from B-01 Boss despite the shared armor label. |
| Donor helmet IDs | Scorch b4027b70, Fixer 45d80a38, Sev c25abb74 and Boss df8e4ada resolve with nonempty LODs. | Sev shares the same host resource as an Empire compact helmet. Always scope compact detection by faction. |
| Historical selector data | Full map with 135 armor, 158 helmet and 118 cape selectors. The kit probe matches all 411 item IDs, types, archive IDs and name keys. The smaller occupancy inventory records only earlier replacements. RE-1861 helmet 677bee02 maps to b10f510b188438d4, separate from armor c71dbba4. | All armor selectors have drawable torso, hip, arm and leg coverage on both body types. RS-20 uses a combined lower body on Empire. Each helmet has at least one drawable piece with four or more nonempty descriptors. A count alone cannot establish that an LOD is active at a given distance. |
| Capes | Empire uses the stock medium and shock trooper UNITs and shared GeometryGroup. The pack supplies the BONES overrides from patches 1030 and 1000. Retained expected resource hashes match in all five tiers. The Foesmasher mask stays native and the Gilded Quill override remains selected. | The selector supplies the mask. The armor supplies the cape mesh. These source checks do not validate cloth motion. |
| K-2SO | B-27 helmet d11da85b and armor d2c578e1. Twelve armor UNITs draw geometry, ten have zero index counts at all four LODs in every tier. Both arm spans, both leg spans, shoulder, hip and chest geometry are present. | The ten empty donor slots are explicitly listed in garment_geometry.py. Keep them separate from visible pieces in reviews. Verify body shape and seams in motion. |

The earlier K-2SO source audit covered only the 22 body entries. Its light material 602931f75369a56e belongs to the chest. The separate helmet UNIT 748fd144e22d74f4 uses **96e81fc26d6d5e04** on both eye regions, with emissive texture 6530e6c286c6b7aa and shared parent 87da288c087e87e2. Both materials and the parent have four positive emission scalars. Across all 20 Empire LOD and tier combinations, the smallest eye group has 372 indices. The lowest per-side RGB channel mean sampled at indexed UV0 coordinates in stored DDS order is 214/255. This establishes authored geometry and texture coverage. Shader behavior and brightness in the game still need a visual check.

## Compact camera classification

The 0.1.10 candidate checks 20 distinct torso UNIT and node-count pairs against all 4,050 armor, body, mode and tier cases. The 190 compact cases each had six compact body pieces and exactly one compact torso. Six full-height Empire hip variants matched the old garment test in each tier, affecting both bodies on KDM-73 Dragoon, O-2 Heavy Operator and TG-122 Demo-Trooper. The torso criterion removes those 30 false positives and ignores standalone helmets. In-game framing after a live outfit change still needs verification.

## Mixed helmet check

The observed Empire lighter outfit combined DP-11 armor E3AAA79D, body 0, BFM-220 helmet 37C61642 and cape 4657CFB3. The helmet UNIT 3b695637fa81e193 remains high above the compact neck stud during pod entry and loadout. Check both body types with the same freely selected items, then repeat with the matching DP-11 helmet EF6D2AD3 as a control. Keep armor matching disabled. Observe the ship, loadout, ground, reload, crouch, sprint, distant teammate, death and reinforcement.

The BFM-220 lower rim starts at z 1.565. DP-11 lean and brawny torso studs end at z 1.493 in authored rest space. The matching helmet starts at z 1.220. The compact head pivot is at z 1.290 while the native head pivot is at z 1.691. Neither that pivot difference nor a screenshot gap is a safe universal offset. The leaf writer owns the compact garment outputs. It has no approved render mapping for the separate BFM-220 helmet or Foesmasher cloth. A player outfit ID alone cannot identify which helmet child belongs to a preview, remote player or retiring corpse. Do not reposition the shared player skeleton or force a helmet choice.
