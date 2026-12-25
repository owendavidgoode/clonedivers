# Upload a prepared content-addressed plan to a new or resumable draft at the qualified commit.
param(
    [Parameter(Mandatory=$true)][string]$PlanPath,
    [Parameter(Mandatory=$true)][string]$NotesPath,
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Target
)
$ErrorActionPreference = 'Stop'
# Windows PowerShell 5.1 emits a JSON array as a single pipeline object.
$plan = @(ConvertFrom-Json -InputObject (Get-Content -LiteralPath $PlanPath -Raw -Encoding UTF8) | ForEach-Object { $_ })
if (!$plan.Count -or $plan[0].tag -cnotmatch '^pack-[a-zA-Z0-9._-]+-files$') { throw 'Expected one pack release tag' }
$tag = $plan[0].tag
$expected = @{}
foreach ($item in $plan) {
    if ($item.tag -cne $tag -or $item.sha -cnotmatch '^[0-9a-f]{64}$' -or $expected.ContainsKey($item.sha)) {
        throw 'Invalid or duplicate asset, or mixed pack tags'
    }
    $file = Get-Item -LiteralPath $item.localPath
    if ($file.Name -cne $item.sha -or $file.Length -ne $item.size -or
        (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ne $item.sha) {
        throw "Local asset mismatch: $($item.sha)"
    }
    $expected[$item.sha] = $item
}
if (!(Test-Path -LiteralPath $NotesPath -PathType Leaf)) { throw 'Missing release notes' }

. (Join-Path $PSScriptRoot 'gh-common.ps1')
$repo = 'owendavidgoode/clonedivers'
# --target cannot retarget a tag that already exists.
$ref = Invoke-Gh api "repos/$repo/git/ref/tags/$tag" --jq '.object.sha'
if ($ref.Code -eq 0) {
    if ($ref.Out.Trim() -ne $Target) { throw "Existing tag does not point at $Target" }
} elseif ($ref.Out -notmatch 'HTTP 404') { throw $ref.Out }

$fields = 'databaseId,isDraft,targetCommitish'
$view = Invoke-Gh release view $tag --repo $repo --json $fields
if ($view.Code -ne 0) {
    if ($view.Out -notmatch 'release not found|HTTP 404') { throw $view.Out }
    $created = Invoke-Gh release create $tag --repo $repo --draft --latest=false --target $Target --title "Clonedivers pack $($tag -replace '^pack-|-files$','') files" --notes-file $NotesPath
    if ($created.Code -ne 0) { throw $created.Out }
    $view = Invoke-Gh release view $tag --repo $repo --json $fields
    if ($view.Code -ne 0) { throw $view.Out }
}
$release = ConvertFrom-Json -InputObject $view.Out
if (!$release.databaseId -or $release.targetCommitish -ne $Target) { throw "Release target mismatch for $tag" }

function Get-VerifiedAssets {
    $r = Invoke-Gh api "repos/$repo/releases/$($release.databaseId)/assets?per_page=100" --paginate --slurp
    if ($r.Code -ne 0) { throw $r.Out }
    $found = @{}
    foreach ($page in (ConvertFrom-Json -InputObject $r.Out)) {
        foreach ($asset in $page) {
            $item = $expected[$asset.name]
            if (!$item -or $found.ContainsKey($asset.name) -or $asset.name -cne $item.sha -or
                $asset.state -ne 'uploaded' -or $asset.size -ne $item.size -or $asset.digest -cne "sha256:$($item.sha)") {
                throw "Hosted asset verification failed: $($asset.name)"
            }
            $found[$asset.name] = $true
        }
    }
    return $found
}

$assets = Get-VerifiedAssets
$paths = @($plan | Where-Object { !$assets.ContainsKey($_.sha) } | ForEach-Object { $_.localPath })
if ($release.isDraft -ne $true) {
    if ($paths.Count) { throw "Refusing to change published release $tag" }
    "Already published $tag with all $($plan.Count) assets verified."
    return
}
for ($i = 0; $i -lt $paths.Count; $i += 40) {
    $batch = $paths[$i..([Math]::Min($i + 39, $paths.Count - 1))]
    $upload = Invoke-Gh release upload $tag @batch --repo $repo
    if ($upload.Code -ne 0) { throw $upload.Out }
}
$assets = Get-VerifiedAssets
if ($assets.Count -ne $expected.Count) { throw "Missing hosted assets for $tag" }
$publish = Invoke-Gh release edit $tag --repo $repo --draft=false --latest=false
if ($publish.Code -ne 0) { throw $publish.Out }
"Published $tag with all $($plan.Count) assets verified by size and GitHub SHA256 digest."
