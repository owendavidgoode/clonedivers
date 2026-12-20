param(
    [Parameter(Mandatory)][string]$Cli,
    [Parameter(Mandatory)][string]$Zig,
    [Parameter(Mandatory)][string]$BuildRoot,
    [Parameter(Mandatory)][string]$Out,
    [Parameter(Mandatory)][ValidateNotNullOrEmpty()][string[]]$GameText
)
$ErrorActionPreference = 'Stop'
$mod = $PSScriptRoot
$captures = @($GameText | ForEach-Object { (Resolve-Path -LiteralPath $_ -ErrorAction Stop).ProviderPath })
# Junctions return absolute Windows paths even when the input used '/'.
$Zig = (Resolve-Path -LiteralPath $Zig -ErrorAction Stop).ProviderPath.TrimEnd('\','/')
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$workspace = Join-Path $BuildRoot ('workspace-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$stage = Join-Path $workspace 'mods\doubled-stratagems'
$sdk = Join-Path $workspace 'app\sdk'
$tools = Join-Path $workspace 'tools'
New-Item -ItemType Directory -Force $sdk,$tools,$stage,$Out | Out-Null
$installedSdk = Join-Path (Split-Path (Split-Path $Cli -Parent) -Parent) 'sdk'
Get-ChildItem -LiteralPath $installedSdk -Filter '*.h' -File | Copy-Item -Destination $sdk
$compiler = Join-Path $tools 'zig'
Copy-Item -LiteralPath "$mod\src","$mod\tests" -Destination $stage -Recurse
Copy-Item -LiteralPath "$mod\hellforge-mod.json","$mod\README.md","$mod\build-offline.ps1" -Destination $stage
if (!(Test-Path -LiteralPath "$stage\src\clonedivers_host_options.h")) {
    Copy-Item -LiteralPath "$mod\..\shared\clonedivers_host_options.h" -Destination "$stage\src"
}
$oldTemp = $env:TEMP; $oldTmp = $env:TMP; $oldGlobal = $env:ZIG_GLOBAL_CACHE_DIR; $oldLocal = $env:ZIG_LOCAL_CACHE_DIR
try {
    $env:TEMP = $BuildRoot; $env:TMP = $env:TEMP
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $tools 'zig-cache'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $BuildRoot 'zig-local'
    New-Item -ItemType Junction -Path $compiler -Target $Zig | Out-Null
    $compilerLink = Get-Item -LiteralPath $compiler
    if ($compilerLink.LinkType -ne 'Junction' -or @($compilerLink.Target)[0] -ne $Zig) { throw 'Compiler junction target differs' }
    & $Cli build-mod --mod $stage | Tee-Object -FilePath "$BuildRoot\build.log"
    if ($LASTEXITCODE -ne 0) { throw 'build-mod failed' }
    if (!(Test-Path -LiteralPath "$stage\doubled_stratagems.dll")) { throw "Missing built DLL." }
    $test = "$BuildRoot\doubled_test.exe"
    & "$Zig\zig.exe" cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -Wno-unused-parameter -I $sdk "$stage\tests\doubled_test.c" -o $test
    if ($LASTEXITCODE -ne 0) { throw 'Test host compilation failed' }
    Push-Location $stage
    try {
        & $test @captures | Tee-Object -FilePath "$BuildRoot\test.log"
        if ($LASTEXITCODE -ne 0) { throw 'Offline regression checks failed' }
    } finally { Pop-Location }
    $modVer = (Get-Content -LiteralPath "$mod\hellforge-mod.json" -Raw | ConvertFrom-Json).version
    $zipPath = Join-Path $Out "doubled-stratagems-$modVer.zip"
    $members = @('README.md','build-offline.ps1','hellforge-mod.json',
                 'src/build_pins.h','src/clonedivers_host_options.h','src/doubled_stratagems.c',
                 'src/drop_prep.h','tests/doubled_test.c')
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $partialZip = $zipPath + '.partial'
    $zipStream = [IO.File]::Open($partialZip, [IO.FileMode]::Create)
    try {
        $writer = [IO.Compression.ZipArchive]::new($zipStream, [IO.Compression.ZipArchiveMode]::Create, $true)
        try {
            foreach ($relative in $members) {
                $entry = $writer.CreateEntry('doubled-stratagems/' + $relative, [IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = [DateTimeOffset]::new(1980,1,1,0,0,0,[TimeSpan]::Zero)
                $member = $entry.Open()
                try {
                    $inputFile = [IO.File]::OpenRead((Join-Path $stage $relative))
                    try { $inputFile.CopyTo($member) } finally { $inputFile.Dispose() }
                } finally { $member.Dispose() }
            }
        } finally { $writer.Dispose() }
    } finally { $zipStream.Dispose() }
    $archive = [IO.Compression.ZipFile]::OpenRead($partialZip)
    try {
        if ($archive.Entries.Count -ne $members.Count) { throw 'Unexpected ZIP contents' }
        foreach ($relative in $members) {
            $entry = $archive.GetEntry("doubled-stratagems/$relative")
            $stream = $entry.Open()
            try {
                if ((Get-FileHash -InputStream $stream).Hash -ne (Get-FileHash -LiteralPath "$stage\$relative").Hash) {
                    throw "ZIP member mismatch $relative"
                }
            } finally { $stream.Dispose() }
        }
        $zipSha = (Get-FileHash -LiteralPath $partialZip -Algorithm SHA256).Hash.ToLowerInvariant()
        $zipLen = (Get-Item -LiteralPath $partialZip).Length
        $hashJson = & $Cli mod-hash --mod $stage
        if ($LASTEXITCODE -ne 0) { throw 'mod-hash failed' }
        $receipt = $hashJson | ConvertFrom-Json
        if ($receipt.hash -notmatch '^[0-9a-f]{64}$' -or $receipt.files -ne $members.Count -or
            $receipt.id -ne 'clonedivers.doubled-stratagems' -or $receipt.version -ne $modVer) { throw 'Unexpected mod-hash receipt' }
        $modHash = $receipt.hash
        $hashJson | Set-Content -LiteralPath "$BuildRoot\mod-hash.json" -Encoding UTF8
    } finally { $archive.Dispose() }
    Move-Item -LiteralPath $partialZip -Destination $zipPath -Force
    "Offline source ZIP $zipPath" | Set-Content -LiteralPath "$BuildRoot\package.log"
    Write-Output "ZIP=$zipPath"
    Write-Output "Bytes=$zipLen"
    Write-Output "Sha256=$zipSha"
    Write-Output "ContentHash=$modHash"
} finally {
    $env:TEMP = $oldTemp; $env:TMP = $oldTmp; $env:ZIG_GLOBAL_CACHE_DIR = $oldGlobal; $env:ZIG_LOCAL_CACHE_DIR = $oldLocal
    $link = Get-Item -LiteralPath $compiler -ErrorAction SilentlyContinue
    if ($link -and $link.FullName -eq $compiler -and $link.LinkType -eq 'Junction' -and @($link.Target)[0] -eq $Zig) {
        [IO.Directory]::Delete($compiler, $false)
    }
}
