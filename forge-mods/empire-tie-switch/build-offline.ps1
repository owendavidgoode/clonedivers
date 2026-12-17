param(
    [string]$Zig = 'D:\ClaudeWork\empire-forge\tie-prerequisites-astra\source\tools\zig',
    [string]$SdkRoot = 'D:\ClaudeWork\hellforge-0.5-probe\hf05\app\sdk',
    [string]$BuildRoot = 'D:\ClaudeWork\swarm-packs\empire-r58-visuals\tie-build',
    [string]$ClonesStagedRoot = 'D:\ClaudeWork\swarm-packs\clones-r28-local03',
    [string]$Out = (Join-Path $PSScriptRoot 'dist'),
    [string]$StagedData = (Join-Path $BuildRoot 'staged-data')
)
$ErrorActionPreference = 'Stop'
$mod = $PSScriptRoot
$zigExe = Join-Path $Zig 'zig.exe'
if (!(Test-Path -LiteralPath $zigExe)) { throw "Offline Zig compiler not found at $zigExe" }
if (!(Test-Path -LiteralPath (Join-Path $SdkRoot 'hellforge_mod.h'))) { throw "SDK v20 headers not found at $SdkRoot" }

$workspace = Join-Path $BuildRoot ('workspace-0.4.9-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
$stage = Join-Path $workspace 'mods\empire-tie-switch'
$sdk = Join-Path $workspace 'app\sdk'
# prepare_tie.py stages the legacy 135-part fixture closure under BuildRoot for regression testing.
if (!(Test-Path -LiteralPath "$stagedData\9ba626afa44a3aa3.patch_2000")) { throw 'Run prepare_tie.py first to stage patch_2000 test fixture' }
if (Test-Path -LiteralPath $stage) { throw "Use a fresh build workspace: $stage" }
New-Item -ItemType Directory -Force $BuildRoot, $sdk, $stage, $Out | Out-Null

Copy-Item -LiteralPath (Get-ChildItem -LiteralPath $SdkRoot -Filter '*.h').FullName -Destination $sdk -Force

Copy-Item -LiteralPath "$mod\src" -Destination $stage -Recurse -Force
Copy-Item -LiteralPath "$mod\hellforge-mod.json", "$mod\README.md", "$mod\CREDITS.md" -Destination $stage -Force

$manifest = Get-Content -LiteralPath "$stage\hellforge-mod.json" -Raw | ConvertFrom-Json
$ver = $manifest.version
$modId = $manifest.id
$dllName = $manifest.code.dll

$oldTemp = $env:TEMP; $oldTmp = $env:TMP; $oldGlobal = $env:ZIG_GLOBAL_CACHE_DIR; $oldLocal = $env:ZIG_LOCAL_CACHE_DIR
$fixture = Join-Path $BuildRoot ('fixtures-' + [guid]::NewGuid().ToString('N'))
try {
    $env:TEMP = $BuildRoot; $env:TMP = $env:TEMP
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $BuildRoot 'zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $BuildRoot 'zig-local'
    New-Item -ItemType Directory -Force $env:ZIG_GLOBAL_CACHE_DIR, $env:ZIG_LOCAL_CACHE_DIR | Out-Null

    # 1. Strict zig cc -std=c11 -O2 -Wall -Wextra -Werror DLL build against SDK v20
    $builtDll = Join-Path $BuildRoot $dllName
    & $zigExe cc -std=c11 -target x86_64-windows-gnu -shared -O2 -Wall -Wextra -Werror -s -I $sdk -I "$stage\src" "$stage\src\empire_tie_switch.c" -o $builtDll
    if ($LASTEXITCODE -ne 0) { throw 'Strict zig cc -Wall -Wextra -Werror DLL build failed' }
    Copy-Item -LiteralPath $builtDll -Destination (Join-Path $mod $dllName) -Force

    # 2. Strict zig cc -std=c11 -O2 -Wall -Wextra -Werror C11 regression suite
    & $zigExe cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -I $sdk -I "$mod\src" "$mod\tests\tie_test.c" -o "$BuildRoot\tie_test.exe" -municode
    if ($LASTEXITCODE -ne 0) { throw 'Test host compilation failed' }
    & "$BuildRoot\tie_test.exe" $stagedData $fixture | Tee-Object -FilePath "$BuildRoot\tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'Regression checks failed' }

    # 3. Scan installable Empire & Clones staged packs
    '' | Set-Content -LiteralPath "$BuildRoot\candidate-gate.log" -Encoding UTF8
    & "$BuildRoot\tie_test.exe" --scan $stagedData | Tee-Object -FilePath "$BuildRoot\candidate-gate.log" -Append
    if ($LASTEXITCODE -ne 0) { throw 'Empire staged closure failed' }
    foreach ($tier in @('full', 'lighter', 'reduced1024', 'reduced512', 'potato256')) {
        $tierDir = Join-Path $ClonesStagedRoot $tier
        if (!(Test-Path -LiteralPath $tierDir)) { throw "Missing Clones tier: $tierDir" }
        & "$BuildRoot\tie_test.exe" --scan $tierDir | Tee-Object -FilePath "$BuildRoot\candidate-gate.log" -Append
        if ($LASTEXITCODE -ne 0) { throw "Clones closure failed: $tier" }
    }

    if (Test-Path -LiteralPath (Join-Path $stage 'data')) { throw 'Code-only package unexpectedly holds data' }

    # 4. Deterministic ModPackage zip & ModSets.ContentHash (exact match to HellForge.Core/ModPackage.cs)
    $zipPath = Join-Path $Out ("empire-tie-switch-$ver.zip")

    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $relFiles = Get-ChildItem -LiteralPath $stage -Recurse -File | ForEach-Object {
        $rel = $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
        $parts = $rel.Split('/')
        $isWs = ($parts | Where-Object { $_.StartsWith('.') -or $_.StartsWith('~$') }).Count -gt 0 -or
                $parts[0] -eq 'build' -or
                $rel.EndsWith('.user', [StringComparison]::OrdinalIgnoreCase) -or
                $rel.EndsWith('.tmp', [StringComparison]::OrdinalIgnoreCase)
        $isSrcOut = ($rel -eq $dllName) -or
                    $rel.EndsWith('.lib', [StringComparison]::OrdinalIgnoreCase) -or
                    $rel.EndsWith('.pdb', [StringComparison]::OrdinalIgnoreCase)
        if (-not $isWs -and -not $isSrcOut) { $rel }
    }
    $sortedList = [System.Collections.Generic.List[string]]::new()
    foreach ($r in $relFiles) { [void]$sortedList.Add($r) }
    $sortedList.Sort([System.StringComparer]::Ordinal)

    $stamp = [DateTimeOffset]::new(2026, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
    $fs = [System.IO.File]::Open($zipPath, [System.IO.FileMode]::Create, [System.IO.FileAccess]::ReadWrite)
    try {
        $za = [System.IO.Compression.ZipArchive]::new($fs, [System.IO.Compression.ZipArchiveMode]::Create, $false)
        try {
            foreach ($rel in $sortedList) {
                $entry = $za.CreateEntry("empire-tie-switch/$rel", [System.IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = $stamp
                $inBytes = [System.IO.File]::ReadAllBytes((Join-Path $stage ($rel.Replace('/', '\'))))
                $es = $entry.Open()
                try { $es.Write($inBytes, 0, $inBytes.Length) } finally { $es.Dispose() }
            }
        } finally { $za.Dispose() }
    } finally { $fs.Dispose() }

    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.Append("$modId|$ver`n")
    foreach ($rel in $sortedList) {
        $fSha = (Get-FileHash -LiteralPath (Join-Path $stage ($rel.Replace('/', '\'))) -Algorithm SHA256).Hash.ToUpperInvariant()
        [void]$sb.Append("$rel|$fSha`n")
    }
    $shaAlg = [System.Security.Cryptography.SHA256]::Create()
    $blockBytes = [System.Text.Encoding]::UTF8.GetBytes($sb.ToString())
    $modHash = ([System.BitConverter]::ToString($shaAlg.ComputeHash($blockBytes)).Replace('-', '')).ToLowerInvariant()

    $zipSha = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $dllSha = (Get-FileHash -LiteralPath $builtDll -Algorithm SHA256).Hash.ToLowerInvariant()
    $zipLen = (Get-Item -LiteralPath $zipPath).Length
    Write-Output "ZIP=$zipPath"
    Write-Output "Bytes=$zipLen"
    Write-Output "Sha256=$zipSha"
    Write-Output "DllSha256=$dllSha"
    Write-Output "ContentHash=$modHash"
} finally {
    # Keep regression fixtures inside BuildRoot as reviewable evidence.
    $env:TEMP = $oldTemp; $env:TMP = $oldTmp; $env:ZIG_GLOBAL_CACHE_DIR = $oldGlobal; $env:ZIG_LOCAL_CACHE_DIR = $oldLocal
}
