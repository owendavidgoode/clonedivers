#Requires -Version 7.0
# Windows QA only. Invoke through pwsh -File so profile redirects are process-local.
param(
    [Parameter(Mandatory)][string]$PrivateRunner,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$Packages = "$HOME\.nuget\packages"
)
$ErrorActionPreference = 'Stop'
if (-not $IsWindows) { throw 'The private desktop launcher requires Windows.' }
$PrivateRunner = (Resolve-Path -LiteralPath $PrivateRunner).Path
$Packages = (Resolve-Path -LiteralPath $Packages).Path
if ((Get-FileHash -LiteralPath $PrivateRunner).Hash -ne '5FBF3C5AACACB6AA88D83539EF3FA65A853F1A53C1A84994CDC81748BC2BB0B5') {
    throw 'Expected the reviewed QA private_tests.exe.'
}
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..").Path
$version = ([xml](Get-Content -LiteralPath "$root\Clonedivers\Clonedivers.csproj" -Raw)).Project.PropertyGroup.Version |
    Where-Object { $_ } | Select-Object -First 1
$area = (New-Item -Path $OutputDirectory -ItemType Directory).FullName
$env:TEMP = (New-Item -Path "$area\tmp" -ItemType Directory).FullName
$env:TMP = $env:TEMP
$env:DOTNET_CLI_HOME = "$area\dotnet-home"
$env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'
$env:NUGET_PACKAGES = $Packages
dotnet build "$root\Clonedivers.Tests" -c Release --artifacts-path "$area\artifacts" --disable-build-servers `
    -p:NuGetAudit=false -p:TreatWarningsAsErrors=true -p:StartupObject=Clonedivers.Tests.LauncherUiFixture `
    -p:Version=$version -p:RestoreSources=$Packages
if ($LASTEXITCODE) { throw 'Isolated UI build failed' }
$env:CLONEDIVERS_UI_FIXTURE = (New-Item -ItemType Directory -Path "$area\preview").FullName
$env:USERPROFILE = "$area\profile"
$env:APPDATA = (New-Item -ItemType Directory -Path "$area\profile\AppData\Roaming").FullName
$env:LOCALAPPDATA = (New-Item -ItemType Directory -Path "$area\profile\AppData\Local").FullName
$exe = "$area\artifacts\bin\Clonedivers.Tests\release\Clonedivers.Tests.exe"
& $PrivateRunner $exe "$area\checks.log"
$code = $LASTEXITCODE
Get-Content -LiteralPath "$area\checks.log"
if ($code) { throw "Private UI tests returned $code" }
if (-not (Select-String -LiteralPath "$area\checks.log" -Pattern '^Launcher fixture checks=\d+ failures=0$' -Quiet)) {
    throw 'Missing test completion record'
}
