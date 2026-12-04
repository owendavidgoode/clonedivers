# Project storage consolidation review — 2026-11-30

Read-only inventory of the six explicitly requested roots. No project data was moved,
deleted, or deduplicated by this review. The scan lists junctions without traversing
them, uses actual Windows file identities to count hardlinks once, and queries NTFS
file allocation. Allocation excludes filesystem metadata. Concurrent root work can
change the snapshot; capacity must be checked again before migration.

## Capacity and a coherent layout

At the initial completed snapshot C: had 234,903,842,816 bytes free. The five named D:
roots require 255,917,956,968 allocated bytes, so moving all of them unchanged to C:
does **not** fit: the shortfall is 21,014,114,152 bytes before operational headroom.
Values below are decimal GB, not GiB.

| Root | Unique allocated bytes | GB |
| --- | ---: | ---: |
| D:/ClaudeWork/clonedivers-dev | 2,784,374,072 | 2.78 |
| D:/ClaudeWork/clonedivers-lab | 2,731,671,856 | 2.73 |
| D:/ClaudeWork/qa | 55,694,943,216 | 55.69 |
| D:/HellForge | 77,088,899,328 | 77.09 |
| D:/Clonedivers-HellForge-cache | 117,618,068,496 | 117.62 |
| C:/Users/goode/Clonedivers-QA (already on C:) | 80,153,308,456 | 80.15 |

All QA plus the legacy export cache would require about 173.31 GB additional space
on C:, leaving approximately 61.59 GB at this snapshot. This is feasible without
depending on unverified duplicate savings. A coherent first layout is:

- C:/Users/goode/Clonedivers-QA/qa for the entire existing QA tree, with
  D:/ClaudeWork/qa preserved by a junction. Active v230-holistic evidence then has
  one canonical parent alongside the other historical QA children.
- C:/Users/goode/Clonedivers-QA/export-cache for the old export cache, with
  D:/Clonedivers-HellForge-cache preserved as a junction.
- Existing C rollback-backups, historical-d-backups, exports, build-temp and review
  results remain inside the same C QA root. Source, harness and installed game stay
  on D: for this first migration.

The follow-up top-level inventory measures v230-holistic at 49,573,038,232 allocated
bytes, excluding its existing backups junction. All QA is 55,694,959,600 bytes in
that later snapshot; small evidence files account for the difference. Copying only
v230-holistic therefore needs about 49.57 GB. Copying all QA needs about 55.69 GB.
The nested backups junction already points to C:/Users/goode/Clonedivers-QA/
historical-d-backups and must remain a link, not become a second recursively copied
tree. There is also a QA localization build cache junction between two QA subtrees.

The two historical backup copies on C: each occupy 24,991,269,968 allocated bytes.
They are distinct retained trees at present, not an accounting duplication. Their
removal is outside this read-only proposal. Existing rollback and archived-backup
paths contain shared hardlink identities: adding their folder sizes independently
would overstate space consumption. Any migration must preserve hardlink groups or
budget for expanded logical size. Across C QA, 374.47 GB of logical file paths use
about 80.15 GB of unique allocation.

## Expensive candidates versus required data

The legacy cache contains ten export snapshots: eight Clones r26 and two Empire r55.
Their saved clonedivers-export.json declarations cover 1,440 files, all currently
present with the declared sizes. Declared content totals 117,595,805,924 bytes; the
union of declared (SHA256, size) values is 24,463,262,850 bytes. This identifies
93,132,543,074 bytes of **potential** repeated content across 261 repeated objects.
It does not verify the current bytes. Source manifests differ between these snapshots,
so deleting entire snapshots merely because their sizes resemble each other would
lose historical distinctions. A future verified immutable cache consolidation could
make the whole named project fit, but that saving cannot yet be promised. Do not
hardlink mutable installed game files to archival exports.

Follow-up at 18:03:35Z: root completed a SHA inventory of the entire cache. Independent
read-only grouping of that saved inventory verifies 1,525 rows and 117,615,201,656
bytes match its completion plan. There are 363 distinct (SHA256, size) contents,
totaling 24,473,918,467 bytes; repeated content accounts for 93,141,283,189 bytes.
This supersedes the declaration-only estimate as evidence of equal bytes at the
parent's prehash time, not permission to merge mutable files. The evidence is
C:/Users/goode/Clonedivers-QA/export-cache-sha-duplicate-review.json; its input
manifest SHA256 is 85411c96a249b73e9711f8c131b0d1e8055bf4aa0f8e3cfcfa89163ee31e2e86.
No content was rehashed or changed by this secondary review. A later immutable
object consolidation could provide sufficient capacity for all five named D roots;
unchanged copying still does not fit, and external Git/build dependencies remain.

The installed D:/HellForge tree contains game/data (~34.40 GB), Empire mod content
(~15.02 GB), Clones (~11.02 GB), Commandos (~10.41 GB), plus tools, app versions,
installer, temporary files and session evidence. Installed data is operational input,
not disposable cache merely because an export declares similar content. The largest
QA subtree, peer-forge (~39.97 GB), is a preserved isolated peer fixture; the canceled
co-op/WFP/UAC boundary remains canceled. Its presence is not proof of co-op testing.

## Path dependencies and why the split exists

The saved continuation instructions explicitly select D:/ClaudeWork/clonedivers-dev
instead of the OneDrive checkout and preserve the separate harness worktree. Current
staging uses C:/Users/goode/Clonedivers-QA/rollback-backups; the saved staging and
storage repair evidence records why backup reuse, deduplication and later historical
QA relocation were needed. Final review builds and temporary outputs were moved to
C: when D: had only about 98 MB free and an atomic restore could not allocate its
temporary original file. The root then retained both verified historical backup
copies on C: and linked the original D QA/backups path to the verified C copy.
This documents the practical recent causes of the split. The original reason each
drive was initially selected is not established by this inventory.

There are 13 recorded junction boundaries in the original six-root scan. Several
native build workspaces refer to D:/HellForge/tools/zig; others refer to
D:/ClaudeWork/workstreams-v21/code-mods/tools/zig and
D:/ClaudeWork/hellforge-0.5-probe/asset-kit-cache. The last two targets are outside
the authorized inventory roots and were not scanned.

The source checkout is a linked worktree: its .git file points into
C:/Users/goode/OneDrive/Desktop/clonedivers/.git/worktrees/clonedivers-dev. Its common
Git directory remains C:/Users/goode/OneDrive/Desktop/clonedivers/.git. The harness
worktree's common Git directory is D:/ClaudeWork/bingus-harness/.git. Those external
metadata dependencies were read from the worktrees, not recursively inventoried.
Thus moving the six named roots would not by itself create a completely standalone
project. Retaining original source/harness paths via junctions avoids breaking their
existing back-pointers; relocating common Git metadata is a separate operation.

## Completed QA pre-move SHA inventory

At root's request, after QA writes were frozen, the entire D:/ClaudeWork/qa tree was
hashed read-only for destination C:/Users/goode/Clonedivers-QA/qa. Completion time:
18:11:24Z; duration 175.84 seconds. The fsynced manifest contains 22,543 files totaling
55,653,447,738 bytes, 2,736 directory rows including 169 empty directories, and 2 junction
rows. Total 25,281 unique relative paths. The backups and localization zig-global
junctions were recorded with raw targets, resolved targets, reparse tags and NTFS
identities, and were not traversed.

Every regular file's path/handle identity, size, modification time, type and attributes
were checked before hashing; each API's own complete metadata signature was compared
after hashing. A second complete tree enumeration matched the initial inventory before
the completion plan was issued. A separate receipt check confirmed all counts, byte
sums, manifest SHA, unique paths, empty directories and absence of descendants below
the two recorded link paths. Cross-volume file IDs are provenance, not destination
equality requirements. The internal D QA junction's raw target remains valid after
the outer D QA path becomes a junction; its final resolved canonical path will change.

Evidence on C:/Users/goode/Clonedivers-QA:

- `consolidation-qa-before.jsonl`, SHA256
  `78c3695fa3139f6d6c53901decdb2767a107349752ad2a7c9f666079b4bc3009`.
- `consolidation-qa-plan.json`, status complete, source/destination and link records.
- `qa-pre-move-manifest.py`, `test_qa_pre_move_manifest.py`, and
  `qa-pre-move-manifest-tests.log`: 4 isolated controls PASS.
- `consolidation-qa-prehash-completed.log`: progress and completion.

Two preliminary checks exposed Windows metadata API differences: empty-directory
st_size 4096→0 during enumeration, and extension-derived executable permissions/legacy
ctime differing between Path.stat and fstat. Directory child inventory replaces its
meaningless data-length comparison; cross-API comparisons use shared fields while
each API remains bracketed against itself. These were not established concurrent
writers. The 154-byte root-only partial manifest and original refusal logs remain
preserved separately; they are not accepted migration evidence. No real QA move was
performed by this reviewer.

## Saved evidence and limits

- C:/Users/goode/Clonedivers-QA/project-storage-inventory.json and matching .py:
  full named-root inventory, allocation, hardlink accounting, 13 junctions, zero errors.
- C:/Users/goode/Clonedivers-QA/project-storage-top-level.json and matching .py:
  exact C QA and D QA top-level union accounting, zero errors.
- C:/Users/goode/Clonedivers-QA/export-cache-declaration-review.json:
  existing export manifest declarations and file-size verification only.
- project-storage-inventory-metadata-invalid.json is the explicitly retained invalid
  first attempt: Windows DirEntry cached stat reported zero inode IDs. It is not used
  for these conclusions. The corrected implementation obtains actual Path.stat file
  identities and refuses zero IDs.

This review did not rehash hundreds of GB, inspect unrelated user folders, change
runtime configuration, or qualify Linux/co-op/gameplay. Migration should verify each
copied source before switching its existing path, preserve junction boundaries and
hardlinks, keep a recoverable original until reviewed, then remeasure actual free space.
