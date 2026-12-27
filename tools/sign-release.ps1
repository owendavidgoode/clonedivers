# Detached ECDSA P-256 release metadata signer and verifier (Windows PowerShell 5.1 & PowerShell 7.2+).
# Signs canonical release payloads ("clonedivers-release-v1|{channel}|{version}|{url}|{size}|{sha256}")
# for Windows manifest feeds (app.signature) and Linux clonedivers-forge-channel.json.
param(
    [ValidateSet('Sign', 'Verify', 'SignCanonical')]
    [string]$Action = 'Sign',
    [string]$KeyPath = 'C:\Users\goode\Clonedivers-QA\keys\clonedivers-release-signing-p256.pem',
    [string[]]$ManifestPath = @(),
    [string]$ForgeChannelPath = '',
    [string]$LinuxTarballPath = '',
    [string]$ReleaseTag = '',
    [AllowEmptyString()]
    [string]$CanonicalChannel = '',
    [string]$CanonicalVersion = '',
    [string]$CanonicalUrl = '',
    [long]$CanonicalSize = 0,
    [string]$CanonicalSha256 = '',
    [string]$PublicKeySpkiBase64 = 'MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEWawN8GbKwKWtHL0bC35cQTFsSsFpT2hiNV4Cc7zsvGGB30lnCAd+Y6v+GJalEoyjx96NeTE6Voo1WvlOmnjKsg==',
    [switch]$AllowExternalTestKey
)

$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSEdition -eq 'Core' -and $PSVersionTable.PSVersion -lt [Version]'7.2.0') {
    throw "sign-release.ps1 on PowerShell Core requires PowerShell 7.2+ (.NET 6+); detected $($PSVersionTable.PSVersion)."
}
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)

function Test-PinnedReleaseUrl([string]$Url) {
    if ([string]::IsNullOrWhiteSpace($Url)) { return $false }
    if ($Url.IndexOfAny([char[]]@('|', "`r", "`n", "`0")) -ge 0) { return $false }
    $uri = $null
    if (-not [Uri]::TryCreate($Url, [UriKind]::Absolute, [ref]$uri)) { return $false }
    if ($uri.Scheme -cne 'https' -or $uri.Host -cne 'github.com' -or -not $uri.IsDefaultPort) { return $false }
    if (-not [string]::IsNullOrEmpty($uri.UserInfo) -or -not [string]::IsNullOrEmpty($uri.Query) -or -not [string]::IsNullOrEmpty($uri.Fragment)) { return $false }
    if (-not $uri.AbsolutePath.StartsWith('/owendavidgoode/clonedivers/releases/download/', [StringComparison]::Ordinal)) { return $false }
    $rest = $uri.AbsolutePath.Substring('/owendavidgoode/clonedivers/releases/download/'.Length)
    if ($rest -notmatch '\A[^/\\]+\/[^/\\]+\z' -or $rest.Contains('..') -or $Url.IndexOf('%2e', [StringComparison]::OrdinalIgnoreCase) -ge 0 -or $Url.IndexOf('%2f', [StringComparison]::OrdinalIgnoreCase) -ge 0 -or $Url.IndexOf('%5c', [StringComparison]::OrdinalIgnoreCase) -ge 0) {
        return $false
    }
    return $true
}

function Get-CanonicalReleasePayload([string]$Channel, [string]$Version, [string]$Url, [long]$Size, [string]$Sha256) {
    $normChannel = if ($null -eq $Channel) { '' } else { $Channel.Trim() }
    if ($normChannel -notmatch '\A[a-z0-9-]*\z') {
        throw "Invalid release channel '$normChannel'."
    }
    if ([string]::IsNullOrWhiteSpace($Version) -or $Version -notmatch '\A\d+\.\d+\.\d+\z') {
        throw "Invalid release version '$Version'."
    }
    if (-not (Test-PinnedReleaseUrl $Url)) {
        throw "Release URL is not a pinned Clonedivers GitHub release asset: $Url"
    }
    if ($Size -le 0) {
        throw "Release asset size must be positive: $Size"
    }
    if ([string]::IsNullOrWhiteSpace($Sha256) -or $Sha256.Trim() -notmatch '\A[0-9a-fA-F]{64}\z') {
        throw "Invalid release SHA-256 digest."
    }
    $normSha = $Sha256.Trim().ToLowerInvariant()
    $sizeText = $Size.ToString([System.Globalization.CultureInfo]::InvariantCulture)
    return "clonedivers-release-v1|$normChannel|$Version|$Url|$sizeText|$normSha"
}

function Import-P256PublicKeyFromSpki([string]$SpkiBase64) {
    $spki = [Convert]::FromBase64String($SpkiBase64)
    # Standard P-256 SPKI DER is 91 bytes ending with 0x03 0x42 0x00 0x04 <X:32> <Y:32>
    if ($spki.Length -ne 91 -or $spki[23] -ne 0x03 -or $spki[24] -ne 0x42 -or $spki[25] -ne 0x00 -or $spki[26] -ne 0x04) {
        throw 'Unsupported ECDSA P-256 SubjectPublicKeyInfo format.'
    }
    if ($PSVersionTable.PSEdition -eq 'Core') {
        $ecdsa = [System.Security.Cryptography.ECDsa]::Create()
        $bytesRead = 0
        $ecdsa.ImportSubjectPublicKeyInfo($spki, [ref]$bytesRead)
        if ($bytesRead -ne $spki.Length -or $ecdsa.KeySize -ne 256) {
            $ecdsa.Dispose()
            throw 'Invalid P-256 SubjectPublicKeyInfo length or key size.'
        }
        return $ecdsa
    }
    # Windows PowerShell 5.1 (.NET Framework): ECS1 magic = 0x31534345, cbKey = 32
    [byte[]]$header = @(0x45, 0x43, 0x53, 0x31, 0x20, 0x00, 0x00, 0x00)
    [byte[]]$xy = $spki[27..90]
    [byte[]]$blob = $header + $xy
    $cngKey = [System.Security.Cryptography.CngKey]::Import($blob, [System.Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
    $ecdsa = New-Object System.Security.Cryptography.ECDsaCng($cngKey)
    $ecdsa.HashAlgorithm = [System.Security.Cryptography.CngAlgorithm]::Sha256
    return $ecdsa
}

function Import-P256PrivateKeyFromPem([string]$PemFile) {
    $fullKeyPath = [IO.Path]::GetFullPath($PemFile)
    $repoPrefix = $repoRoot.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    if ($fullKeyPath.Equals($repoRoot, [StringComparison]::OrdinalIgnoreCase) -or $fullKeyPath.StartsWith($repoPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing private key inside git repository: $fullKeyPath"
    }
    if (-not (Test-Path -LiteralPath $fullKeyPath -PathType Leaf)) {
        throw "Signing private key not found at: $fullKeyPath"
    }
    $attr = [IO.File]::GetAttributes($fullKeyPath)
    if (($attr -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw "Refusing symlinked or reparse-point private key: $fullKeyPath"
    }
    $pem = [IO.File]::ReadAllText($fullKeyPath)
    if ($pem -notmatch '(?s)-----BEGIN PRIVATE KEY-----(.+?)-----END PRIVATE KEY-----') {
        throw 'Expected PKCS#8 PEM (-----BEGIN PRIVATE KEY-----) for P-256 release signing key.'
    }
    $b64 = ($Matches[1] -replace '\s+', '')
    $der = [Convert]::FromBase64String($b64)
    # Locate prime256v1 OID (06 08 2A 86 48 CE 3D 03 01 07) and 32-byte private scalar (04 20 <d:32>) + uncompressed point (00 04 <X:32> <Y:32>)
    [byte[]]$p256Oid = @(0x06, 0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07)
    $hasOid = $false
    for ($i = 0; $i -le $der.Length - $p256Oid.Length; $i++) {
        $match = $true
        for ($j = 0; $j -lt $p256Oid.Length; $j++) {
            if ($der[$i + $j] -ne $p256Oid[$j]) { $match = $false; break }
        }
        if ($match) { $hasOid = $true; break }
    }
    if (-not $hasOid) { throw 'PKCS#8 key is not an ECDSA nistP256 (prime256v1) key.' }

    $dOffset = -1
    for ($i = 20; $i -le $der.Length - 34; $i++) {
        if ($der[$i] -eq 0x02 -and $der[$i + 1] -eq 0x01 -and $der[$i + 2] -eq 0x01 -and $der[$i + 3] -eq 0x04 -and $der[$i + 4] -eq 0x20) {
            $dOffset = $i + 5
            break
        }
    }
    if ($dOffset -lt 0) { throw 'Could not parse 32-byte P-256 scalar from PKCS#8 structure.' }
    [byte[]]$d = $der[$dOffset..($dOffset + 31)]

    $pubOffset = -1
    for ($i = $dOffset + 32; $i -le $der.Length - 66; $i++) {
        if ($der[$i] -eq 0x03 -and $der[$i + 1] -eq 0x42 -and $der[$i + 2] -eq 0x00 -and $der[$i + 3] -eq 0x04) {
            $pubOffset = $i + 4
            break
        }
    }
    if ($pubOffset -lt 0) { throw 'PKCS#8 P-256 key must include the uncompressed public point.' }
    [byte[]]$x = $der[$pubOffset..($pubOffset + 31)]
    [byte[]]$y = $der[($pubOffset + 32)..($pubOffset + 63)]

    [byte[]]$spkiPrefix = @(
        0x30, 0x59,
        0x30, 0x13,
          0x06, 0x07, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01,
          0x06, 0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07,
        0x03, 0x42, 0x00, 0x04
    )
    $derivedSpkiBase64 = [Convert]::ToBase64String(($spkiPrefix + $x + $y))
    if (-not $AllowExternalTestKey -and $derivedSpkiBase64 -cne $PublicKeySpkiBase64) {
        throw 'Private key does not match the embedded production Clonedivers public key.'
    }

    if ($PSVersionTable.PSEdition -eq 'Core') {
        $ecdsa = [System.Security.Cryptography.ECDsa]::Create()
        $bytesRead = 0
        $ecdsa.ImportPkcs8PrivateKey($der, [ref]$bytesRead)
        if ($bytesRead -ne $der.Length -or $ecdsa.KeySize -ne 256) {
            $ecdsa.Dispose()
            throw 'Invalid PKCS#8 P-256 private key DER length or key size.'
        }
        return @{ Signer = $ecdsa; PublicSpkiBase64 = $derivedSpkiBase64 }
    }

    # Windows PowerShell 5.1 (.NET Framework): ECS2 magic = 0x32534345, cbKey = 32
    [byte[]]$header = @(0x45, 0x43, 0x53, 0x32, 0x20, 0x00, 0x00, 0x00)
    [byte[]]$blob = $header + $x + $y + $d
    $cngKey = [System.Security.Cryptography.CngKey]::Import($blob, [System.Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
    $ecdsa = New-Object System.Security.Cryptography.ECDsaCng($cngKey)
    $ecdsa.HashAlgorithm = [System.Security.Cryptography.CngAlgorithm]::Sha256
    return @{ Signer = $ecdsa; PublicSpkiBase64 = $derivedSpkiBase64 }
}

function Sign-CanonicalString([System.Security.Cryptography.ECDsa]$Signer, [System.Security.Cryptography.ECDsa]$Verifier, [string]$Canonical) {
    $data = $utf8NoBom.GetBytes($Canonical)
    if ($PSVersionTable.PSEdition -eq 'Core') {
        $p1363 = [System.Security.Cryptography.DSASignatureFormat]::IeeeP1363FixedFieldConcatenation
        $sha256Alg = [System.Security.Cryptography.HashAlgorithmName]::SHA256
        $sig = $Signer.SignData($data, $sha256Alg, $p1363)
        if ($sig.Length -ne 64) { throw "Unexpected P-256 IEEE P1363 signature byte length: $($sig.Length)" }
        if (-not $Verifier.VerifyData($data, $sig, $sha256Alg, $p1363)) {
            throw 'Self-verification of generated ECDSA P-256 signature failed.'
        }
        return [Convert]::ToBase64String($sig)
    }
    $sig = $Signer.SignData($data)
    if ($sig.Length -ne 64) { throw "Unexpected P-256 IEEE P1363 signature byte length: $($sig.Length)" }
    if (-not $Verifier.VerifyData($data, $sig)) {
        throw 'Self-verification of generated ECDSA P-256 signature failed.'
    }
    return [Convert]::ToBase64String($sig)
}

function Test-CanonicalSignature([System.Security.Cryptography.ECDsa]$Verifier, [string]$Canonical, [string]$SignatureBase64) {
    if ([string]::IsNullOrWhiteSpace($SignatureBase64) -or $SignatureBase64.Length -gt 256) { return $false }
    try {
        $sig = [Convert]::FromBase64String($SignatureBase64.Trim())
    } catch {
        return $false
    }
    if ($sig.Length -ne 64) { return $false }
    $data = $utf8NoBom.GetBytes($Canonical)
    if ($PSVersionTable.PSEdition -eq 'Core') {
        return $Verifier.VerifyData(
            $data,
            $sig,
            [System.Security.Cryptography.HashAlgorithmName]::SHA256,
            [System.Security.Cryptography.DSASignatureFormat]::IeeeP1363FixedFieldConcatenation)
    }
    return $Verifier.VerifyData($data, $sig)
}

function Get-FileSha256Lower([string]$FilePath) {
    (Get-FileHash -Algorithm SHA256 -LiteralPath $FilePath).Hash.ToLowerInvariant()
}

$script:JsonWsRx = New-Object System.Text.RegularExpressions.Regex('\G[\x20\x09\x0A\x0D]*', [System.Text.RegularExpressions.RegexOptions]::Compiled)
$script:JsonStrRx = New-Object System.Text.RegularExpressions.Regex('\G"(?:[^"\\\x00-\x1F]+|\\(?:["\\/bfnrt]|u[0-9a-fA-F]{4}))*"', [System.Text.RegularExpressions.RegexOptions]::Compiled)
$script:JsonScalarRx = New-Object System.Text.RegularExpressions.Regex('\G(?:-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?|true|false|null)', [System.Text.RegularExpressions.RegexOptions]::Compiled)
$script:JsonFastSkipRx = New-Object System.Text.RegularExpressions.Regex('\G(?:[\x20\x09\x0A\x0D,:]+|"(?:[^"\\\x00-\x1F]+|\\(?:["\\/bfnrt]|u[0-9a-fA-F]{4}))*"|(?:-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?|true|false|null))+', [System.Text.RegularExpressions.RegexOptions]::Compiled)

function ConvertFrom-JsonStringLiteral([string]$Literal) {
    $parsed = ConvertFrom-Json -InputObject "[$Literal]"
    return [string]$parsed[0]
}

function ConvertTo-JsonStringLiteral([string]$Value) {
    $sb = New-Object System.Text.StringBuilder ($Value.Length + 2)
    [void]$sb.Append('"')
    for ($i = 0; $i -lt $Value.Length; $i++) {
        $ch = $Value[$i]
        $code = [int][char]$ch
        switch ($code) {
            0x22 { [void]$sb.Append('\"') }
            0x5C { [void]$sb.Append('\\') }
            0x08 { [void]$sb.Append('\b') }
            0x0C { [void]$sb.Append('\f') }
            0x0A { [void]$sb.Append('\n') }
            0x0D { [void]$sb.Append('\r') }
            0x09 { [void]$sb.Append('\t') }
            default {
                if ($code -lt 0x20) {
                    [void]$sb.AppendFormat('\u{0:x4}', $code)
                } else {
                    [void]$sb.Append($ch)
                }
            }
        }
    }
    [void]$sb.Append('"')
    return $sb.ToString()
}

function Skip-JsonValueSpan([string]$Text, [int]$StartIndex) {
    $len = $Text.Length
    $pos = $StartIndex + $script:JsonWsRx.Match($Text, $StartIndex).Length
    if ($pos -ge $len) { throw "Unexpected end of JSON at offset $pos." }
    $first = $Text[$pos]
    if ($first -eq '"') {
        $m = $script:JsonStrRx.Match($Text, $pos)
        if (-not $m.Success) { throw "Invalid JSON string literal at offset $pos." }
        return ($pos + $m.Length)
    }
    if ($first -ne '{' -and $first -ne '[') {
        $m = $script:JsonScalarRx.Match($Text, $pos)
        if (-not $m.Success) { throw "Invalid JSON value token at offset $pos." }
        return ($pos + $m.Length)
    }
    $stack = New-Object System.Collections.Generic.Stack[char]
    $stack.Push($(if ($first -eq '{') { '}' } else { ']' }))
    $pos++
    while ($stack.Count -gt 0) {
        $skip = $script:JsonFastSkipRx.Match($Text, $pos)
        if ($skip.Success) { $pos += $skip.Length }
        if ($pos -ge $len) { throw 'Unterminated JSON container.' }
        $c = $Text[$pos]
        if ($c -eq '{') {
            $stack.Push('}')
            $pos++
        } elseif ($c -eq '[') {
            $stack.Push(']')
            $pos++
        } elseif ($c -eq '}' -or $c -eq ']') {
            $expectedClose = $stack.Pop()
            if ($c -ne $expectedClose) { throw "Mismatched JSON closing delimiter '$c' at offset $pos." }
            $pos++
        } else {
            throw "Unexpected character '$c' while scanning JSON container at offset $pos."
        }
    }
    return $pos
}

function Get-JsonObjectProperties([string]$Text, [int]$ObjectStart) {
    $len = $Text.Length
    if ($ObjectStart -ge $len -or $Text[$ObjectStart] -ne '{') {
        throw "Expected JSON object '{' at offset $ObjectStart."
    }
    $props = New-Object System.Collections.Generic.List[object]
    $seenKeys = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::Ordinal)
    $pos = $ObjectStart + 1
    $pos += $script:JsonWsRx.Match($Text, $pos).Length
    if ($pos -lt $len -and $Text[$pos] -eq '}') {
        return @{ Properties = $props; EndIndex = ($pos + 1) }
    }
    while ($true) {
        $pos += $script:JsonWsRx.Match($Text, $pos).Length
        $km = $script:JsonStrRx.Match($Text, $pos)
        if (-not $km.Success) { throw "Expected JSON object property name at offset $pos." }
        $keyStart = $pos
        $keyLiteral = $km.Value
        $keyName = ConvertFrom-JsonStringLiteral $keyLiteral
        if (-not $seenKeys.Add($keyName)) {
            throw "Duplicate JSON key '$keyName' at offset $keyStart."
        }
        $pos += $km.Length
        $pos += $script:JsonWsRx.Match($Text, $pos).Length
        if ($pos -ge $len -or $Text[$pos] -ne ':') {
            throw "Expected ':' after JSON property '$keyName' at offset $pos."
        }
        $pos++
        $pos += $script:JsonWsRx.Match($Text, $pos).Length
        $valStart = $pos
        $valEnd = Skip-JsonValueSpan $Text $valStart
        [void]$props.Add([PSCustomObject]@{
            Name       = $keyName
            KeyStart   = $keyStart
            ValueStart = $valStart
            ValueEnd   = $valEnd
        })
        $pos = $valEnd
        $pos += $script:JsonWsRx.Match($Text, $pos).Length
        if ($pos -ge $len) { throw 'Unterminated JSON object.' }
        if ($Text[$pos] -eq ',') {
            $pos++
            continue
        }
        if ($Text[$pos] -eq '}') {
            return @{ Properties = $props; EndIndex = ($pos + 1) }
        }
        throw "Expected ',' or '}' in JSON object at offset $pos."
    }
}

function Set-ManifestAppSignaturePreservingBytes([string]$RawJson, [string]$SignatureBase64) {
    $offset = 0
    if ($RawJson.Length -gt 0 -and [int][char]$RawJson[0] -eq 0xFEFF) { $offset = 1 }
    $offset += $script:JsonWsRx.Match($RawJson, $offset).Length
    if ($offset -ge $RawJson.Length -or $RawJson[$offset] -ne '{') {
        throw 'Manifest root must be a JSON object.'
    }
    $rootScan = Get-JsonObjectProperties $RawJson $offset
    $afterRoot = $rootScan.EndIndex + $script:JsonWsRx.Match($RawJson, $rootScan.EndIndex).Length
    if ($afterRoot -ne $RawJson.Length) {
        throw "Unexpected trailing content after root JSON object at offset $afterRoot."
    }
    $appProp = $null
    foreach ($p in $rootScan.Properties) {
        if ($p.Name -ceq 'app') { $appProp = $p; break }
    }
    if ($null -eq $appProp -or $RawJson[$appProp.ValueStart] -ne '{') {
        throw "Manifest root must contain an 'app' JSON object."
    }
    $appStart = $appProp.ValueStart
    $appEnd = $appProp.ValueEnd
    $appScan = Get-JsonObjectProperties $RawJson $appStart
    if ($appScan.EndIndex -ne $appEnd) {
        throw "Internal JSON span mismatch on root 'app' object."
    }
    $sigLiteral = ConvertTo-JsonStringLiteral $SignatureBase64
    $sigProp = $null
    foreach ($ap in $appScan.Properties) {
        if ($ap.Name -ceq 'signature') { $sigProp = $ap; break }
    }

    $prefix = $RawJson.Substring(0, $appStart)
    $suffix = $RawJson.Substring($appEnd)
    if ($null -ne $sigProp) {
        $newAppRaw = $RawJson.Substring($appStart, $sigProp.ValueStart - $appStart) +
                     $sigLiteral +
                     $RawJson.Substring($sigProp.ValueEnd, $appEnd - $sigProp.ValueEnd)
    } else {
        if ($appScan.Properties.Count -eq 0) {
            throw "Manifest 'app' object cannot be empty."
        }
        $lastProp = $appScan.Properties[$appScan.Properties.Count - 1]
        $appSlice = $RawJson.Substring($appStart, $appEnd - $appStart)
        if ($appSlice.IndexOf("`n") -ge 0) {
            $nl = if ($RawJson.IndexOf("`r`n") -ge 0) { "`r`n" } else { "`n" }
            $lineStart = $RawJson.LastIndexOf("`n", $lastProp.KeyStart)
            $indent = if ($lineStart -ge $appStart) {
                $RawJson.Substring($lineStart + 1, $lastProp.KeyStart - ($lineStart + 1))
            } else {
                '    '
            }
            $insert = ',' + $nl + $indent + '"signature": ' + $sigLiteral
        } else {
            $sep = if ($appSlice.IndexOf(': ') -ge 0) { ': ' } else { ':' }
            $comma = if ($appSlice.IndexOf(', ') -ge 0) { ', ' } else { ',' }
            $insert = $comma + '"signature"' + $sep + $sigLiteral
        }
        $newAppRaw = $RawJson.Substring($appStart, $lastProp.ValueEnd - $appStart) +
                     $insert +
                     $RawJson.Substring($lastProp.ValueEnd, $appEnd - $lastProp.ValueEnd)
    }

    $updated = $prefix + $newAppRaw + $suffix
    if (-not $updated.StartsWith($prefix, [StringComparison]::Ordinal) -or -not $updated.EndsWith($suffix, [StringComparison]::Ordinal)) {
        throw 'Byte-preservation invariant check failed outside root app block.'
    }
    return $updated
}

function Write-AtomicUtf8([string]$TargetPath, [string]$Content) {
    $full = [IO.Path]::GetFullPath($TargetPath)
    if ((Test-Path -LiteralPath $full) -and (([IO.File]::GetAttributes($full) -band [IO.FileAttributes]::ReparsePoint) -ne 0)) {
        throw "Refusing to overwrite symlinked file: $full"
    }
    $dir = [IO.Path]::GetDirectoryName($full)
    $tmp = Join-Path $dir ('.' + [IO.Path]::GetFileName($full) + '.' + [Guid]::NewGuid().ToString('N') + '.tmp')
    try {
        [IO.File]::WriteAllText($tmp, $Content, $utf8NoBom)
        if (Test-Path -LiteralPath $full) { [IO.File]::Delete($full) }
        [IO.File]::Move($tmp, $full)
    } finally {
        if (Test-Path -LiteralPath $tmp) { [IO.File]::Delete($tmp) }
    }
}

if ($Action -eq 'SignCanonical') {
    $loaded = Import-P256PrivateKeyFromPem $KeyPath
    $signer = $loaded.Signer
    $verifier = Import-P256PublicKeyFromSpki $loaded.PublicSpkiBase64
    try {
        $canonical = Get-CanonicalReleasePayload $CanonicalChannel $CanonicalVersion $CanonicalUrl $CanonicalSize $CanonicalSha256
        $sig = Sign-CanonicalString $signer $verifier $canonical
        Write-Output $sig
        return
    } finally {
        $verifier.Dispose()
        $signer.Dispose()
    }
}

if ($ManifestPath.Count -eq 0 -and [string]::IsNullOrWhiteSpace($ForgeChannelPath)) {
    throw 'Specify at least one -ManifestPath and/or -ForgeChannelPath.'
}

$keyMaterial = $null
$signer = $null
$verifier = $null
try {
    if ($Action -eq 'Sign') {
        $keyMaterial = Import-P256PrivateKeyFromPem $KeyPath
        $signer = $keyMaterial.Signer
        $verifier = Import-P256PublicKeyFromSpki $keyMaterial.PublicSpkiBase64
    } else {
        $verifier = Import-P256PublicKeyFromSpki $PublicKeySpkiBase64
    }

    foreach ($mPath in $ManifestPath) {
        $fullM = [IO.Path]::GetFullPath($mPath)
        if (-not (Test-Path -LiteralPath $fullM -PathType Leaf)) { throw "Manifest not found: $fullM" }
        $raw = [IO.File]::ReadAllText($fullM, $utf8NoBom)
        $manifest = $raw | ConvertFrom-Json
        if (-not $manifest.app) { throw "Manifest has no 'app' release block: $fullM" }
        $app = $manifest.app
        $channel = if ($null -ne $app.PSObject.Properties['channel'] -and $null -ne $app.channel) { [string]$app.channel } else { '' }
        $expectedUrl = "https://github.com/owendavidgoode/clonedivers/releases/download/v$($app.version)/Clonedivers.exe"
        if ([string]$app.url -cne $expectedUrl) {
            throw "App URL '$($app.url)' does not match pinned release URL '$expectedUrl'."
        }
        $canonical = Get-CanonicalReleasePayload $channel ([string]$app.version) ([string]$app.url) ([long]$app.size) ([string]$app.sha256)
        if ($Action -eq 'Sign') {
            $sig = Sign-CanonicalString $signer $verifier $canonical
            $jsonOut = Set-ManifestAppSignaturePreservingBytes $raw $sig
            $reparsed = $jsonOut | ConvertFrom-Json
            if (-not $reparsed.app -or -not (Test-CanonicalSignature $verifier $canonical ([string]$reparsed.app.signature))) {
                throw "Post-edit verification of signed manifest failed: $fullM"
            }
            Write-AtomicUtf8 $fullM $jsonOut
            Write-Host "SIGNED manifest app v$($app.version) ($channel): $fullM"
        } else {
            $existingSig = if ($null -ne $app.PSObject.Properties['signature']) { [string]$app.signature } else { '' }
            if (-not (Test-CanonicalSignature $verifier $canonical $existingSig)) {
                throw "Signature verification FAILED for manifest: $fullM"
            }
            Write-Host "VERIFIED manifest app v$($app.version) ($channel): $fullM"
        }
    }

    if (-not [string]::IsNullOrWhiteSpace($ForgeChannelPath)) {
        $fullC = [IO.Path]::GetFullPath($ForgeChannelPath)
        if (-not (Test-Path -LiteralPath $fullC -PathType Leaf)) { throw "Forge channel metadata not found: $fullC" }
        $channelObj = [IO.File]::ReadAllText($fullC, $utf8NoBom) | ConvertFrom-Json
        if ([string]$channelObj.channel -cne 'forge') { throw "Forge channel metadata must have channel='forge'." }
        $arch = [string]$channelObj.architecture
        if ($arch -notin @('x64', 'arm64')) { throw "Unsupported architecture in Forge channel metadata: $arch" }
        $linuxVersion = [string]$channelObj.versions.linux
        if ($linuxVersion -notmatch '\A\d+\.\d+\.\d+\z') { throw "Invalid versions.linux in Forge channel metadata: $linuxVersion" }

        if ($Action -eq 'Sign') {
            if ([string]::IsNullOrWhiteSpace($LinuxTarballPath) -or -not (Test-Path -LiteralPath $LinuxTarballPath -PathType Leaf)) {
                throw 'Signing clonedivers-forge-channel.json requires -LinuxTarballPath pointing to Clonedivers-linux-<arch>.tar.gz.'
            }
            $tag = if (-not [string]::IsNullOrWhiteSpace($ReleaseTag)) { $ReleaseTag.Trim() } else { "linux-v$linuxVersion" }
            if ($tag -cne "linux-v$linuxVersion" -and $tag -cne "v$linuxVersion") {
                throw "ReleaseTag '$tag' does not match versions.linux '$linuxVersion'."
            }
            $tarItem = Get-Item -LiteralPath $LinuxTarballPath
            $expectedTarName = "Clonedivers-linux-$arch.tar.gz"
            if ($tarItem.Name -cne $expectedTarName) {
                throw "Linux tarball file name '$($tarItem.Name)' must be '$expectedTarName'."
            }
            $tarSize = [long]$tarItem.Length
            $tarSha = Get-FileSha256Lower $tarItem.FullName
            $tarUrl = "https://github.com/owendavidgoode/clonedivers/releases/download/$tag/$expectedTarName"
            $canonical = Get-CanonicalReleasePayload 'forge' $linuxVersion $tarUrl $tarSize $tarSha
            $sig = Sign-CanonicalString $signer $verifier $canonical
            $channelObj | Add-Member -Force -NotePropertyName url -NotePropertyValue $tarUrl
            $channelObj | Add-Member -Force -NotePropertyName size -NotePropertyValue $tarSize
            $channelObj | Add-Member -Force -NotePropertyName sha256 -NotePropertyValue $tarSha
            $channelObj | Add-Member -Force -NotePropertyName signature -NotePropertyValue $sig
            $jsonOut = ($channelObj | ConvertTo-Json -Depth 12 -Compress) + "`n"
            Write-AtomicUtf8 $fullC $jsonOut
            $channelSha = Get-FileSha256Lower $fullC
            $channelFileName = [IO.Path]::GetFileName($fullC)
            $sumsPath = Join-Path ([IO.Path]::GetDirectoryName($fullC)) 'SHA256SUMS'
            if (Test-Path -LiteralPath $sumsPath -PathType Leaf) {
                $sumLines = [IO.File]::ReadAllLines($sumsPath, $utf8NoBom)
                $updatedSums = New-Object System.Collections.Generic.List[string]
                $replacedChannel = $false
                foreach ($line in $sumLines) {
                    if ([string]::IsNullOrWhiteSpace($line)) { continue }
                    if ($line -match '\A([0-9a-fA-F]{64})\s+\*?([^\r\n]+)\z') {
                        $recordedHash = $Matches[1].ToLowerInvariant()
                        $recordedName = [IO.Path]::GetFileName($Matches[2].Trim())
                        if ($recordedName -ceq $expectedTarName -and $recordedHash -cne $tarSha) {
                            throw "SHA256SUMS entry for '$expectedTarName' ($recordedHash) does not match signed tarball ($tarSha)."
                        }
                        if ($recordedName -ceq $channelFileName) {
                            [void]$updatedSums.Add("$channelSha  $channelFileName")
                            $replacedChannel = $true
                            continue
                        }
                    }
                    [void]$updatedSums.Add($line)
                }
                if ($replacedChannel) {
                    Write-AtomicUtf8 $sumsPath (($updatedSums -join "`n") + "`n")
                    Write-Host "UPDATED SHA256SUMS for $channelFileName ($channelSha): $sumsPath"
                }
            }
            Write-Host "SIGNED Linux Forge channel v$linuxVersion ($arch, $tag): $fullC"
        } else {
            $tarUrl = [string]$channelObj.url
            $tarSize = [long]$channelObj.size
            $tarSha = [string]$channelObj.sha256
            $existingSig = [string]$channelObj.signature
            $tag = if (-not [string]::IsNullOrWhiteSpace($ReleaseTag)) { $ReleaseTag.Trim() } else { '' }
            if ($tag) {
                $expectedUrl = "https://github.com/owendavidgoode/clonedivers/releases/download/$tag/Clonedivers-linux-$arch.tar.gz"
                if ($tarUrl -cne $expectedUrl) { throw "Forge channel URL '$tarUrl' does not match expected '$expectedUrl'." }
            }
            $canonical = Get-CanonicalReleasePayload 'forge' $linuxVersion $tarUrl $tarSize $tarSha
            if (-not (Test-CanonicalSignature $verifier $canonical $existingSig)) {
                throw "Signature verification FAILED for Forge channel metadata: $fullC"
            }
            Write-Host "VERIFIED Linux Forge channel v$linuxVersion ($arch): $fullC"
        }
    }
} finally {
    if ($null -ne $verifier) { $verifier.Dispose() }
    if ($null -ne $signer) { $signer.Dispose() }
}
