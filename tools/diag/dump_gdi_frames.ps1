# Dump every GIF frame exactly the way img2lcd_gui.ps1 sees it:
#   [System.Drawing.Image]::FromFile + SelectActiveFrame(FrameDimensionTime)
# Output: one 24bpp BMP per frame (source resolution), top-down pixel order.
# ASCII only on purpose (no BOM needed).
param(
    [Parameter(Mandatory=$true)][string]$Image,
    [Parameter(Mandatory=$true)][string]$OutDir,
    [int]$Max = 0
)

Add-Type -AssemblyName System.Drawing

if (-not (Test-Path -LiteralPath $OutDir)) { [void](New-Item -ItemType Directory -Path $OutDir -Force) }

$img = [System.Drawing.Image]::FromFile((Resolve-Path -LiteralPath $Image).Path)
try {
    if ($img.FrameDimensionsList.Count -eq 0) { throw 'no frame dimensions' }
    $dim = New-Object System.Drawing.Imaging.FrameDimension($img.FrameDimensionsList[0])
    $n = $img.GetFrameCount($dim)
    if ($Max -gt 0 -and $Max -lt $n) { $n = $Max }
    Write-Output ("frames={0} size={1}x{2}" -f $n, $img.Width, $img.Height)

    for ($i = 0; $i -lt $n; $i++) {
        [void]$img.SelectActiveFrame($dim, $i)
        $bmp = New-Object System.Drawing.Bitmap($img.Width, $img.Height, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            $g.DrawImage($img, 0, 0, $img.Width, $img.Height)
        } finally { $g.Dispose() }
        $p = Join-Path $OutDir ('gdi_{0:d3}.bmp' -f $i)
        $bmp.Save($p, [System.Drawing.Imaging.ImageFormat]::Bmp)
        $bmp.Dispose()
    }
} finally {
    $img.Dispose()
}
Write-Output 'done'
