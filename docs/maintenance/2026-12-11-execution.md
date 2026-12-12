# Clonedivers 2.4 implementation and verification

The working route is the full candidate based on d13a823. The unchanged 2.3.5 binaries came from 1e409f4, and d2661bd records the published feed. No patch is being transferred between these bases. The optional repair-only route stays inactive. The 44 rows marked Required in the stable column govern this effort. C04b, C07b, W03b, W05b, X01 and X02 stay off. No release, update feed change, clearing of current codes or production profile operation is authorized here.

The operator has one Windows QA machine. Only run the game in the isolated profile on an idle desktop and suspend input on user activity. Ethan will check Linux and Proton separately. A second Windows player and independent co-op peers have no reserved time. Retain those test cases as external checks, even where the logic has a passing harness. A synthetic callback, a Windows cross-build or simulated peer can only qualify the behavior it actually exercises.

## Frozen test policy

Q (Clonedivers 2.4) and an independent population reviewer (spawns) approved the canonical JSON digest of [criteria v1](../../tools/forge-lab/criteria-v1.json) before candidate tuning on December 12 UTC.

`60eed319bd1bae9808b70f718bd6926f001aee76d1431f0766df19b5e8b3ddea`

Serialize sorted JSON keys with no spacing and ASCII escaping, then apply SHA-256. A changed value requires a new cohort and controls. Keep all attempts, including failures and interrupted runs, with the criteria digest. Reserve the held-out seeds and independent recordings. The digest fixes the study design. Comparison still requires matching controls, trigger calibration, minimum sample sizes and independent review on the tested hashes.

[The original plan](2026-12-11-implementation-plan.md) defines the matrix and conditions. Keep recordings, profiles, source media, private receipts and transient builds outside the repository. Only sanitized measurements and checksums belong in handoffs.
