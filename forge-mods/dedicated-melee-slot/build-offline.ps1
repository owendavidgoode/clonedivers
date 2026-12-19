param(
    [Parameter(Mandatory)][Alias('Cli')][string]$CliPath,
    [Parameter(Mandatory)][Alias('Zig')][string]$ZigRoot,
    [Parameter(Mandatory)][ValidateNotNullOrEmpty()][string[]]$GameText,
    [Parameter(Mandatory)][string]$Lua51,
    [string]$SdkRoot,
    [string]$BuildRoot = (Join-Path $PSScriptRoot 'build'),
    [string]$Out = (Join-Path $PSScriptRoot 'dist'),
    [string]$Python = '3.13'
)
$ErrorActionPreference = 'Stop'
$mod = $PSScriptRoot
$captures = @($GameText | ForEach-Object { (Resolve-Path -LiteralPath $_).ProviderPath })
$Lua51 = (Resolve-Path -LiteralPath $Lua51).ProviderPath
$Zig = (Resolve-Path -LiteralPath $ZigRoot).ProviderPath.TrimEnd('\','/')
$Cli = (Resolve-Path -LiteralPath $CliPath).ProviderPath
if (!$SdkRoot) { $SdkRoot = Join-Path (Split-Path (Split-Path $Cli -Parent) -Parent) 'sdk' }
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$workspace = Join-Path $BuildRoot ('workspace-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$stage = Join-Path $workspace 'mods\dedicated-melee-slot'
$sdk = Join-Path $workspace 'app\sdk'
$tools = Join-Path $workspace 'tools'
$compiler = Join-Path $tools 'zig'
$fixture = Join-Path $workspace 'fixture'
New-Item -ItemType Directory -Force $sdk,$tools,$fixture,$stage,$Out | Out-Null
Get-ChildItem -LiteralPath $SdkRoot -Filter '*.h' -File | Copy-Item -Destination $sdk

# Stage only package inputs. Build and test the picker in this workspace so
# verification never rewrites data/, saves or settings in the source tree.
$members = @('CREDITS.md','LICENSE','README.md','build-offline.ps1',
             'data/9ba626afa44a3aa3.patch_920','data/9ba626afa44a3aa3.patch_920.gpu_resources',
             'data/9ba626afa44a3aa3.patch_920.stream','hellforge-mod.json',
             'picker/build.py','picker/check.lua','picker/data/sigs.json','picker/pack.py',
             'picker/src/melee_picker.lua','src/clonedivers_em_layout.h','src/melee_slot.c',
             'tests/melee_picker_test.py','tests/melee_slot_test.c','tests/test_picker_input_source.py')
foreach ($relative in $members) {
    if ($relative.StartsWith('data/')) { continue }
    $src = Join-Path $mod $relative
    if ($relative -eq 'src/clonedivers_em_layout.h' -and !(Test-Path -LiteralPath $src)) {
        $src = Join-Path $mod '..\shared\clonedivers_em_layout.h'
    }
    $dst = Join-Path $stage $relative
    New-Item -ItemType Directory -Force (Split-Path $dst -Parent) | Out-Null
    Copy-Item -LiteralPath $src -Destination $dst
}
$oldTemp = $env:TEMP; $oldTmp = $env:TMP; $oldGlobal = $env:ZIG_GLOBAL_CACHE_DIR; $oldLocal = $env:ZIG_LOCAL_CACHE_DIR
try {
    $env:TEMP = $BuildRoot; $env:TMP = $BuildRoot
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $tools 'zig-cache'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $BuildRoot 'zig-local'
    $py = @('run','--offline','--no-project','--python',$Python,'python','-B')
    & uv @py "$stage\picker\build.py" | Tee-Object -FilePath "$BuildRoot\picker-build.log"
    if ($LASTEXITCODE) { throw 'Picker build failed' }
    foreach ($relative in $members) {
        if ($relative.StartsWith('data/') -and
            (Get-FileHash -LiteralPath "$stage\$relative").Hash -ne (Get-FileHash -LiteralPath "$mod\$relative").Hash) {
            throw "Stale $relative. Run picker/build.py and review the generated patch."
        }
    }
    & uv @py "$stage\tests\melee_picker_test.py" --lua51 $Lua51 --game-text @captures |
        Tee-Object -FilePath "$BuildRoot\lua-tests.log"
    if ($LASTEXITCODE) { throw 'Packed picker or binary verification failed' }
    & uv @py "$stage\tests\test_picker_input_source.py" | Tee-Object -FilePath "$BuildRoot\input-tests.log"
    if ($LASTEXITCODE) { throw 'Picker input regression failed' }

    New-Item -ItemType Junction -Path $compiler -Target $Zig | Out-Null
    $compilerLink = Get-Item -LiteralPath $compiler
    if ($compilerLink.LinkType -ne 'Junction' -or @($compilerLink.Target)[0] -ne $Zig) { throw 'Compiler junction target differs' }
    & $Cli build-mod --mod $stage | Tee-Object -FilePath "$BuildRoot\build.log"
    if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath "$stage\melee_weapon_slot.dll")) { throw 'ModKit build failed' }
    $cc = @('cc','-std=c11','-target','x86_64-windows-gnu','-O2','-Wall','-Wextra','-Werror','-I',$sdk,'-I',"$stage\src")
    & "$Zig\zig.exe" @cc -shared -s "$stage\src\melee_slot.c" -o "$BuildRoot\strict_melee_weapon_slot.dll"
    if ($LASTEXITCODE) { throw 'Strict DLL build failed' }
    $test = "$BuildRoot\melee_slot_test.exe"
    & "$Zig\zig.exe" @cc "$stage\tests\melee_slot_test.c" -o $test
    if ($LASTEXITCODE) { throw 'C11 test build failed' }
    & $test $fixture "$stage\build\tmp\lua_env\CowboyBingus\Helldivers2\Logs" @captures |
        Tee-Object -FilePath "$BuildRoot\c-tests.log"
    if ($LASTEXITCODE) { throw 'C11 or binary verification failed' }

    $modVer = (Get-Content -LiteralPath "$stage\hellforge-mod.json" -Raw | ConvertFrom-Json).version
    $zipPath = Join-Path $Out "dedicated-melee-slot-$modVer.zip"
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $partialZip = $zipPath + '.partial'
    $zipStream = [IO.File]::Open($partialZip, [IO.FileMode]::Create)
    try {
        $writer = [IO.Compression.ZipArchive]::new($zipStream, [IO.Compression.ZipArchiveMode]::Create, $true)
        try {
            foreach ($relative in $members) {
                $entry = $writer.CreateEntry('dedicated-melee-slot/' + $relative, [IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = [DateTimeOffset]::new(2026,1,1,0,0,0,[TimeSpan]::Zero)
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
            $entry = $archive.GetEntry("dedicated-melee-slot/$relative")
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
            $receipt.id -ne 'vibeslacker.dedicated-melee-slot' -or $receipt.version -ne $modVer) { throw 'Unexpected mod-hash receipt' }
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
