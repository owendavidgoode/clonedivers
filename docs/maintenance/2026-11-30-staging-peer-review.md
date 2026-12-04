# FRV package and asset-overlay staging peer review

Scope: source and temporary-file fixtures only. No live call, real staging,
installation restoration, candidate rebuild or artifact mutation was performed.
Root owns the active game's exit/restore and subsequent Empire/G36 fixture.
All staging-source edits were declared stable and frozen before root's restore.

## Reproduced defects and corrections

**Interrupted direct copy broke reversibility.** `stage` copied a candidate
directly over its installed target. Simulated disk-full errors left both an
existing GPU file and a previously absent main file containing partial bytes.
Those bytes would fail restore's concurrent-edit hash guard. Durable backup
existence alone did not make this interrupted path recoverable.

`holistic_qa.replace_verified` now copies to a unique same-directory temporary
file, fsyncs and checks its expected SHA, rechecks idle state and the installed
preimage, closes the temporary handle, then atomically replaces the target.
Failures remove only that owned temporary file. It retains a writable handle
across copied attributes and handles read-only temporary cleanup. Stage and
restore both use it; every stage backup and durable receipt still precedes the
temporary copy. Target bytes remain previous/candidate until replacement.

Restore also retains the target hash observed before potentially slow backup
verification. A concurrent edit during that verification is refused instead of
being adopted as the new baseline. Existing concurrent-edit refusal remains.

**FRV staging accepted incomplete lists and changed source bytes.** The legacy
FRV report loop accepted empty, one-file and duplicate-entry triplets. It also
discarded the reviewed source hash after preflight and later recomputed a new
accepted hash, permitting a changed FRV source to be installed. Four negative
subcases reproduced these behaviors. Stage now requires exactly three unique
approved FRV filenames and retains FRV/base-selection source hashes through
the verified temporary copy. A changed source cannot become a new candidate.

**Resolved overlay aliases could change the approved filename.** A modeled
same-directory symlink resolution redirected an approved overlay filename to
an unrelated filename while satisfying the old parent-directory check. The
preflight now requires the resolved destination to equal `target / approvedName`.
The test models Path.resolve's documented result; it neither needs Windows
symlink privilege nor creates a real installed link.

## Package-source guard review

The existing FRV `package` guard correctly binds its default to
`D:/HellForge/game/data`, checks the supported bundles.nxa SHA before loading the
shared builder or writing output, and explicitly passes steam_data to
ClonesR26Builder. The shared builder routes native reads through that argument;
the pinned bank-main SHA remains checked. No regression was found in that
source-binding change, and no package-source code edit/rebuild was necessary.

Its existing three-test/four-case receipt is
`frv-package-source-guard-review.json`; this peer review did not duplicate those
external-file checks. Catalogue identity is not a hash pin for every dependency
byte or live audio qualification. Candidate triplet/readback pins and live FRV
startup/shutdown/audio checks remain separate requirements.

## Saved evidence and exact focused coverage

All logs below are under `D:/ClaudeWork/qa/v230-holistic/`:

- `staging-atomic-peer-before.log`: two interrupted-copy failures reproduced.
- `staging-atomic-peer-after.log`:20 focused checks pass after initial atomic fix.
- `staging-atomic-peer-final.log`:22 checks pass, adding copy-hash/preimage/
  rename-failure and restore-during-backup-verification controls.
- `frv-staging-peer-before.log`: four FRV rejection/source-hash failures reproduced.
- `frv-overlay-atomic-peer-final.log`:24 unique test methods pass across atomic,
  FRV, overlay and backup-reuse suites after fixes.
- `overlay-target-alias-peer-before.log`: alias guard failure reproduced.
- `overlay-target-alias-peer-after.log`:new alias control plus five existing
  overlay tests pass. This adds one unique method to the preceding24, not six.

New tests are `test_staging_atomic_review.py` and `test_frv_staging_review.py`.
Existing receipt-before-copy tests in test_asset_overlay.py and
test_staging_backup_reuse.py were updated to observe the new temporary-copy
destination while still asserting durable backup/receipt order. The prior
manifest one-buffer hash/parse and final source/preimage race tests still pass.
Scoped diff checks pass. No broad suite or real staging was repeated.

Atomic replacement protects against partial writes; it is not a global writer
lock or a power-loss durability guarantee for every filesystem. The existing
single-owner/idle workflow remains required, and a detected independent target
edit is preserved rather than overwritten. Root may need sufficient same-volume
space for one full temporary file; allocation/copy failure preserves the target.

The release agent is independently reviewing the stable code before root's
next staging. Their first alias test ran while that fix was in progress and
recorded the expected pre-fix failure; it is not a post-fix failure.

Independent final review passed8 focused methods in
`gate-audit-atomic-stage-independent-final.log`. Root's actual run52 restore then
hit WinError112 while filling an atomic temporary file. Installed bytes were
retained intact. Read-only inventory observed D free98,041,856bytes and C
free284,912,291,840bytes; original stream restoration had consumed the prior D
headroom. Remaining size differences had net -5,965,200bytes, but reverse order
still required a larger temporary file before later smaller originals freed
space. No candidate offload was performed by this agent.

Root preserved/relocated historical archives after user authorization; policy
rejections of specific relocation/deletion commands were preserved and not
retried by this agent. Original backup paths were retained through the root's
junction workflow. The release owner added a separately tested skip for already
restored rows, avoiding redundant full copies on retry. Root's independent
run52 check completed136/136 at17:54:30Z. Final staging source SHA with that fix:
038744da89f27346f55851dd725530cbd3b7442a36ca791c51af78238face165.
Run53 now includes a stage+reverse-restore peak-space preflight, not merely a
net-size estimate. This recovery does not qualify any deferred gameplay gate.
