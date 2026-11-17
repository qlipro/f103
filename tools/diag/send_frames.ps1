# Diagnostic frame sender (command line) for the func>display> mode.
#
# Encodes exactly like tools/img2lcd_gui.ps1 (same C# encoder, same v2 header),
# but is scriptable so the discriminating experiments can be run with exact
# byte counts and predicted paint times.
#
# Protocol v2 (what the current firmware accepts):
#   'L' 'F' '2' mode  + w(LE16) + h(LE16)  + payload
#     mode 0 = raw RGB332, w*h bytes
#     mode 1 = RLE RGB332, pairs (count,color), count 1..255
#
# Examples:
#   # experiment 1: one static frame, then a far-away frame, 1 s apart
#   .\send_frames.ps1 -Image ..\C030598BC3A11143CC5D9AE7ACA25F9B.jpg -Mode single -Frames 0,15 -Gap 1000
#
#   # experiment 2: play with a 150 ms gap
#   .\send_frames.ps1 -Image ..\C030598BC3A11143CC5D9AE7ACA25F9B.jpg -Mode play -Gap 150 -Loops 10
#
#   # experiment 3: the 4-colour test clip
#   .\send_frames.ps1 -Image ..\test_anim.gif -Mode play -Gap 0 -Loops 10
#
#   # numbers only, no serial port touched
#   .\send_frames.ps1 -Image ..\test_anim.gif -DryRun
#
# ASCII only on purpose (no BOM needed).

param(
    [Parameter(Mandatory = $true)][string]$Image,
    [ValidateSet('single', 'play')][string]$Mode = 'play',
    [int[]]$Frames = @(),
    [int]$Gap = 0,
    [int]$Loops = 1,          # whole-sequence repeats; 0 is rejected (use -Forever)
    [switch]$Forever,         # repeat until Ctrl+C
    [string]$Port = 'COM9',
    [int]$Baud = 2000000,
    [ValidateSet('fit', 'fill', 'stretch')][string]$Fit = 'fit',
    [ValidateSet('rle', 'raw')][string]$Codec = 'rle',
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$W = 128
$H = 160

# --- same encoder as img2lcd_gui.ps1 -----------------------------------------
$encSrc = @"
using System;
using System.Collections.Generic;

public static class DiagFrameEncoder
{
    // mode: 0=raw332, 1=rle332
    public static byte[] Build(byte[] bgra, int w, int h, int stride, bool compress)
    {
        byte[] px = new byte[w * h];
        for (int y = 0; y < h; y++)
        {
            int baseI = y * stride;
            for (int x = 0; x < w; x++)
            {
                int i = baseI + x * 4;
                byte b = bgra[i];
                byte g = bgra[i + 1];
                byte r = bgra[i + 2];
                px[y * w + x] = (byte)(((r >> 5) << 5) | ((g >> 5) << 2) | (b >> 6));
            }
        }

        byte[] payload;
        int mode;
        if (compress)
        {
            List<byte> rle = new List<byte>(w * h);
            int i = 0;
            while (i < px.Length)
            {
                byte c = px[i];
                int run = 1;
                while (i + run < px.Length && px[i + run] == c && run < 255) run++;
                rle.Add((byte)run);
                rle.Add(c);
                i += run;
            }
            if (rle.Count < px.Length) { payload = rle.ToArray(); mode = 1; }
            else { payload = px; mode = 0; }
        }
        else { payload = px; mode = 0; }

        byte[] frame = new byte[8 + payload.Length];
        frame[0] = (byte)'L';
        frame[1] = (byte)'F';
        frame[2] = (byte)'2';
        frame[3] = (byte)mode;
        frame[4] = (byte)(w & 0xFF);
        frame[5] = (byte)((w >> 8) & 0xFF);
        frame[6] = (byte)(h & 0xFF);
        frame[7] = (byte)((h >> 8) & 0xFF);
        Buffer.BlockCopy(payload, 0, frame, 8, payload.Length);
        return frame;
    }
}
"@
if (-not ('DiagFrameEncoder' -as [type])) {
    Add-Type -TypeDefinition $encSrc -Language CSharp
}

if (-not (Test-Path -LiteralPath $Image)) { throw "image not found: $Image" }
$srcPath = (Resolve-Path -LiteralPath $Image).Path
$img = [System.Drawing.Image]::FromFile($srcPath)
$dim = $null
$total = 1
try {
    if ($img.FrameDimensionsList.Count -gt 0) {
        $dim = New-Object System.Drawing.Imaging.FrameDimension($img.FrameDimensionsList[0])
        $total = $img.GetFrameCount($dim)
    }

    $rect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)

    function Get-EncodedFrame {
        param([int]$index)

        if ($dim -and $total -gt 1) { [void]$img.SelectActiveFrame($dim, $index) }

        $bmp = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            $g.Clear([System.Drawing.Color]::Black)
            $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
            switch ($Fit) {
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

        $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $stride = [Math]::Abs($data.Stride)
            $bottomUp = ($data.Stride -lt 0)
            $raw = New-Object byte[] ($stride * $H)
            [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $raw, 0, $raw.Length)
        } finally { $bmp.UnlockBits($data) }
        $bmp.Dispose()

        if ($bottomUp) {
            $fixed = New-Object byte[] $raw.Length
            for ($y = 0; $y -lt $H; $y++) {
                [Array]::Copy($raw, ($H - 1 - $y) * $stride, $fixed, $y * $stride, $stride)
            }
            $raw = $fixed
        }

        return [DiagFrameEncoder]::Build($raw, $W, $H, $stride, ($Codec -eq 'rle'))
    }

    # ---- which frames, in which order ----
    $seq = @()
    if ($Mode -eq 'single') {
        if ($Frames.Count -gt 0) { $seq = $Frames }
        else { $seq = @(0) }
    } else {
        $seq = 0..($total - 1)
    }
    foreach ($f in $seq) {
        if ($f -lt 0 -or $f -ge $total) { throw "frame $f out of range (0..$($total - 1))" }
    }

    Write-Host ("source : {0}  {1}x{2}  frames={3}  fit={4}  codec={5}" -f `
        (Split-Path $srcPath -Leaf), $img.Width, $img.Height, $total, $Fit, $Codec)
    Write-Host ("link   : {0} baud, gap {1} ms, mode {2}, loops {3}{4}" -f `
        $Baud, $Gap, $Mode, $Loops, $(if ($Forever) { ' (forever)' } else { '' }))

    if (-not $Forever -and $Loops -lt 1) {
        throw '-Loops must be >= 1. Use -Forever for endless playback (Ctrl+C stops it).'
    }

    # ---- encode + report ----
    $table = @{}
    $rows = @()
    foreach ($f in $seq) {
        if (-not $table.ContainsKey($f)) {
            $fr = Get-EncodedFrame -index $f
            $table[$f] = $fr
            $rows += , @($f, $fr.Length)
        }
    }

    Write-Host ''
    Write-Host ' frame   bytes   wire ms   fps cap   payload'
    $sum = 0
    foreach ($r in $rows) {
        $f = $r[0]; $n = $r[1]
        $sum += $n
        $ms = $n * 10.0 / $Baud * 1000.0
        $payloadMode = $table[$f][3]
        $payload = if ($payloadMode -eq 0) { 'raw332' } else { 'rle332' }
        Write-Host ("{0,6} {1,7} {2,9:F1} {3,9:F1}   {4}" -f $f, $n, $ms, (1000.0 / $ms), $payload)
    }
    $avg = $sum / $rows.Count
    Write-Host ("  avg {0,7:F0} {1,9:F1} {2,9:F1}" -f $avg, ($avg * 10 / $Baud * 1000), (1000.0 / ($avg * 10 / $Baud * 1000)))
    Write-Host ''
    Write-Host ("reading : the panel is written as the bytes arrive, so one frame needs")
    Write-Host ("          about {0:F0} ms to be painted top-to-bottom at {1} baud." -f ($avg * 10 / $Baud * 1000), $Baud)

    if ($DryRun) {
        Write-Host 'dry run: serial port not opened'
        return
    }

    # ---- send ----
    $sp = New-Object System.IO.Ports.SerialPort($Port, $Baud, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
    $sp.WriteTimeout = [Math]::Max(5000, [int](40968 * 10.0 * 1000 / $Baud) + 3000)
    try {
        $sp.Open()
        Start-Sleep -Milliseconds 100
        Write-Host ("sending to {0} ..." -f $Port)

        $pass = 0
        $framesSent = 0
        $tStart = Get-Date
        $tLog = Get-Date
        $totalFrames = if ($Forever) { 'inf' } else { $Loops * $seq.Count }
        $etaSec = if ($Forever) { -1 } else {
            $Loops * (($avg * 10.0 / $Baud) + ($Gap / 1000.0)) * $seq.Count
        }
        Write-Host ("total  : {0} frame(s){1}" -f $totalFrames,
            $(if ($Forever) { ', Ctrl+C to stop' } else { ", about {0:F0} s" -f $etaSec }))

        while ($true) {
            foreach ($f in $seq) {
                $fr = $table[$f]
                $chunk = 1024
                for ($off = 0; $off -lt $fr.Length; $off += $chunk) {
                    $n = [Math]::Min($chunk, $fr.Length - $off)
                    $sp.Write($fr, $off, $n)
                }
                $framesSent++
                if ($Gap -gt 0) { Start-Sleep -Milliseconds $Gap }
                elseif ($seq.Count -eq 1) { Start-Sleep -Milliseconds 50 }

                # heartbeat: never leave the user staring at a silent console
                if (((Get-Date) - $tLog).TotalSeconds -ge 2) {
                    $secs = ((Get-Date) - $tStart).TotalSeconds
                    Write-Host ("  pass {0}  frame {1}  {2:F1}s  {3:F1} fps" -f `
                        ($pass + 1), $framesSent, $secs, ($framesSent / [Math]::Max(0.001, $secs)))
                    $tLog = Get-Date
                }
            }
            $pass++
            if (-not $Forever -and $pass -ge $Loops) { break }
        }
        $sp.BaseStream.Flush()
        Start-Sleep -Milliseconds 300
        Write-Host ("sent: {0} pass(es) x {1} frame(s)" -f $pass, $seq.Count)
    } finally {
        try {
            if ($sp.IsOpen) { $sp.Close() }
            $sp.Dispose()
        } catch { }
    }
} finally {
    $img.Dispose()
}
