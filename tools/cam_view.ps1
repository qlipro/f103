# cam_view.ps1 - bridge camera frames (probe CDC) to the F103 LCD
#   probe: 160x120 RGB565 over "CAM DUMP 38400" frames
#   LCD  : 128x160 RGB332, header 'L','F','3',mode,w_lo,w_hi,h_lo,h_hi
# Usage: powershell -NoProfile -File tools\cam_view.ps1 -CamPort COM8 -LcdPort COM10 -Count 30

param(
  [string]$CamPort = 'COM8',
  [string]$LcdPort = 'COM10',
  [int]$Count = 20,
  [int]$IntervalMs = 100
)

$ErrorActionPreference = 'Stop'
$DumpBytes = 38400
$Pattern = [System.Text.Encoding]::ASCII.GetBytes("CAM DUMP 38400`r`n")

$cam = New-Object System.IO.Ports.SerialPort($CamPort, 115200, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
$cam.ReadTimeout = 500
$cam.Open()

$script:cam = $cam
$script:buf = New-Object byte[] 8192
$script:all = New-Object System.Collections.Generic.List[byte]

function Get-CamFrame {
  $script:all.Clear()
  $deadline = (Get-Date).AddSeconds(30)
  $start = -1
  while ((Get-Date) -lt $deadline) {
    try {
      $n = $script:cam.Read($script:buf, 0, $script:buf.Length)
      if ($n -gt 0) {
        for ($k = 0; $k -lt $n; $k++) { $script:all.Add($script:buf[$k]) }
      }
    } catch { }

    if ($start -lt 0 -and $script:all.Count -gt ($Pattern.Length + $DumpBytes)) {
      $a = $script:all.ToArray()
      for ($i = 0; $i -le $a.Length - $Pattern.Length; $i++) {
        if ($a[$i] -eq $Pattern[0]) {
          $m = $true
          for ($j = 1; $j -lt $Pattern.Length; $j++) {
            if ($a[$i + $j] -ne $Pattern[$j]) { $m = $false; break }
          }
          if ($m) { $start = $i + $Pattern.Length; break }
        }
      }
    }

    if ($start -ge 0 -and $script:all.Count -ge ($start + $DumpBytes)) {
      $a = $script:all.ToArray()
      $f = New-Object byte[] $DumpBytes
      [Array]::Copy($a, $start, $f, 0, $DumpBytes)
      return , $f
    }
  }
  return $null
}

# 160x120 landscape -> rotate 90 deg -> 120x160 portrait, centred in 128 wide
function Convert-Frame([byte[]]$src) {
  $out = New-Object byte[] (128 * 160)
  for ($y = 0; $y -lt 160; $y++) {
    $sx = $y
    for ($x = 0; $x -lt 120; $x++) {
      $sy = 119 - $x
      $idx = ($sy * 160 + $sx) * 2
      $hi = [int]$src[$idx]
      $lo = [int]$src[$idx + 1]
      $r5 = ($hi -shr 3) -band 0x1F
      $g6 = (($hi -band 0x07) -shl 3) -bor ($lo -shr 5)
      $b5 = $lo -band 0x1F
      $v = (($r5 -shr 2) -shl 5) -bor (($g6 -shr 3) -shl 2) -bor ($b5 -shr 3)
      $out[$y * 128 + 4 + $x] = [byte]$v
    }
  }
  return , $out
}

$lcd = New-Object System.IO.Ports.SerialPort($LcdPort, 115200, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
$lcd.WriteTimeout = 3000
$lcd.Open()
$lcd.DiscardInBuffer()

$sent = 0
for ($i = 0; $i -lt $Count; $i++) {
  $f = Get-CamFrame
  if ($null -eq $f) { Write-Output 'camera frame timeout'; break }

  $px = Convert-Frame $f
  $hdr = [byte[]](0x4C, 0x46, 0x33, 0x00, 0x80, 0x00, 0xA0, 0x00)
  $lcd.Write($hdr, 0, $hdr.Length)
  $lcd.Write($px, 0, $px.Length)
  $lcd.BaseStream.Flush()
  $sent++
  Start-Sleep -Milliseconds $IntervalMs
}

$cam.Close()
$lcd.Close()
Write-Output "sent $sent frames to $LcdPort"
