# Run the publisher in isolation. Its adjacent gh-common.ps1 is empty and all CLI calls use this fixture.
$ErrorActionPreference = 'Stop'
$temp = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$root = Join-Path $temp ("pack test " + [char]0xe9 + [guid]::NewGuid().ToString('N'))
$scriptPath = Join-Path $root 'publish-tested-assets.ps1'
$planPath = Join-Path $root 'plan.json'
$commit = 'a' * 40
$tag = 'pack-test-files'
$utf8 = [Text.UTF8Encoding]::new($false)

function Invoke-Gh {
    $command = "$($args[0]) $($args[1])"
    $ok = @{ Code = 0; Out = '' }
    $missing = @{ Code = 1; Out = 'HTTP 404' }
    switch -Wildcard ($command) {
        'api */git/ref/tags/*' {
            if (!$db.Ref) { return $missing }
            $ok.Out = $db.Ref
        }
        'release view' {
            if (!$db.Exists) { return $missing }
            $ok.Out = ConvertTo-Json @{ databaseId=17; isDraft=$db.Draft; targetCommitish=$db.Target }
        }
        'release create' {
            if ($args -notcontains '--draft' -or $args -notcontains '--latest=false' -or
                $args -notcontains '--target' -or $args[1 + $args.IndexOf('--target')] -ne $commit) { throw 'Unsafe create' }
            $db.Exists = $true
        }
        'api */releases/17/assets*' {
            if ($args -notcontains '--paginate' -or $args -notcontains '--slurp') { throw 'No pagination' }
            $pages = @()
            for ($i = 0; $i -lt $db.Hosted.Count; $i += 100) {
                $pages += ,@($db.Hosted[$i..([Math]::Min($i + 99, $db.Hosted.Count - 1))])
            }
            if (!$pages.Count) { $pages = ,@() }
            $ok.Out = ConvertTo-Json -InputObject $pages -Compress -Depth 6
        }
        'release upload' {
            $paths = @($args[3..($args.IndexOf('--repo') - 1)])
            if (!$db.Draft -or $paths.Count -gt 40 -or $args -contains '--clobber') { throw 'Unsafe upload' }
            foreach ($path in $paths) {
                $file = Get-Item -LiteralPath $path
                if ($db.Hosted.name -contains $file.Name) { throw 'Re-uploaded an existing asset' }
                $db.Hosted += @{ name=$file.Name; size=$file.Length; state='uploaded'; digest="sha256:$($file.Name)" }
            }
            $db.Uploads += $paths.Count
            if ($db.Corrupt) { $db.Hosted[-1].digest = 'bad' }
        }
        'release edit' {
            if ($args -notcontains '--draft=false' -or $args -notcontains '--latest=false') { throw 'Unsafe publication' }
            $db.Draft = $false
        }
        default { throw "Unexpected command $command" }
    }
    return $ok
}

function Test-Plan([array]$Rows, [string]$ExpectedError) {
    [IO.File]::WriteAllText($planPath, (ConvertTo-Json -InputObject $Rows -Compress), $utf8)
    try { & $scriptPath -PlanPath $planPath -NotesPath $planPath -Target $commit | Out-Null }
    catch {
        if ($ExpectedError -and $_.Exception.Message.StartsWith($ExpectedError)) { return }
        throw
    }
    if ($ExpectedError -or $db.Draft -or $db.Hosted.Count -ne $Rows.Count) { throw "Unexpected result for $ExpectedError" }
}
[void][IO.Directory]::CreateDirectory($root)
try {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'publish-tested-assets.ps1') -Destination $scriptPath
    [IO.File]::WriteAllText((Join-Path $root 'gh-common.ps1'), '')
    $rows = @(1..102 | ForEach-Object {
        $source = Join-Path $root 'blob'
        [IO.File]::WriteAllText($source, "file $_", $utf8)
        $sha = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant()
        $path = Join-Path $root $sha
        [IO.File]::Move($source, $path)
        @{ tag=$tag; sha=$sha; size=(Get-Item -LiteralPath $path).Length; localPath=$path }
    })
    $db = @{ Exists=$false; Draft=$true; Target=$commit; Hosted=@(); Uploads=0 }
    Test-Plan $rows[0]
    Write-Host 'PASS: one UTF-8 plan entry, empty draft and exact target'
    Test-Plan $rows 'Refusing to change published release'
    Write-Host 'PASS: incomplete public release is immutable'
    $db.Draft = $true
    Test-Plan $rows[0..100]
    if ($db.Uploads -ne 101) { throw 'Incorrect resume count' }
    Write-Host 'PASS: batched upload and second page verification'
    $db.Draft = $true
    Test-Plan $rows
    if ($db.Uploads -ne 102) { throw 'Incorrect page two resume' }
    Write-Host 'PASS: resume after page two uploads only one missing file'
    $db.Draft = $true
    $db.Hosted[-1].digest = 'bad'
    Test-Plan $rows 'Hosted asset verification failed'
    Write-Host 'PASS: mismatch on page two blocks publication'
    $db.Hosted = @()
    $db.Corrupt = $true
    Test-Plan $rows[0] 'Hosted asset verification failed'
    if (!$db.Draft) { throw 'Published a bad upload' }
    Write-Host 'PASS: recheck after upload blocks a bad digest'
    $db.Target = 'b' * 40
    Test-Plan $rows[0] 'Release target mismatch'
    Write-Host 'PASS: wrong draft target rejected'
    $db.Ref = 'b' * 40
    Test-Plan $rows[0] 'Existing tag does not point'
    Write-Host 'PASS: an existing tag cannot override the qualified target'
    $rows[1].size++
    Test-Plan $rows 'Local asset mismatch'
    Write-Host 'PASS: local mismatch on second row rejected before release lookup'
}
finally {
    if ([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($root)) -ne $temp.TrimEnd('\','/')) { throw 'Unexpected fixture root' }
    Remove-Item -LiteralPath $root -Recurse -Force
}
