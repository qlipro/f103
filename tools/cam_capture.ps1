# cam_capture.ps1 - record everything the probe's camera firmware sends on its CDC port
# Usage: powershell -NoProfile -ExecutionPolicy Bypass -File tools\cam_capture.ps1 -Port COM8 -Seconds 10
#
# The stream is a mix of plain-text "CAM ..." reports and binary frames
# ("CAM DUMP 38400\r\n" + 38400 bytes).  Nothing is interpreted here: the raw
# bytes go to a file so the analysis can be repeated offline, byte for byte.

param(
  [string]$Port = 'COM8',
  [int]$Seconds = 10,
  [string]$Out = ''
)

if (-not $Out) {
  $Out = Join-Path $PSScriptRoot ("cam_raw_{0}.bin" -f (Get-Date -Format 'HHmmss'))
}

$sp = New-Object System.IO.Ports.SerialPort($Port, 115200, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
$sp.ReadTimeout = 50
$sp.WriteTimeout = 500
try {
  $sp.Open()
  $sp.DtrEnable = $true
} catch {
  Write-Output ("open failed: " + $_.Exception.Message)
  exit 2
}

$fs = [System.IO.File]::Open($Out, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
$deadline = (Get-Date).AddSeconds($Seconds)
$total = 0

try {
  # Never call Read() with nothing buffered: on a USB CDC port whose device
  # stalls (no IN data, device re-enumerated) usbser.sys does NOT honour
  # ReadTimeout, and a blocking Read() hangs the whole script while holding the
  # port exclusively - which then makes every later Open() fail with
  # "Access to the port is denied".  Only read what is already there.
  while ((Get-Date) -lt $deadline) {
    $n = $sp.BytesToRead
    if ($n -gt 0) {
      $buf = New-Object byte[] $n
      $got = $sp.Read($buf, 0, $n)
      if ($got -gt 0) {
        $fs.Write($buf, 0, $got)
        $total += $got
      }
    } else {
      Start-Sleep -Milliseconds 10
    }
  }
} finally {
  $fs.Close()
  $sp.Close()
}

Write-Output ("captured {0} bytes in {1}s -> {2}" -f $total, $Seconds, $Out)
