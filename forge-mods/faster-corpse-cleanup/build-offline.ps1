param(
    [string]$CliPath = '',
    [string]$ZigRoot = ''
)
$ErrorActionPreference='Stop'
$mod=$PSScriptRoot
if (-not $CliPath) {
    $CliPath = if (Test-Path -LiteralPath 'C:\Users\goode\Clonedivers-QA\project\HellForge\app\cli\HellForge.Cli.exe') {
        'C:\Users\goode\Clonedivers-QA\project\HellForge\app\cli\HellForge.Cli.exe'
    } else {
        'D:\HellForge\app\cli\HellForge.Cli.exe'
    }
}
$zigRoot = if ($ZigRoot) { $ZigRoot } elseif (Test-Path -LiteralPath 'C:\Users\goode\Clonedivers-QA\project\HellForge\tools\zig\zig.exe') { 'C:\Users\goode\Clonedivers-QA\project\HellForge\tools\zig' } elseif (Test-Path -LiteralPath 'D:\HellForge\tools\zig\zig.exe') { 'D:\HellForge\tools\zig' } else { 'D:\ClaudeWork\workstreams-v21\code-mods\tools\zig' }
$globalZigCache = Join-Path $mod 'build\zig-global'
$workspace=Join-Path $mod 'build\workspace'
$stage=Join-Path $workspace 'mods\faster-corpse-cleanup'
$sdk=Join-Path $workspace 'app\sdk'
$compiler=Join-Path $workspace 'tools\zig'
$out=Join-Path $mod 'dist'
$fixture=Join-Path $mod ('build\fixture-'+[guid]::NewGuid().ToString('N'))

# Resolve each existing directory component, including a short-path workspace junction.
function Resolve-CleanupBuildPath([string]$Path,[int]$LinkDepth=0) {
    if($LinkDepth -gt 16){throw "Build-path link resolution exceeds16 links"}
    $absolute=[IO.Path]::GetFullPath($Path)
    $root=[IO.Path]::GetPathRoot($absolute)
    $resolved=$root
    foreach($part in $absolute.Substring($root.Length).Split([char[]]'\/',[StringSplitOptions]::RemoveEmptyEntries)) {
        $resolved=Join-Path $resolved $part
        if(Test-Path -LiteralPath $resolved) {
            $item=Get-Item -LiteralPath $resolved -Force
            if($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                # FileSystem provider Target is available in Windows PowerShell5.1.
                # Only a single explicit absolute local target is accepted; unknown
                # reparse types, relative targets and remote/device paths fail closed.
                $targets=@($item.Target)
                if($item.LinkType -notin @('Junction','SymbolicLink') -or $targets.Count -ne 1 -or
                   !($targets[0] -is [string]) -or $targets[0] -notmatch '^[A-Za-z]:[\\/]') {
                    throw "Unsupported or ambiguous build-path reparse point: $resolved"
                }
                $resolved=Resolve-CleanupBuildPath $targets[0] ($LinkDepth+1)
            }
        }
    }
    [IO.Path]::GetFullPath($resolved).TrimEnd('\','/')
}
function Remove-CleanupBuildDirectory([string]$Path,[string]$AllowedRoot) {
    if(!(Test-Path -LiteralPath $Path)){return}
    $item=Get-Item -LiteralPath $Path -Force
    if(!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Refusing non-directory/reparse deletion target: $Path"
    }
    $resolved=Resolve-CleanupBuildPath $Path
    $allowed=(Resolve-CleanupBuildPath $AllowedRoot)+[IO.Path]::DirectorySeparatorChar
    if(!$resolved.StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase)) {
        throw "Build deletion target escapes allowed root: $resolved"
    }
    if(Get-ChildItem -LiteralPath $Path -Recurse -Force | Where-Object {$_.Attributes -band [IO.FileAttributes]::ReparsePoint} | Select-Object -First 1) {
        throw "Refusing recursive deletion containing reparse points: $resolved"
    }
    Remove-Item -LiteralPath $Path -Recurse -Force
}
$expectedZip=Join-Path $out 'faster-corpse-cleanup-1.0.6-clonedivers.22.zip'
Remove-CleanupBuildDirectory $stage (Join-Path $mod 'build\workspace\mods')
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

Copy-Item "$mod\src","$mod\notices","$mod\reference" $stage -Recurse -Force
Copy-Item -LiteralPath (Join-Path (Split-Path $mod -Parent) 'shared\clonedivers_host_options.h') -Destination "$stage\src\clonedivers_host_options.h" -Force
Copy-Item -LiteralPath (Join-Path (Split-Path $mod -Parent) 'shared\clonedivers_em_layout.h') -Destination "$stage\src\clonedivers_em_layout.h" -Force
Copy-Item "$mod\hellforge-mod.json","$mod\config.ini","$mod\LICENSE.txt","$mod\LICENSE-CLIENT-INTERFACE.txt","$mod\LICENSE-MENU-ADAPTER.txt","$mod\LICENSE-SDK.txt","$mod\README.md","$mod\CHANGELOG.md","$mod\PATCH_NOTES.md","$mod\THIRD-PARTY-NOTICES.md" $stage -Force

$oldTemp=$env:TEMP; $oldTmp=$env:TMP; $oldGlobal=$env:ZIG_GLOBAL_CACHE_DIR; $oldLocal=$env:ZIG_LOCAL_CACHE_DIR
try {
    $env:TEMP=Join-Path $mod 'build'; $env:TMP=$env:TEMP
    $env:ZIG_GLOBAL_CACHE_DIR=$globalZigCache
    $env:ZIG_LOCAL_CACHE_DIR=Join-Path $mod 'build\zig-local'

    # 1. Explicit strict zig cc -O2 -Wall -Wextra -Werror check across all C translation units
    $cSources = Get-ChildItem -LiteralPath "$stage\src" -Filter '*.c' | Sort-Object Name | ForEach-Object { $_.FullName }
    & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -shared -O2 -Wall -Wextra -Werror -Wno-unused-function -s -I $sdk -I "$stage\src" @cSources -o "$mod\build\strict_corpse_cleanup.dll"
    if ($LASTEXITCODE -ne 0) { throw 'Strict zig cc -Wall -Wextra -Werror DLL build failed' }

    # 2. Official HellForge.Cli build-mod
    & $CliPath build-mod --mod $stage | Tee-Object "$mod\build\build.log"
    if ($LASTEXITCODE -ne 0) { throw 'HellForge.Cli build-mod failed' }
    Copy-Item "$stage\corpse_cleanup.dll" $mod -Force

    # 3. Build and execute host/joiner + host-options unit test suite
    & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -Wno-unused-function -I $sdk -I "$mod\src" -I (Join-Path (Split-Path $mod -Parent) 'shared') "$mod\tests\corpse_cleanup_test.c" -o "$mod\build\corpse_cleanup_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Unit test compilation failed' }
    & "$mod\build\corpse_cleanup_test.exe" $fixture | Tee-Object "$mod\build\tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'Unit test execution failed' }

    # Each lifecycle test needs fresh static dispatcher state and isolated settings.
    foreach ($scenario in @('reject-end','end-at-init','replay-reject','replay-ok','end-in-batch')) {
        $caseRoot=Join-Path $fixture $scenario
        & "$mod\build\corpse_cleanup_test.exe" $caseRoot $scenario | Tee-Object "$mod\build\tests-$scenario.log"
        if ($LASTEXITCODE -ne 0) { throw "Cleanup lifecycle test failed: $scenario" }
    }
    # Functional current-health protection must remain in the official lane.
    & "$compiler\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -Wno-unused-function -I $sdk -I "$mod\src" -I (Join-Path (Split-Path $mod -Parent) 'shared') "$mod\tests\live_protection_test.c" -o "$mod\build\live_protection_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Live protection test compilation failed' }
    & "$mod\build\live_protection_test.exe" | Tee-Object "$mod\build\live-protection-tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'Live protection tests failed' }
    # Package only this explicit stage. package-mod probes installed game
    # trees, which are unrelated to the offline source ZIP.
    $zipPath = $expectedZip
    Add-Type -AssemblyName System.IO.Compression
    $partialZip = $zipPath + '.partial'
    $zipStream = [IO.File]::Open($partialZip, [IO.FileMode]::Create)
    try {
        $archive = [IO.Compression.ZipArchive]::new($zipStream,[IO.Compression.ZipArchiveMode]::Create,$true)
        try {
            foreach ($member in (Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName)) {
                if ($member.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unexpected staged link' }
                $relative = $member.FullName.Substring($stage.Length+1).Replace('\','/')
                if ($relative -eq 'corpse_cleanup.dll') { continue }
                if ($relative -match '\.(dll|exe|pdb|lib)$') { throw "Unexpected binary $relative" }
                $entry = $archive.CreateEntry('faster-corpse-cleanup/'+$relative,[IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = [DateTimeOffset]::new(1980,1,1,0,0,0,[TimeSpan]::Zero)
                $inputStream = [IO.File]::OpenRead($member.FullName)
                try {
                    $outputStream = $entry.Open()
                    try { $inputStream.CopyTo($outputStream) }
                    finally { $outputStream.Dispose() }
                } finally { $inputStream.Dispose() }
            }
        } finally { $archive.Dispose() }
    } finally { $zipStream.Dispose() }
    Move-Item -LiteralPath $partialZip -Destination $zipPath -Force
    "Offline source ZIP $zipPath" | Set-Content "$mod\build\package.log"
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
    Remove-CleanupBuildDirectory $fixture (Join-Path $mod 'build')
}
