# Dump every GIF frame in the exact LCD domain the tool transmits:
#   source -> New-ConvertedBitmap (128x160, fit/fill/stretch, black bg)
#          -> RGB332 byte per pixel  (same formula as LcdFrameEncoder.Build)
# Output: one raw file per frame, 128*160 = 20480 bytes, row-major.
# ASCII only on purpose.
param(
    [Parameter(Mandatory=$true)][string]$Image,
    [Parameter(Mandatory=$true)][string]$OutDir,
    [ValidateSet('fit','fill','stretch')][string]$Fit = 'fit',
    [int]$Max = 0
)

Add-Type -AssemblyName System.Drawing

$W = 128
$H = 160

if (-not (Test-Path -LiteralPath $OutDir)) { [void](New-Item -ItemType Directory -Path $OutDir -Force) }
Get-ChildItem -LiteralPath $OutDir -Filter *.raw -ErrorAction SilentlyContinue | Remove-Item -Force

function New-ConvertedBitmap {
    param([System.Drawing.Image]$img, [string]$fit)

    $bmp = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try {
        $g.Clear([System.Drawing.Color]::Black)
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        switch ($fit) {
            'stretch' { $g.DrawImage($img, 0, 0, $W, $H) }
            'fit' {
                $s = [Math]::Min($W / $img.Width, $H / $img.Height)
                $dw = [int][Math]::Round($img.Width * $s)
                $dh = [int][Math]::Round($img.Height * $s)
                $g.DrawImage($img, [int](($W - $dw) / 2), [int](($H - $dh) / 2), $dw, $dh)
            }
            'fill' {
                $s = [Math]::Max($W / $img.Width, $H / $img.Height)
                $dw = [int][Math]::Round($img.Width * $s)
                $dh = [int][Math]::Round($img.Height * $s)
                $g.DrawImage($img, [int](($W - $dw) / 2), [int](($H - $dh) / 2), $dw, $dh)
            }
        }
    } finally { $g.Dispose() }
    return $bmp
}

$img = [System.Drawing.Image]::FromFile((Resolve-Path -LiteralPath $Image).Path)
try {
    if ($img.FrameDimensionsList.Count -eq 0) { throw 'no frame dimensions' }
    $dim = New-Object System.Drawing.Imaging.FrameDimension($img.FrameDimensionsList[0])
    $n = $img.GetFrameCount($dim)
    if ($Max -gt 0 -and $Max -lt $n) { $n = $Max }

    $rect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
    $px = New-Object byte[] ($W * $H)

    for ($i = 0; $i -lt $n; $i++) {
        [void]$img.SelectActiveFrame($dim, $i)
        $bmp = New-ConvertedBitmap -img $img -fit $Fit
        $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $stride = $data.Stride
            $raw = New-Object byte[] ([Math]::Abs($stride) * $H)
            [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $raw, 0, $raw.Length)
        } finally { $bmp.UnlockBits($data) }
        $bmp.Dispose()

        $rows = $H
        for ($y = 0; $y -lt $rows; $y++) {
            $srcRow = $y
            if ($stride -lt 0) { $srcRow = $rows - 1 - $y }
            $baseI = $srcRow * [Math]::Abs($stride)
            for ($x = 0; $x -lt $W; $x++) {
                $o = $baseI + $x * 4
                $r = $raw[$o + 2]; $g = $raw[$o + 1]; $b = $raw[$o]
                $px[$y * $W + $x] = [byte](((($r -shr 5) -shl 5) -bor (($g -shr 5) -shl 2) -bor ($b -shr 6)))
            }
        }
        [System.IO.File]::WriteAllBytes((Join-Path $OutDir ('lcd_{0:d3}.raw' -f $i)), $px)
    }
    Write-Output ("frames={0} fit={1} out={2}" -f $n, $Fit, $OutDir)
} finally {
    $img.Dispose()
}
