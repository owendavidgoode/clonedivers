# Mission catalogue focus regression

The .11 Empire equipment run exposed a QA-helper side effect, not an established game or shipped-mod defect. The initial board had planet213 selected and viewed. The frozen driver delegated `catalogue` to `qa/v230-holistic/phase2_live_driver.py`, whose default requested planet was100. Its `cmd_catalogue` calls `deployer.focus()` when the operation-array planet differs. It therefore changed focus while the operator expected a read-only catalogue.

The pilot's saved board states show213 before the first catalogue and100 afterward. A normal D2-to-D1 UI refresh restored213; the second catalogue100 focused away again. The displayed Overgoe Prime UI and underlying requested/viewed state consequently disagreed. Root's subsequent direct `Deployer.catalogue` diagnostic made no focus call and preserved the then-current100 state. That diagnostic's D1 request was specific to the visibly selected D1 case; its use of the idle value must not be generalized into a difficulty conversion.

One explicitly authorized corrective use of the existing helper with planet213 restored the board. The pilot selected an actual visible operation normally, then verified planet213/D1/op1/record1, mission18/type83, seed2683580667, field tag1 before drop and Ready. No operation was forced, mission seed rewritten or guard bypassed. The wrong-planet catalogues remain preserved alongside `catalogue-actual213.json` and `root-direct-catalogue-01.json` under `C:/Users/goode/Clonedivers-QA/dec04-empire-equipment-11`.

## Successor implementation and review

The current frozen .11 driver and old helper remain untouched. Fresh candidate `C:/Users/goode/Clonedivers-QA/dec04-catalogue-candidate12/drive.py` requires an explicit planet for catalogue reads and calls only the already-focused read API. A mismatched operation-array/view planet is rejected without focus, mission action or output. Identity and session ownership are rechecked before exclusive creation of the receipt; the reader closes on failure.

The first candidate incorrectly treated idle `sel_difficulty` as the visible difficulty. Root withdrew its initial acceptance after comparing the real idle board (`active_op=0`, `sel_difficulty=0`) with valid D1 catalogue rows. The correction uses the existing `open_missions` checks on both operation and mission-record difficulty. It preserves raw selected fields and explicitly marks `selectedUiFixtureVerified=false`. Active-operation scope and the later strict selected-fixture/drop/Ready checks remain unchanged. No guessed zero-based conversion was introduced.

The corrected candidate passed22 offline tests, including the actual captured idle-board case, wrong-planet/no-side-effect refusal, explicit-planet requirement, active-operation scope, stale-board rejection and reader cleanup. Independent peer review accepted the corrected source and fixtures. Earlier candidate bytes and logs remain preserved.

- Driver SHA256: `47c947383fbbf404f10f693db08ad29e6b19f984d359b9557b4e000ece7a7bcf`.
- Tests SHA256: `0deddcacab6d6072cfcaed2eb271bbab0cce1c7ed7f14306d29077c34ea9a6a7`.

This is an unsealed successor for a future fresh plan. It has not replaced the active .11 driver or received live acceptance.
