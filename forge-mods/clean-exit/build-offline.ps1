param(
    [string]$CliPath = '',
    [string]$ZigRoot = '',
    [string]$SdkRoot = '',
    [string]$CapturePath = ''
)
$ErrorActionPreference = 'Stop'
$mod = $PSScriptRoot

$zigRootResolved = if ($ZigRoot) {
    $ZigRoot
} elseif (Test-Path -LiteralPath 'C:\Users\goode\Clonedivers-QA\project\HellForge\tools\zig\zig.exe') {
    'C:\Users\goode\Clonedivers-QA\project\HellForge\tools\zig'
} elseif (Test-Path -LiteralPath 'D:\ClaudeWork\empire-forge\tie-prerequisites-astra\source\tools\zig\zig.exe') {
    'D:\ClaudeWork\empire-forge\tie-prerequisites-astra\source\tools\zig'
} else {
    throw 'Offline zig.exe not found'
}

$sdkSource = if ($SdkRoot) {
    $SdkRoot
} elseif (Test-Path -LiteralPath 'C:\Users\goode\Clonedivers-QA\project\HellForge\app\sdk\hellforge_mod.h') {
    'C:\Users\goode\Clonedivers-QA\project\HellForge\app\sdk'
} elseif (Test-Path -LiteralPath 'D:\ClaudeWork\hellforge-0.5-probe\hf05\app\sdk\hellforge_mod.h') {
    'D:\ClaudeWork\hellforge-0.5-probe\hf05\app\sdk'
} else {
    throw 'HellForge SDK headers (hellforge_mod.h) not found'
}

$qaCli = if ($CliPath) {
    $CliPath
} elseif (Test-Path -LiteralPath 'C:\Users\goode\Clonedivers-QA\project\HellForge\app\cli\HellForge.Cli.exe') {
    'C:\Users\goode\Clonedivers-QA\project\HellForge\app\cli\HellForge.Cli.exe'
} else {
    ''
}

$zigExe = Join-Path $zigRootResolved 'zig.exe'
if (!(Test-Path -LiteralPath $zigExe)) { throw "Offline Zig compiler not found at $zigExe" }

$stage     = Join-Path $mod 'build\stage'
$sdkStage  = Join-Path $mod 'build\sdk'
$out       = Join-Path $mod 'dist'
$zigGlobal = if ($env:ZIG_GLOBAL_CACHE_DIR) { $env:ZIG_GLOBAL_CACHE_DIR } else { Join-Path $mod 'build\zig-global' }
$zigLocal  = if ($env:ZIG_LOCAL_CACHE_DIR) { $env:ZIG_LOCAL_CACHE_DIR } else { Join-Path $mod 'build\zig-local' }
$tmpDir    = Join-Path $mod 'build\tmp'
$fixture   = Join-Path $mod ('build\fixture-' + [guid]::NewGuid().ToString('N'))

if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
if (Test-Path -LiteralPath $sdkStage) { Remove-Item -LiteralPath $sdkStage -Recurse -Force }
New-Item -ItemType Directory -Force $stage, $sdkStage, $fixture, $out, $zigGlobal, $zigLocal, $tmpDir | Out-Null

Copy-Item (Join-Path $sdkSource '*.h') $sdkStage -Force
Copy-Item -LiteralPath "$mod\src" -Destination $stage -Recurse -Force
Copy-Item -LiteralPath "$mod\hellforge-mod.json", "$mod\README.md" -Destination $stage -Force

$manifest = Get-Content -LiteralPath "$stage\hellforge-mod.json" -Raw | ConvertFrom-Json
$version  = $manifest.version
$modId    = $manifest.id
$dllName  = $manifest.code.dll

$oldTemp = $env:TEMP; $oldTmp = $env:TMP
$oldGlobal = $env:ZIG_GLOBAL_CACHE_DIR; $oldLocal = $env:ZIG_LOCAL_CACHE_DIR
$oldLocalAppData = $env:LOCALAPPDATA
try {
    $env:TEMP = $tmpDir; $env:TMP = $tmpDir
    $env:ZIG_GLOBAL_CACHE_DIR = $zigGlobal
    $env:ZIG_LOCAL_CACHE_DIR  = $zigLocal
    $env:LOCALAPPDATA         = $fixture

    # 1. Strict C11 DLL build (-std=c11 -O2 -Wall -Wextra -Werror)
    $builtDll = Join-Path $mod ("build\$dllName")
    & $zigExe cc -std=c11 -target x86_64-windows-gnu -shared -O2 -Wall -Wextra -Werror -s -I $sdkStage -I "$stage\src" "$stage\src\clean_exit.c" -o $builtDll
    if ($LASTEXITCODE -ne 0) { throw 'Strict zig cc -Wall -Wextra -Werror DLL build failed' }

    # 2. Full C11 Bikeshed Task Pool Guard & Build 25480438 Capture Pin Verification Suite
    $bikeshedTestExe = Join-Path $mod 'build\test_bikeshed_guard.exe'
    & $zigExe cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -I $sdkStage -I "$mod\src" "$mod\tests\test_bikeshed_guard.c" -o $bikeshedTestExe -luser32
    if ($LASTEXITCODE -ne 0) { throw 'test_bikeshed_guard.c build failed' }
    if ($CapturePath -and !(Test-Path -LiteralPath $CapturePath -PathType Leaf)) {
        throw "Build 25480438 unpacked EXE capture unavailable at $CapturePath"
    }
    & $bikeshedTestExe $CapturePath | Tee-Object "$mod\build\test_bikeshed_guard.log"
    if ($LASTEXITCODE -ne 0) { throw 'test_bikeshed_guard.exe execution failed' }

    # 3. 0.2.1 Shutdown Watchdog & Teardown VEH Regression Suite
    $cleanExitTestExe = Join-Path $mod 'build\clean_exit_test.exe'
    & $zigExe cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -I $sdkStage -I "$mod\src" "$mod\tests\clean_exit_test.c" -o $cleanExitTestExe -luser32
    if ($LASTEXITCODE -ne 0) { throw 'clean_exit_test.c build failed' }
    & $cleanExitTestExe --private-desktop window_churn
    if ($LASTEXITCODE -ne 0) { throw 'Window churn regression failed' }
    Write-Host "PASS clean_exit_test window_churn"
    & $cleanExitTestExe --private-desktop selftest_false_kill | Out-Null
    if ($LASTEXITCODE -eq 0) { throw 'clean_exit_test selftest_false_kill failed to detect false TerminateProcess(0)' }
    Write-Host "PASS clean_exit_test selftest_false_kill"
    $luaDll = if ($env:CLEAN_EXIT_LUA51_DLL) { $env:CLEAN_EXIT_LUA51_DLL } else { 'C:\Users\goode\Clonedivers-QA\project\HellForge\game\bin\lua51.dll' }
    if (!(Test-Path -LiteralPath $luaDll -PathType Leaf)) { throw "Missing Lua test runtime $luaDll" }
    foreach ($mode in @(
        'normal', 'collector', 'slow_normal', 'fault', 'menu_fault',
        'crash_before_window_close', 'crash_before_wm_close', 'logic', 'inplay',
        'window_open_inplay', 'hidden_window_inplay', 'surviving_popup_after_destroy',
        'menu_hang', 'caught_probe_then_menu_quit', 'wm_close_hang', 'wm_close_ignored',
        'nonzero', 'hang'
    )) {
        & $cleanExitTestExe --private-desktop $mode | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "clean_exit_test.exe failed in mode '$mode' ($LASTEXITCODE)" }
        Write-Host "PASS clean_exit_test $mode"
    }

    # 4. Deterministic ZIP package & ModSets.ContentHash (byte-identical across consecutive runs)
    $zipPath = Join-Path $out ("clean-exit-$version.zip")

    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $relFiles = Get-ChildItem -LiteralPath $stage -Recurse -File | ForEach-Object {
        $rel = $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
        $parts = $rel.Split('/')
        $isWs = ($parts | Where-Object { $_.StartsWith('.') -or $_.StartsWith('~$') }).Count -gt 0 -or
                $parts[0] -eq 'build' -or
                $rel.EndsWith('.user', [StringComparison]::OrdinalIgnoreCase) -or
                $rel.EndsWith('.tmp', [StringComparison]::OrdinalIgnoreCase)
        $isSrcOut = ($rel -ieq $dllName) -or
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
                $entry = $za.CreateEntry("clean-exit/$rel", [System.IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = $stamp
                $inBytes = [System.IO.File]::ReadAllBytes((Join-Path $stage ($rel.Replace('/', '\'))))
                $es = $entry.Open()
                try { $es.Write($inBytes, 0, $inBytes.Length) } finally { $es.Dispose() }
            }
        } finally { $za.Dispose() }
    } finally { $fs.Dispose() }

    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.Append("$modId|$version`n")
    foreach ($rel in $sortedList) {
        $fSha = (Get-FileHash -LiteralPath (Join-Path $stage ($rel.Replace('/', '\'))) -Algorithm SHA256).Hash.ToUpperInvariant()
        [void]$sb.Append("$rel|$fSha`n")
    }
    $shaAlg = [System.Security.Cryptography.SHA256]::Create()
    try {
        $blockBytes = [System.Text.Encoding]::UTF8.GetBytes($sb.ToString())
        $folderHash = ([System.BitConverter]::ToString($shaAlg.ComputeHash($blockBytes)).Replace('-', '')).ToLowerInvariant()
    } finally { $shaAlg.Dispose() }

    if ($qaCli -and (Test-Path -LiteralPath $qaCli)) {
        $cliJson = (& $qaCli mod-hash --mod $zipPath | Out-String) | ConvertFrom-Json
        if ($LASTEXITCODE -ne 0) { throw 'HellForge.Cli mod-hash verification failed' }
        if ($cliJson.hash -ne $folderHash) {
            throw "ModSets.ContentHash mismatch: computed=$folderHash vs HellForge.Cli=$($cliJson.hash)"
        }
    }

    $zipItem = Get-Item -LiteralPath $zipPath
    $zipSha  = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $dllSha  = (Get-FileHash -LiteralPath $builtDll -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Host "ZIP=$zipPath"
    Write-Host "Bytes=$($zipItem.Length)"
    Write-Host "Sha256=$zipSha"
    Write-Host "DllSha256=$dllSha"
    Write-Host "ContentHash=$folderHash"
} finally {
    $env:TEMP = $oldTemp; $env:TMP = $oldTmp
    $env:ZIG_GLOBAL_CACHE_DIR = $oldGlobal; $env:ZIG_LOCAL_CACHE_DIR = $oldLocal
    $env:LOCALAPPDATA = $oldLocalAppData
    if (Test-Path -LiteralPath $fixture) { Remove-Item -LiteralPath $fixture -Recurse -Force -ErrorAction SilentlyContinue }
}
