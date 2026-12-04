# November 28: direct official account sync

The locked owned Warbonds were caused by an account snapshot sealed by an older
HellForge. A fresh official capture completed successfully, passed the installed
backend's seal verifier, and was imported into the existing profile. The preview
recognized 16 premium Warbond ownership tokens, 21 Superstore items, and 8 DLC
items. Existing ownership tokens were retained; no additional tokens were needed.

## Launcher behavior

Windows setup now offers **Sync HD2 Account** directly. It starts the installed
official capture proxy through Windows UAC, opens normal HD2 once that proxy is
ready, and waits for its game/network cleanup. It then verifies the staged capture
with the installed official backend, promotes the snapshot with backups and
rollback on write failure, and runs the existing account import and Warbond flow.
The launcher does not implement or bypass seal verification. Other platforms keep
their existing sync flow.

The completed capture is recorded at
`D:\HellForge\logs\sync-clonedivers-20261128-205019`. The official proxy exited
successfully, closed HD2, removed its temporary hosts redirect, and removed its
temporary machine certificate. The original snapshot is backed up there.

## Validation

Evidence is under `D:\ClaudeWork\qa\v230-resume`:

- `account-preview-fresh.json`: official backend accepts the new sealed capture.
- `account-import-fresh.log`: account imported successfully; existing owned
  Warbonds required zero additional tokens.
- `account-sync-core-qualification.log`: the new core staging/promotion path passed
  the installed official verifier using the real sealed capture.
- `account-sync-tests-final.log`: **2,785 Windows assertions passed**, including
  readiness ownership, failed verification, changed captures, partial captures,
  promotion rollback, successful retry, and direct Sync UI copy.
- `account-sync-linux-tests.log`: **245 cross-platform checks passed**.
- `account-sync-bridge-tests.log`: **331 bridge assertions passed**.
- `account-sync-publish.log`: Release publish passed with warnings as errors.

The actual capture used a temporary helper calling the installed official
HellForge API; the launcher coordinator's elevation/readiness wiring was covered
by fixtures, and its staging/verifier/promotion path was qualified against the
real capture. A second UAC/game capture was not required. In-game Warbond UI was
not rechecked after import.

The rebuilt local candidate is installed at
`D:\ClaudeWork\hellforge-0.5-probe\published-win-v23\Clonedivers.exe`,
**76,567,668 bytes**, SHA-256
`a332243a85f89b1c7f650e763552676d3e7125b157b1b2deafa9f98e98df9dd2`.
The prior executable is retained as `account-sync-previous-launcher.exe` in the
evidence directory. No public release or push was performed.
