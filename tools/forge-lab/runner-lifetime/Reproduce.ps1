param(
    [Parameter(Mandatory)][string]$EngineRepo,
    [Parameter(Mandatory)][string]$Work,
    [Parameter(Mandatory)][string]$Sdk,
    [string]$Feed = "$HOME\.nuget\packages\sharpcompress\0.50.7"
)
$ErrorActionPreference = 'Stop'
$commit = '2436b97483f1ff277ad204ee06b6c2ab4e843efc'
$EngineRepo = (Resolve-Path -LiteralPath $EngineRepo).Path
$Sdk = (Resolve-Path -LiteralPath $Sdk).Path
$Feed = (Resolve-Path -LiteralPath $Feed).Path
$Work = [IO.Path]::GetFullPath($Work)
if (Test-Path -LiteralPath $Work) { throw 'Use a new output directory.' }
if ($Work.StartsWith($EngineRepo+'\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Use an isolated directory.' }
$dotnet = Join-Path $Sdk 'dotnet.exe'
if (!(Test-Path -LiteralPath (Join-Path $Feed 'sharpcompress.0.50.7.nupkg'))) { throw 'Local SharpCompress 0.50.7 package required.' }
if (!(Test-Path -LiteralPath $dotnet)) { throw 'Missing SDK.' }
$source = Join-Path $Work 'source'
$fixture = Join-Path $Work 'fixture'
$archive = Join-Path $Work 'engine.tar'
$patch = Join-Path $Work 'retirement.patch'
$oldVariables = @{}
foreach ($key in 'DOTNET_ROOT','DOTNET_CLI_HOME','NUGET_PACKAGES','DOTNET_CLI_TELEMETRY_OPTOUT','DOTNET_NOLOGO','TMP','TEMP') {
    $oldVariables[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
}
New-Item -ItemType Directory -Path $Work | Out-Null
New-Item -ItemType Directory -Path $source,$fixture,"$Work\tmp" | Out-Null
Push-Location -LiteralPath $Work
try {
    $env:DOTNET_ROOT = $Sdk
    $env:DOTNET_CLI_HOME = "$Work\dotnet-home"
    $env:NUGET_PACKAGES = "$Work\nuget"
    $env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'
    $env:DOTNET_NOLOGO = '1'
    $env:TEMP = "$Work\tmp"
    $env:TMP = $env:TEMP
    if ((& $dotnet --version) -ne '10.0.403') { throw 'Use SDK 10.0.403.' }
    & git -C $EngineRepo archive --format=tar -o $archive $commit
    if ($LASTEXITCODE) { throw 'Could not archive pinned source.' }
    & tar -xf $archive -C $source
    if ($LASTEXITCODE) { throw 'Could not expand pinned source.' }
    $diff = [IO.File]::ReadAllText("$PSScriptRoot\retirement.patch")
    [IO.File]::WriteAllText($patch, $diff.Replace("`r`n","`n"), [Text.UTF8Encoding]::new($false))
    & git -C $source apply --check $patch
    if ($LASTEXITCODE) { throw 'Patch does not match pinned source.' }
    & git -C $source apply $patch
    if ($LASTEXITCODE) { throw 'Failed to patch isolated copy.' }
    $props = @('-c','Release','-p:PublishAot=false','-p:NuGetAudit=false',"-p:RestoreSources=$Feed",'-p:UseAppHost=false','--disable-build-servers')
    & $dotnet build "$source\src\HellForge.Session\HellForge.Session.csproj" @props | Tee-Object "$Work\build.log"
    if ($LASTEXITCODE) { throw 'Runner build failed.' }
    Copy-Item -LiteralPath "$PSScriptRoot\LifetimeFixture.csproj","$PSScriptRoot\Program.cs" -Destination $fixture
    & $dotnet build "$fixture\LifetimeFixture.csproj" @props | Tee-Object "$Work\fixture-build.log"
    if ($LASTEXITCODE) { throw 'Fixture build failed.' }
    & $dotnet "$fixture\bin\Release\net10.0-windows\LifetimeFixture.dll" "$Work\diagnostics" | Tee-Object "$Work\tests.log"
    if ($LASTEXITCODE) { throw 'Fixture failed.' }
    [ordered]@{
        commit = $commit
        engine = '0.1.58'
        sdk = '10.0.403'
        archiveSha256 = (Get-FileHash -LiteralPath $archive).Hash
        patchSha256 = (Get-FileHash -LiteralPath $patch).Hash
        tests = Get-Content -LiteralPath "$Work\tests.log" -Tail 1
        sessionLaunched = $false
        published = $false
    } | ConvertTo-Json | Set-Content -LiteralPath "$Work\receipt.json" -Encoding utf8
} finally {
    Pop-Location
    foreach ($key in $oldVariables.Keys) {
        [Environment]::SetEnvironmentVariable($key,$oldVariables[$key],'Process')
    }
}
