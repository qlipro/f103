# 从 img2lcd_gui.ps1 里取出 C# 编码器，生成一帧 v2 数据 + 期望图片，用于离线验证
param(
    [Parameter(Mandatory = $true)][string]$Image,
    [string]$OutBin = 'C:\Users\jt\Desktop\stm\f103\tools\frame_dump.bin',
    [string]$OutPng = 'C:\Users\jt\Desktop\stm\f103\tools\frame_expected.png',
    [int]$Index = 0,
    [switch]$NoCompress
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$guiPath = Join-Path $PSScriptRoot 'img2lcd_gui.ps1'
$gui = [System.IO.File]::ReadAllText($guiPath, [System.Text.Encoding]::UTF8)
$m = [regex]::Match($gui, '(?s)\$encSrc = @"\r?\n(.*?)\r?\n"@')
if (-not $m.Success) { throw '没找到 C# 编码器源码' }
if (-not ('LcdFrameEncoder' -as [type])) {
    Add-Type -TypeDefinition $m.Groups[1].Value -Language CSharp
}

$W = 128; $H = 160
$img = [System.Drawing.Image]::FromFile((Resolve-Path -LiteralPath $Image).Path)
try {
    if ($img.FrameDimensionsList.Count -gt 0) {
        $dim = New-Object System.Drawing.Imaging.FrameDimension($img.FrameDimensionsList[0])
        if ($img.GetFrameCount($dim) -gt 1) { [void]$img.SelectActiveFrame($dim, $Index) }
    }

    $bmp = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $s = [Math]::Min($W / $img.Width, $H / $img.Height)
    $dw = [int][Math]::Round($img.Width * $s)
    $dh = [int][Math]::Round($img.Height * $s)
    $g.Clear([System.Drawing.Color]::Black)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.DrawImage($img, [int](($W - $dw) / 2), [int](($H - $dh) / 2), $dw, $dh)
    $g.Dispose()

    $bmp.Save($OutPng, [System.Drawing.Imaging.ImageFormat]::Png)

    $rect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $stride = $data.Stride
        $raw = New-Object byte[] ([Math]::Abs($stride) * $H)
        [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $raw, 0, $raw.Length)
    } finally {
        $bmp.UnlockBits($data)
    }
    $bmp.Dispose()

    $frame = [LcdFrameEncoder]::Build($raw, $W, $H, $stride, (-not $NoCompress))
    [System.IO.File]::WriteAllBytes($OutBin, $frame)
    Write-Output ("frame: {0} bytes, header={1} {2} {3} mode={4}" -f `
        $frame.Length, [char]$frame[0], [char]$frame[1], [char]$frame[2], $frame[3])
} finally {
    $img.Dispose()
}
