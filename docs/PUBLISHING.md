# Release workflow

Check [published versions](STATUS.md) before preparing an update.

## Forge 2.7.0

Use the [Forge release plan](maintenance/2026-12-03-release-plan.md) for the release sequence. Its December 3 version numbers are historical. Read current inputs from the [preset](forge-preset-build25480438.json) and the [package workflow](../.github/workflows/forge-packages.yml).

1. Qualify one commit, confirm [redistribution permissions](SEAF-COMPATIBILITY-PERMISSION.md) and use fresh tags targeting that commit. Publish the archive and pack assets first with Latest disabled. The [tested pack publisher](../tools/publish-tested-assets.ps1) requires `-Target` with the full commit SHA and one plan per pack tag. It publishes after verification. Upload only the 13 ZIPs whose URLs reference `forge-mods-2026-12-25-r32` (2,054,854 bytes) and their `SHA256SUMS` to that tag. Leave the three r5 downloads, the December 12 VPM Compat download and both direct author URLs unchanged.
2. Verify all 19 gameplay downloads against the catalog, run Forge readiness and package CI on the same commit, and check the resulting Windows and Linux files. Sign the external `clonedivers-forge-channel.json` against `Clonedivers-linux-x64.tar.gz` with [`tools/sign-release.ps1`](../tools/sign-release.ps1) (which refreshes `SHA256SUMS`), re-run `tools/qa-forge-package.sh`, and publish the complete Linux prerelease before making the Windows release Latest.
3. Read back the public files and checksums. Use [the Forge feed tool](../tools/prepare-forge-app-feeds.py) on the downloaded CI executable, sign the three prepared feeds with `tools/sign-release.ps1 -Action Sign -ManifestPaths ...`, and review the receipt. Activate the three app feeds together, preserving the legacy pack data. Verify the public updates and record results in [STATUS.md](STATUS.md).

## Legacy Steam pack workflow

The commands below apply to the older combined Steam feeds. Keep `release.ps1`, `publish-pack.ps1` and `publish-app.ps1` out of the Forge release sequence. Earlier notes are in the [archive](archive/2026-09-12-session/PUBLISHING.md).

## Rebuild and validate locally

Run `deploy-mods.ps1` into a separate staging game/data directory for a new pack.
It writes the deployment report and a receipt covering the recipe, report and every
file hash. A manifest build rejects missing/stale receipts, incorrect file membership,
changed content, and a texture variant from a different base pack.

Build new texture variants into a **fresh output directory** using:

```powershell
./tools/optimize-verified-pack.ps1 -Source <staged-data> -OutDir <new-variant-folder>
```

Set the recipe variant directory before deploying. The wrapper invokes the existing
optimizer, verifies the source remained unchanged, and records output provenance.
Do not hand-seal an old variant to silence a mismatch. r8's existing verified variant
is `dist/pack-optimized-current`.

Build a candidate without touching the shared manifest:

```powershell
./tools/build-manifest.ps1 -Version <pack-version> -GameDir <staged-game> -ManifestPath dist/candidate/manifest.json -UploadPlanPath dist/candidate/upload-plan.json
```

The recipe/report default to this workspace. Pass `-RecipePath` / `-DeployReport` when
building elsewhere. The report must describe the entire base pack, including RC files;
a clones-only installation is not a complete release source.

Alternatively `prepare-tested-pack.ps1` promotes a saved, fully tested manifest and
hash-named assets. `Release.Check` verifies every mode/texture combination against the
tested manifest and the expected Clonedivers baseline, plus the deployed default mode.
For intentional changes to ordinary Clonedivers, supply the explicitly tested new baseline.

## One release command, two explicit actions

For a format-3 profile release, use `-ProfileDirectories` with an array of
`{ "id": "full", "directory": "..." }` records, including every published profile.
Stage runs `Profile.Release.Check` against those source folders and the format-2
baseline. `-GameDir` and `-TestedManifest` are only required for legacy releases.

Format-3 staging seals three feeds. `compatibility-manifest.json` retains the existing
format-2 pack and changes only app metadata; it publishes as root `manifest.json`.
`profile-compatibility-manifest.json` projects the candidate onto Clonedivers and
Commandos for older profile-aware launchers and publishes as `manifest-v3.json`.
The full candidate, including Empire, publishes as `manifest-v3-current.json`, read
by launcher 1.7.1 and later. All three files are committed together after asset
verification. This lets 1.4.x and 1.6.x clients discover the launcher update without
parsing unsupported pack metadata. Stage validates the compatibility projection,
including its content identities; the old two-feed plan remains resumable.

Do not include Reduced profiles or additional RC streaming until their gameplay
acceptance is recorded. The 1.5.0/r9 release spec is
`dist/release-final/directories.json`: Full/Lighter with unchanged r8 assets and
zero new game-asset uploads. The earlier streaming candidate and reduced-profile
trials are private. A sealed staging receipt is not gameplay evidence.

Commit the intended source changes before preparing a future release. Build the
versioned executable to a separate folder. The existing public binary is never a
scratch build target. Put new content-addressed files in an asset directory.

```powershell
./tools/release.ps1 -Directory dist/release-ready -CandidateManifest dist/candidate/manifest.json -TestedManifest <tested-manifest> -BaselineManifest <expected-clone-baseline> -GameDir <tested-game> -AppExe <built-exe> -NotesPath <release-notes> -AssetDirectory <hash-named-assets>
```

The default **Stage** action is offline. It runs native tests and mode validation,
checks executable metadata and asset identities, copies the candidate into a sealed
staging directory, and writes `release.json`. It does not edit the shared manifest,
install anything, authenticate to GitHub, or publish. Use a fresh staging directory
after input changes. The current r8 dry run is `dist/maintenance-review/staged-r8`.

Only when a new player release is authorized:

```powershell
./tools/release.ps1 -Action Publish -Directory dist/release-ready
```

Publish requires committed changes and the prepared source commit. It pushes that
commit, creates/resumes draft releases, uploads missing assets, verifies every hosted
size and SHA256 digest, publishes verified assets, and downloads/checks the executable.
**Only then** does it commit and push the candidate manifest. A changed remote main
branch causes a stop, never a force push. Existing asset content is never overwritten.

Re-running the same Publish command resumes by rechecking hosted evidence. The state
file records a completed feed commit so a failed push can be retried. No failure before
artifact verification may activate the update feed. Already completed runs are no-ops.
The publication state machine has offline failure/resume tests. Each real release
also records hosted verification and feed completion in its staging receipt.

Old `publish-app.ps1` / `publish-pack.ps1` remain for historical compatibility; use the
new staged workflow for coordinated releases. `pack.json` stays frozen for 1.2 clients.
Never delete old `pack-*-files` releases: current manifests reuse their assets.

## Local maintenance checks

```powershell
./tools/test-deployment-contract.ps1
./tools/test-release-workflow.ps1
./tools/rebuild-rc-voices.ps1 -Template <verified-template> -OutDir <fresh-rebuild-folder>
```

Do not use test counts as a substitute for [gameplay evidence](PLAYTEST.md). Routine
experiments begin with a known-good baseline, change one variable, and use a small
sample before a full build. Record findings in STATUS rather than appending competing
“current state” paragraphs to old investigation logs.
