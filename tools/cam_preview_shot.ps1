# cam_preview_shot.ps1 - grab the tool's preview area a few times while it runs,
# so the "tearing seen in the preview" can be judged offline.
#
#   powershell -NoProfile -File tools\cam_preview_shot.ps1 -Count 12 -IntervalMs 120
param(
    [int]$Count = 12,
    [int]$IntervalMs = 120,
    [string]$OutDir = '',
    [int]$ProcId = 0
)
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms

if (-not $OutDir) { $OutDir = Join-Path $PSScriptRoot '_shots' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

Add-Type @"
using System;
using System.Runtime.InteropServices;
public class W32 {
$h = [W32]::FindWindow($null, 'LCD 图片/动图转换发送  (128x160 RGB565)')
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
"@

$h = [W32]::FindWindow($null, 'LCD 图片/动图转换发送  (128x160 RGB565)')
if ($h -eq [IntPtr]::Zero) { "window not found"; exit 2 }
$r = New-Object W32+RECT
[void][W32]::GetWindowRect($h, [ref]$r)
$w = $r.Right - $r.Left; $ht = $r.Bottom - $r.Top
"window {0}x{1} at {2},{3}" -f $w, $ht, $r.Left, $r.Top

for ($i = 0; $i -lt $Count; $i++) {
    $bmp = New-Object System.Drawing.Bitmap($w, $ht)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $ht)))
    $g.Dispose()
    $p = Join-Path $OutDir ("shot{0:D2}.png" -f $i)
    $bmp.Save($p, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    Start-Sleep -Milliseconds $IntervalMs
}
"wrote $Count shots to $OutDir"


