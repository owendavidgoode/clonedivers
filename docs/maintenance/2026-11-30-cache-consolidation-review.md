# Cache relocation and canonical configuration review

The independently verified cache move preserved all 1,525 relative file paths,
117,615,201,656 bytes and every SHA-256. Verification completed at
2026-11-30T18:09:35.852680Z. A second metadata inventory remained stable, no
interior reparse points were present, and `D:/Clonedivers-HellForge-cache` was
the expected junction to `C:/Users/goode/Clonedivers-QA/export-cache`.

Evidence on C (outside the moving QA tree):

- `consolidation-export-cache-before.jsonl`, SHA-256
  `85411c96a249b73e9711f8c131b0d1e8055bf4aa0f8e3cfcfa89163ee31e2e86`.
- `consolidation-export-cache-after.json`: durable, fsynced independent result.
- `verify_export_cache_after.py`: verifier; no cache writes or runtime calls.
- `cache-canonical-source-guard-review.{ps1,json}`: exact existing C# link
  guards compiled in isolation, canonical C accepted and historical D alias
  rejected as expected.

## New source configuration, pending review-build qualification

Existing Windows preferences live at `%APPDATA%/Clonedivers/hellforge.json`, or
the file explicitly selected by `CLONEDIVERS_FORGE_PREFS`. There was no existing
cache override. `InstallRoot` changes the game installation identity, and the
preferences-file environment variable alone does not change the derived cache.

The new optional `CacheLocations` map uses full installation paths as keys:

```json
"CacheLocations": {
  "D:\\HellForge": "C:\\Users\\goode\\Clonedivers-QA\\export-cache"
}
```

This is a local configuration example, not a shipping default. No actual user
preferences were changed by the source/test agent. Root must retain the exact
original preference bytes and hash before any reviewed configuration write.
The shared resolver is used by HellForgeClient, ForgeDiskManager, account leases,
installer cache selection and Ultrakill runtime backups. It retains the sibling
default when unset and rejects linked configuration ancestors, linked cache
ancestors, relative paths, drive roots, UNC paths, files and cache/install overlap.
Windows installation matching is case insensitive; duplicate normalized keys
are refused. ForgeBridge uses the same preference behavior; the native Linux
launcher retains its existing default through an explicit edition symbol.

`cache-location-tests.log` records 27 focused passing checks; no game/runtime
was opened. `cache-location-linux-build.log` records a clean native Linux build.
The independent reviewer reproduced a missing bridge compile include during
implementation; the include and edition distinction were corrected before
requesting review-build qualification. The bridge independently compiled with
zero warnings/errors and passed ten reflection-only persisted-config/guard
checks (`cache-location-peer-review.{ps1,log,json}`). Root also identified a
forward-slash UNC path bypass of the pre-normalization check; pure path APIs
reproduced it, and normalized network/device paths are now rejected before any
filesystem lookup. Three focused controls cover those forms. Broader gameplay
qualification is separate.

**Installed older launchers cannot consume this new override and will reject
the D-drive cache junction.** Preserving historical aliases and passing all byte
checks do not establish compatibility with those binaries. This requires a
review build containing the change; no installed launcher, release pin or
production deployment was changed. Removing only the new preference does not
repair older-binary compatibility while the old cache path remains a junction.

## Export immutability boundary

WindowsForgeHost creates new GUID export directories. HellForgePack.ExportAsync
refuses an existing output; nonempty payload copies use PackArtifactEngine's
`FileMode.CreateNew`. The QA prepare-attachments program similarly generates a
new GUID output by default and verifies an explicitly existing export without
rewriting its payload. The inspected r55 Empire builder scripts read the fixed
r54 export as an input. Its blob staging helper can overwrite a mismatched-size
blob using `shutil.copy2`, so generated blob stores are not automatically immutable.

This supports a narrow future review of completed, SHA-pinned export resource
files, not blanket hardlink deduplication of the cache. Metadata, preferences,
account locks, unfinished downloads, hash caches, verification caches and build
outputs remain mutable. No export files were deduplicated by this review. Current
writers do not prove every historical/ad-hoc tool will preserve shared hardlinks;
any future dedup scope must explicitly exclude mutable files and retain source
hashes, inactive-writer conditions and recovery receipts.

## Prepared resource deduplication plan (not executed)

`C:/Users/goode/Clonedivers-QA/export-resource-dedup-plan.json`, SHA-256
`c5ca89a74012d6d1315300685a2d69098907a52db2e32d41da2f7402d2899c16`,
proposes ten nonempty resource replacements, potentially freeing 2,264,242,086
bytes (about 2.11 GiB). Only two completed GUID exports qualify: the current
Empire attachment export `1e65a9494efa4755bf674bf13dab7868` and current Clones
attachment export `2d9bcae5c7974dfc835de9b66eb10e4e`. Their complete selections
passed source-built PinnedSelection plus VerifyMetadataAsync, exact directory
inventory, cosmetic manifest routing, metadata hashes and each resource's
catalogue size/SHA against the already independently verified cache manifest.

Seven historical GUID exports failed the current trusted catalogue comparison;
their recorded manifest hashes were not found among current source catalogues.
They remain excluded rather than trusting their own receipts. The static Empire
export is explicitly excluded. This plan does not qualify the larger duplicate
byte total. Nonempty candidate payloads currently have one link each, preventing
an unenumerated installed-file hardlink alias from entering the proposal.

Execution is not authorized by preparation of this plan: root review is required.
The plan requires inactive writers, fresh per-file hashes and stat/identity
brackets, durable intents, same-directory temporary hardlinks, atomic replacement,
preservation of every public path and the first object, followed by independent
verification. Shared files must never subsequently be modified in place. Root's
active run53 export and all cache files were left untouched by this work.

Root also reported that the existing preference `PreparedPack` pointed to
`D:/Clonedivers-HellForge-cache/exports/empire-017fd5e5140344768bd55de41dcd6789`,
which was already missing before migration. The canonical cache setting does
not repair that unrelated stale selection; no preference was silently rewritten.
