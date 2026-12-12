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

The staging folders retain catalog slot numbers so the files can be compared against older donors. Empire uses slots starting at 1000. Its `launcher/full` and `launcher/lighter` folders contain the same bytes with the zero-based patch numbers produced by the launcher. Clones already starts at zero.

The gate checks the selected MAIN layouts, companion ranges and exact Wwise stream hashes for every combination. It shares event checks only across stacks with identical ordered audio bytes. Complete embedded media and winning mod streams are decoded at all sizes. A 16-bit peak of 2 or less is considered silent. The optional peak cache is keyed by SHA256. Omit it for a fresh decode.

The checks cover playback routing, missing or silent events, active random and switch branches, codecs and prefetch bytes. Some unvoiced lines use the game's native recordings. A small number of missing Clone exertions use other available Clone exertions of similar duration. Event routing and sample amplitude cannot establish the in-game mix, timing or voice fit. Those still need a listening test.
