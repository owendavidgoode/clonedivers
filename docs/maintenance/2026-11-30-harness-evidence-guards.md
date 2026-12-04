# Focused source review: archive and evidence guards

All reproductions used temporary files or fakes. No real backup mutation,
gameplay, staging, binary/dump investigation or deployment was performed here.

## Deduplication bracket

`tools/forge-lab/deduplicate_qa_backups.py` originally captured baseline file
stats after hashing. A temporary-file test edited the canonical archive after
the second digest returned; the operation incorrectly linked changed bytes over
the intact duplicate. Root stopped the real dedup process before this fix. No
concurrent writer or altered real archive was observed.

The baseline now precedes both hashes, with identity/device/size/mtime checked
after hashing and again after the temporary hardlink. Existing hardlinks also
must pass expected-digest validation before the no-op return. The workflow still
depends on restored archival files remaining immutable; this metadata bracket
does not constitute an OS lock against all possible concurrent writers.

`test_dedup_review.py`: **5 passed**, covering that reproduced race, edit during
link, successful/idempotent merge, corrupt existing hardlink, and failed atomic
replacement preserving both originals and removing the temporary link.
Results: `D:/ClaudeWork/qa/v230-holistic/dedup-independent-review-before.log`
and `dedup-independent-review-after.log`. Only root may resume the real job,
using a new receipt; the interrupted receipt is retained.

## Earlier faults must survive later output

`tools/forge-lab/session_report.py` inspected only the final64KiB of native text
logs. A temporary log with one native fault followed by6000 normal cleanup lines
incorrectly reported zero faults. It now streams the complete text files line
by line, retains matching faults, and deduplicates repeated root/legacy copies.
Normal log volume is not accumulated as one large string. Guard-startup lines
still do not invent faults. No binary or dump contents are inspected.

`test_session_report.py`: **4 passed**, including the earlier-fault regression.
Results: `D:/ClaudeWork/qa/v230-holistic/session-report-early-fault-before.log`
and `session-report-early-fault-after.log`. The manual-step crash guard reuses
this reader and still refuses unavailable logs; its adapter's focused text-only
test passed in `manual-crash-adapter-tests.log`.

These fixes improve evidence retention and refusal behavior. They do not
qualify a game candidate, prove mission completion, or close full gameplay QA.
