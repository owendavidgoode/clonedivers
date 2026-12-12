# L02a offline launcher fixture

On the Windows QA host, use .NET 8, PowerShell 7 and the existing local NuGet cache. Run from the checkout with a fresh output directory outside it.

```powershell
pwsh -NoProfile -File tools/forge-lab/test-launcher-layout.ps1 -PrivateRunner D:\ClaudeWork\clonedivers-2.4-qa\persistent\control\private_tests.exe -OutputDirectory D:\ClaudeWork\clonedivers-2.4-qa\persistent\ui\repeat01
```

The local runner was reviewed against private_tests.c with SHA-256 4c00024384bff958ac5f25e3f3b0c06531ca2a80158cc34009a1416f93d14644. It starts Clonedivers.Tests.exe on a fresh ClonediversFixtures-* desktop and never switches desktops. The script checks the runner hash. The dedicated startup class refuses other desktop names before initializing Avalonia. There is no interactive fallback.

The fixture uses the preview host, fake IPC, a disabled telemetry queue and a temporary preferences file. No real account, game, desktop input, configured Discord endpoint, dashboard, update download or shell tray action is needed. The visible QR is a synthetic demo. Keep PNGs, logs, dotnet-home, temporary profile and build outputs in the fixture directory.

## Review

- Check checks.log for the final failure count. A nonzero exit code or missing completion line fails the run.
- Review the 17 preview states at 100%, 150% and 200%. The first two use the regular 900×680 logical layout on a large display. The third exercises a short 900×460 logical viewport like a 1080p desktop at 200% after allowing for the taskbar and window frame. These are Avalonia renders. Monitor transitions and native OS scaling need separate live review.
- Verify Settings and Customize cycle in both keyboard directions, nested confirmation cancellation restores focus and long messages leave actions available. Check each mode's primary action, setup QR, stage transition, error and update banners, high contrast focus indicators and compact home text.
- Check manually selected quality and mute after reloading temporary preferences. The simulated duplicate launch holds one request open, tests a second activation and verifies subsequent reuse. It never creates a game process.
- Distinct Windows and Linux changelog tags, fallback text, stale reply rejection, absent tray, simulated Discord acknowledgement and rejection, and disabled or oversized telemetry batches have offline checks. Real tray, configured integrations, Linux display rendering and screen readers remain unverified by this run.

The initial private run reproduced keyboard focus leaks, missing accessible labels, clipped long confirmations and a 620 DIP minimum height that did not fit the compact test viewport. The final Windows run passed 83 checks and generated 51 PNGs. Independent isolated Release builds of Clonedivers.Linux with ForgeEdition=true and false retained version 2.4.0 and 0.5.0 respectively.
