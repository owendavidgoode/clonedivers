$ErrorActionPreference='Stop'
$mod=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$stage=Join-Path $mod 'build\workspace\mods\chaos-invasions'
function Test-OfflineCompiler {
 $installed=Join-Path $mod 'build\workspace\tools\zig'
 $target=@((Get-Item -LiteralPath $installed -Force).Target)[0]
 $probe=Join-Path $mod ('build\compiler-test-'+[guid]::NewGuid().ToString('N'))
 $slot=Join-Path $probe 'build\workspace\tools\zig'
 New-Item -ItemType Directory -Path (Split-Path $slot) | Out-Null
 try {
  Copy-Item -LiteralPath (Join-Path $mod 'build-offline.ps1') -Destination $probe
  # The copy has no mod sources. A stale target must fail before staging.
  foreach($kind in 'Junction','Directory'){
   if($kind -eq 'Junction'){New-Item -ItemType Junction -Path $slot -Target $target | Out-Null}
   else{New-Item -ItemType Directory -Path $slot | Out-Null}
   # A working compiler reached through a different root must still be refused.
   try { & "$probe\build-offline.ps1" -ZigRoot $installed -CliPath "$mod\build\workspace\app\cli\HellForge.Cli.exe"; throw 'Build accepted a stale compiler' }
   catch { if($_.Exception.Message -notlike 'Compiler junction target differs*'){throw} }
   finally { (Get-Item -LiteralPath $slot -Force).Delete() }
  }
  # Correct target, wrong version, successful exit.
  Set-Content -LiteralPath "$probe\version.c" -Encoding ASCII -Value '#include <stdio.h>','int main(void){puts("0.16.0");return 0;}'
  $wrong=New-Item -ItemType Directory -Path "$probe\wrong"
  & "$installed\zig.exe" cc -std=c11 -target x86_64-windows-gnu -Wall -Wextra -Werror "$probe\version.c" -o "$wrong\zig.exe"
  if($LASTEXITCODE){throw 'Compiler version fixture build failed'}
  try { & "$probe\build-offline.ps1" -ZigRoot $wrong.FullName -CliPath "$mod\build\workspace\app\cli\HellForge.Cli.exe"; throw 'Build accepted the wrong Zig version' }
  catch { if($_.Exception.Message -notlike "Expected Zig 0.17.0*'0.16.0'*"){throw} }
  finally { (Get-Item -LiteralPath $slot -Force).Delete() }
 } finally {
  $item=Get-Item -LiteralPath $probe -Force
  if($item.FullName -ne [IO.Path]::GetFullPath($probe) -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Unsafe compiler fixture'}
  Remove-Item -LiteralPath $probe -Recurse -Force
 }
 Write-Output 'PASS 3 offline compiler checks'
}
Test-OfflineCompiler
$original=Join-Path $mod 'dist\chaos-invasions-0.5.106.zip'
$repeat=Join-Path $mod 'build\chaos-invasions-0.5.106-repeat.zip'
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
