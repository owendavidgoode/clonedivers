# Canonical cache peer review — 2026-11-30

The explicit per-install cache override now lets the launcher use a canonical relocated
cache while retaining rejection of junctions and symlinks. No machine-specific path is
introduced as a shipping default. The existing sibling directory remains the default
when CacheLocations has no matching installation. All five Windows callers share the
resolver: client, installer, account lease, disk analysis/cleanup and runtime backups.

Independent source review caught a concrete bridge regression: its explicit project
file list omitted HellForgeCacheLocation.cs. A build reproduced four CS0103 failures
from the shared callers, retained in C:/Users/goode/Clonedivers-QA/
cache-location-bridge-before.log. Adding the file alone would still ignore the map,
because the first implementation selected preferences only under the WINDOWS TFM
symbol. The owner corrected both: the native Linux launcher alone defines
LINUX_NATIVE_LAUNCHER; the Windows launcher and shared bridge read their existing
HellForgePreferences. The native Linux frontend preserves its prior sibling default
without importing a Windows preference dependency. The repaired bridge build passes
with zero warnings/errors in cache-location-bridge-after.log.

Ten independent reflection-only controls passed against the repaired net8 bridge:
unset default, persisted override, client/disk/account/runtime caller agreement,
linked preferences ancestor with existing or missing JSON, linked cache root, and a
linked ancestor above a missing cache leaf. Isolated C fixtures contain inert program
marker files only; no assembly entry point, game, network or live cache operation was
invoked. Script, log and JSON receipt are C:/Users/goode/Clonedivers-QA/
cache-location-peer-review.*. The first peer fixture omitted the required installation
marker and stopped after two checks; its incomplete log/receipt are preserved as
cache-location-peer-incomplete-fixture.* and are not classified as a product defect.

Root independently identified a forward-slash UNC normalization bypass. The owner
fixed rejection after Path.GetFullPath, before ancestor filesystem access, and added
three UNC/device controls. The final resolver source SHA256 is
132dab4a8ed2d2b11be4ce740bc62e58054934d9c12bd0e124bbc197e3e9565e.

## Focused final-source regression

All evidence below is C:/Users/goode/Clonedivers-QA/launcher-review-20261130-cache.
These were targeted follow-ups, not a repeated broad suite.

| Suite | Result | Evidence |
| --- | --- | --- |
| Canonical cache/root/config guards | 27 PASS | cache-tests.log |
| Clones/Empire/Regular rollback | 26 PASS | mode-tests.log |
| Account lease/concurrency | 18 PASS | account-tests.log |
| Existing disk analysis/cleanup safety fixtures | 7 PASS | disk-tests.log, disk-tests.json |

The seven disk controls were invoked through the existing private fixture method from
the latest test assembly. They verify exact category/reclaimed totals, preservation of
active game/mod/profile/account data, refusal to clean unresolved/corrupt transaction
backups, respect for held transaction locks and stale-cutoff handling. All work used
new isolated C files. The peer script is disk-fixture-review.ps1.

## Review builds

All three final-source self-contained single-file builds succeeded with warnings
treated as errors. Output, intermediates, TEMP and TMP were on C. These are local
review artifacts only, not executed, staged, published or deployed. No release pins
were changed.

| Artifact under the evidence directory | Bytes | SHA256 |
| --- | ---: | --- |
| windows/Clonedivers.exe | 76567668 | 2b0ca5cb5fbd5e94ddff4dc3d42ae74208e64bf5e193bbdf8593dbf370403dce |
| linux/clonedivers | 44389905 | 4d5f734a078c4269978018a25943310bfdc6a956814b301e8fc8c705dd60cf56 |
| bridge/HellForge.Launcher.ClonediversBridge | 36433687 | 7096cb80fcffedc5cd6df1e7dc88feaee4f49c6b0459fd20995d0d627bbcdb25 |

review-receipt.json records artifact and source hashes plus focused test/log hashes.
Each publish log and exit record is retained. These results qualify source/build
behavior only. They do not prove a Linux runtime, migrated launcher UI, co-op, native
gameplay or release installation. Root owns any local preference write after review;
this reviewer made none. Older installed launchers do not know this preference and
cannot be treated as compatible with a relocated sibling cache junction.

## Actual local preference routing

At 18:54 UTC root invoked only the current review bridge's public path resolvers
and constructors against the real `D:/HellForge` install and existing saved
preferences. The shared resolver, client and disk manager all resolved
`C:/Users/goode/Clonedivers-QA/export-cache`; runtime backups and the account
lease path resolved beneath that same canonical root. The preferences hash was
unchanged before/after. No assembly entry point, network request, lease
acquisition, installation or cleanup was invoked.

Receipt: `C:/Users/goode/Clonedivers-QA/canonical-cache-actual-config-review.json`.
This verifies the migrated local configuration through the review assembly,
in addition to the earlier isolated fixtures. It does not update or qualify
the older running launcher, or prove a real install/update transaction.
