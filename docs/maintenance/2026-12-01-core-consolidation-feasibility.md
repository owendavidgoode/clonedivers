# Remaining core consolidation — December 1 read-only update

The remaining dev checkout, harness/lab and HellForge core now fit on C:. A fresh metadata-only scan found73,352,071,648 bytes unique NTFS allocation (68.3GiB) or88,207,771,605 bytes as ordinary file copies (82.2GiB). C: had272,053,501,952 bytes free (253.4GiB); an ordinary core copy would leave183,845,730,347 bytes (171.2GiB), before later writes. Even a20GiB reserve fits. This supersedes the earlier capacity-only refusal based on54.5GiB free. The cause of the increased free space was not investigated or assumed.

| Existing physical root | Files | Logical copy bytes | Unique allocation bytes |
| --- | ---: | ---: | ---: |
| D:/ClaudeWork/clonedivers-dev | 36,876 | 2,709,124,422 | 2,785,422,648 |
| D:/ClaudeWork/clonedivers-lab | 46,533 | 2,651,803,385 | 2,731,921,712 |
| D:/HellForge | 35,902 | 82,846,843,798 | 67,834,727,288 |

The12-second scan read file metadata only, skipped11 nested junctions, and reported zero errors. It did not rehash payloads or mutate any source. QA and export-cache are already canonical on C: with their original D: junctions retained. Proposed physical destinations are fresh folders under `C:/Users/goode/Clonedivers-QA/project/`, retaining the three existing D: paths as junction aliases after verified cutover. Continue all repository work at the authorized `D:/ClaudeWork/clonedivers-dev` path, never the OneDrive checkout.

Path compatibility is the remaining condition. `HellForgeCommands.ValidateRoot` rejects linked roots/ancestors, so the launcher must use the explicit canonical C: install path and an appropriate existing cache override for that root; a D:/HellForge junction alone will not work. Do not weaken guards. The QA helper has a literal D:/HellForge root and historical plans pin source/path identities. Preserve their exact bytes and receipts; review future fixtures/configuration against the new canonical root separately. Do not promise unchanged frozen helpers can execute after relocation without that compatibility check.

Keep the dev `.git` pointer to `C:/Users/goode/OneDrive/Desktop/clonedivers/.git/worktrees/clonedivers-dev` and its D: backpointer unchanged. The harness worktree similarly depends on `D:/ClaudeWork/bingus-harness/.git`; retain that metadata and D: backpointer. The11 nested junctions also lead to existing Zig/asset-kit dependencies outside these three roots. Moving the core is therefore not a standalone relocation of every project dependency. The prior eight-root inventory had much larger logical-copy requirements; this result does not qualify that broader move.

A concrete later migration would freeze writers while no game/runner is active, copy into fresh C: destinations without following nested links, preserve hardlink/sparse/compression semantics, and verify complete SHA/relative-directory/empty-directory/reparse inventories before changing aliases/config. Keep recoverable originals through independent verification and remeasure capacity. No move, delete, dedup, configuration change or full SHA pass was performed here. Previously rejected archive deletion was not retried.

Evidence: `C:/Users/goode/Clonedivers-QA/core-storage-refresh-20261201.json` and `core-consolidation-feasibility-20261201.json`; prior capacity conclusion remains preserved. This is a live metadata snapshot and feasibility plan, not migration or runtime acceptance.
