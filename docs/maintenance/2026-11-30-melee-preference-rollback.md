# Melee preference rollback helper

Separate from frozen run62 files: `D:/ClaudeWork/qa/v230-holistic/melee_preference_rollback.py`, SHA256 `32265c607e0aa9c5c28e379fc06c53cf3550dc70d27d204d309b56120422c76b`.

The snapshot command reads only the two exact reviewed plan targets (Documents and sandbox Logs choice files), rejects symlink/reparse ancestors, and records bytes as base64, SHA256, byte length and mtimeNs, or absence. It checks for file drift during and across reads. Its only write is a new exclusive evidence receipt; it does not invoke process APIs or modify preferences. Root can capture before selection without modifying run62's pinned helpers. Preserve the printed receipt SHA.

`snapshot --plan PLAN --plan-sha256 SHA --out NEW_SNAPSHOT.json`

Restoration is a separate explicitly invoked command after game shutdown. It requires the pinned original snapshot and plan, a trial referencing the exact successful postselection proof path/SHA, matching PID/run/Forge identities, and exactly the known two paths. Current bytes and timestamp must equal the selection proof, or already equal the originals. Any observed external edit or process-inventory uncertainty refuses. The process check rejects any helldivers2.exe, not just the trial PID. Known QA D→C evidence aliases may resolve to one identity; preference paths themselves still reject aliases/reparse points.

`restore --snapshot ORIGINAL.json --snapshot-sha256 SHA --trial TRIAL.json --proof SELECTION.json --proof-sha256 SHA --out NEW_RESTORE.json`

Run either command with `uv run --python 3.13 --offline --no-project python D:/ClaudeWork/qa/v230-holistic/melee_preference_rollback.py ...`. The restore command writes and fsyncs intent before each operation, rechecks stopped/current state, atomically replaces an existing original from an exclusive same-directory temporary file, restores exact bytes/mtime, or unlinks only the exact run-created file when the original was absent. It never deletes a directory. A partial operation remains recorded and can resume idempotently with a new receipt. No ownership, ACL or creation-time restoration is claimed; the requested bytes and last-write timestamp are verified.

The operation requires no other preference writer while restoring. Repeated checks detect observed changes, including changes during journal writes, but are not an atomic compare-and-swap against an unrelated writer racing the final filesystem operation. No additional game hook or process manipulation is used.

Eight tests use only synthetic temporary files and fake process inventory: existing bytes/timestamps, absent originals and unrelated-file preservation, idempotence, external edit refusal before either target changes, live/wrong-session refusal, change/restart at the final write boundary, known-path/reparse rejection, and missing/error/live/stopped inventory parsing. Tests: `D:/ClaudeWork/qa/v230-holistic/test_melee_preference_rollback.py`; log: `C:/Users/goode/Clonedivers-QA/melee-preference-rollback-tests.log`. No real preference snapshot or restore was performed by the author. Actual cleanup requires root review/invocation after the run.
