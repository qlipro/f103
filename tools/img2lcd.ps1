<#
.SYNOPSIS
    把任意图片转成 ST7735 展示模式帧，并可通过串口发送。

.DESCRIPTION
    协议（USART2，展示模式下固件自动切到 921600 8N1；退出展示恢复 115200）：
      8 字节帧头：'L' 'F' '1' 'M' + width(uint16 LE) + height(uint16 LE)
      负载：width*height 个 RGB565 像素，高字节在前，逐行
    默认输出 128x160 全屏（居中 fit，不足补黑边）。

.EXAMPLE
    .\img2lcd.ps1 -Image .\test_image.png -Port COM9
    .\img2lcd.ps1 -Image .\a.jpg -Port COM9 -Fit fill
    .\img2lcd.ps1 -Image .\a.png -NoSend -SaveFrame frame.bin -Preview preview.png
#>
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$Image,

    [string]$Port = '',

    [int]$Baud = 921600,

    [ValidateSet('fit', 'fill', 'stretch')]
    [string]$Fit = 'fit',

    [string]$SaveFrame = '',

    [string]$Preview = '',

    [switch]$NoSend
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$W = 128
$H = 160

if (-not (Test-Path -LiteralPath $Image)) {
    throw "找不到图片: $Image"
}

$srcPath = (Resolve-Path -LiteralPath $Image).Path
$src = [System.Drawing.Image]::FromFile($srcPath)
try {
    Write-Host ("source : {0}  {1}x{2}" -f (Split-Path $srcPath -Leaf), $src.Width, $src.Height)

    $bmp = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try {
        $g.Clear([System.Drawing.Color]::Black)
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality

        switch ($Fit) {
            'stretch' {
                $g.DrawImage($src, 0, 0, $W, $H)
            }
            'fit' {
                $s = [Math]::Min($W / $src.Width, $H / $src.Height)
                $dw = [int][Math]::Round($src.Width * $s)
                $dh = [int][Math]::Round($src.Height * $s)
                $g.DrawImage($src, [int](($W - $dw) / 2), [int](($H - $dh) / 2), $dw, $dh)
            }
            'fill' {
                $s = [Math]::Max($W / $src.Width, $H / $src.Height)
                $dw = [int][Math]::Round($src.Width * $s)
                $dh = [int][Math]::Round($src.Height * $s)
                $g.DrawImage($src, [int](($W - $dw) / 2), [int](($H - $dh) / 2), $dw, $dh)
            }
        }
    } finally {
        $g.Dispose()
    }

    $rect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $stride = [Math]::Abs($data.Stride)
        $bottomUp = ($data.Stride -lt 0)
        $raw = New-Object byte[] ($stride * $H)
        [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $raw, 0, $raw.Length)
    } finally {
        $bmp.UnlockBits($data)
    }

    if ($Preview) {
        $bmp.Save((Join-Path (Get-Location) $Preview), [System.Drawing.Imaging.ImageFormat]::Png)
        Write-Host ("preview: {0}" -f $Preview)
    }
    $bmp.Dispose()

    # 组帧：帧头 + RGB565 大端
    $frame = New-Object byte[] (8 + $W * $H * 2)
    $frame[0] = 0x4C   # 'L'
    $frame[1] = 0x46   # 'F'
    $frame[2] = 0x31   # '1'
    $frame[3] = 0x4D   # 'M'
    $frame[4] = [byte]($W -band 0xFF)
    $frame[5] = [byte](($W -shr 8) -band 0xFF)
    $frame[6] = [byte]($H -band 0xFF)
    $frame[7] = [byte](($H -shr 8) -band 0xFF)

    $o = 8
    for ($py = 0; $py -lt $H; $py++) {
        $row = if ($bottomUp) { $H - 1 - $py } else { $py }
        $base = $row * $stride
        for ($px = 0; $px -lt $W; $px++) {
            $i = $base + $px * 4
            $b = $raw[$i]
            $gg = $raw[$i + 1]
            $r = $raw[$i + 2]
            $v = ((($r -shr 3) -band 0x1F) -shl 11) -bor
                 ((($gg -shr 2) -band 0x3F) -shl 5) -bor
                 (($b -shr 3) -band 0x1F)
            $frame[$o++] = [byte](($v -shr 8) -band 0xFF)
            $frame[$o++] = [byte]($v -band 0xFF)
        }
    }

    Write-Host ("frame  : {0} bytes ({1}x{2}, RGB565 BE, fit={3})" -f $frame.Length, $W, $H, $Fit)

    if ($SaveFrame) {
        [System.IO.File]::WriteAllBytes((Join-Path (Get-Location) $SaveFrame), $frame)
        Write-Host ("saved  : {0}" -f $SaveFrame)
    }

    if ($NoSend) {
        Write-Host 'send   : skipped (-NoSend)'
        return
    }

    if (-not $Port) {
        $ports = [System.IO.Ports.SerialPort]::GetPortNames()
        if ($ports.Count -eq 1) {
            $Port = $ports[0]
        } else {
            throw "请用 -Port 指定串口。可用: $($ports -join ', ')"
        }
    }

    $sp = New-Object System.IO.Ports.SerialPort($Port, $Baud, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
    $sp.WriteTimeout = [Math]::Max(5000, [int]($frame.Length * 10.0 * 1000 / $Baud) + 3000)

    try {
        $sp.Open()
        Start-Sleep -Milliseconds 100

        $chunk = 1024
        for ($off = 0; $off -lt $frame.Length; $off += $chunk) {
            $n = [Math]::Min($chunk, $frame.Length - $off)
            $sp.Write($frame, $off, $n)
            $pct = [int](100 * ($off + $n) / $frame.Length)
            Write-Progress -Activity '发送图像帧' -Status ("{0}/{1} bytes" -f ($off + $n), $frame.Length) -PercentComplete $pct
        }

        $sp.BaseStream.Flush()

        # 等驱动把最后的数据真正发出去（115200 下 128x160 约 3.6s）
        $tmpMs = $frame.Length * 10.0 * 1000 / $Baud
        $waitMs = [int]$tmpMs + 1000
        Start-Sleep -Milliseconds $waitMs
        Write-Progress -Activity '发送图像帧' -Completed
        Write-Host ("sent   : {0} @ {1} 8N1" -f $Port, $Baud)
    } finally {
        if ($sp.IsOpen) { $sp.Close() }
        $sp.Dispose()
    }
}
finally {
    $src.Dispose()
}