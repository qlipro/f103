# End-to-end check of the USB CDC display path with the real v2 protocol.
# ASCII only on purpose (no BOM issues).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\usb_frame_test.ps1 -Port COM10 -Frames 30
#
# Encodes a 128x160 RGB332+RLE frame from test_image.png with the same encoder
# the GUI uses, then sends it unpaced over the board's native USB CDC port
# (exactly what the tool does in USB mode) and reports fps + board telemetry.

param(
    [string]$Port = 'COM10',
    [int]$Baud = 115200,
    [int]$Frames = 30,
    [string]$Image = 'test_image.png',
    [switch]$TrueColor
)

$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Drawing
if (-not ('LcdFrameEncoder' -as [type])) {
    $src = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'enc\encoder.cs')
    Add-Type -TypeDefinition $src -Language CSharp
}
[LcdFrameEncoder]::V1 = [bool]$TrueColor

# ---- 128x160 BGRA ----
$img = [System.Drawing.Image]::FromFile((Resolve-Path $Image))
$bmp = New-Object System.Drawing.Bitmap 128, 160, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBilinear
$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
$g.Clear([System.Drawing.Color]::Black)
$sc = [Math]::Max(128.0 / $img.Width, 160.0 / $img.Height)
$dw = [int][Math]::Round($img.Width * $sc)
$dh = [int][Math]::Round($img.Height * $sc)
$g.DrawImage($img, [int]((128 - $dw) / 2), [int]((160 - $dh) / 2), $dw, $dh)
$g.Dispose()

$rect = New-Object System.Drawing.Rectangle 0, 0, 128, 160
$data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$stride = $data.Stride
$raw = New-Object byte[] ($stride * 160)
[System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $raw, 0, $raw.Length)
$bmp.UnlockBits($data)
$bmp.Dispose()
$img.Dispose()

$frame = [LcdFrameEncoder]::Build($raw, 128, 160, $stride, $true, 1.0, 1.0, 0, 1.0, 0)
Write-Host ("frame: {0} B, ver={1}, mode={2}, {3}x{4}" -f `
    $frame.Length, [char]$frame[2], [int]$frame[3], ($frame[4] -bor ($frame[5] -shl 8)), ($frame[6] -bor ($frame[7] -shl 8)))

$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud
$sp.WriteTimeout = 5000
$sp.ReadTimeout = 30
$sp.Open()

$sw = [System.Diagnostics.Stopwatch]::StartNew()
for ($i = 0; $i -lt $Frames; $i++) { $sp.Write($frame, 0, $frame.Length) }
$sw.Stop()

# Drain ~400 ms of telemetry after the burst: the overrun counter is cumulative,
# so a post-hoc read still tells us whether the board ever dropped a byte.
$rx = 0L; $peak = 0; $ovf = 0; $flags = 0
$w = New-Object byte[] 7
$wn = 0
$burst = New-Object byte[] 512
$t = [System.Diagnostics.Stopwatch]::StartNew()
while ($t.ElapsedMilliseconds -lt 400) {
    try { $n = $sp.Read($burst, 0, $burst.Length) } catch [System.TimeoutException] { continue }
    if ($n -le 0) { continue }
    $rx += $n
    for ($i = 0; $i -lt $n; $i++) {
        for ($k = 0; $k -lt 6; $k++) { $w[$k] = $w[$k + 1] }
        $w[6] = $burst[$i]
        if ($wn -lt 7) { $wn++; continue }
        if ($w[0] -ne 0xA5 -or $w[1] -ne 0x05) { continue }
        $bl = $w[3] -bor ($w[4] -shl 8)
        $o = $w[5] -bor ($w[6] -shl 8)
        if ($bl -gt $peak) { $peak = $bl }
        if ($o -gt 0) { $ovf += $o; $flags = $w[2] }
    }
}
try { $sp.Close() } catch { }

$sec = [Math]::Max(0.001, $sw.Elapsed.TotalSeconds)
Write-Host ("sent {0} frames in {1:N2} s = {2:N1} fps, {3:N0} KiB/s (unpaced)" -f `
    $Frames, $sec, ($Frames / $sec), (($Frames * $frame.Length) / 1024.0 / $sec))
Write-Host ("telemetry: rx {0} B, backlog peak {1}, overrun {2}, flags {3}" -f $rx, $peak, $ovf, $flags)
