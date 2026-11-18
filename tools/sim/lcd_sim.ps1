# lcd_sim.ps1 —— ST7735S 屏幕模拟器（设备侧）
#
# 屏幕：吃工具发来的画面协议（'L' 'F' '1'/'2'/'3'/'4'），按固件里同样的解码规则
#       还原成 128x160 画面（真彩色 / RGB332 / RLE / 图块增量都支持）。
# 编码器：一个旋钮 + 一个按钮。旋钮转一格发一条 "E:+1"/"E:-1"，
#       按钮按下/松开发 "B:1"/"B:0"（走"编码器串口"，默认 115200）。
# 串口：屏幕数据从一个 COM 口进（默认 2000000），编码器事件从另一个 COM 口出。
#
# 用法：
#   powershell -ExecutionPolicy Bypass -File tools\sim\lcd_sim.ps1
#   powershell ... -File tools\sim\lcd_sim.ps1 -Port COM9 -Baud 2000000 -EncPort COM10
#
param(
    [string]$Port     = '',
    [int]   $Baud     = 2000000,
    [string]$EncPort  = '',
    [int]   $EncBaud  = 115200,
    [switch]$SelfTest
)

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$cs   = Join-Path $here 'lcd_sim.cs'
if (-not (Test-Path -LiteralPath $cs)) { throw "missing lcd_sim.cs" }
if (-not ('St7735Sim' -as [type])) {
    Add-Type -Path $cs
}

# ---------------- 自检：喂一帧色条，检查解码 ----------------
if ($SelfTest) {
    $sim = New-Object St7735Sim
    # v2 raw RGB332: 128x160，每行 8 色循环
    $len = 8 + 128 * 160
    $f = New-Object byte[] $len
    $f[0] = [byte][char]'L'; $f[1] = [byte][char]'F'; $f[2] = [byte][char]'2'; $f[3] = 0
    $f[4] = 128; $f[5] = 0; $f[6] = 160; $f[7] = 0
    for ($i = 0; $i -lt 128 * 160; $i++) {
        $x = $i % 128
        $f[8 + $i] = [byte](($x / 16) * 32)
    }
    $sim.Feed($f, $len)
    $ok = ($sim.Frames -eq 1) -and ($sim.GetPixel(0, 0) -ne $sim.GetPixel(64, 0))
    # v1：纯红一帧
    $f2 = New-Object byte[] (8 + 4 * 2 * 2)
    $f2[0] = [byte][char]'L'; $f2[1] = [byte][char]'F'; $f2[2] = [byte][char]'1'; $f2[3] = [byte][char]'M'
    $f2[4] = 4; $f2[5] = 0; $f2[6] = 2; $f2[7] = 0
    $f2[8] = 0xF8; $f2[9] = 0x00; $f2[10] = 0xF8; $f2[11] = 0x00
    $f2[12] = 0xF8; $f2[13] = 0x00; $f2[14] = 0xF8; $f2[15] = 0x00
    $sim.Feed($f2, $f2.Length)
    $red = $sim.GetPixel(0, 0) -eq 0xF800
    "selftest: frames=$($sim.Frames) bytes=$($sim.BytesIn) v2ok=$ok red=$red"
    if (-not ($ok -and $red)) { exit 1 }
    exit 0
}

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()

$script:sim     = New-Object St7735Sim
$script:sp      = $null      # 屏幕串口
$script:encSp   = $null      # 编码器事件串口
$script:zoom    = 3
$script:lastBytes = 0
$script:fpsT    = Get-Date
$script:fpsN    = 0
$script:fps     = 0

$form = New-Object System.Windows.Forms.Form
$form.Text = 'ST7735S 屏幕模拟器 + 虚拟编码器'
$form.ClientSize = New-Object System.Drawing.Size(680, 640)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedSingle'
$form.MaximizeBox = $false

# ---------- 屏幕 ----------
$screen = New-Object System.Windows.Forms.Panel
$screen.Location = New-Object System.Drawing.Point(12, 44)
$screen.Size = New-Object System.Drawing.Size(384, 480)
$screen.BackColor = [System.Drawing.Color]::Black
$screen.BorderStyle = 'FixedSingle'
$form.Controls.Add($screen)

$script:bmp = New-Object System.Drawing.Bitmap(128, 160, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)

$screen.Add_Paint({
    param($s, $e)
    $e.Graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
    $e.Graphics.PixelOffsetMode   = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
    $e.Graphics.DrawImage($script:bmp, 0, 0, $screen.Width, $screen.Height)
})

# ---------- 串口 ----------
$lblPort = New-Object System.Windows.Forms.Label
$lblPort.Text = '屏幕串口:'
$lblPort.Location = New-Object System.Drawing.Point(12, 14)
$lblPort.AutoSize = $true
$form.Controls.Add($lblPort)

$cmbPort = New-Object System.Windows.Forms.ComboBox
$cmbPort.Location = New-Object System.Drawing.Point(80, 10)
$cmbPort.Width = 90
$cmbPort.DropDownStyle = 'DropDown'
[void]$cmbPort.Items.AddRange([System.IO.Ports.SerialPort]::GetPortNames())
if ($Port) { $cmbPort.Text = $Port } elseif ($cmbPort.Items.Count) { $cmbPort.SelectedIndex = 0 }
$form.Controls.Add($cmbPort)

$lblBaud = New-Object System.Windows.Forms.Label
$lblBaud.Text = '波特率:'
$lblBaud.Location = New-Object System.Drawing.Point(178, 14)
$lblBaud.AutoSize = $true
$form.Controls.Add($lblBaud)

$cmbBaud = New-Object System.Windows.Forms.ComboBox
$cmbBaud.Location = New-Object System.Drawing.Point(228, 10)
$cmbBaud.Width = 90
$cmbBaud.DropDownStyle = 'DropDown'
[void]$cmbBaud.Items.AddRange(@(921600, 1152000, 1500000, 2000000, 3000000))
$cmbBaud.SelectedItem = $Baud
$form.Controls.Add($cmbBaud)

$btnOpen = New-Object System.Windows.Forms.Button
$btnOpen.Text = '打开'
$btnOpen.Location = New-Object System.Drawing.Point(326, 9)
$btnOpen.Width = 60
$form.Controls.Add($btnOpen)

# ---------- 虚拟编码器 ----------
$grpEnc = New-Object System.Windows.Forms.GroupBox
$grpEnc.Text = '虚拟编码器'
$grpEnc.Location = New-Object System.Drawing.Point(408, 44)
$grpEnc.Size = New-Object System.Drawing.Size(258, 480)
$form.Controls.Add($grpEnc)

$knob = New-Object System.Windows.Forms.Panel
$knob.Location = New-Object System.Drawing.Point(49, 40)
$knob.Size = New-Object System.Drawing.Size(160, 160)
$grpEnc.Controls.Add($knob)

$script:detents = 0
$script:btnDown = $false
$script:dragY   = $null

$knob.Add_Paint({
    param($s, $e)
    $g = $e.Graphics
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $rect = New-Object System.Drawing.Rectangle(10, 10, 140, 140)
    $brush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(60, 60, 66))
    $g.FillEllipse($brush, $rect)
    $brush.Dispose()
    $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(200, 200, 210), 2)
    $g.DrawEllipse($pen, $rect)
    # 指针按 detents 旋转（每格 30 度）
    $ang = ($script:detents * 30) * [Math]::PI / 180.0
    $cx = 80; $cy = 80; $r = 58
    $x2 = $cx + [Math]::Sin($ang) * $r
    $y2 = $cy - [Math]::Cos($ang) * $r
    $pen2 = New-Object System.Drawing.Pen([System.Drawing.Color]::Orange, 5)
    $g.DrawLine($pen2, $cx, $cy, [int]$x2, [int]$y2)
    $pen2.Dispose(); $pen.Dispose()
})

$knob.Add_MouseWheel({
    param($s, $e)
    $script:detents += [Math]::Sign($e.Delta)
    Send-EncEvent ($(if ($e.Delta -gt 0) { 'E:+1' } else { 'E:-1' }))
    $knob.Invalidate()
    Update-EncLabel
})

$knob.Add_MouseDown({
    param($s, $e)
    $script:dragY = $e.Y
})

$knob.Add_MouseMove({
    param($s, $e)
    if ($null -ne $script:dragY) {
        $d = $script:dragY - $e.Y
        if ([Math]::Abs($d) -ge 18) {
            $step = [Math]::Sign($d)
            $script:detents += $step
            Send-EncEvent ($(if ($step -gt 0) { 'E:+1' } else { 'E:-1' }))
            $script:dragY = $e.Y
            $knob.Invalidate()
            Update-EncLabel
        }
    }
})

$knob.Add_MouseUp({ param($s, $e) $script:dragY = $null })

$btn = New-Object System.Windows.Forms.Button
$btn.Text = '按钮（按下保持）'
$btn.Location = New-Object System.Drawing.Point(49, 220)
$btn.Size = New-Object System.Drawing.Size(160, 44)
$grpEnc.Controls.Add($btn)

$btn.Add_MouseDown({ param($s, $e) $script:btnDown = $true; Send-EncEvent 'B:1'; Update-EncLabel })
$btn.Add_MouseUp({ param($s, $e) $script:btnDown = $false; Send-EncEvent 'B:0'; Update-EncLabel })

$lblEnc = New-Object System.Windows.Forms.Label
$lblEnc.Location = New-Object System.Drawing.Point(20, 280)
$lblEnc.Size = New-Object System.Drawing.Size(220, 40)
$lblEnc.Text = '格数: 0   按钮: 松开'
$grpEnc.Controls.Add($lblEnc)

$lblHint = New-Object System.Windows.Forms.Label
$lblHint.Location = New-Object System.Drawing.Point(20, 330)
$lblHint.Size = New-Object System.Drawing.Size(220, 120)
$lblHint.Text = "旋钮：滚轮，或按住上下拖（18px 一格）`r`n按钮：按住=按下，松开=弹起`r`n事件从下面这个串口发出："
$grpEnc.Controls.Add($lblHint)

$cmbEncPort = New-Object System.Windows.Forms.ComboBox
$cmbEncPort.Location = New-Object System.Drawing.Point(20, 420)
$cmbEncPort.Width = 110
$cmbEncPort.DropDownStyle = 'DropDown'
[void]$cmbEncPort.Items.AddRange([System.IO.Ports.SerialPort]::GetPortNames())
if ($EncPort) { $cmbEncPort.Text = $EncPort }
$grpEnc.Controls.Add($cmbEncPort)

$btnEncOpen = New-Object System.Windows.Forms.Button
$btnEncOpen.Text = '打开事件口'
$btnEncOpen.Location = New-Object System.Drawing.Point(136, 418)
$btnEncOpen.Width = 100
$grpEnc.Controls.Add($btnEncOpen)

# ---------- 状态 ----------
$status = New-Object System.Windows.Forms.Label
$status.Location = New-Object System.Drawing.Point(12, 548)
$status.Size = New-Object System.Drawing.Size(654, 22)
$status.Text = '就绪'
$form.Controls.Add($status)

$log = New-Object System.Windows.Forms.TextBox
$log.Location = New-Object System.Drawing.Point(12, 574)
$log.Size = New-Object System.Drawing.Size(654, 54)
$log.Multiline = $true
$log.ScrollBars = 'Vertical'
$log.ReadOnly = $true
$form.Controls.Add($log)

$script:logLines = New-Object System.Collections.ArrayList
function Add-Log([string]$s) {
    [void]$script:logLines.Add(("{0} {1}" -f (Get-Date -Format 'HH:mm:ss'), $s))
    while ($script:logLines.Count -gt 200) { $script:logLines.RemoveAt(0) }
    $log.Text = ($script:logLines -join "`r`n")
    $log.SelectionStart = $log.Text.Length
    $log.ScrollToCaret()
}

function Send-EncEvent([string]$line) {
    if ($script:encSp -and $script:encSp.IsOpen) {
        try { $script:encSp.Write($line + "`r`n") } catch { Add-Log ("事件发送失败: " + $_.Exception.Message) }
    }
    Add-Log ("编码器: " + $line)
}

function Update-EncLabel {
    $lblEnc.Text = ("格数: {0}   按钮: {1}" -f $script:detents, $(if ($script:btnDown) { '按下' } else { '松开' }))
}

# ---------- 屏幕串口开关 ----------
$btnOpen.Add_Click({
    if ($script:sp -and $script:sp.IsOpen) {
        $script:sp.Close(); $script:sp.Dispose(); $script:sp = $null
        $btnOpen.Text = '打开'; Add-Log '屏幕串口已关闭'
        return
    }
    try {
        $sp = New-Object System.IO.Ports.SerialPort $cmbPort.Text, [int]$cmbBaud.SelectedItem
        $sp.ReadTimeout = 50
        $sp.Open()
        $script:sp = $sp
        $btnOpen.Text = '关闭'
        $script:sim.Reset()
        Add-Log ("屏幕串口打开: {0} @ {1}" -f $cmbPort.Text, $cmbBaud.SelectedItem)
    } catch {
        Add-Log ("打开失败: " + $_.Exception.Message)
    }
})

$btnEncOpen.Add_Click({
    if ($script:encSp -and $script:encSp.IsOpen) {
        $script:encSp.Close(); $script:encSp.Dispose(); $script:encSp = $null
        $btnEncOpen.Text = '打开事件口'; Add-Log '事件串口已关闭'
        return
    }
    if (-not $cmbEncPort.Text) { Add-Log '先选一个事件串口'; return }
    try {
        $sp = New-Object System.IO.Ports.SerialPort $cmbEncPort.Text, $EncBaud
        $sp.Open()
        $script:encSp = $sp
        $btnEncOpen.Text = '关闭'
        Add-Log ("事件串口打开: {0} @ {1}" -f $cmbEncPort.Text, $EncBaud)
    } catch {
        Add-Log ("事件串口打开失败: " + $_.Exception.Message)
    }
})

# ---------- 主循环 ----------
$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = 25
$timer.Add_Tick({
    if ($script:sp -and $script:sp.IsOpen) {
        try {
            $n = $script:sp.BytesToRead
            if ($n -gt 0) {
                $buf = New-Object byte[] $n
                $read = $script:sp.Read($buf, 0, $n)
                $script:sim.Feed($buf, $read)
                $script:fpsN++
            }
        } catch {
            Add-Log ("读串口失败: " + $_.Exception.Message)
        }
    }

    if ($script:sim.Dirty) {
        $script:sim.ClearDirty()
        $data = $script:sim.SnapshotBgra()
        $rect = New-Object System.Drawing.Rectangle(0, 0, 128, 160)
        $bd = $script:bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::WriteOnly,
                                   [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        [System.Runtime.InteropServices.Marshal]::Copy($data, 0, $bd.Scan0, $data.Length)
        $script:bmp.UnlockBits($bd)
        $screen.Invalidate()
    }

    $now = Get-Date
    if (($now - $script:fpsT).TotalSeconds -ge 1) {
        $script:fps = $script:fpsN / ($now - $script:fpsT).TotalSeconds
        $script:fpsT = $now
        $script:fpsN = 0
        $status.Text = ("帧 {0}   收 {1:N0} B   重同步 {2}   约 {3:F1} fps   {4}" -f
                        $script:sim.Frames, $script:sim.BytesIn, $script:sim.Resyncs, $script:fps,
                        $(if ($script:sim.LastError) { $script:sim.LastError } else { '' }))
    }
})
$timer.Start()

Add-Log '模拟器已启动：先打开"屏幕串口"，再让工具开始发送'
[void]$form.ShowDialog()
