# cam_preview.ps1 - live preview of the probe camera over its CDC port
# Usage: powershell -NoProfile -ExecutionPolicy Bypass -File tools\cam_preview.ps1 -Port COM8

param(
  [string]$Port = 'COM8',
  [int]$Scale = 3
)

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

$W = 160
$H = 120
$DumpBytes = $W * $H * 2
$Pattern = [System.Text.Encoding]::ASCII.GetBytes("CAM DUMP 38400`r`n")

$form = New-Object System.Windows.Forms.Form
$form.Text = "Camera preview - $Port"
$form.ClientSize = New-Object System.Drawing.Size(($W * $Scale), ($H * $Scale + 24))
$form.FormBorderStyle = 'FixedSingle'
$form.MaximizeBox = $false

$pic = New-Object System.Windows.Forms.PictureBox
$pic.Location = New-Object System.Drawing.Point(0, 24)
$pic.Size = New-Object System.Drawing.Size(($W * $Scale), ($H * $Scale))
$pic.SizeMode = 'Zoom'
$pic.BackColor = [System.Drawing.Color]::Black
$form.Controls.Add($pic)

$status = New-Object System.Windows.Forms.Label
$status.Location = New-Object System.Drawing.Point(4, 3)
$status.Size = New-Object System.Drawing.Size(($W * $Scale), 18)
$status.Text = "opening $Port ..."
$form.Controls.Add($status)

$script:sp = $null
$script:buf = New-Object System.Collections.Generic.List[byte]
$script:frames = 0
$script:lastTick = Get-Date
$script:bmp = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$script:bgra = New-Object byte[] ($W * $H * 4)

try {
  $script:sp = New-Object System.IO.Ports.SerialPort($Port, 115200, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
  $script:sp.ReadTimeout = 50
  $script:sp.Open()
  $status.Text = "reading $Port"
} catch {
  $status.Text = "open failed: $($_.Exception.Message)"
}

function Render([byte[]]$rgb565) {
  for ($i = 0; $i -lt ($W * $H); $i++) {
    $hi = [int]$rgb565[$i * 2]
    $lo = [int]$rgb565[$i * 2 + 1]
    $r = (($hi -shr 3) -shl 3)
    $g = (((($hi -band 0x07) -shl 3) -bor ($lo -shr 5)) -shl 2)
    $b = (($lo -band 0x1F) -shl 3)
    $o = $i * 4
    $script:bgra[$o] = [byte]$b
    $script:bgra[$o + 1] = [byte]$g
    $script:bgra[$o + 2] = [byte]$r
    $script:bgra[$o + 3] = 255
  }

  $rect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
  $data = $script:bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::WriteOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  [System.Runtime.InteropServices.Marshal]::Copy($script:bgra, 0, $data.Scan0, $script:bgra.Length)
  $script:bmp.UnlockBits($data)
  $pic.Image = $script:bmp
}

$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = 30
$timer.Add_Tick({
  if ($null -eq $script:sp -or -not $script:sp.IsOpen) { return }

  try {
    $n = $script:sp.BytesToRead
    while ($n -gt 0) {
      $tmp = New-Object byte[] $n
      $got = $script:sp.Read($tmp, 0, $n)
      for ($k = 0; $k -lt $got; $k++) { $script:buf.Add($tmp[$k]) }
      $n = $script:sp.BytesToRead
    }
  } catch { }

  # first complete frame in the buffer wins; leftovers are kept for next tick
  $a = $script:buf.ToArray()
  $pos = -1
  $maxStart = $a.Length - $Pattern.Length - $DumpBytes
  if ($maxStart -ge 0) {
    for ($i = 0; $i -le $maxStart; $i++) {
      if ($a[$i] -eq $Pattern[0]) {
        $m = $true
        for ($j = 1; $j -lt $Pattern.Length; $j++) { if ($a[$i + $j] -ne $Pattern[$j]) { $m = $false; break } }
        if ($m) { $pos = $i; break }
      }
    }
  }

  if ($pos -ge 0 -and $a.Length -ge ($pos + $Pattern.Length + $DumpBytes)) {
    # text that arrived just before this frame header belongs to the report
    $tlen = [Math]::Min(400, $pos)
    if ($tlen -gt 0) {
      $slice = New-Object byte[] $tlen
      [Array]::Copy($a, $pos - $tlen, $slice, 0, $tlen)
      $txt = [System.Text.Encoding]::ASCII.GetString($slice)
      $m = [regex]::Matches($txt, 'CAM [A-Z0-9]+:[^\r\n]*')
      if ($m.Count -gt 0) {
        $pick = $m[$m.Count - 1].Value
        foreach ($x in $m) {
          if ($x.Value.StartsWith('CAM DMA') -or $x.Value.StartsWith('CAM PICK')) { $pick = $x.Value }
        }
        $status.Text = $pick
      }
    }

    $frame = New-Object byte[] $DumpBytes
    [Array]::Copy($a, $pos + $Pattern.Length, $frame, 0, $DumpBytes)
    Render $frame
    $script:frames++

    $keep = $a.Length - ($pos + $Pattern.Length + $DumpBytes)
    $script:buf.Clear()
    for ($k = $a.Length - $keep; $k -lt $a.Length; $k++) { $script:buf.Add($a[$k]) }
  } elseif ($script:buf.Count -gt 200000) {
    $script:buf.Clear()
  }
})
$timer.Start()

$form.Add_FormClosed({
  $timer.Stop()
  if ($null -ne $script:sp -and $script:sp.IsOpen) { $script:sp.Close() }
})

[void]$form.ShowDialog()
