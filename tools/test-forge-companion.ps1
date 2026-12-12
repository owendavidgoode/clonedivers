param([string]$OutputRoot=(Join-Path ([IO.Path]::GetTempPath()) ('forge-companion-tests-'+[Guid]::NewGuid().ToString('N'))))
$ErrorActionPreference='Stop'
New-Item -ItemType Directory -Path $OutputRoot -ErrorAction Stop|Out-Null
$builder=Join-Path $PSScriptRoot 'build-forge-companion.ps1'
$results=@()
function New-BridgeHeader {
    $bytes=[byte[]]::new(64)
    $bytes[0]=127;$bytes[1]=69;$bytes[2]=76;$bytes[3]=70
    $bytes[4]=2;$bytes[5]=1;$bytes[6]=1;$bytes[16]=3;$bytes[18]=62;$bytes[20]=1;$bytes[52]=64
    return ,$bytes
}
foreach($case in @('stable','source-changed','copy-corrupted')) {
    $directory=Join-Path $OutputRoot $case
    New-Item -ItemType Directory -Path $directory|Out-Null
    $source=Join-Path $directory 'bridge'
    [IO.File]::WriteAllBytes($source,(New-BridgeHeader))
    $global:forgeCompanionTestSource=[IO.Path]::GetFullPath($source)
    $global:forgeCompanionTestCase=$case
    # A deterministic copy-boundary injection, with no runtime or network work.
    function Copy-Item {
        param([string]$LiteralPath,[string]$Destination)
        Microsoft.PowerShell.Management\Copy-Item -LiteralPath $LiteralPath -Destination $Destination
        if([IO.Path]::GetFullPath($LiteralPath) -eq $global:forgeCompanionTestSource) {
            if($global:forgeCompanionTestCase -eq 'source-changed') {[IO.File]::WriteAllText($LiteralPath,'concurrent rebuild')}
            if($global:forgeCompanionTestCase -eq 'copy-corrupted') {[IO.File]::WriteAllText($Destination,'incomplete copy')}
        }
    }
    $output=Join-Path $directory 'output'
    $rejected=$false
    try { & $builder -BridgeBinary $source -OutputFolder $output }
    catch { if($_.Exception.Message -notlike 'Bridge changed during packaging*'){throw};$rejected=$true }
    finally { Remove-Item Function:\Copy-Item;Remove-Variable forgeCompanionTestSource,forgeCompanionTestCase -Scope Global }
    $metadata=Join-Path $output 'companion.json'
    if($case -eq 'stable') {
        if($rejected){throw 'Stable source rejected'}
        $manifest=Get-Content -LiteralPath $metadata -Raw|ConvertFrom-Json
        $actual=(Get-FileHash -LiteralPath (Join-Path $output 'HellForge.Launcher.ClonediversBridge') -Algorithm SHA256).Hash.ToLowerInvariant()
        if($manifest.bridgeSha256 -ne $actual){throw 'Packaged digest mismatch'}
        $repeat=Join-Path $directory 'repeat'
        & $builder -BridgeBinary $source -OutputFolder $repeat
        $duplicate=Join-Path $repeat 'companion.json'
        if((Get-FileHash -LiteralPath $duplicate).Hash -ne (Get-FileHash -LiteralPath $metadata).Hash){
            throw 'Companion metadata must be byte-identical across builds'
        }
        $canonical=($manifest|ConvertTo-Json -Compress)+"`n"
        $prefix='{"format":1,"bridgeVersion":"0.5.0","bridgeSha256":'
        if(!$canonical.StartsWith($prefix) -or
           [Convert]::ToBase64String([IO.File]::ReadAllBytes($metadata)) -ne
           [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($canonical))){
            throw 'Companion metadata ordering or encoding changed'
        }
        $overwriteRejected=$false
        try { & $builder -BridgeBinary $source -OutputFolder $output } catch { if($_.Exception.Message -ne 'Use a fresh companion output folder.'){throw};$overwriteRejected=$true }
        if(!$overwriteRejected){throw 'Existing package overwritten'}
        $results+=@{case='existing-output-refused';pass=$true}
    } elseif(!$rejected -or (Test-Path -LiteralPath $metadata)) { throw "Mutation accepted: $case" }
    $results+=@{case=$case;pass=$true}
}
foreach($case in @('windows-pe','arm64','elf32','big-endian','relocatable','truncated')) {
    $source=Join-Path $OutputRoot $case
    $bytes=New-BridgeHeader
    switch($case){
        'windows-pe' {$bytes[0]=77;$bytes[1]=90}
        'arm64' {$bytes[18]=183}
        'elf32' {$bytes[4]=1}
        'big-endian' {$bytes[5]=2}
        'relocatable' {$bytes[16]=1}
        'truncated' {$bytes=[byte[]]$bytes[0..31]}
    }
    [IO.File]::WriteAllBytes($source,$bytes)
    $output=Join-Path $OutputRoot ($case+'-output')
    $rejected=$false
    try {& $builder -BridgeBinary $source -OutputFolder $output}
    catch {if($_.Exception.Message -notlike 'Bridge must have a complete ELF64*'){throw};$rejected=$true}
    if(!$rejected -or (Test-Path -LiteralPath $output)){throw "Wrong platform accepted: $case"}
    $results+=@{case=$case;pass=$true}
}
$results|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $OutputRoot 'results.json') -Encoding utf8
"PASS $($results.Count) focused companion packaging checks; evidence: $OutputRoot"
