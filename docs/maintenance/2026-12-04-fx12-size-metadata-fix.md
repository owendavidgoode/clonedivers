# FX-12 embedded-media size correction

The authored FX-12 bank replaced 53 embedded media payloads but retained their native HIRC source-size fields. DIDX sizes were correct. This is a reproduced metadata inconsistency, not a proven cause of the user's reported silence on Windows and Linux.

The shared builder in `tools/hd2-bank-rebase.py` now updates each embedded Sound reference, including duplicates, using the cache ID when present and source ID otherwise. Streamed/prefetch sizes and generators remain unchanged. Explicit codec and size edit receipts allow exact reversal to the native hierarchy. The compatibility updater uses both edit lists and reports the broader metadata exception truthfully.

Independent candidate reconstruction and the builder produce the same bank: SHA256 `f2aec2edce8c9f35cc02a8dc053d58080d236820fecb1a742a01e183cd37c4de`, 2,959,396 bytes, 53 uint32 fields and 121 changed bytes. Nine portable tests and one saved-bank regression passed in the isolated candidate. After canonical integration, nine portable tests and the exact corrected-bank/idempotence check also passed. The isolated saved-bank regression reproduces the original defect; the integrated check binds the actual canonical builder path.

All five Clones patch22 and five Empire patch1022 MAINs have independently reviewed corrected candidates. Each differs from its own baseline only at the same 121 bank bytes. The first Empire packaging attempt also normalized three archive-header bytes; those outputs remain preserved and excluded. The reviewed v2 keeps original headers, directories, all other payloads, and sidecar references exact.

Evidence under `C:/Users/goode/Clonedivers-QA/exports`:
- `fx12-rebase-source-fix-02/source-fix-v2-receipt.json` and `independent-peer-review.json`.
- `fx12-rebase-source-integration-01/integration-receipt.json` and `portable-tests.log`; original source bytes are preserved there.
- `fx12-size-correction-alltiers-02/all10-v2-closure-receipt.json`.
- `fx12-size-peer-review-01/independent-all10-v2-review.json`.

Runtime remains separate. A17's combat-confounded captures support authored waveform output before this correction, especially the ending sample; they do not establish perceived audibility or controlled impact sound. Run19 is testing corrected Full144 with Chaos .30 and Heavy .10 in an ordinary D1 full-mission attempt. D11 run18 failed through native Bug melee deaths, with 271.738 seconds of census, and does not qualify sustained D11 or mission completion. No new catalog, public release or update feed is activated by this source fix.
