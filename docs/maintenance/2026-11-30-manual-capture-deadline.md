# Manual capture deadline regression

Run57b `manual-qa/20261130T200938-b8a2c3bf1bab/receipt.json` saved 21 samples but reported `Refused: Step deadline reached` for a 15-second read-only capture. The loop allowed a final telemetry call whose duration crossed the sampling deadline; that expected window boundary was incorrectly treated as an activity refusal.

The helper now separates its requested sampling window from the existing hard overall deadline and landing budget. It reserves the observed full sample duration before scheduling another sample. If unexpectedly slow telemetry crosses the window, it starts no screenshot. A screenshot already in progress may finish after the window; elapsed time and overrun are recorded. Synchronous backend calls cannot be preempted. Session, trial, mission-end, crash and hard-time-limit checks remain active.

Seven new fake-only regression tests and the existing positive capture test pass. Controls distinguish slow telemetry from slow screenshot completion, and preserve refusal for mission end, crash, changed trial, expired landing budget and overall deadline. No live retest or physical input was performed. The source was activated only after root confirmed run57b quit and exact restoration.

Evidence: `C:/Users/goode/Clonedivers-QA/manual-capture-deadline-review.json`, with source/test/log hashes; `manual-capture-deadline-before.log` reproduces two timing failures and the missing overrun field; `manual-capture-deadline-final.log` records eight passing tests. The reviewed candidate diff is `manual-capture-candidate.patch` in the same directory.

Root peer review found a final-sleep exit path that could skip lifecycle validation. Two additional fake subcases reproduced false completion when mission end or a trial change arrived during that sleep. A final `guard.boundary()` now covers every normal loop exit. Nine focused test methods pass, including those subcases. `manual-capture-final-boundary-review.json` and its before/after logs in the same C evidence directory supersede the earlier source pin; run58 preparation receives the final SHA. No live retest occurred.

## Scoped live witness â€” run59

The read-only 15-second Patriot delivery capture at `harness-home/runs/20261130-144054-mods-hellforge/manual-qa/20261130T205056-ded8ae8f66ad/receipt.json` completed with 21 saved samples, 14.857600299990736 seconds within the capture window, zero window overrun, zero input actions, and `inputMayHaveOccurred=false`. Its stop reason was `no-room-for-another-complete-sample`. Receipt SHA256: `3c72828b1e9cfde9aa4a1023c4b7da5d27453b1d76bc1e845389f6048c30d3dd`. This witnesses normal bounded capture completion in the current game session; it does not replace the fake failure-path controls or guarantee synchronous backend latency. Overall receipt wall time also includes setup/final bookkeeping outside the sampling window.
