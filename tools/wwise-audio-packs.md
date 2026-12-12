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
python tools/verify-wwise-audibility.py @native @roots --blob-root $out `
  --catalog "$clones\release-template\hellforge-clones-r30.json" `
  --catalog "$empire\release-template\hellforge-empire-r59.json" `
  --staged-dir "$clones\full" --staged-dir "$clones\lighter" `
  --staged-dir "$empire\full" --staged-dir "$empire\lighter" `
  --peak-cache "$out\wem_peaks_cache.json" --out "$out\audibility-verification.json"
```

## Reading the results

`audio-repair-summary.json` records replacements, donor remaps and healed sounds. Each pack includes two staged views, an unsigned local catalog, a delta upload plan, and hash receipts. No upload is performed.

The staging folders retain catalog slot numbers so the files can be compared against older donors. Empire uses slots starting at 1000. Its `launcher/full` and `launcher/lighter` folders preserve the 1000-series slots and gaps because the launcher prunes Empire before numbering. Clones starts at zero and compacts selected slots. Pass `--audit-routing` to the builder to check staged launcher views and write route evidence.

The gate checks the selected MAIN layouts, companion ranges and exact Wwise stream hashes for every combination. It shares event checks only across stacks with identical ordered audio bytes. Complete embedded media and winning mod streams are decoded at all sizes. A 16-bit peak of 2 or less is considered silent. The optional peak cache is keyed by SHA256. Omit it for a fresh decode.

The checks cover playback routing, missing or silent events, active random and switch branches, codecs and prefetch bytes. Some unvoiced lines use the game's native recordings. A small number of missing Clone exertions use other available Clone exertions of similar duration. Event routing and sample amplitude cannot establish the in-game mix, timing or voice fit. Those still need a listening test.

## Verify the installed selection logic

Use the pinned catalogs and the same local blobs used to build them. This requires the .NET 8 SDK, two fresh output locations and enough space for two full exports. The helper references the shared launcher code, enumerates 180 requests per pack and can export locally with downloads disabled. Reuse existing verified launcher exports by skipping the second invocation and pointing the two launcher arguments at their directories.

```powershell
$qa = 'D:\QA\audio-results'
$w = "$qa\build\bin\AudioSelectionWitness\debug\AudioSelectionWitness.dll"
dotnet build tools/forge-lab/AudioSelectionWitness.csproj --artifacts-path "$qa\build" -p:NuGetAudit=false
dotnet $w "$qa\selections.json"
python tools/empire-forge/build_eweb_visual.py @native @roots --blob-root $out `
  --catalog Clonedivers/Resources/hellforge-empire-r59.json --out "$qa\eweb"
dotnet $w --export commandos full "$qa\exports\commandos" mixed "$clones\full"
dotnet $w --export empire full "$qa\exports\empire" mixed "$empire\full" "$qa\eweb\patch"
python tools/test-wwise-routes.py
python tools/verify-wwise-audibility.py @native @roots --blob-root $out --blob-root "$qa\eweb\patch" `
  --catalog Clonedivers/Resources/hellforge-clones-r30.json `
  --catalog Clonedivers/Resources/hellforge-empire-r60.json `
  --witness "$qa\selections.json" --allowlist tools/wwise-routing-r30-r59.json `
  --launcher-dir "$qa\exports\commandos" --launcher-dir "$qa\exports\empire" `
  --route-dir "$qa\routes" --peak-cache "$qa\peaks.json" --out "$qa\audit.json"
python tools/forge-lab/audit_pack_audio_content.py --audit "$qa\audit.json" `
  --peak-cache "$qa\peaks.json" --out "$qa\content" @roots --blob-root $out --blob-root "$qa\eweb\patch"
```

The builder above produces Empire r59. The pinned r60 adds a private visual delta at slot 1050 and retains the r59 audio baseline. Include all r59 texture dependencies in the roots for the visual builder. With complete consolidated roots the original `dotnet $w --exports CLONES_FULL EMPIRE_FULL OUTPUT_DIR` still works.

Use `--export MODE TIER OUTPUT_DIR OPTIONS ROOT...` to stage a single local soak in a fresh folder. Use `clonedivers`, `commandos` or `empire` and `full`, `lighter`, `reduced1024`, `reduced512` or `potato256`. Options are `default` for launcher defaults, `mixed` for all extras, `none` or a comma-separated subset of `aimpoints,droids,mixed-droids,covenant,mixed-covenant`. Include the base option with each mixed option. Supply complete roots for these tests, including the r60 delta under the Empire root.

```powershell
python tools/forge-lab/test_audio_selection_witness.py --witness $w `
  --clones "$qa\clones-cache" --empire "$qa\empire-cache" --output "$qa\tier-check"
```

The two physical exports cover the full mixed options in Commandos and Empire. Their receipts, file sets, MAIN and stream SHA256 values and GPU sizes are checked. The remaining requests use the catalog, byte-verified audio sources and independent launcher selection hashes. Keep the working directory and proof files available for the content audit.

The r30/r59 baseline freezes nine distinct routing proofs. Each digest covers the ordered providers, winning banks, events and reachable sounds, media, stream owners, v154 bus overrides and silence classifications. New providers, changed winners, audible substitutions and missing selectors require review. Compare the compressed proofs before updating a baseline. Existing cross-bank IDs with different media or silence stay visible in the proof. They do not demonstrate runtime aliasing or authorize replacing silent siblings. External parents, bus gains, voice fit and actual output require separate review.

The content audit ties every selector to its movie and audio, FX-12 colors and materials, HMG aliases, archive voice labels and a compressed per-sound listening list. Archive labels precede runtime localization overrides. All listening rows begin pending. See [process-only evidence](forge-lab/AUDIO-QA.md).
