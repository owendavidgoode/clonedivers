param([Parameter(Mandatory=$true)][string]$BridgeBinary,[Parameter(Mandatory=$true)][string]$OutputFolder)
$ErrorActionPreference='Stop'
$output=[IO.Path]::GetFullPath($OutputFolder)
if(Test-Path -LiteralPath $output){throw 'Use a fresh companion output folder.'}
if(!(Test-Path -LiteralPath $BridgeBinary)){throw 'Native Linux bridge binary missing.'}
# Check the package format without executing or decoding native instructions.
# This package and its channel marker are explicitly linux-x64.
function Assert-LinuxBridgeHeader([string]$BridgeBinary) {
$header=[byte[]]::new(64)
$stream=[IO.File]::OpenRead([IO.Path]::GetFullPath($BridgeBinary))
try {
    $read=0
    while($read -lt $header.Length){
        $count=$stream.Read($header,$read,$header.Length-$read)
        if($count -eq 0){break}
        $read+=$count
    }
} finally {$stream.Dispose()}
if($read -ne 64 -or $header[0] -ne 127 -or $header[1] -ne 69 -or $header[2] -ne 76 -or $header[3] -ne 70 -or
   $header[4] -ne 2 -or $header[5] -ne 1 -or $header[6] -ne 1 -or
   $header[16] -notin @(2,3) -or $header[17] -ne 0 -or $header[18] -ne 62 -or $header[19] -ne 0 -or
   $header[20] -ne 1 -or $header[21] -ne 0 -or $header[22] -ne 0 -or $header[23] -ne 0 -or
   $header[52] -ne 64 -or $header[53] -ne 0){
    throw 'Bridge must have a complete ELF64 little-endian x86-64 executable header.'
}
}
Assert-LinuxBridgeHeader $BridgeBinary
$sourceHash=(Get-FileHash -LiteralPath $BridgeBinary -Algorithm SHA256).Hash.ToLowerInvariant()
New-Item -ItemType Directory -Path $output|Out-Null
$packagedBridge=Join-Path $output 'HellForge.Launcher.ClonediversBridge'
Copy-Item -LiteralPath $BridgeBinary -Destination $packagedBridge
$packagedHash=(Get-FileHash -LiteralPath $packagedBridge -Algorithm SHA256).Hash.ToLowerInvariant()
if($packagedHash -ne $sourceHash -or
   (Get-FileHash -LiteralPath $BridgeBinary -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sourceHash){
    throw 'Bridge changed during packaging; incomplete output retained without companion metadata.'
}
Assert-LinuxBridgeHeader $packagedBridge
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '../LICENSE') -Destination (Join-Path $output 'LICENSE-CLONEDIVERS.txt')
$metadata=[ordered]@{format=1;bridgeVersion='2.5.5';bridgeSha256=$packagedHash;gameBuild='25480438';
 control='native-linux';hellforge='0.5.0-beta';engine='0.1.58';modSdk=20;
 qualification='Native control/package checks; actual Linux capture, gameplay and multiplayer need separate acceptance';
 runtime='Uses the installed official native CLI/backend/launcher and full official namespace/sandbox/relay helpers. No 0.3 helper scripts are overlaid.'}
# Use stable key order and bytes across independent hosts.
[IO.File]::WriteAllText((Join-Path $output 'companion.json'), (($metadata | ConvertTo-Json -Compress) + "`n"), [Text.UTF8Encoding]::new($false))
