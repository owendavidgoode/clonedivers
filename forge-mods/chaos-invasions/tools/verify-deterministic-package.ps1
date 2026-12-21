$ErrorActionPreference='Stop'
$mod=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$stage=Join-Path $mod 'build\workspace\mods\chaos-invasions'
$original=Join-Path $mod 'dist\chaos-invasions-0.5.103.zip'
$repeat=Join-Path $mod 'build\chaos-invasions-0.5.103-repeat.zip'
Add-Type -AssemblyName System.IO.Compression
$stream=[IO.File]::Open($repeat,[IO.FileMode]::Create)
$archive=[IO.Compression.ZipArchive]::new($stream,[IO.Compression.ZipArchiveMode]::Create,$false)
try {
 foreach($member in (Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName)) {
  if($member.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected staging link'}
  $relative=$member.FullName.Substring($stage.Length+1).Replace('\','/')
  $entry=$archive.CreateEntry('chaos-invasions/'+$relative,[IO.Compression.CompressionLevel]::Optimal)
  $entry.LastWriteTime=[DateTimeOffset]::new(1980,1,1,0,0,0,[TimeSpan]::Zero)
  $inputStream=[IO.File]::OpenRead($member.FullName);$outputStream=$entry.Open()
  try{$inputStream.CopyTo($outputStream)}finally{$outputStream.Dispose();$inputStream.Dispose()}
 }
} finally {$archive.Dispose();$stream.Dispose()}
$sha=(Get-FileHash -LiteralPath $original -Algorithm SHA256).Hash.ToLowerInvariant()
if($sha -ne (Get-FileHash -LiteralPath $repeat -Algorithm SHA256).Hash.ToLowerInvariant()){throw 'Non-deterministic ZIP'}
if((Get-Item -LiteralPath $original).Length -ne (Get-Item -LiteralPath $repeat).Length){throw 'Different ZIP sizes'}
$reader=[IO.Compression.ZipArchive]::new([IO.File]::OpenRead($repeat),[IO.Compression.ZipArchiveMode]::Read,$false)
try{foreach($entry in $reader.Entries){if($entry.LastWriteTime.Year -ne 1980){throw 'Non-deterministic ZIP timestamp'}}}finally{$reader.Dispose()}
Write-Output "PASS 3 deterministic package checks; ZipSha256=$sha"
