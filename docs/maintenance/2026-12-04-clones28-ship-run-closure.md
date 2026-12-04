# .28 ship/transit run closure; no mission started

Plan `C:/Users/goode/Clonedivers-QA/dec04-clones28-transit-07`, PID277184, run `20261204-033250-mods-hellforge`, HF `4141f7e8a4f3472b86097d9830600eac`. Air was exclusive gameplay controller; this auditor made no gameplay inputs or live queries. No landing, combat, normal-D11 census, heavy appearance, hostile-air grace or objective acceptance was obtained. This is **not evidence of a .28 gameplay defect**.

Bridge/transit evidence is preserved independently: `fleet-before-01/02`, `fleet-after-01` JSON/PNG/receipts, `ftl-poses-01`, and `fleet-transit-analysis-01.json`. The existing analysis explicitly has`acceptedTransitFix=false`; it includes all43owned fleet units and four usable native references, improving observability without claiming a fix. This closure does not rewrite the asset lane's findings.

Controller accidentally pressed ESC after the fourth loadout selection had auto-closed the picker. That returned to briefing and cleared native drop acceptance. The frozen driver refused another sealed drop. Root-authorized reconfirmation was peer-reviewed and made exactly one existing confirmation with a pending Ready latch reserved beforehand. Numerical returned coordinates failed the original0.01m equality criterion; the latch remained, no successful receipt or Ready/landing occurred, and root stopped the session. Exact returned coordinates were not serialized before rejection and cannot be reconstructed from a consumed mailbox response; preserve that limitation. Original successful drop receipt and frozen source pins were not rewritten. See plan `controller-recovery-incident.md` and `2026-12-04-drop-reconfirmation-peer.md`.

## Final bounded log and memory evidence

`acceptance-audit-ship-closed.json` uses explicit expected version0.5.28 and normal Clone Wars scope for the **intended** D11 fixture. Actual Chaos log contains no mission-context, landing or population sample. Mission-dependent gates are therefore insufficient/unknown, not runtime-tested failures. `releaseQualified=false`. Zero native-crash, unsupported explosion/projectile or exact game-clock-stall matches in the bounded closed loader log. No gameplay-pressure conclusion follows from a ship-only fault scan.

Root's exact-PID/start-time memory watcher completed automatically on game exit, exit0, GPU-counter errors0. Final `process-memory.jsonl` has128 samples09:34:31.478802–09:57:58.775174Z, all ship/menus/transit. Saved `memory-ship-final-01.json` summarizes this one phase:

| Accounting view | First bytes | Last bytes | Peak bytes |
|---|---:|---:|---:|
|Private|28,590,690,304|28,939,816,960|29,029,732,352|
|Working set|13,149,011,968|13,431,398,400|13,432,692,736|
|GPU dedicated|16,468,160,512|16,642,412,544|16,721,674,240|
|GPU shared|5,854,650,368|5,881,126,912|5,881,126,912|

These are separate decimal-byte accounting views and must not be summed into physical memory. Private net increase349,126,656bytes over the observed ship/menu interval is descriptive, not evidence of a leak, mission memory profile or stable long-combat behavior. Earlier baseline files remain preserved; empty `memory-ship-baseline-01.json` was an invalid PowerShell date-filter artifact and is explicitly superseded by the37-sample .02 baseline and finalized128-sample report.

HellForge exited naturally at**09:58:08.839950Z**, exit0/gameExitCode0x00000000. `restored.json` at**09:59:06.215829Z** confirms **135/135 SHA PASS, allRestored=true**. No public deployment occurred. A fresh properly reviewed mission attempt is needed for .28 runtime gates; do not erase or reinterpret this failed controller recovery as gameplay acceptance.
