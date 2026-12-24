param(
    [string]$CliPath = 'D:\HellForge\app\cli\HellForge.Cli.exe',
    [string]$ZigRoot = ''
)
$ErrorActionPreference='Stop'
$mod=$PSScriptRoot
$zigRoot = if ($ZigRoot) { $ZigRoot } elseif (Test-Path -LiteralPath 'D:\HellForge\tools\zig\zig.exe') { 'D:\HellForge\tools\zig' } else { 'D:\ClaudeWork\workstreams-v21\code-mods\tools\zig' }
$globalZigCache = if ($env:ZIG_GLOBAL_CACHE_DIR) { $env:ZIG_GLOBAL_CACHE_DIR } else { Join-Path $mod 'build\zig-global' }
$workspace=Join-Path $mod 'build\workspace'
$stage=Join-Path $workspace 'mods\chaos-invasions'
$sdk=Join-Path $workspace 'app\sdk'
$compiler=Join-Path $workspace 'tools\zig'
$out=Join-Path $mod 'dist'
$fixture=Join-Path $mod ('build\fixture-'+[guid]::NewGuid().ToString('N'))
$catchupFixture=Join-Path $mod ('build\catchup-fixture-'+[guid]::NewGuid().ToString('N'))
$aliasFixture=Join-Path $mod ('build\alias-fixture-'+[guid]::NewGuid().ToString('N'))

foreach ($parent in @((Join-Path $mod 'build'),$workspace,(Split-Path $compiler),(Split-Path $stage),(Split-Path $sdk))) {
    if ((Test-Path -LiteralPath $parent) -and ((Get-Item -LiteralPath $parent -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Unsafe build directory: $parent"
    }
}
$zigRoot = (Resolve-Path -LiteralPath $zigRoot).ProviderPath.TrimEnd('\','/')
New-Item -ItemType Directory -Force (Split-Path $compiler) | Out-Null
if (!(Test-Path -LiteralPath $compiler)) {
    New-Item -ItemType Junction -Path $compiler -Target $zigRoot | Out-Null
}
$compilerLink = Get-Item -LiteralPath $compiler -Force
if ($compilerLink.LinkType -ne 'Junction' -or [IO.Path]::GetFullPath(@($compilerLink.Target)[0]).TrimEnd('\','/') -ne $zigRoot) {
    throw "Compiler junction target differs from requested Zig root '$zigRoot' at '$compiler'. Refusing build."
}
$zigVersion = & "$compiler\zig.exe" version
if ($LASTEXITCODE -ne 0 -or "$zigVersion" -cne '0.17.0') {
    throw "Expected Zig 0.17.0 at '$zigRoot', got '$zigVersion' (exit $LASTEXITCODE)."
}
Write-Host "Zig=$zigVersion Root=$zigRoot"

foreach ($ownedStage in @($stage,$sdk)) {
    if (!(Test-Path -LiteralPath $ownedStage)) { continue }
    $stageItem = Get-Item -LiteralPath $ownedStage -Force
    if (!$stageItem.PSIsContainer -or $stageItem.FullName -ne [IO.Path]::GetFullPath($ownedStage) -or
        ($stageItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        (Get-ChildItem -LiteralPath $ownedStage -Recurse -Force -Attributes ReparsePoint | Select-Object -First 1)) {
        throw "Unsafe build staging directory: $ownedStage"
    }
    Remove-Item -LiteralPath $stageItem.FullName -Recurse -Force
}
New-Item -ItemType Directory -Force $stage,$sdk,$fixture,$catchupFixture,$aliasFixture,$out,$globalZigCache | Out-Null
$cliSdk = Join-Path (Split-Path (Split-Path $CliPath -Parent) -Parent) 'sdk'
$sdkSource = if (Test-Path -LiteralPath (Join-Path $cliSdk 'hellforge_mod.h')) { $cliSdk } else { 'D:\ClaudeWork\hellforge-src\native\mod-sdk' }
Copy-Item (Join-Path $sdkSource '*.h') $sdk -Force
if (Test-Path -LiteralPath (Join-Path $sdkSource 'tools.json')) { Copy-Item -LiteralPath (Join-Path $sdkSource 'tools.json') -Destination $sdk -Force }
$sharedAssetCache = Join-Path $mod 'build\asset-kit-cache'
New-Item -ItemType Directory -Force $sharedAssetCache,(Join-Path $workspace 'temp') | Out-Null
Set-Content -LiteralPath (Join-Path $workspace 'hellforge-install.json') -Value '{"schemaVersion":1,"buildId":"25480438","createdUtc":"2026-11-28T00:00:00Z"}' -Encoding UTF8
$assetKitLink = Join-Path $workspace 'temp\asset-kit'
if (Test-Path -LiteralPath $assetKitLink) {
    $oldAssetLink = Get-Item -LiteralPath $assetKitLink -Force
    if ($oldAssetLink.Attributes -band [IO.FileAttributes]::ReparsePoint) { $oldAssetLink.Delete() }
    elseif ($oldAssetLink.FullName -ne [IO.Path]::GetFullPath($assetKitLink)) { throw 'Unsafe asset cache path' }
}
if (!(Test-Path -LiteralPath $assetKitLink)) { New-Item -ItemType Junction -Path $assetKitLink -Target $sharedAssetCache | Out-Null }
$gameLink = Join-Path $workspace 'game'
# Offline compilation and source packaging never need a game-directory junction.
if (Test-Path -LiteralPath $gameLink) {
    $oldGameLink=Get-Item -LiteralPath $gameLink -Force
    if (!($oldGameLink.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Expected game junction' }
    $oldGameLink.Delete()
}

& 'C:\Users\goode\AppData\Local\Programs\Python\Python313\python.exe' "$mod\tools\delivery.py" prepare
if ($LASTEXITCODE -ne 0) { throw 'Lua archive preparation failed' }

Copy-Item "$mod\src","$mod\data" $stage -Recurse -Force
Copy-Item "$mod\..\shared\clonedivers_host_options.h" "$stage\src\clonedivers_host_options.h" -Force
Copy-Item "$mod\..\shared\clonedivers_em_layout.h" "$stage\src\clonedivers_em_layout.h" -Force
Copy-Item "$mod\hellforge-mod.json","$mod\README.md","$mod\CREDITS.md","$mod\options.ini" $stage -Force

$oldFactoryModeOuter=$env:CHAOS_FACTORY_MODE_ONLY; $oldRespawnAirOuter=$env:CHAOS_RESPAWN_AIR_ONLY; $oldHostCardinalityOuter=$env:CHAOS_HOST_CARDINALITY_ONLY; $oldRatioOuter=$env:CHAOS_D12_RATIO_ONLY; $oldD12Outer=$env:CHAOS_D12_OBSERVATION_ONLY; $oldCatchupOuter=$env:CHAOS_CATCHUP_ONLY; $oldAliasOuter=$env:CHAOS_ALIAS_ONLY; $oldTelemetryOuter=$env:CHAOS_TELEMETRY_ONLY; $oldRecyclerOuter=$env:CHAOS_RECYCLER_ONLY; $oldRecyclerPressureOuter=$env:CHAOS_RECYCLER_PRESSURE_ONLY
$oldTemp=$env:TEMP; $oldTmp=$env:TMP; $oldGlobal=$env:ZIG_GLOBAL_CACHE_DIR; $oldLocal=$env:ZIG_LOCAL_CACHE_DIR
try {
    # Release lanes are explicit: inherited developer test selectors cannot skip the baseline.
    $env:CHAOS_PORTAL64_ONLY=$null; $env:CHAOS_UNISSUED_ONLY=$null; $env:CHAOS_FACTORY_MODE_ONLY=$null; $env:CHAOS_RESPAWN_AIR_ONLY=$null; $env:CHAOS_HOST_CARDINALITY_ONLY=$null; $env:CHAOS_D12_RATIO_ONLY=$null; $env:CHAOS_D12_OBSERVATION_ONLY=$null; $env:CHAOS_CATCHUP_ONLY=$null; $env:CHAOS_ALIAS_ONLY=$null; $env:CHAOS_TELEMETRY_ONLY=$null; $env:CHAOS_RECYCLER_ONLY=$null; $env:CHAOS_RECYCLER_PRESSURE_ONLY=$null
    $env:TEMP=Join-Path $mod 'build'; $env:TMP=$env:TEMP
    $env:ZIG_GLOBAL_CACHE_DIR=$globalZigCache
    if (!$env:ZIG_LOCAL_CACHE_DIR) { $env:ZIG_LOCAL_CACHE_DIR=Join-Path $mod 'build\zig-local' }

    # 1. Explicit strict zig cc -O2 -Wall -Wextra -Werror check
    & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -shared -O2 -Wall -Wextra -Werror -Wno-unused-function -s -I $sdk -I "$stage\src" "$stage\src\chaos_invasions.c" -o "$mod\build\strict_chaos_invasions.dll"
    if ($LASTEXITCODE -ne 0) { throw 'Strict zig cc -Wall -Wextra -Werror DLL build failed' }

    # 2. Official HellForge.Cli build-mod
    $buildJson = & $CliPath build-mod --mod $stage | Tee-Object "$mod\build\build.log"
    if ($LASTEXITCODE -ne 0) { throw 'Native build failed' }
    $builtDll = (($buildJson | Out-String) | ConvertFrom-Json).dll
    # Keep the local compiler output outside the deterministic source archive.
    $builtItem = Get-Item -LiteralPath $builtDll -Force
    $expectedDll = [IO.Path]::GetFullPath((Join-Path $stage 'chaos_invasions.dll'))
    $cachePrefix = [IO.Path]::GetFullPath((Join-Path $workspace 'temp\mod-builds\clonedivers.chaos-invasions')) + [IO.Path]::DirectorySeparatorChar
    if ($builtItem.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected Chaos compiler link' }
    if ($builtItem.FullName -eq $expectedDll) {
        Move-Item -LiteralPath $builtItem.FullName -Destination "$mod\chaos_invasions.dll" -Force
    } elseif ($builtItem.Name -eq 'chaos_invasions.dll' -and
        $builtItem.FullName.StartsWith($cachePrefix, [StringComparison]::OrdinalIgnoreCase)) {
        Copy-Item -LiteralPath $builtItem.FullName -Destination "$mod\chaos_invasions.dll" -Force
    } else { throw 'Unexpected Chaos compiler output path' }

    # 3. Full C11 unit test suite
    & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -Wno-unused-function -DCHAOS_UNIT_TEST -I $sdk -I "$mod\src" -I "$mod\..\shared" "$mod\tests\chaos_test.c" -o "$mod\build\chaos_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Fixture build failed' }
    & "$mod\build\chaos_test.exe" $fixture | Tee-Object "$mod\build\tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'Fixture failed' }

    & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-function -DCHAOS_UNIT_TEST -I $sdk -I "$mod\src" -I "$mod\..\shared" "$mod\tests\population_matrix.c" -o "$mod\build\population_matrix.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Population controls build failed' }
    & "$mod\build\population_matrix.exe" --controls | Tee-Object "$mod\build\population-controls.log"
    if ($LASTEXITCODE -ne 0) { throw 'Population controls failed' }

    $scale = Join-Path $mod 'build\population_d10_d12_scale.exe'
    & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-function -DCHAOS_UNIT_TEST -I $sdk -I "$mod\src" -I "$mod\..\shared" "$mod\tests\population_d10_d12_scale.c" -o $scale
    if ($LASTEXITCODE -ne 0) { throw 'Population scaling build failed' }
    & $scale --controls | Tee-Object "$mod\build\scale-controls.log"
    if ($LASTEXITCODE -ne 0) { throw 'Population scaling controls failed' }
    & $scale --combat-floor | Tee-Object "$mod\build\combat-floor.log"
    if ($LASTEXITCODE -ne 0) { throw 'D10-D12 desert simulation failed' }
    & $scale --endurance | Tee-Object "$mod\build\endurance.log"
    if ($LASTEXITCODE -ne 0) { throw 'D10-D12 full mission simulation failed' }

    # Run the real roster picker in its own process, preserving baseline fixture state.
    & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-function -DCHAOS_UNIT_TEST -I $sdk -I "$mod\src" -I "$mod\..\shared" "$mod\tests\rockets_test.c" -o "$mod\build\rockets_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Rocket fixture build failed' }
    & "$mod\build\rockets_test.exe" | Tee-Object "$mod\build\rocket-tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'Rocket fixture failed' }

    # Independent reviewed population followups. Never replace the baseline main
    # with a focused early return; fresh processes preserve baseline mock state.
    foreach ($lane in @('population_queue','population_trace','population_factory','voteless','carbon51','p0_guards52','diegetic_spawns53','field_pressure')) {
        $laneSource = Join-Path $mod "tests\$($lane)_test.c"
        $laneExe = Join-Path $mod "build\$($lane)_test.exe"
        $laneFixture = Join-Path $mod ("build\$lane-fixture-"+[guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $laneFixture | Out-Null
        & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-function -DCHAOS_UNIT_TEST -I $sdk -I "$mod\src" -I "$mod\..\shared" $laneSource -o $laneExe
        if ($LASTEXITCODE -ne 0) { throw "$lane fixture build failed" }
        if ($lane -eq 'voteless') {
            & $laneExe | Tee-Object "$mod\build\$lane-tests.log"
        } else {
            & $laneExe $laneFixture | Tee-Object "$mod\build\$lane-tests.log"
        }
        if ($LASTEXITCODE -ne 0) { throw "$lane fixture failed" }
        # Preserve these small unique fixture folders as finite build evidence.
    }

    # Persistent regression lane: independent process and fresh fixture retain all
    # baseline tests, including their state/lifetime assumptions.
    $oldCatchup=$env:CHAOS_CATCHUP_ONLY
    try {
        $env:CHAOS_CATCHUP_ONLY='1'
        & "$mod\build\chaos_test.exe" $catchupFixture | Tee-Object "$mod\build\catchup-tests.log"
        if ($LASTEXITCODE -ne 0) { throw 'Catch-up/escrow regression fixture failed' }
    } finally { $env:CHAOS_CATCHUP_ONLY=$oldCatchup }

    $oldAlias=$env:CHAOS_ALIAS_ONLY
    try {
        $env:CHAOS_ALIAS_ONLY='1'
        & "$mod\build\chaos_test.exe" $aliasFixture | Tee-Object "$mod\build\alias-tests.log"
        if ($LASTEXITCODE -ne 0) { throw 'Experimental owned-alias regression fixture failed' }
    } finally { $env:CHAOS_ALIAS_ONLY=$oldAlias }

    $telemetryFixture=Join-Path $mod ('build\telemetry-fixture-'+[guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force (Join-Path $telemetryFixture 'mods\.unpacked') | Out-Null
    try {
        $env:CHAOS_TELEMETRY_ONLY='1'
        & "$mod\build\chaos_test.exe" $telemetryFixture | Tee-Object "$mod\build\telemetry-tests.log"
        if ($LASTEXITCODE -ne 0) { throw 'Bounded journal regression fixture failed' }
    } finally { $env:CHAOS_TELEMETRY_ONLY=$null }

    # Run all ownership & kill-credit suites against this candidate's actual production headers.
    foreach ($ownershipLane in @('attribution','diagnostic','alias_registration','alias_publication','kill_credit_guard','map_capacity_guard','air_notifications')) {
        & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -Wno-unused-function -I $sdk "$mod\tests\$($ownershipLane)_test.c" -o "$mod\build\$($ownershipLane)_test.exe"
        if ($LASTEXITCODE -ne 0) { throw "$ownershipLane fixture compilation failed" }
        & "$mod\build\$($ownershipLane)_test.exe" | Tee-Object "$mod\build\$ownershipLane-tests.log"
        if ($LASTEXITCODE -ne 0) { throw "$ownershipLane fixture failed" }
    }

    $unissuedFixture=Join-Path $mod ('build\unissued-fixture-'+[guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force (Join-Path $unissuedFixture 'mods\.unpacked') | Out-Null
    try {
        $env:CHAOS_UNISSUED_ONLY='1'
        & "$mod\build\chaos_test.exe" $unissuedFixture | Tee-Object "$mod\build\unissued-tests.log"
        if ($LASTEXITCODE -ne 0) { throw 'Unissued constructor reservation fixture failed' }
    } finally { $env:CHAOS_UNISSUED_ONLY=$null }

    $portalFixture=Join-Path $mod ('build\portal-fixture-'+[guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force (Join-Path $portalFixture 'mods\.unpacked') | Out-Null
    try {
        $env:CHAOS_PORTAL64_ONLY='1'
        & "$mod\build\chaos_test.exe" $portalFixture | Tee-Object "$mod\build\portal-tests.log"
        if ($LASTEXITCODE -ne 0) { throw 'Physical breach attachment fixture failed' }
    } finally { $env:CHAOS_PORTAL64_ONLY=$null }

    $respawnFixture=Join-Path $mod ('build\respawn-air-fixture-'+[guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force (Join-Path $respawnFixture 'mods\.unpacked') | Out-Null
    try {
        $env:CHAOS_RESPAWN_AIR_ONLY='1'
        & "$mod\build\chaos_test.exe" $respawnFixture | Tee-Object "$mod\build\respawn-air-tests.log"
        if ($LASTEXITCODE -ne 0) { throw 'Fresh-avatar hostile-air grace fixture failed' }
    } finally { $env:CHAOS_RESPAWN_AIR_ONLY=$null }

    $factoryModeFixture=Join-Path $mod ('build\factory-mode-fixture-'+[guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force (Join-Path $factoryModeFixture 'mods\.unpacked') | Out-Null
    try {
        $env:CHAOS_FACTORY_MODE_ONLY='1'
        & "$mod\build\chaos_test.exe" $factoryModeFixture | Tee-Object "$mod\build\factory-mode-tests.log"
        if ($LASTEXITCODE -ne 0) { throw 'Current-pack factory-only air fixture failed' }
    } finally { $env:CHAOS_FACTORY_MODE_ONLY=$null }

    # 4. Standalone LuaJIT menu bridge suite
    & 'C:\Users\goode\AppData\Local\Programs\Python\Python313\python.exe' "$mod\tests\menu_test.py" | Tee-Object "$mod\build\menu-tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'Menu fixture failed' }

    # 5. Package & verify
    # package-mod now scans both installed game trees. Package only this explicit
    # source stage offline instead; delivery.py verifies every byte against source.
    Add-Type -AssemblyName System.IO.Compression
    $zipPath=Join-Path $out 'chaos-invasions-0.5.105.zip'
    $partialZip=$zipPath+'.partial'
    $zipStream=[IO.File]::Open($partialZip,[IO.FileMode]::Create)
    $archive=[IO.Compression.ZipArchive]::new($zipStream,[IO.Compression.ZipArchiveMode]::Create,$false)
    try {
        foreach ($member in (Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName)) {
            if ($member.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected staged link' }
            $relative=$member.FullName.Substring($stage.Length+1).Replace('\','/')
            $entry=$archive.CreateEntry('chaos-invasions/'+$relative,[IO.Compression.CompressionLevel]::Optimal)
            $entry.LastWriteTime=[DateTimeOffset]::new(1980,1,1,0,0,0,[TimeSpan]::Zero)
            $inputStream=[IO.File]::OpenRead($member.FullName)
            $outputStream=$entry.Open()
            try { $inputStream.CopyTo($outputStream) }
            finally { $outputStream.Dispose(); $inputStream.Dispose() }
        }
    } finally { $archive.Dispose(); $zipStream.Dispose() }
    Move-Item -LiteralPath $partialZip -Destination $zipPath -Force
    'Offline source ZIP; installed game trees not accessed by packaging.',"Zig=$zigVersion Root=$zigRoot" | Set-Content "$mod\build\package.log"
    & 'C:\Users\goode\AppData\Local\Programs\Python\Python313\python.exe' "$mod\tools\delivery.py" verify | Tee-Object "$mod\build\verify.log"
    if ($LASTEXITCODE -ne 0) { throw 'Delivery verification failed' }

    $zipPath=Join-Path $out 'chaos-invasions-0.5.105.zip'
    $zipItem=Get-Item -LiteralPath $zipPath
    $zipSha=(Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $folderHashJson=& $CliPath mod-hash --mod $stage
    if ($LASTEXITCODE -ne 0) { throw 'mod-hash failed' }
    $folderHash=($folderHashJson | ConvertFrom-Json).hash
    Write-Host "ZIP=$zipPath"
    Write-Host "Bytes=$($zipItem.Length)"
    Write-Host "Sha256=$zipSha"
    Write-Host "ContentHash=$folderHash"
} finally {
    $env:CHAOS_FACTORY_MODE_ONLY=$oldFactoryModeOuter; $env:CHAOS_RESPAWN_AIR_ONLY=$oldRespawnAirOuter; $env:CHAOS_HOST_CARDINALITY_ONLY=$oldHostCardinalityOuter; $env:CHAOS_D12_RATIO_ONLY=$oldRatioOuter; $env:CHAOS_D12_OBSERVATION_ONLY=$oldD12Outer; $env:CHAOS_CATCHUP_ONLY=$oldCatchupOuter; $env:CHAOS_ALIAS_ONLY=$oldAliasOuter; $env:CHAOS_TELEMETRY_ONLY=$oldTelemetryOuter; $env:CHAOS_RECYCLER_ONLY=$oldRecyclerOuter; $env:CHAOS_RECYCLER_PRESSURE_ONLY=$oldRecyclerPressureOuter
    $env:TEMP=$oldTemp; $env:TMP=$oldTmp; $env:ZIG_GLOBAL_CACHE_DIR=$oldGlobal; $env:ZIG_LOCAL_CACHE_DIR=$oldLocal
    if (Test-Path -LiteralPath $gameLink) {
        $gameJunction = Get-Item -LiteralPath $gameLink -Force
        if (!($gameJunction.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Expected game junction' }
        $gameJunction.Delete() # Remove only the junction, never its game files.
    }
    foreach ($ownedFixture in @($fixture,$catchupFixture,$aliasFixture)) {
      if (Test-Path -LiteralPath $ownedFixture) {
        $fixtureItem = Get-Item -LiteralPath $ownedFixture -Force
        $buildRoot = [IO.Path]::GetFullPath((Join-Path $mod 'build')) + [IO.Path]::DirectorySeparatorChar
        if (-not $fixtureItem.FullName.StartsWith($buildRoot, [StringComparison]::OrdinalIgnoreCase) -or
            ($fixtureItem.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe fixture cleanup path' }
        Remove-Item -LiteralPath $fixtureItem.FullName -Recurse -Force
      }
    }
}
