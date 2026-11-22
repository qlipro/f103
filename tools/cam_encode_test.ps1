# cam_encode_test.ps1 - offline: how many bytes does one real camera frame need
# at each quantisation level?  Also renders what the panel would show.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\cam_encode_test.ps1
#
# Reads the first usable frame out of a raw probe capture (tools\cam_now.bin or
# any cam_capture.ps1 output), applies the SAME pipeline as cam_source.ps1
# (RGB565 -> 32bpp bitmap -> rotate 90 -> fit-fill 128x160) and then runs the
# real C# encoder from enc\encoder.cs + enc\adaptive.cs.
param(
    [string]$In   = '',
    [int]$Frame   = 0,
    [int]$Rotate  = 90,
    [string]$OutDir = ''
)

$ErrorActionPreference = 'Stop'
$toolDir = $PSScriptRoot
if (-not $In) {
    $In = Join-Path $toolDir 'cam_now.bin'
    if (-not (Test-Path $In)) { $In = Join-Path $toolDir 'camera_raw_2026-11-19b.bin' }
}
if (-not $OutDir) { $OutDir = Join-Path $toolDir '_enctest' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

Add-Type -AssemblyName System.Drawing

$W = 128; $H = 160
$CAMW = 160; $CAMH = 120

# --- encoder sources (same files the tool loads) ---
Add-Type -TypeDefinition (Get-Content -LiteralPath (Join-Path $toolDir 'enc\encoder.cs') -Raw -Encoding UTF8) -Language CSharp
Add-Type -TypeDefinition (Get-Content -LiteralPath (Join-Path $toolDir 'enc\adaptive.cs') -Raw -Encoding UTF8) -Language CSharp

# --- pull one frame out of the capture ---
$data = [System.IO.File]::ReadAllBytes($In)
$hdr = [System.Text.Encoding]::ASCII.GetBytes("CAM DUMP 38400`r`n")
$frameLen = 38400
$pos = 0; $n = 0; $frameOff = -1
while ($true) {
    $i = -1
    for ($k = $pos; $k -le $data.Length - $hdr.Length; $k++) {
        if ($data[$k] -ne $hdr[0]) { continue }
        $ok = $true
        for ($j = 1; $j -lt $hdr.Length; $j++) { if ($data[$k + $j] -ne $hdr[$j]) { $ok = $false; break } }
        if ($ok) { $i = $k; break }
    }
    if ($i -lt 0 -or ($i + $hdr.Length + $frameLen) -gt $data.Length) { break }
    if ($n -eq $Frame) { $frameOff = $i + $hdr.Length; break }
    $n++
    $pos = $i + $hdr.Length + $frameLen
}
if ($frameOff -lt 0) { throw "frame $Frame not found in $In" }
$rgb = New-Object byte[] $frameLen
[Array]::Copy($data, $frameOff, $rgb, 0, $frameLen)

# --- RGB565 -> 32bpp bitmap (same maths as LcdCamDecoder.ToBgra) ---
$src = New-Object System.Drawing.Bitmap($CAMW, $CAMH, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$rect = New-Object System.Drawing.Rectangle(0, 0, $CAMW, $CAMH)
$bits = $src.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::WriteOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
try {
    $bgra = New-Object byte[] ($CAMW * $CAMH * 4)
    for ($p = 0; $p -lt $CAMW * $CAMH; $p++) {
        $hi = [int]$rgb[$p * 2]; $lo = [int]$rgb[$p * 2 + 1]
        $r5 = ($hi -shr 3) -band 0x1F
        $g6 = ((($hi -band 0x07) -shl 3) -bor ($lo -shr 5))
        $b5 = $lo -band 0x1F
        $o = $p * 4
        $bgra[$o]     = [byte](($b5 -shl 3) -bor ($b5 -shr 2))
        $bgra[$o + 1] = [byte](($g6 -shl 2) -bor ($g6 -shr 4))
        $bgra[$o + 2] = [byte](($r5 -shl 3) -bor ($r5 -shr 2))
        $bgra[$o + 3] = 255
    }
    [System.Runtime.InteropServices.Marshal]::Copy($bgra, 0, $bits.Scan0, $bgra.Length)
} finally { $src.UnlockBits($bits) }

switch ($Rotate) {
    90  { $src.RotateFlip([System.Drawing.RotateFlipType]::Rotate90FlipNone) }
    180 { $src.RotateFlip([System.Drawing.RotateFlipType]::Rotate180FlipNone) }
    270 { $src.RotateFlip([System.Drawing.RotateFlipType]::Rotate270FlipNone) }
}

# --- fit-fill into 128x160, same as New-ConvertedBitmap ---
$conv = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($conv)
try {
    $g.Clear([System.Drawing.Color]::Black)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $s = [Math]::Max($W / $src.Width, $H / $src.Height)
    $dw = [int][Math]::Round($src.Width * $s)
    $dh = [int][Math]::Round($src.Height * $s)
    $g.DrawImage($src, [int](($W - $dw) / 2), [int](($H - $dh) / 2), $dw, $dh)
} finally { $g.Dispose() }
$src.Dispose()

# --- grab BGRA once ---
$rect2 = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
$b2 = $conv.LockBits($rect2, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
try {
    $stride = $b2.Stride
    $raw = New-Object byte[] ([Math]::Abs($stride) * $H)
    [System.Runtime.InteropServices.Marshal]::Copy($b2.Scan0, $raw, 0, $raw.Length)
} finally { $conv.UnlockBits($b2) }

function Write-EncPng {
    param([int]$levels, [bool]$dither, [string]$path)
    [LcdAdaptiveEncoder]::Tile = $false
    [LcdAdaptiveEncoder]::Auto = $false
    [LcdAdaptiveEncoder]::Force565 = $false
    [LcdAdaptiveEncoder]::Compress = $true
    [LcdAdaptiveEncoder]::Dither = $dither
    [LcdAdaptiveEncoder]::Reset()
    $f = [LcdAdaptiveEncoder]::Build($raw, $W, $H, $stride, 1.0, 1.0, $levels, 1.0, 0)
    # decode what the panel would get: RGB332 raw or RLE
    $mode = $f[3]; $payload = New-Object byte[] ($f.Length - 8)
    [Array]::Copy($f, 8, $payload, 0, $payload.Length)
    $px = New-Object byte[] ($W * $H)
    if ($mode -eq 1) {
        $o = 0; $q = 0
        while ($q -lt $payload.Length -and $o -lt $px.Length) {
            $run = [int]$payload[$q]; $c = $payload[$q + 1]; $q += 2
            for ($i = 0; $i -lt $run -and $o -lt $px.Length; $i++) { $px[$o++] = $c }
        }
    } else {
        [Array]::Copy($payload, 0, $px, 0, [Math]::Min($payload.Length, $px.Length))
    }
    $out = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $r3 = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
    $d3 = $out.LockBits($r3, [System.Drawing.Imaging.ImageLockMode]::WriteOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $buf = New-Object byte[] ($W * $H * 4)
        for ($i = 0; $i -lt $px.Length; $i++) {
            $v = $px[$i]
            $r5 = (($v -shr 5) -band 7); $g3 = (($v -shr 2) -band 7); $b2v = ($v -band 3)
            $o = $i * 4
            $buf[$o]     = [byte](($b2v * 255) / 3)
            $buf[$o + 1] = [byte](($g3 * 255) / 7)
            $buf[$o + 2] = [byte](($r5 * 255) / 7)
            $buf[$o + 3] = 255
        }
        [System.Runtime.InteropServices.Marshal]::Copy($buf, 0, $d3.Scan0, $buf.Length)
    } finally { $out.UnlockBits($d3) }
    $out.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $out.Dispose()
    return $f.Length
}

"frame {0} of {1}  ({2} B source)" -f $Frame, $In, $frameLen
"levels  dither   bytes   -> ms @250KB/s   PNG"
foreach ($dither in @($false, $true)) {
    foreach ($lv in @(1, 2, 3, 4, 5, 6, 8, 12, 16)) {
        $tag = if ($dither) { 'd' } else { 'n' }
        $png = Join-Path $OutDir ("lv{0}{1}.png" -f $lv, $tag)
        $len = Write-EncPng -levels $lv -dither $dither -path $png
        "{0,6}  {1,6}  {2,6}   {3,8:N1}          {4}" -f $lv, $dither, $len, ($len / 250.0), (Split-Path $png -Leaf)
    }
}
$conv.Dispose()
