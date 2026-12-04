# Tiny cross-volume junction transfer fixtures

Only newly created test trees and two text files per test were involved. No real
QA tree, export cache, installed game or existing archive was moved by this agent.
No cleanup deletion was performed. Resolved absolute source/destination paths
were checked against the explicitly named test roots before every move.

## PowerShell Move-Item does not preserve this directory junction

PowerShell7.6.9 cross-volume `Move-Item -LiteralPath source -Destination moved`
was tested with an ordinary file and a nested directory junction to a separate
new C-volume test directory. It followed the junction: the destination became a
normal directory, the referent text file was moved out of its original target,
and the ordinary file arrived unchanged. This disqualifies a blanket Move-Item
of the real QA tree containing junctions.

The first fixture's DirectoryInfo properties were read lazily after moving the
source, so its before-link fields were null. A second fixture saved primitive
before values first, positively demonstrating Junction/Directory,ReparsePoint
before and ordinary Directory afterward. The moved referent SHA matched its
original bytes while the old referent path no longer contained the file.

Second fixture evidence:
`C:/Users/goode/Clonedivers-QA/move-semantics-cf7144864d454e008420d39c986ccdb6/before.json`
and adjacent result.json. First fixture is
`C:/Users/goode/Clonedivers-QA/move-semantics-e171ca1199f14a8f928734f4578257a0/result.json`.

## Robocopy with explicit link flags preserved the tested junction

Local `robocopy /?` documents `/SJ` as copying junctions as junctions instead of
targets, `/SL` as copying symbolic links as links, and `/MOVE` as moving files
and directories after copying. The requested exact functional flags were tested:

```
/E /MOVE /SJ /SL /COPY:DAT /DCOPY:DAT /R:0 /W:0
```

Result: exit1 (files copied); destination remained Junction/ReparsePoint with
the exact original target; external referent file still existed with identical
SHA; ordinary file SHA unchanged; source tree gone. No retries were configured.
This fixture tests a directory junction, not every symbolic-link/reparse type.
Actual transfer still needs explicit inventories, the known junction targets,
full pre/post hashes, code handling>=8 failures, and original-path preservation.

Evidence:
`C:/Users/goode/Clonedivers-QA/robocopy-semantics-0c263cf1d4944698b42469ba06a0cb37/`
contains before.json, result.json and robocopy.log. No real QA/cache transfer was
performed here. Root owns any separately authorized consolidation operation.
