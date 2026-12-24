param(
    [string]$CliPath = '',
    [string]$ZigRoot = '',
    # The HellForge install whose game files, SDK globals and Smarter SEAF 1.1.0 archive the steering layout is checked against.
    [string]$HellForgeRoot = '',
    [string]$PythonPath = 'python.exe',
    [string]$BuildDir = '',
    [string]$GameText = '',
    [string]$ExeText = ''
)
$ErrorActionPreference='Stop'
$mod=$PSScriptRoot
if (!$BuildDir) { $BuildDir = Join-Path $mod 'build' }
$BuildDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDir)
if (!$CliPath) {
    if (!$ZigRoot) { $ZigRoot = Split-Path -Path (Get-Command -Name 'zig.exe' -CommandType Application).Source -Parent }
    $CliPath = Join-Path (Split-Path (Split-Path $ZigRoot -Parent) -Parent) 'app\cli\HellForge.Cli.exe'
}
$cliRoot = Split-Path (Split-Path (Split-Path $CliPath -Parent) -Parent) -Parent
if (!$ZigRoot) { $ZigRoot = Join-Path $cliRoot 'tools\zig' }
if (!$HellForgeRoot) { $HellForgeRoot = $cliRoot }
if ([bool]$GameText -ne [bool]$ExeText) { throw 'Supply both unpacked .text captures together' }
$globalZigCache = Join-Path $BuildDir 'zig-global'
$workspace=Join-Path $BuildDir 'workspace'
$stage=Join-Path $workspace 'mods\heavy'
$sdk=Join-Path $workspace 'app\sdk'
$compiler=Join-Path $workspace 'tools\zig'
$out=Join-Path $mod 'dist'
$fixture=Join-Path $BuildDir ('fixture-'+[guid]::NewGuid().ToString('N'))

foreach ($dir in $BuildDir,$workspace,(Split-Path $compiler),(Split-Path $stage),(Split-Path $sdk)) {
    if ((Test-Path -LiteralPath $dir) -and
        ((Get-Item -LiteralPath $dir -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Unsafe build directory: $dir"
    }
}
$ZigRoot = (Resolve-Path -LiteralPath $ZigRoot).ProviderPath.TrimEnd('\','/')
if (!(Test-Path -LiteralPath $compiler)) {
    New-Item -ItemType Directory -Force -Path (Split-Path $compiler) | Out-Null
    New-Item -ItemType Junction -Path $compiler -Target $ZigRoot | Out-Null
}
$compilerLink = Get-Item -LiteralPath $compiler -Force
if ($compilerLink.LinkType -ne 'Junction' -or
    [IO.Path]::GetFullPath(@($compilerLink.Target)[0]).TrimEnd('\','/') -ne $ZigRoot) {
    throw "Compiler junction target differs from $ZigRoot at $compiler"
}
$zigVersion = (& "$compiler\zig.exe" version | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $zigVersion -cne '0.17.0') {
    throw "Expected Zig 0.17.0 at $ZigRoot, got '$zigVersion' (exit $LASTEXITCODE)"
}
Write-Host "ZigVersion=$zigVersion"
"ZigVersion=$zigVersion","ZigRoot=$ZigRoot" | Set-Content -LiteralPath "$BuildDir\compiler.log"

$sdkSource = Join-Path $cliRoot 'app\sdk'
if (!(Test-Path -LiteralPath (Join-Path $sdkSource 'hellforge_mod.h'))) { throw 'HellForge CLI SDK missing' }
if ((Resolve-Path -LiteralPath $sdkSource).ProviderPath -eq $sdk) { throw 'SDK source overlaps staging' }
foreach ($dir in $stage,$sdk) {
    if (!(Test-Path -LiteralPath $dir)) { continue }
    $stageItem = Get-Item -LiteralPath $dir -Force
    if (!$stageItem.PSIsContainer -or $stageItem.FullName -ne [IO.Path]::GetFullPath($dir) -or
        ($stageItem.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe build staging directory' }
    if ($dir -eq $sdk -and (Get-ChildItem -LiteralPath $dir -Force | Where-Object {
        $_.PSIsContainer -or ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        ($_.Extension -ne '.h' -and $_.Name -ne 'tools.json')
    })) { throw 'Unexpected SDK staging contents' }
    Remove-Item -LiteralPath $stageItem.FullName -Recurse -Force
}
New-Item -ItemType Directory -Force $stage,$sdk,$fixture,$out,$globalZigCache | Out-Null
Get-ChildItem -LiteralPath $sdkSource -File -Filter '*.h' | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $sdk -Force
}
if (Test-Path -LiteralPath (Join-Path $sdkSource 'tools.json')) { Copy-Item -LiteralPath (Join-Path $sdkSource 'tools.json') -Destination $sdk -Force }
$gameLink = Join-Path $workspace 'game'
# Offline compilation and source packaging never need a game-directory junction.
if (Test-Path -LiteralPath $gameLink) {
    $oldGameLink=Get-Item -LiteralPath $gameLink -Force
    if (!($oldGameLink.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Expected game junction' }
    $oldGameLink.Delete()
}

# 1. Build the Lua bridge and Republic assets from the pinned local templates.
# Set HF_LUA51_DLL to the offline LuaJIT runtime if lua51.dll is not in the loader path.
& $PythonPath -I "$mod\tools\pack_lua_900.py"
if ($LASTEXITCODE -ne 0) { throw 'Lua patch_900 pack/verify failed' }

# 1b. Always verify packed files, SDK globals and upstream constants. The
# unpacked captures additionally verify instruction patterns and flight inputs.
& $PythonPath -I "$mod\tools\verify_steer_layout.py" --known-build $HellForgeRoot
if ($LASTEXITCODE -ne 0) { throw 'Steering layout known-build check failed' }
if ($GameText) {
    & $PythonPath -I "$mod\tools\verify_steer_layout.py" --captures $GameText $ExeText
    if ($LASTEXITCODE -ne 0) { throw 'Unpacked flight and steering layout check failed' }
}

Copy-Item -LiteralPath "$mod\src","$mod\data" -Destination $stage -Recurse -Force
Copy-Item -LiteralPath "$mod\..\shared\clonedivers_host_options.h","$mod\..\shared\clonedivers_em_layout.h" -Destination "$stage\src" -Force
Copy-Item -LiteralPath "$mod\CMakeLists.txt","$mod\CMakePresets.json","$mod\galactic-war-effects.json","$mod\hellforge-mod.json","$mod\options.ini","$mod\README.md" -Destination $stage -Force

$oldTemp=$env:TEMP; $oldTmp=$env:TMP; $oldGlobal=$env:ZIG_GLOBAL_CACHE_DIR; $oldLocal=$env:ZIG_LOCAL_CACHE_DIR
try {
    $env:TEMP=$BuildDir; $env:TMP=$env:TEMP
    $env:ZIG_GLOBAL_CACHE_DIR=$globalZigCache
    $env:ZIG_LOCAL_CACHE_DIR=Join-Path $BuildDir 'zig-local'

    # 2. Strict zig c++ -std=c++17 -O2 -Wall -Werror check across all C++ translation units
    $cppSources = Get-ChildItem -LiteralPath "$stage\src" -Recurse -Filter '*.cpp' | Sort-Object FullName | ForEach-Object { $_.FullName }
    & "$compiler\zig.exe" c++ -std=c++17 -target x86_64-windows-gnu -shared -O2 -Wall -Werror -Wno-unused-parameter -s -I $sdk -I "$stage\src" @cppSources -o "$BuildDir\strict_heavy_seaf_presence.dll"
    if ($LASTEXITCODE -ne 0) { throw 'Strict zig c++ -Wall -Werror DLL build failed' }

    # 3. Official HellForge.Cli build-mod
    $buildJson = & $CliPath build-mod --mod $stage | Tee-Object "$BuildDir\build.log"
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
    & "$compiler\zig.exe" c++ -std=c++17 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -Wno-unused-function -I $sdk -I "$mod\src" -I "$mod\..\shared" "$mod\tests\heavy_seaf_test.cpp" -o "$BuildDir\heavy_seaf_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'heavy_seaf_test compilation failed' }
    & "$BuildDir\heavy_seaf_test.exe" $fixture "$stage\data\9ba626afa44a3aa3.patch_900" | Tee-Object "$BuildDir\tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'heavy_seaf_test failed' }

    & "$compiler\zig.exe" c++ -std=c++17 -target x86_64-windows-gnu -O2 -Wall -Werror -I "$mod\src" -I "$mod\..\shared" "$mod\tests\steer_test.cpp" -o "$BuildDir\steer_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'steer_test compilation failed' }
    & "$BuildDir\steer_test.exe" | Tee-Object "$BuildDir\steer-tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'steer_test failed' }

    # The pool fixture includes squad_pool.cpp and links the other production units.
    $poolSources = @($cppSources | Where-Object { [IO.Path]::GetFileName($_) -ne 'squad_pool.cpp' })
    & "$compiler\zig.exe" c++ -std=c++17 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -Wno-unused-function -I $sdk -I "$stage\src" "$mod\tests\squad_pool_test.cpp" @poolSources -o "$BuildDir\squad_pool_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'squad_pool_test compilation failed' }
    & "$BuildDir\squad_pool_test.exe" | Tee-Object "$BuildDir\squad-pool-tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'squad_pool_test failed' }

    # Run both ownership suites against this candidate's actual production headers.
    foreach ($ownershipLane in @('attribution','diagnostic')) {
        & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -Wno-unused-function -I $sdk "$mod\tests\$($ownershipLane)_test.c" -o "$BuildDir\$($ownershipLane)_test.exe"
        if ($LASTEXITCODE -ne 0) { throw "$ownershipLane fixture compilation failed" }
        & "$BuildDir\$($ownershipLane)_test.exe" | Tee-Object "$BuildDir\$ownershipLane-tests.log"
        if ($LASTEXITCODE -ne 0) { throw "$ownershipLane fixture failed" }
    }

    # 5. Package zip & compute SHA-256 + ContentHash
    # Preserve earlier candidate ZIPs as immutable rollback evidence.
    $version = (Get-Content -LiteralPath "$stage\hellforge-mod.json" -Raw | ConvertFrom-Json).version
    $zipPath=Join-Path $out "Clonedivers-Heavy-SEAF-$version.zip"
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
    'Offline source ZIP; installed game trees not accessed by packaging.' | Set-Content -LiteralPath "$BuildDir\package.log"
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
        $buildRoot = [IO.Path]::GetFullPath($BuildDir) + [IO.Path]::DirectorySeparatorChar
        if (-not $fixtureItem.FullName.StartsWith($buildRoot, [StringComparison]::OrdinalIgnoreCase) -or
            ($fixtureItem.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe fixture cleanup path' }
        Remove-Item -LiteralPath $fixtureItem.FullName -Recurse -Force
    }
}
