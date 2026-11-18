<#
  v4 图块增量刷新 —— 独立测试器（不依赖 GUI）

  用法：
    powershell -ExecutionPolicy Bypass -File tools\tile_test.ps1
    powershell -ExecutionPolicy Bypass -File tools\tile_test.ps1 -Mode rgb332 -Fps 30 -Seconds 8

  前提：板子已在 display> 展示模式，且 COM 口没有被别的程序占用。

  协议 v4（板端 display_mode.c 的 FM_TILE 分支）：
    帧头 8 字节: 'L' 'F' '3' color(0=RGB332,1=RGB565) tile_cnt len_lo len_hi seq
    图块 5 字节: tx ty enc(0=raw,1=RLE) len_lo len_hi
    紧跟 len 字节负载：
      RGB565 raw : 256 像素 × 2 字节（大端）
      RGB332 raw : 256 像素 × 1 字节
      RLE        : (count, color) 对；RGB565 的 color 占 2 字节
#>

param(
    [string]$Port = 'COM8',
    [int]$Baud = 2000000,
    [ValidateSet('rgb565', 'rgb332')][string]$Mode = 'rgb565',
    [int]$Fps = 30,
    [int]$Seconds = 6
)

$ErrorActionPreference = 'Stop'

$tileW = 16
$tileH = 16
$cols = 8      # 128 / 16
$rows = 10     # 160 / 16
$colorMode = if ($Mode -eq 'rgb565') { 1 } else { 0 }
$rawLen = if ($colorMode -eq 1) { 512 } else { 256 }

function New-TilePayload([int]$r, [int]$g, [int]$b) {
    $c = ((($r -shr 3) -shl 11) -bor (($g -shr 2) -shl 5) -bor ($b -shr 3))
    $hi = [byte](($c -shr 8) -band 0xFF)
    $lo = [byte]($c -band 0xFF)
    if ($colorMode -eq 1) {
        $buf = New-Object byte[] 512
        for ($i = 0; $i -lt 512; $i += 2) { $buf[$i] = $hi; $buf[$i + 1] = $lo }
    } else {
        $buf = New-Object byte[] 256
        for ($i = 0; $i -lt 256; $i++) { $buf[$i] = [byte]((($r -band 0xE0)) -bor (($g -band 0xE0) -shr 3) -bor (($b -band 0xC0) -shr 6)) }
    }
    return $buf
}

$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud
$sp.WriteTimeout = 3000
$sp.Open()
$sp.DiscardInBuffer()
$sp.DiscardOutBuffer()

Write-Host ("打开 {0} @ {1}，模式 {2}，目标 {3} fps，{4} 秒" -f $Port, $Baud, $Mode, $Fps, $Seconds)

$totalFrames = $Fps * $Seconds
$totalBytes = 0
$seq = 0
$sw = [Diagnostics.Stopwatch]::StartNew()
$period = [double](1000.0 / $Fps)

# 一个 2x2 图块的方块，沿对角线来回移动
for ($f = 0; $f -lt $totalFrames; $f++) {
    $t = $f % (2 * ($cols - 2))
    if ($t -ge ($cols - 2)) { $t = 2 * ($cols - 2) - $t }
    $bx = $t
    $by = [int]([math]::Floor($f / 8)) % ($rows - 2)

    # 颜色随帧变化，方便肉眼确认在刷新
    $r = [int](127 + 127 * [math]::Sin($f * 0.3))
    $g = [int](127 + 127 * [math]::Sin($f * 0.3 + 2.1))
    $b = [int](127 + 127 * [math]::Sin($f * 0.3 + 4.2))
    $payload = New-TilePayload $r $g $b

    $tiles = @(
        @($bx, $by), @(($bx + 1), $by),
        @($bx, ($by + 1)), @(($bx + 1), ($by + 1))
    )

    $ms = New-Object System.IO.MemoryStream
    $ms.Write([byte[]](0x4C, 0x46, 0x34, [byte]$colorMode, [byte]$tiles.Count, 0, 0, [byte]($seq -band 0xFF)), 0, 8)
    foreach ($tile in $tiles) {
        $ms.Write([byte[]]([byte]$tile[0], [byte]$tile[1], 0, [byte]($rawLen -band 0xFF), [byte](($rawLen -shr 8) -band 0xFF)), 0, 5)
        $ms.Write($payload, 0, $payload.Length)
    }
    $frame = $ms.ToArray()
    $ms.Dispose()

    $sp.Write($frame, 0, $frame.Length)
    $totalBytes += $frame.Length
    $seq++

    $target = [int]($f * $period)
    $elapsed = [int]$sw.Elapsed.TotalMilliseconds
    if ($target -gt $elapsed) { Start-Sleep -Milliseconds ($target - $elapsed) }
}

$elapsedSec = $sw.Elapsed.TotalSeconds
$sp.Close()

$fpsReal = [math]::Round($totalFrames / $elapsedSec, 1)
$kbs = [math]::Round(($totalBytes / 1024) / $elapsedSec, 1)
$perFrame = [math]::Round($totalBytes / $totalFrames, 0)
Write-Host ("完成：{0} 帧 / {1:N2} s = {2} fps；每帧 {3} B；吞吐 {4} KiB/s" -f $totalFrames, $elapsedSec, $fpsReal, $perFrame, $kbs)
