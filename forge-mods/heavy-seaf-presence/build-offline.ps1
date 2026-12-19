param(
    [string]$CliPath = 'D:\HellForge\app\cli\HellForge.Cli.exe',
    [string]$ZigRoot = '',
    # The HellForge install whose game files, SDK globals and Smarter SEAF 1.1.0 archive the steering layout is checked against.
    [string]$HellForgeRoot = ''
)
$ErrorActionPreference='Stop'
$mod=$PSScriptRoot
$zigRoot = if ($ZigRoot) { $ZigRoot } elseif (Test-Path -LiteralPath 'D:\HellForge\tools\zig\zig.exe') { 'D:\HellForge\tools\zig' } else { 'D:\ClaudeWork\workstreams-v21\code-mods\tools\zig' }
$globalZigCache = Join-Path $mod 'build\zig-global'
$workspace=Join-Path $mod 'build\workspace'
$stage=Join-Path $workspace 'mods\heavy'
$sdk=Join-Path $workspace 'app\sdk'
$compiler=Join-Path $workspace 'tools\zig'
$out=Join-Path $mod 'dist'
$fixture=Join-Path $mod ('build\fixture-'+[guid]::NewGuid().ToString('N'))

if (Test-Path -LiteralPath $stage) {
    $stageItem = Get-Item -LiteralPath $stage -Force
    if ($stageItem.FullName -ne [IO.Path]::GetFullPath($stage) -or
        ($stageItem.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe build staging directory' }
    Remove-Item -LiteralPath $stageItem.FullName -Recurse -Force
}
New-Item -ItemType Directory -Force $stage,$sdk,(Split-Path $compiler),$fixture,$out,$globalZigCache | Out-Null
$cliSdk = Join-Path (Split-Path (Split-Path $CliPath -Parent) -Parent) 'sdk'
$sdkSource = if (Test-Path -LiteralPath (Join-Path $cliSdk 'hellforge_mod.h')) { $cliSdk } else { 'D:\ClaudeWork\hellforge-src\native\mod-sdk' }
Copy-Item (Join-Path $sdkSource '*.h') $sdk -Force
if (Test-Path -LiteralPath (Join-Path $sdkSource 'tools.json')) { Copy-Item -LiteralPath (Join-Path $sdkSource 'tools.json') -Destination $sdk -Force }
if ((Test-Path -LiteralPath $compiler) -and !(Test-Path -LiteralPath (Join-Path $compiler 'zig.exe'))) {
    $staleCompiler = Get-Item -LiteralPath $compiler -Force
    if ($staleCompiler.Attributes -band [IO.FileAttributes]::ReparsePoint) { $staleCompiler.Delete() }
}
if (!(Test-Path -LiteralPath $compiler)) {
    New-Item -ItemType Junction -Path $compiler -Target $zigRoot | Out-Null
}
$gameLink = Join-Path $workspace 'game'
# Offline compilation and source packaging never need a game-directory junction.
if (Test-Path -LiteralPath $gameLink) {
    $oldGameLink=Get-Item -LiteralPath $gameLink -Force
    if (!($oldGameLink.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Expected game junction' }
    $oldGameLink.Delete()
}

# 1. Repack data/9ba626afa44a3aa3.patch_900 from updated src/menu_bridge.lua & verify in LuaJIT
& 'C:\Users\goode\AppData\Local\Programs\Python\Python311\Scripts\uv.exe' run --no-project --offline --python 3.13 python -I "$mod\tools\pack_lua_900.py"
if ($LASTEXITCODE -ne 0) { throw 'Lua patch_900 pack/verify failed' }

# 1b. src/steer/layout.h must match build 25480438: file hashes, PE stamps, SDK globals and the upstream constants
if (!$HellForgeRoot) { $HellForgeRoot = Split-Path (Split-Path (Split-Path $CliPath -Parent) -Parent) -Parent }
& 'C:\Users\goode\AppData\Local\Programs\Python\Python311\Scripts\uv.exe' run --no-project --offline --python 3.13 python -I "$mod\tools\verify_steer_layout.py" --known-build $HellForgeRoot
if ($LASTEXITCODE -ne 0) { throw 'Steering layout known-build check failed' }

Copy-Item "$mod\src","$mod\data" $stage -Recurse -Force
Copy-Item "$mod\..\shared\clonedivers_host_options.h" "$stage\src\clonedivers_host_options.h" -Force
Copy-Item "$mod\..\shared\clonedivers_em_layout.h" "$stage\src\clonedivers_em_layout.h" -Force
Copy-Item "$mod\CMakeLists.txt","$mod\CMakePresets.json","$mod\galactic-war-effects.json","$mod\hellforge-mod.json","$mod\options.ini","$mod\README.md" $stage -Force

$oldTemp=$env:TEMP; $oldTmp=$env:TMP; $oldGlobal=$env:ZIG_GLOBAL_CACHE_DIR; $oldLocal=$env:ZIG_LOCAL_CACHE_DIR
try {
    $env:TEMP=Join-Path $mod 'build'; $env:TMP=$env:TEMP
    $env:ZIG_GLOBAL_CACHE_DIR=$globalZigCache
    $env:ZIG_LOCAL_CACHE_DIR=Join-Path $mod 'build\zig-local'

    # 2. Strict zig c++ -std=c++17 -O2 -Wall -Werror check across all C++ translation units
    $cppSources = Get-ChildItem -LiteralPath "$stage\src" -Recurse -Filter '*.cpp' | Sort-Object FullName | ForEach-Object { $_.FullName }
    & "$compiler\zig.exe" c++ -std=c++17 -target x86_64-windows-gnu -shared -O2 -Wall -Werror -Wno-unused-parameter -s -I $sdk -I "$stage\src" @cppSources -o "$mod\build\strict_heavy_seaf_presence.dll"
    if ($LASTEXITCODE -ne 0) { throw 'Strict zig c++ -Wall -Werror DLL build failed' }

    # 3. Official HellForge.Cli build-mod
    $buildJson = & $CliPath build-mod --mod $stage | Tee-Object "$mod\build\build.log"
    if ($LASTEXITCODE -ne 0) { throw 'HellForge.Cli build-mod failed' }
    $builtDll = (($buildJson | Out-String) | ConvertFrom-Json).dll
    # Keep the local compiler output outside the deterministic source archive.
    $builtItem = Get-Item -LiteralPath $builtDll -Force
    $expectedDll = [IO.Path]::GetFullPath((Join-Path $stage 'heavy_seaf_presence.dll'))
    $cachePrefix = [IO.Path]::GetFullPath((Join-Path $workspace 'temp\mod-builds\local.heavy-seaf-presence')) + [IO.Path]::DirectorySeparatorChar
    if ($builtItem.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected Heavy compiler link' }
    if ($builtItem.FullName -eq $expectedDll) {
        Move-Item -LiteralPath $builtItem.FullName -Destination "$mod\heavy_seaf_presence.dll" -Force
    } elseif ($builtItem.Name -eq 'heavy_seaf_presence.dll' -and
        $builtItem.FullName.StartsWith($cachePrefix, [StringComparison]::OrdinalIgnoreCase)) {
        Copy-Item -LiteralPath $builtItem.FullName -Destination "$mod\heavy_seaf_presence.dll" -Force
    } else { throw 'Unexpected Heavy compiler output path' }

    # 4. Build and execute C++17 unit test suite
    & "$compiler\zig.exe" c++ -std=c++17 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -Wno-unused-function -I $sdk -I "$mod\src" -I "$mod\..\shared" "$mod\tests\heavy_seaf_test.cpp" -o "$mod\build\heavy_seaf_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'heavy_seaf_test compilation failed' }
    & "$mod\build\heavy_seaf_test.exe" $fixture | Tee-Object "$mod\build\tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'heavy_seaf_test failed' }

    & "$compiler\zig.exe" c++ -std=c++17 -target x86_64-windows-gnu -O2 -Wall -Werror -I "$mod\src" -I "$mod\..\shared" "$mod\tests\steer_test.cpp" -o "$mod\build\steer_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'steer_test compilation failed' }
    & "$mod\build\steer_test.exe" | Tee-Object "$mod\build\steer-tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'steer_test failed' }

    # The pool fixture includes squad_pool.cpp and links the other production units.
    $poolSources = @($cppSources | Where-Object { [IO.Path]::GetFileName($_) -ne 'squad_pool.cpp' })
    & "$compiler\zig.exe" c++ -std=c++17 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -Wno-unused-function -I $sdk -I "$stage\src" "$mod\tests\squad_pool_test.cpp" @poolSources -o "$mod\build\squad_pool_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'squad_pool_test compilation failed' }
    & "$mod\build\squad_pool_test.exe" | Tee-Object "$mod\build\squad-pool-tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'squad_pool_test failed' }

    # Run both ownership suites against this candidate's actual production headers.
    foreach ($ownershipLane in @('attribution','diagnostic')) {
        & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -Wno-unused-function -I $sdk "$mod\tests\$($ownershipLane)_test.c" -o "$mod\build\$($ownershipLane)_test.exe"
        if ($LASTEXITCODE -ne 0) { throw "$ownershipLane fixture compilation failed" }
        & "$mod\build\$($ownershipLane)_test.exe" | Tee-Object "$mod\build\$ownershipLane-tests.log"
        if ($LASTEXITCODE -ne 0) { throw "$ownershipLane fixture failed" }
    }

    # 5. Package zip & compute SHA-256 + ContentHash
    # Preserve earlier candidate ZIPs as immutable rollback evidence.
    $zipPath=Join-Path $out 'Clonedivers-Heavy-SEAF-1.2.0-clonedivers.43.zip'
    Add-Type -AssemblyName System.IO.Compression
    $partialZip=$zipPath+'.partial'
    $zipStream=[IO.File]::Open($partialZip,[IO.FileMode]::Create)
    $archive=[IO.Compression.ZipArchive]::new($zipStream,[IO.Compression.ZipArchiveMode]::Create,$false)
    try {
        foreach ($member in (Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName)) {
            if ($member.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected staged link' }
            $relative=$member.FullName.Substring($stage.Length+1).Replace('\','/')
            $entry=$archive.CreateEntry('heavy/'+$relative,[IO.Compression.CompressionLevel]::Optimal)
            $entry.LastWriteTime=[DateTimeOffset]::new(1980,1,1,0,0,0,[TimeSpan]::Zero)
            $inputStream=[IO.File]::OpenRead($member.FullName)
            $outputStream=$entry.Open()
            try { $inputStream.CopyTo($outputStream) }
            finally { $outputStream.Dispose(); $inputStream.Dispose() }
        }
    } finally { $archive.Dispose(); $zipStream.Dispose() }
    Move-Item -LiteralPath $partialZip -Destination $zipPath -Force
    'Offline source ZIP; installed game trees not accessed by packaging.' | Set-Content "$mod\build\package.log"
    $zipItem = Get-Item -LiteralPath $zipPath
    $zipSha = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $folderHashJson = & $CliPath mod-hash --mod $stage
    if ($LASTEXITCODE -ne 0) { throw 'mod-hash failed' }
    $folderHash = ($folderHashJson | ConvertFrom-Json).hash
    Write-Host "ZIP=$zipPath"
    Write-Host "Bytes=$($zipItem.Length)"
    Write-Host "Sha256=$zipSha"
    Write-Host "ContentHash=$folderHash"
} finally {
    $env:TEMP=$oldTemp; $env:TMP=$oldTmp; $env:ZIG_GLOBAL_CACHE_DIR=$oldGlobal; $env:ZIG_LOCAL_CACHE_DIR=$oldLocal
    if (Test-Path -LiteralPath $gameLink) {
        $gameJunction = Get-Item -LiteralPath $gameLink -Force
        if (!($gameJunction.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Expected game junction' }
        $gameJunction.Delete() # Remove only the junction, never its game files.
    }
    if (Test-Path -LiteralPath $fixture) {
        $fixtureItem = Get-Item -LiteralPath $fixture -Force
        $buildRoot = [IO.Path]::GetFullPath((Join-Path $mod 'build')) + [IO.Path]::DirectorySeparatorChar
        if (-not $fixtureItem.FullName.StartsWith($buildRoot, [StringComparison]::OrdinalIgnoreCase) -or
            ($fixtureItem.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe fixture cleanup path' }
        Remove-Item -LiteralPath $fixtureItem.FullName -Recurse -Force
    }
}
