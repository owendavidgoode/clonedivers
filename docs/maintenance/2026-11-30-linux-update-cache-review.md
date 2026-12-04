# Linux update cache architecture review — 2026-11-30

Source-level Linux parity fix; no Linux/Proton runtime acceptance or deployment.

`LauncherUpdates.SelectRelease` correctly requires an uploaded archive for the
requested architecture, but its persisted cache only identified the channel.
Reusing the same configuration directory on ARM64 after x64 could therefore
offer a release that had no ARM64 archive. Conversely, a fresh failed ARM64 check
could suppress an available x64 check for fifteen minutes.

The cache now records the architecture whose assets were validated and refuses
caches for another architecture. Old cache files without that field are also
revalidated once. Matching-architecture success caching and retention of the
last valid offer during a transient failure are preserved. Channel filenames
and the six-hour/fifteen-minute durations remain unchanged. Alternating between
architectures in one directory may cause an extra lookup, but cannot reuse an
incompatible offer.

`Clonedivers.Linux.Tests/LinuxUpdateCacheTests.cs` uses only an in-memory HTTP
handler. Its twelve assertions cover both channels: valid x64 offer, same-CPU
cache hit, ARM64 rejection of the x64-only release, subsequent x64 lookup after
ARM64 failure, same-CPU offline fallback, and migration of old unscoped cache.
The suite runs in the full test entry point as well as the narrow
`--linux-update-cache-only` entry point. Existing manually written cache fixtures
now specify their intended architecture, preserving their original version and
CLI-notice checks.

Saved evidence under `D:/ClaudeWork/qa/v230-holistic`:

- `linux-update-cache-before.log`: original source fails the ARM64 isolation
  assertion after two passing controls.
- `linux-update-cache-after.log`: all twelve focused assertions pass.
- `linux-update-cache-channel.log`: first channel invocation passed selection
  checks, then failed its expected-edition assertion because the command omitted
  `--expected-forge-edition` for the default Forge build. This is a test invocation
  error, not a product failure.
- `linux-update-cache-channel-after.log`: corrected existing channel suite passes
  129 assertions.
- `linux-update-cache-channel-final.log`: final source integrates the twelve new
  assertions into ordinary runs; all 141 assertions pass.
- `linux-update-cache-review.json`: source hashes and evidence references.

SDK: `D:/ClaudeWork/empire-forge/tie-prerequisites-astra/dotnet-10.0.403/dotnet.exe`,
`DOTNET_ROLL_FORWARD=Major`. Final command (from the development checkout):

```powershell
dotnet run --project Clonedivers.Linux.Tests/Clonedivers.Linux.Tests.csproj --no-restore -- --forge-channel-only --expected-forge-edition
```

The final channel run uses a local fixture server for existing tests; the new
architecture tests make no network requests. No game actions, real installation
writes, release pins, publishing, or Linux runtime claims were made.
