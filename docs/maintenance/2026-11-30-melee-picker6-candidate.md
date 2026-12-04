# Dedicated melee picker .6 candidate

Run61 established a rendered, yellow-hovered MELEE NONE box but neither the 0.1-second nor 0.4-second physical click opened its list. `.6` adds a separate ordinary keyboard route; it does not claim to diagnose the mouse failure. Hover the box with Space released, then press Space to open. That press cannot select; release and use W/S, then a fresh Space press to choose. The closed box includes `[SPACE]`. The mouse path, native C, callback order and existing input-consumer routine remain unchanged.

The existing consumer is now requested at its existing location during an eligible released/armed hover frame before the fresh opening press, throughout the list and its existing grace period. Offline tests prove that scheduling only. Whether the game carries suppression across its update remains a live stop gate: any stock-menu activation from opening Space must stop this fixture and preserve evidence.

The Lua file chooser now compares the FILETIME high/low words exactly and chooses Documents on equal timestamps, matching native `ReadConfig`. It does not make the two config writes atomic. README explicitly labels this a candidate with no new co-op or all-class/outdoor acceptance.

## Offline evidence

Ten source-executing tests passed with Lua 5.1 (`lupa` under Python 3.13). They execute the actual extracted `ui_step`, navigation, pointer and file chooser with fake adapters: held-on-entry/focus/card/hover controls, no same-press choice, release/new-press choice, no hover/held pointer, existing mouse press/release and drag behavior, W/S wrap, close/reopen, suppression-request timing, exact FILETIME ties/near-ties/carries/missing timestamps and full-source syntax. No game process, native DLL, capture or live configuration was opened by these tests. The initial source produced eight failing subcases before fixes. Logs: `C:/Users/goode/Clonedivers-QA/melee-picker6-source-before.log` and `melee-picker6-source-final.log`.

Command: `uv run --python 3.13 --offline --no-project --with lupa python -m unittest discover -s forge-mods/dedicated-melee-slot/tests -p test_picker_input_source.py -v`.

Candidate: `C:/Users/goode/Clonedivers-QA/melee-slot-1.5.2-clonedivers.6-candidate-final/dist/dedicated-melee-slot-1.5.2-clonedivers.6.zip`.

- ZIP SHA256: `d7f05f67c27a9ccc9b94e835cd6ad949bfaad7d80aa623e71ca604f5e92fc57a`.
- Registry/content hash: `34062f403a63485121fe20a9d033a0e047604583b0fbb95cb1949c092254828d`.
- Picker source SHA256: `bdb33f19a833e46af70d830b4f4571c5a0d97f97269a27cd27f486694d370075`.
- Complete archive/file/native-preservation hashes: `candidate-review.json` at the candidate-final root.

Exactly four archive entries differ from `.5`: README, manifest version, picker Lua and its patch920. Native C/header, signature table, build/pack logic and all other entries remain byte-identical to the previous ZIP. The working C file differs from its archived version only by CRLF/LF; the candidate retains the exact `.5` archived bytes. The `.5` ZIP, original data patch, working C and prebuilt DLL remain unchanged. No installation, live preference, release pin or staged candidate was changed.

The isolated existing `picker/build.py` built the source archive. `package-mod` refused with `The mod SDK was not found above C:\Users\goode\Clonedivers-QA\melee-slot-1.5.2-clonedivers.6-candidate\dedicated-melee-slot.` That CLI auto-compiles source mods, so no SDK was added and that path was stopped. Packaging instead used only the existing `build-offline.ps1` ZIP/content-hash block, without its cleanup, C builds or capture/signature tests. The first packaging-only subprocess returned exit1 without retained stderr; a subsequent invocation completed, and an independent final verifier checked every archive entry, content hash, embedded Lua roundtrip and Lua5.1 compilation. Both attempts' folders remain preserved; only candidate-final is eligible for review.

## Remaining acceptance

Root must observe the `.6` loaded identity, readable hint, stable hover, opened list without stock-menu interference, selected Machete label, fresh pick-saved log and exact effective choice before ordinary Ready. Extra-item draw/model/attack outdoors remains a separate live gate. No tests here qualify all classes, tiers, co-op, Linux or deployment.

## Run62 runtime evidence — 2026-11-30 22:28 UTC

The exact candidate above loaded with all18 required/current modules. Ordinary hover → Space opened the custom list without a stock stratagem picker in the reviewed frames. S wrapped to Machete; fresh Space selected it, the box rendered MELEE: MACHETE, and a new saved-choice log/readback matched. The native P19 remained selected. Independent review: Q/run62-picker-visual-config-peer-review.json.

One planet100/D1 outdoor Spread Democracy mission was accepted at22:23:10Z; control was recorded22:23:42.111531Z. Ordinary2 drew the retained pistol, another2 drew an actual hand-held Machete and melee HUD. W.3 moved with the blade present; a .2-second attack yielded overhead and follow-through blade poses. Another2 returned to the pistol. Independent Q/run62-machete-world-visual-peer-review.json qualifies these sampled states only; low light limits fine material/grip assessment. No damage, audio or mission-completion claim.

The game returned through the ordinary Return to Ship Alone confirmation, then actual ship-menu Quit and its confirmation. Process absence was observed22:27:43Z before cleanup. Eight original installation files were restored/SHA-verified22:27:48Z; both preference states were restored exactly (Documents absent, Logs original bytes and timestamp). Q/melee62-final-outcome.json, sixtysecond-restore-verification.json and melee62-preferences-restored.json retain evidence. Backend natural-exit corroboration is independently audited separately.

This closes the observed keyboard-opening failure for this fixture and supplies one outdoor Machete case. It does not qualify other classes/city/all tiers, completed-mission Quit, long stability, Linux/co-op or deployment. No release pin was promoted.
