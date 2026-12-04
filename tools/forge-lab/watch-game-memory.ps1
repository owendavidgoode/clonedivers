param(
    [Parameter(Mandatory)][int]$GameProcessId,
    [Parameter(Mandatory)][string]$OutputFile,
    [int]$Seconds = 3600,
    [int]$IntervalSeconds = 10
)
$ErrorActionPreference = 'Stop'
if ($Seconds -lt 1 -or $Seconds -gt 14400 -or $IntervalSeconds -lt 1) { throw 'Invalid sampling bounds' }
$process = Get-Process -Id $GameProcessId
if ($process.ProcessName -ne 'helldivers2') { throw 'Expected a Helldivers 2 process' }
$started = $process.StartTime
$deadline = [DateTime]::UtcNow.AddSeconds($Seconds)
while ([DateTime]::UtcNow -lt $deadline) {
    $process = Get-Process -Id $GameProcessId -ErrorAction SilentlyContinue
    if (-not $process -or $process.StartTime -ne $started) { break }
    $row = [ordered]@{
        utc = [DateTime]::UtcNow.ToString('o'); pid = $GameProcessId
        privateBytes = $process.PrivateMemorySize64; workingSetBytes = $process.WorkingSet64
    }
    try {
        $samples = (Get-Counter '\GPU Process Memory(*)\Dedicated Usage','\GPU Process Memory(*)\Shared Usage' -ErrorAction Stop).CounterSamples |
            Where-Object InstanceName -Match "^pid_${GameProcessId}_"
        $row.gpuDedicatedBytes = ($samples | Where-Object Path -Like '*\Dedicated Usage' | Measure-Object CookedValue -Sum).Sum
        $row.gpuSharedBytes = ($samples | Where-Object Path -Like '*\Shared Usage' | Measure-Object CookedValue -Sum).Sum
        if (-not $samples) { $row.gpuCounterError = 'No matching GPU process counters' }
    } catch { $row.gpuCounterError = $_.Exception.Message }
    $row | ConvertTo-Json -Compress | Add-Content -LiteralPath $OutputFile -Encoding utf8
    Start-Sleep -Seconds $IntervalSeconds
}
