# Offline audio packs for game build 25480438

Use Python 3.11 or newer. Put `vgmstream-cli` on PATH or set `VGMSTREAM_CLI` to its executable. Run from the repository root with an offline copy of the game's native archives and a matching native index. The tools do not install packs or publish assets.

## Inputs

The builder reads the r28, r29 and r58 catalogs in `Clonedivers/Resources`. Point `--packs` at the local donor archive tree containing these folders.

- `clones-r28-local03/full` contains the donor patch triplets.
- `clones-r29-local01` and `empire-r58-audio-base` contain the earlier `source-resolution.json` maps. Missing paths in those maps can be resolved from the blob roots.
- `empire-r57-local01/release-template/hellforge-empire-r57.json` describes the donor Empire banks.
- `--r46` points to the separate Empire r46 donor folder containing numbered patch triplets.

Supply additional `--blob-root` arguments for previous release assets, including the exact Empire reduced-tier streams, full and lighter visual assets, and any moved caches. Blobs may be named by SHA256 or by their original filenames. The builder requires a fresh output directory. Treat hardlinked files in the staged views as read-only.

## Example in PowerShell

```powershell
$packs = 'D:\QA\donors'
$out = 'D:\QA\audio-candidate'
$native = @('--native-data', 'D:\QA\native\data', '--native-index', 'D:\QA\native-index-25480438.json')
$roots = @('--blob-root', $packs, '--blob-root', 'D:\QA\release-cache')
python tools/test-hd2-bank-rebase.py
python tools/build-wwise-audio-packs.py @native @roots --packs $packs --r46 'D:\QA\empire-r46' --out $out
$clones = Join-Path $out 'clones-r30-local03'
$empire = Join-Path $out 'empire-r59-local03'
# Optional historical negative control. This r30 input must fail the current extraction voice gate.
python tools/verify-wwise-audibility.py @native @roots --blob-root $out `
  --catalog "$clones\release-template\hellforge-clones-r30.json" `
  --catalog "$empire\release-template\hellforge-empire-r59.json" `
  --staged-dir "$clones\full" --staged-dir "$clones\lighter" `
  --staged-dir "$empire\full" --staged-dir "$empire\lighter" `
  --peak-cache "$out\wem_peaks_cache.json" --out "$out\audibility-verification.json"
```

## Reading the results

`audio-repair-summary.json` records replacements, donor remaps and healed sounds. Each pack includes two staged views, an unsigned local catalog, a delta upload plan, and hash receipts. No upload is performed.

The staging folders retain catalog slot numbers so the files can be compared against older donors. Empire uses slots starting at 1000. Its `launcher/full` and `launcher/lighter` folders preserve the 1000-series slots and gaps because the launcher prunes Empire before numbering. Clones starts at zero and compacts selected slots. The historical r30 builder’s optional staged routing check now fails on the three known extraction calls. Apply the separate repair before expecting a passing result.

The gate checks the selected MAIN layouts, companion ranges and exact Wwise stream hashes for every combination. It shares event checks only across stacks with identical ordered audio bytes. Complete embedded media and winning mod streams are decoded at all sizes. A 16-bit peak of 2 or less is considered silent. The voice gate also rejects quiet replacements of at most 20 ms and peak at most 512 when the supported original lasts at least 350 ms. This catches a residual click with a nonzero peak. The optional peak cache is keyed by SHA256. Omit it for a fresh decode.

The checks cover playback routing, missing or silent events, active random and switch branches, codecs and prefetch bytes. Some unvoiced lines use the game's native recordings. A small number of missing Clone exertions use other available Clone exertions of similar duration. Event routing and sample amplitude cannot establish the in-game mix, timing or voice fit. Those still need a listening test.

## Restore missing extraction radio calls

The r30 Clones archives at slots 7, 15 and 28 override three distinct extraction-abort streams with one 5.19 ms clip. In both the Extraction Pilot and Shuttle Pilot banks each event has one active leaf. The r31 repair removes just those overrides at all five tiers. It preserves all payload offsets and bytes and changes only the resource counts, directory entries and dense ordinals. Unindexed bytes in the stream companions no longer own any route. No game recording is copied into the pack.

| Slot | Media ID | Original duration | Native stream key |
| --- | --- | --- | --- |
| 7 | 940432235 | 3.626 s | `d7f3656fab013e27` |
| 15 | 704616667 | 3.928 s | `d994832667085e8f` |
| 28 | 364682190 | 4.728 s | `3a56b668257659fc` |

Build against the exact LF r30 reference and complete local sources. The unsigned candidate and a private directory receipt are written under `r31`. These offline commands do not publish the URL targets in the catalog.

```powershell
python tools/repair-extraction-voices.py @native @roots --blob-root $out `
  --catalog Clonedivers/Resources/hellforge-clones-r30.json --out "$out\r31"
```

## Verify the installed selection logic

Use the pinned catalogs and the same local blobs used to build them. This requires the .NET 8 SDK, two fresh output locations and enough space for two full exports. The helper references the shared launcher code, enumerates 180 requests per pack and can export locally with downloads disabled. Reuse existing verified launcher exports by skipping the second invocation and pointing the two launcher arguments at their directories.

```powershell
$qa = 'D:\QA\audio-results'
$w = "$qa\build\bin\AudioSelectionWitness\debug\AudioSelectionWitness.dll"
dotnet build tools/forge-lab/AudioSelectionWitness.csproj --artifacts-path "$qa\build" -p:NuGetAudit=false
dotnet $w "$qa\selections.json"
python tools/empire-forge/build_eweb_visual.py @native @roots --blob-root $out `
  --catalog Clonedivers/Resources/hellforge-empire-r59.json --out "$qa\eweb"
dotnet $w --export commandos full "$qa\exports\commandos" mixed "$clones\full" "$out\r31\blobs"
dotnet $w --export empire full "$qa\exports\empire" mixed "$empire\full" "$qa\eweb\patch"
python tools/test-wwise-routes.py
python tools/verify-wwise-audibility.py @native @roots --blob-root $out --blob-root "$qa\eweb\patch" `
  --catalog Clonedivers/Resources/hellforge-clones-r31.json `
  --catalog Clonedivers/Resources/hellforge-empire-r60.json `
  --witness "$qa\selections.json" --allowlist tools/wwise-routing-wrapped-native-v1.json `
  --launcher-dir "$qa\exports\commandos" --launcher-dir "$qa\exports\empire" `
  --route-dir "$qa\routes" --peak-cache "$qa\peaks.json" --out "$qa\audit.json"
python tools/forge-lab/audit_pack_audio_content.py --audit "$qa\audit.json" `
  --peak-cache "$qa\peaks.json" --out "$qa\content" @roots --blob-root $out --blob-root "$qa\eweb\patch"
```

The builder above produces Empire r59. The pinned r60 adds a private visual delta at slot 1050 and retains the r59 audio baseline. Include all r59 texture dependencies in the roots for the visual builder. With complete consolidated roots the original `dotnet $w --exports CLONES_FULL EMPIRE_FULL OUTPUT_DIR` still works.

Use `--export MODE TIER OUTPUT_DIR OPTIONS ROOT...` to stage a single local soak in a fresh folder. Use `clonedivers`, `commandos` or `empire` and `full`, `lighter`, `reduced1024`, `reduced512` or `potato256`. Options are `default` for launcher defaults, `mixed` for all extras, `none` or a comma-separated subset of `aimpoints,droids,mixed-droids,covenant,mixed-covenant`. Include the base option with each mixed option. Supply complete roots for these tests, including the r31 changed MAINs and r60 delta under their respective roots.

```powershell
python tools/forge-lab/test_audio_selection_witness.py --witness $w `
  --clones "$qa\clones-cache" --empire "$qa\empire-cache" --output "$qa\tier-check"
```

The two physical exports cover the full mixed options in Commandos and Empire. Their receipts, file sets, MAIN and stream SHA256 values and GPU sizes are checked. The remaining requests use the catalog, byte-verified audio sources and independent launcher selection hashes. Keep the working directory and proof files available for the content audit.

The wrapped-native-v1 allowlist covers 15 reviewed routing proofs for build 25480438. Each invocation uses one Clones manifest and one Empire manifest. The r31 profile has six proofs, the r34 and r35 alternatives share six, and r60 has three. Each pair must match all 360 selectors, including every attached stream and every effective provider in order. A manifest from one profile cannot use a selector from the other. An identical route in a new catalog still needs independent review and explicit catalog approval. Route approval does not select a shipping version.

The classifier recognizes native recordings in complete supported WEMs, including external media and attached streams. It ignores a 16-byte Wwise hash and up to 16 bytes of zero-filled JUNK padding. It requires zero alignment bytes at odd chunk boundaries. It keeps gain, loop, cue and unknown chunks in order. Raw media hashes, stream references and prefetch matching still apply. The r31 and r60 classifier transition changed only audible leaf labels and derived duplicate-media labels. It preserved all raw providers, route ownership, event actions, bus paths and voice leaves. The r35 comparison to r31 changed only sound 824254370 on event 0x91cfe70a in a single embedded bank. Source 780946295 previously supplied a 223 ms native recording. The candidate uses a 200 ms custom sibling. The five matched primary variants are unchanged. The r34 visual variant produced identical audio proofs to r35.

The archived r30/r59 and r31/r60 flat allowlists refer to the previous classifier. To reproduce a historical comparison, use the verifier and tools from the same archived revision as its allowlist, along with the corresponding catalogs, build and witness. Retain original proofs and do not relabel them. The current verifier requires a format 2 allowlist and records its byte digest in the report. Compare the new proof files and the complete selector maps independently before accepting any change.

Each digest covers the ordered providers, winning banks, events and reachable sounds, media, stream owners, v154 bus overrides and silence classifications. New providers, changed winners, audible substitutions and missing selectors require review. Compare the compressed proofs before updating a baseline. Existing cross-bank IDs with different media or silence stay visible in the proof. They do not demonstrate runtime aliasing or authorize replacing silent siblings. External parents, bus gains, voice fit and actual output require separate review.

The content audit ties every selector to its movie and audio, FX-12 colors and materials, HMG aliases, archive voice labels and a compressed per-sound listening list. Archive labels precede runtime localization overrides. All listening rows begin pending. See [process-only evidence](forge-lab/AUDIO-QA.md).

For the private LEGO cue, use the [character mod offline build](../forge-mods/empire-lego-yoda/README.md) first. Keep the two SHA-named caches on the same volume as a fresh private results folder. The audit creates read-only-by-convention hardlinked archive views and stores a local copy of the reviewed WAV. Do not distribute these outputs.

```powershell
python tools/forge-lab/audit_character_audio.py --host "$privateBuild\yoda_test.exe" `
  --package "$privateOutput\empire-lego-yoda-0.2.4.zip" --witness "$qa\selections.json" `
  --clones "$qa\clones-cache" --empire "$qa\empire-cache" --out "$qa\character-check"
```
