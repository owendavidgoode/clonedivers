# Dedicated melee picker .7: honest save errors

`.7` checks ordinary Lua file open, write and close/flush results. It attempts close even after a failed or throwing write. A successful pick requires at least one completed write/close and a matching effective-choice readback; stale matching readback alone can no longer turn two failed writes into `pick saved`. A single failed path gets an explicit log diagnostic without assuming every failure is sandbox denial.

On a failed pick, the list remains available and the actual box displays `MELEE: SAVE FAILED`. The immediate attempt does not replace `ui.choice` with the requested item. A fresh successful retry clears the error; hiding the card resets it. The error participates in the existing draw-cache signature, so it is rendered even when all other layout fields are unchanged. Existing periodic choice refresh still reflects disk state; no transactional or rollback guarantee is added to the two writes.

The `.6` candidate and run62 evidence remain frozen. The keyboard opener, exact FILETIME comparison, suppression scheduling, callback order, native C/DLL, signature data, mouse handling and archive composition remain unchanged except the described persistence/error display and candidate metadata. No runtime, staging, release-pin or configuration action was performed for `.7` preparation.

## Tests and archive proof

Sixteen source-executing Lua5.1 tests pass. The added cases cover nil and exceptional open/write/close results, closing after failed/throwing writes, both failed paths with stale matching readback, mixed successful/failed paths with matching or mismatched readback, success-log accuracy, failed selection/retry UI behavior, and execution of the actual draw function with fake GUI to verify error redraw/clear. Earlier keyboard/mouse/timestamp controls remain. The pre-fix suite saved seven failing cases. Root also identified and corrected a test fixture field shadowing `unittest.TestCase.run`; the final suite uses `run_choice` and passed again.

Logs: `C:/Users/goode/Clonedivers-QA/melee-picker7-source-before.log` and `melee-picker7-source-final.log`. Command: `uv run --python 3.13 --offline --no-project --with lupa python -m unittest discover -s forge-mods/dedicated-melee-slot/tests -p test_picker_input_source.py -v`.

Candidate: `C:/Users/goode/Clonedivers-QA/melee-slot-1.5.2-clonedivers.7-candidate/dist/dedicated-melee-slot-1.5.2-clonedivers.7.zip`.

- ZIP SHA256: `f183384e577f21ae9835e2899df1bdd39d898b32f1cf18396c79a8cfc665e8bb`.
- Registry/content hash: `b1282e8bacdd4893aa61f773ca0103d3b73e339b8a1989bbb94d48e2c915b0e5`.
- Picker Lua SHA256: `5c6f5fd6380c33690f9827af32cfbb4ed1d7eb6b5055d69b0cf083b29e832ae1`.
- Full per-file hashes, exact delta and preservation receipts: `candidate-review.json` at the candidate root.

Exactly four ZIP entries change from `.6`: picker Lua, its patch920, README and manifest version. Every other entry, including native C/header and signature data, is byte-identical. The opaque prebuilt DLL is retained unchanged in the candidate folder; the existing source-package contract excludes it from the ZIP. Embedded Lua matches the built source byte-for-byte and compiles under ordinary Lua5.1 without executing native adapters.

Only existing `picker/build.py` and the existing packaging-only ZIP/content-hash block ran. No SDK/native compile, signature verification, game DLL, dump or legacy full test entrypoint ran. The initial packaging shell under uv could not autoload `Get-FileHash`; its precise error remains in `package-output.log`. The same packaging-only script completed in the normal PowerShell environment, and final archive/hash verification passed. Future preparation script selects `pwsh` to avoid the legacy-shell module environment mismatch.

## Remaining acceptance

The preparation review above predates gameplay. Subsequent `.7` runs63–67 positively exercised ordinary keyboard opening, selection, successful save and effective-choice proof. World evidence is narrower: run63 showed city Machete draw only; run64 completed the sampled outdoor Stun Lance sequence; run65 showed city Lance draw/movement before an enemy interrupted the attack; runs66/67 completed sampled Saber draw/movement/swing/recovery/P19 return outdoors and in a city. Exact receipts and limitations remain in the full QA ledger. Run68 stopped before picker selection or launch and supplies no Baton evidence.

Root's `.6` run62 Machete outdoor result remains separate evidence and is not relabeled as `.7` gameplay. The live failure indication and filesystem failure recovery remain unobserved; offline fault injection does not establish those live behaviors. All-class, tier, co-op, audio and damage gaps remain as recorded in the ledger. The two writes are not atomic, and an unrelated concurrent writer can still alter the effective choice. No release pins or deployment were promoted by these observations.
