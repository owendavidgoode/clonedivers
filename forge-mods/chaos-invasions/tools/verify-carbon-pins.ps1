$ErrorActionPreference='Stop'
$binary='D:\HellForge\game\bin\game.dll'
$capDir='C:\Users\goode\Clonedivers-QA\project\clonedivers-lab\camera-evidence-astra\camera-capture-mission'
$useCapture = -not (Test-Path -LiteralPath $binary)
if ($useCapture) {
 $hdr=[IO.File]::ReadAllBytes((Join-Path $capDir 'capture-game.dll-00000000.bin'))
 $b=[IO.File]::ReadAllBytes((Join-Path $capDir 'capture-game.dll-00001000.bin'))
 $pe=[BitConverter]::ToInt32($hdr,0x3c)
 $stamp=[BitConverter]::ToUInt32($hdr,$pe+8)
 $imageSize=[BitConverter]::ToUInt32($hdr,$pe+24+56)
} else {
 $b=[IO.File]::ReadAllBytes($binary)
 $pe=[BitConverter]::ToInt32($b,0x3c)
 $stamp=[BitConverter]::ToUInt32($b,$pe+8)
 $imageSize=[BitConverter]::ToUInt32($b,$pe+24+56)
}
if ($stamp -ne 0x6AB3B43F -or $imageSize -ne 0x04744000) { throw 'Wrong pinned binary' }
$count = if ($useCapture) { 0 } else { [BitConverter]::ToUInt16($b,$pe+6) }
$section = if ($useCapture) { 0 } else { $pe+24+[BitConverter]::ToUInt16($b,$pe+20) }
$source=Get-Content (Join-Path $PSScriptRoot '..\src\chaos_carbon_abi.h') -Raw
$pins=@{kCarbonStickPin=0x6A2A30;kCarbonShipPin=0x4FB680;kCarbonMountPin=0x4FE170;kCarbonInitPin=0x687E40;kCarbonAttachPin=0x6846C0}
foreach ($name in ($pins.Keys | Sort-Object)) {
 $rva=$pins[$name];$offset=-1
 if ($useCapture) {
  if ($rva -ge 0x1000 -and ($rva - 0x1000) -lt $b.Length) { $offset = $rva - 0x1000 }
 } else {
  for($i=0;$i -lt $count;$i++) {
   $at=$section+$i*40;$va=[BitConverter]::ToUInt32($b,$at+12);$size=[BitConverter]::ToUInt32($b,$at+16)
   if($rva -ge $va -and $rva -lt $va+$size){$offset=[BitConverter]::ToUInt32($b,$at+20)+$rva-$va;break}
  }
 }
 if($offset -lt 0){throw "Unmapped RVA $name"}
 $m=[regex]::Match($source,($name+'\[\d+\]=\{([^}]+)\}'))
 if(!$m.Success){throw "Missing source pin $name"}
 $expected=@($m.Groups[1].Value.Split(',') | ForEach-Object {[Convert]::ToByte($_.Substring(2),16)})
 for($i=0;$i -lt $expected.Count;$i++){if($b[$offset+$i] -ne $expected[$i]){throw "Mismatch $name byte $i"}}
 Write-Output ('PASS {0} RVA=0x{1:X} bytes={2}' -f $name,$rva,$expected.Count)
}
Write-Output ('PASS Build25480438 timestamp=0x{0:X} image=0x{1:X}; five ABI pins verified read-only' -f $stamp,$imageSize)
