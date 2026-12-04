# Linux update cache edge coverage — 2026-11-30

This follow-up coverage was written by the original architecture-cache fix
author, so it is not labeled independent review. The release/gate-audit agent
independently read `LauncherUpdates.cs` and the original twelve assertions and
reported no concrete defect: architecture validation precedes either success or
failure reuse, old unscoped caches revalidate, same-architecture offline retention
is preserved, and channel cache filenames are separate.

New `Clonedivers.Linux.Tests/LinuxUpdateCacheEdgeTests.cs` adds 33 in-memory-feed
assertions. It is invoked by ordinary test runs and `--linux-update-cache-only`:

- Successful cache: one tick before six hours, exactly six hours, seven hours,
  and a future timestamp.
- Failed cache: one tick before fifteen minutes, exactly fifteen minutes, and
  a future timestamp.
- Missing, empty, unknown, case-mismatched and ARM64 cached architectures when
  the requested architecture is x64.
- Future timestamp plus unavailable feed: refresh is attempted and fails,
  retaining the prior same-architecture offer as an unavailable-check result.
- Unsupported requested architecture (`unknown`, empty, `X64`) against the
  normal supported feed: no fallback x64 offer.
- Shared configuration directory: newer legacy and older marked Forge offers
  remain distinct on subsequent cached checks with an unavailable feed.

All tests passed without a production change. The original twelve tests plus
the new 33 checks total **45 PASS** in `C:/Users/goode/linux-update-cache-edges.log`.
Hashes are in `C:/Users/goode/linux-update-cache-edges.json`. Output/build artifacts
were directed to C: and the original D: QA/cache tree was not written.

```powershell
$env:DOTNET_ROLL_FORWARD='Major'
& D:/ClaudeWork/empire-forge/tie-prerequisites-astra/dotnet-10.0.403/dotnet.exe run --project Clonedivers.Linux.Tests/Clonedivers.Linux.Tests.csproj --artifacts-path C:/Users/goode/Clonedivers-QA/launcher-regression-20261130-final/artifacts-linux --no-restore -- --linux-update-cache-only
```

The release agent's immediately preceding full Linux suite passed 257 assertions
before these 33 new edge checks were integrated. It is not relabeled 290 without
another full run; no such repeat was needed for this test-only addition. Its
test-output repository-locator fix near the end of Program.cs was preserved.

Scope limitations: internal requested architecture names are exact/case-sensitive;
no arbitrary unsupported-CPU package is provided by these fixtures. Current
production default maps Arm64 to arm64 and other process architectures to x64,
while published application RIDs are x64/arm64. This review does not invent an
additional supported CPU architecture or qualify a Linux runtime. Channel identity
is supplied by separate cache paths; intentional external movement of one channel's
JSON into the other's filename is not an ordinary cross-channel operation tested
here. No network connection, browser, installation or game action occurred.
