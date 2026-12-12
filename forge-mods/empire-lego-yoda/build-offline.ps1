param(
    [Parameter(Mandatory)][string]$Cli,
    [Parameter(Mandatory)][string]$Zig,
    [Parameter(Mandatory)][string[]]$Candidate,
    [Parameter(Mandatory)][string]$DeathWave,
    [string]$BuildRoot = (Join-Path $PSScriptRoot 'build'),
    [string]$Out = (Join-Path $PSScriptRoot 'dist')
)
$ErrorActionPreference = 'Stop'
$mod = $PSScriptRoot
$expected = 'f5f49f73e435113295fef77add8c4941b2b6fd7f0c1958ba1a8b3a9d038f4cef'
if ((Get-FileHash -LiteralPath $DeathWave -Algorithm SHA256).Hash -ne $expected) { throw 'Wrong DeathWave SHA256.' }
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$Candidate = @($Candidate | ForEach-Object { (Resolve-Path -LiteralPath $_).Path })
$workspace = Join-Path $BuildRoot ('workspace-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$stage = Join-Path $workspace 'mods\empire-lego-yoda'
$sharedStage = Join-Path $workspace 'mods\shared'
$sdk = Join-Path $workspace 'app\sdk'
$tools = Join-Path $workspace 'tools'
New-Item -ItemType Directory -Force $sdk,$tools,$stage,$sharedStage,$Out | Out-Null
$installedSdk = Join-Path (Split-Path (Split-Path $Cli -Parent) -Parent) 'sdk'
Copy-Item "$installedSdk\*.h" $sdk -Force
$compiler = Join-Path $tools 'zig'
if (!(Test-Path -LiteralPath $compiler)) { New-Item -ItemType Junction -Path $compiler -Target $Zig | Out-Null }
$compilerLink = Get-Item -LiteralPath $compiler
if ($compilerLink.LinkType -ne 'Junction' -or @($compilerLink.Target)[0] -ne $Zig) { throw 'Compiler junction target differs; refusing build.' }
Copy-Item "$mod\src","$mod\tests" $stage -Recurse -Force
New-Item -ItemType Directory "$stage\audio" | Out-Null
Copy-Item -LiteralPath "$mod\audio\stormtrooper-salute.source.json","$mod\audio\stormtrooper-salute.wav" -Destination "$stage\audio"
$cue = "$stage\audio\classic-lego-yoda-death.wav"
Copy-Item -LiteralPath $DeathWave -Destination $cue
if (Test-Path -LiteralPath "$mod\..\shared\clonedivers_em_layout.h") {
    Copy-Item -LiteralPath "$mod\..\shared\clonedivers_em_layout.h" -Destination $sharedStage -Force
    Copy-Item -LiteralPath "$mod\..\shared\clonedivers_em_layout.h" -Destination "$stage\src\clonedivers_em_layout.h" -Force
}
Copy-Item "$mod\hellforge-mod.json","$mod\README.md","$mod\CREDITS.md","$mod\build-offline.ps1","$mod\yoda-torsos.json" $stage -Force
$oldTemp = $env:TEMP; $oldTmp = $env:TMP; $oldGlobal = $env:ZIG_GLOBAL_CACHE_DIR; $oldLocal = $env:ZIG_LOCAL_CACHE_DIR
try {
    $env:TEMP = $BuildRoot; $env:TMP = $env:TEMP
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $tools 'zig-cache'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $BuildRoot 'zig-local'
    & $Cli build-mod --mod $stage | Tee-Object -FilePath "$BuildRoot\build.log"
    if ($LASTEXITCODE -ne 0) { throw 'build-mod failed' }
    if (!(Test-Path -LiteralPath "$stage\empire_lego_yoda.dll")) { throw "Missing built DLL." }
    & "$Zig\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -I $sdk "$mod\tests\yoda_test.c" -o "$BuildRoot\yoda_test.exe" -municode
    if ($LASTEXITCODE -ne 0) { throw 'Test host compilation failed' }
    Push-Location $stage
    try {
        foreach ($view in $Candidate) {
            $fixture = Join-Path $workspace ('fixtures-' + [guid]::NewGuid().ToString('N'))
            & "$BuildRoot\yoda_test.exe" $view $fixture $cue | Tee-Object -FilePath "$fixture.log"
            if ($LASTEXITCODE -ne 0) { throw 'Offline regression checks failed' }
        }
    } finally {
        Pop-Location
    }
    & $Cli package-mod --mod $stage --out $Out | Tee-Object -FilePath "$BuildRoot\package.log"
    if ($LASTEXITCODE -ne 0) { throw 'package-mod failed' }
    $modVer = (Get-Content -LiteralPath "$mod\hellforge-mod.json" -Raw | ConvertFrom-Json).version
    $zipPath = Join-Path $Out "empire-lego-yoda-$modVer.zip"
    if (!(Test-Path -LiteralPath $zipPath)) { throw 'Missing package.' }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($zipPath)
    try {
        $entries = @($archive.Entries | Where-Object { $_.FullName -eq 'empire-lego-yoda/audio/classic-lego-yoda-death.wav' })
        if ($entries.Count -ne 1) { throw 'Missing or ambiguous packaged death cue.' }
        $inputStream = $entries[0].Open()
        try {
            if ((Get-FileHash -InputStream $inputStream -Algorithm SHA256).Hash -ne $expected) { throw 'Packaged WAV SHA256 mismatch.' }
        } finally { $inputStream.Dispose() }
        $zipSha = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
        $zipLen = (Get-Item -LiteralPath $zipPath).Length
        $modHash = ($($Cli | ForEach-Object { & $_ mod-hash --mod $stage }) | ConvertFrom-Json).hash
        Write-Output "ZIP=$zipPath"
        Write-Output "Bytes=$zipLen"
        Write-Output "Sha256=$zipSha"
        Write-Output "ContentHash=$modHash"
    } finally { $archive.Dispose() }
} finally {
    $env:TEMP = $oldTemp; $env:TMP = $oldTmp; $env:ZIG_GLOBAL_CACHE_DIR = $oldGlobal; $env:ZIG_LOCAL_CACHE_DIR = $oldLocal
}
