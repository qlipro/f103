param(
    [string]$Image = '',
    [string]$Port  = '',
    [int]$Baud     = 2000000,
    [int]$VideoFps = 2,
    [switch]$SelfTest
)

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

# 打包版（f103_tool.exe）里编进了 C# 后台发送器 F103Port：
# 串口读写全在它的后台线程上，UI 线程零 I/O。
# 直接 powershell -File 跑脚本时没有这个类型，自动退回同步发送路径。
$script:hasSender = [bool]('F103Port' -as [type])
$script:useLegacySend = $true
# 抓屏时额外的色阶量化（0=不量化；抓屏用 4 级可再省 20~40% 字节）
$script:frameLevels = 0
$script:shotLevels = $null
$script:encSig = ''   # 播放预编码时的色彩参数签名
$script:shotLevels = $null   # 上次抓屏选定的量化级别（锁存，避免色调跳动）
$script:lowResW = 0
$script:useNewEnc = $false   # 自适应色深 / v4 图块编码器开关（界面复选框控制）
[System.Windows.Forms.Application]::EnableVisualStyles()

# ---- 会话日志（文件 + 界面）----
# 卡死时窗口可能不响应，但文件里的最后几行能告诉我们卡在哪一步
$script:guiBuild = '2026-11-19-usb'
# 工具自身所在目录：直接用 powershell -File 跑时有 $PSScriptRoot；
# 被打包程序托管运行（PowerShell SDK runspace）时 $PSScriptRoot 可能为空，退回当前目录。
$script:toolDir = if ($PSScriptRoot) { $PSScriptRoot } else { (Get-Location).Path }

# ---- 可调参数集中管理（改这里，别散落在各处）----
$script:cfg = @{
    # 实测（2026-11-18 22:28，2 Mbps + 探针遥测）：板子积压恒 ≤2 B、溢出 0，
    # 说明 F103 一直饿着；峰值 190 KB/s 是 PC→探针→UART 这段的真实上限。
    # 老值 130000 每帧会白睡 20ms，直接吃掉了 1/3 的帧率。
    LinkBytesPerSec = 190000
    SafeFrameBase   = 20000     # 2 Mbps 下的"安全帧大小"基准
    SmallFrameBase  = 10000     # 勾"限制帧大小"时的 2 Mbps 预算
    SendTimeoutMs   = 5000      # 一次发送最长等待
    DrainRatio      = 0.075     # 发完按波特率留的排空时间比例
    # 原生 USB CDC 直连（F103 的 USB 版固件）：实测整速推 310~440 KB/s，
    # 板子侧积压 0、溢出 0（CDC NAK 反压不丢字节），所以按 300 KB/s 估链路即可。
    UsbBytesPerSec  = 300000
}

# ---- USB CDC 直连识别 ----
# 板子原生 USB（ST VID/PID 0483:5740）枚举成"USB 串行设备"，波特率对它无意义。
# 识别方式：读注册表把 COM 名映射回 USB 设备实例（本机 WMI 被限制，查不到）。
$script:usbPortCache = @{}

function Test-UsbCdcPort {
    param([string]$portName)
    if (-not $portName) { return $false }
    if ($script:usbPortCache.ContainsKey($portName)) { return [bool]$script:usbPortCache[$portName] }
    $isUsb = $false
    try {
        foreach ($vid in Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Enum\USB' -ErrorAction Stop) {
            if ($vid.PSChildName -notmatch '^VID_0483&PID_5740') { continue }
            foreach ($inst in Get-ChildItem $vid.PSPath -ErrorAction SilentlyContinue) {
                $dp = Join-Path $inst.PSPath 'Device Parameters'
                $pn = (Get-ItemProperty -LiteralPath $dp -ErrorAction SilentlyContinue).PortName
                if ($pn -eq $portName) { $isUsb = $true; break }
            }
            if ($isUsb) { break }
        }
    } catch { }
    $script:usbPortCache[$portName] = $isUsb
    return $isUsb
}

function Get-LinkBytesPerSec {
    # 连续抓屏用的链路字节率：USB 直连按实测，串口按 2 Mbps + 探针的实测值。
    param([string]$portName)
    if (Test-UsbCdcPort $portName) { return [int]$script:cfg.UsbBytesPerSec }
    return [int]$script:cfg.LinkBytesPerSec
}
# 连续抓屏的"快路径"开关：True 时缩放用 Bilinear、预览每 3 帧才刷一次，
# 把每帧 60ms 左右的抓屏/编码开销压下来（实测墙钟 102 KB/s 而链路有 215 KB/s，差的就是它）。
$script:fastGrab = $false
$script:pvTick   = 0
$script:logFile  = Join-Path $script:toolDir 'img2lcd_gui.log'
try {
    if ((Test-Path -LiteralPath $script:logFile) -and
        ((Get-Item -LiteralPath $script:logFile).Length -gt 512KB)) {
        Move-Item -LiteralPath $script:logFile -Destination ($script:logFile + '.old') -Force
    }
    # 新文件补一个 BOM，记事本才会按 UTF-8 打开（否则中文是乱码）
    if (-not (Test-Path -LiteralPath $script:logFile)) {
        [System.IO.File]::WriteAllText($script:logFile, [string][char]0xFEFF)
    }
    [System.IO.File]::AppendAllText($script:logFile,
        ("`r`n===== session {0} build {1} =====`r`n" -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $script:guiBuild))
} catch { }

# 兜底：UI 线程上漏网的异常只在控制台/日志里报，绝不弹模态框。
# 主窗口是“窗口置顶”，模态框会被它盖住 -> 表现就是窗口关不掉、点任务栏也回不来。
[System.Windows.Forms.Application]::SetUnhandledExceptionMode(
    [System.Windows.Forms.UnhandledExceptionMode]::CatchException)
[System.Windows.Forms.Application]::add_ThreadException({
    param($sender, $e)
    $msg = $e.Exception.Message
    Write-Host ("[unhandled UI exception] " + $msg)
    try {
        $lg = Get-Variable -Name log -Scope Script -ErrorAction SilentlyContinue
        if ($lg -and $lg.Value -and -not $lg.Value.IsDisposed) {
            $lg.Value.AppendText(("[{0}] [unhandled] {1}`r`n" -f (Get-Date -Format 'HH:mm:ss'), $msg))
        }
    } catch { }
})

# 帧编码器：RGB332 / RLE / v1 RGB565，C# 编译执行，避免 PowerShell 逐像素太慢
# C# 编码器源码独立在 tools\enc\encoder.cs；打包版 exe 已把类型编进去，
# 这段只在 powershell -File 直接跑脚本时用到。
$encSrc = Get-Content -LiteralPath (Join-Path $script:toolDir 'enc\encoder.cs') -Raw -Encoding UTF8

# ---------------------------------------------------------------------------
# 可选编码器：v4 图块增量 + 自适应色深。
# 只有界面勾选「自适应色深」或「v4 图块增量」时才会用到；不勾选时行为与原版完全一致。
# ---------------------------------------------------------------------------
# 自适应/图块编码器：同样读文件
$encSrc2 = Get-Content -LiteralPath (Join-Path $script:toolDir 'enc\adaptive.cs') -Raw -Encoding UTF8

if (-not ('LcdFrameEncoder' -as [type])) {
    # 打包版（dist\f103_tool.exe）已经把编码器编进 exe，这里通常不会执行；
    # 直接用 powershell 跑脚本时才会走 Add-Type。失败时一定要留痕，
    # 否则表现为"能开界面但发出去 0 字节 + 找不到类型"。
    try {
        Add-Type -TypeDefinition $encSrc -Language CSharp -ErrorAction Stop
    } catch {
        $encErr = "编码器编译失败(Add-Type): " + $_.Exception.Message
        try { [System.IO.File]::AppendAllText($script:logFile, ("[{0}] {1}`r`n" -f (Get-Date -Format 'HH:mm:ss'), $encErr)) } catch { }
        Write-Host $encErr
        try { [System.Windows.Forms.MessageBox]::Show($encErr, 'f103 tool') } catch { }
    }
    if (-not ('LcdFrameEncoder' -as [type])) {
        $encErr2 = '编码器类型 LcdFrameEncoder 不可用：会无法编码/发送'
        try { [System.IO.File]::AppendAllText($script:logFile, ("[{0}] {1}`r`n" -f (Get-Date -Format 'HH:mm:ss'), $encErr2)) } catch { }
        Write-Host $encErr2
    }
}

# 可选编码器（自适应色深 / v4 图块）。编译失败不影响原路径。
try {
    if (-not ('LcdAdaptiveEncoder' -as [type])) {
        Add-Type -TypeDefinition $encSrc2 -Language CSharp -ErrorAction Stop
    }
} catch {
    $encErr3 = '自适应编码器编译失败(Add-Type): ' + $_.Exception.Message
    try { [System.IO.File]::AppendAllText($script:logFile, ("[{0}] {1}`r`n" -f (Get-Date -Format 'HH:mm:ss'), $encErr3)) } catch { }
    Write-Host $encErr3
}

$W = 128
$H = 160
$SCALE = 2

$script:srcImg      = $null
$script:gifDim      = $null
$script:frameCount  = 1
$script:frameDelays = @()
$script:convBmp     = $null
$script:pvBmp       = $null
$script:frame       = $null
$script:playing     = $false
$script:sp          = $null

# ---------------- 图像处理 ----------------

# 进程是 DPI 感知的（抓屏需要物理像素），但 WinForms 不会自动缩放写死的布局，
# 所以在显示前按 当前DPI/96 把所有控件（含字体）等比放大一遍。
function Get-UiScale {
    try {
        $bmp = New-Object System.Drawing.Bitmap(1, 1)
        $dpi = $bmp.VerticalResolution
        $bmp.Dispose()
        if ($dpi -gt 0) { return ($dpi / 96.0) }
    } catch { }
    return 1.0
}

function Scale-Controls {
    param($parent, [double]$s)
    if ($s -le 1.001) { return }
    foreach ($c in @($parent.Controls)) {
        if ($null -eq $c) { continue }
        $c.Location = New-Object System.Drawing.Point([int]($c.Location.X * $s), [int]($c.Location.Y * $s))
        $c.Size = New-Object System.Drawing.Size([int]($c.Size.Width * $s), [int]($c.Size.Height * $s))
        if ($c.Font) {
            $c.Font = New-Object System.Drawing.Font($c.Font.FontFamily, [single]($c.Font.SizeInPoints * $s), $c.Font.Style)
        }
        if ($c.HasChildren) { Scale-Controls $c $s }
    }
}

function New-ConvertedBitmap {
    # TW/TH 是目标画布尺寸，默认就是面板 128x160；旋转横屏时会传 160x128。
    param([System.Drawing.Image]$img, [string]$fit, [int]$TW = 0, [int]$TH = 0)
    if ($TW -le 0) { $TW = $W }
    if ($TH -le 0) { $TH = $H }

    $bmp = New-Object System.Drawing.Bitmap($TW, $TH, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try {
        $g.Clear([System.Drawing.Color]::Black)
        if ($script:fastGrab) {
            # 连续抓屏：834x462 -> 128x160 用 Bilinear 就够（差 20ms/帧），肉眼几乎看不出
            $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::Bilinear
            $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
            $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::None
        } else {
            $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        }

        switch ($fit) {
            'stretch' {
                $g.DrawImage($img, 0, 0, $TW, $TH)
            }
            'fit' {
                $s = [Math]::Min($TW / $img.Width, $TH / $img.Height)
                $dw = [int][Math]::Round($img.Width * $s)
                $dh = [int][Math]::Round($img.Height * $s)
                $g.DrawImage($img, [int](($TW - $dw) / 2), [int](($TH - $dh) / 2), $dw, $dh)
            }
            'fill' {
                $s = [Math]::Max($TW / $img.Width, $TH / $img.Height)
                $dw = [int][Math]::Round($img.Width * $s)
                $dh = [int][Math]::Round($img.Height * $s)
                $g.DrawImage($img, [int](($TW - $dw) / 2), [int](($TH - $dh) / 2), $dw, $dh)
            }
        }
    } finally {
        $g.Dispose()
    }
    return $bmp
}

function Get-FrameBytes {
    param([System.Drawing.Bitmap]$bmp, [bool]$compress = $true,
          [double]$rGain = 1.0, [double]$bGain = 1.0, [int]$levels = 0, [double]$gamma = 1.0, [int]$bright = 0)

    $rect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $stride = $data.Stride
        $raw = New-Object byte[] ([Math]::Abs($stride) * $H)
        [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $raw, 0, $raw.Length)
    } finally {
        $bmp.UnlockBits($data)
    }

    if ($stride -lt 0) {
        $fixed = New-Object byte[] $raw.Length
        $rowBytes = [Math]::Abs($stride)
        for ($y = 0; $y -lt $H; $y++) {
            [Array]::Copy($raw, ($H - 1 - $y) * $rowBytes, $fixed, $y * $rowBytes, $rowBytes)
        }
        $raw = $fixed
        $stride = $rowBytes
    }

    if ($script:useNewEnc -and ('LcdAdaptiveEncoder' -as [type])) {
        # 摄像头那一路会把这个覆盖成 $false：抖动噪点会把 RLE 打散（12 KB -> 20 KB）。
        $dth = [bool]($chkDither -and $chkDither.Checked)
        if ($null -ne $script:encDitherOverride) { $dth = [bool]$script:encDitherOverride }
        [LcdAdaptiveEncoder]::Dither = $dth
        # 逗号包一层：Build 可能返回空数组（画面没变），直接 return 会被展开成 $null
        return ,([LcdAdaptiveEncoder]::Build($raw, $W, $H, $stride, $rGain, $bGain, $levels, $gamma, $bright))
    }

    return ,([LcdFrameEncoder]::Build($raw, $W, $H, $stride, $compress, $rGain, $bGain, $levels, $gamma, $bright))
}

function New-PreviewBitmap {
    param([System.Drawing.Bitmap]$bmp, [int]$scale)

    $pw = $W * $scale
    $ph = $H * $scale
    $pv = New-Object System.Drawing.Bitmap($pw, $ph, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $g = [System.Drawing.Graphics]::FromImage($pv)
    try {
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
        $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
        $g.DrawImage($bmp, 0, 0, $pw, $ph)
    } finally {
        $g.Dispose()
    }
    return $pv
}

# ---------------- 界面 ----------------

$form = New-Object System.Windows.Forms.Form
$form.Text = 'LCD 图片/动图转换发送  (128x160 RGB565)'
# 布局全部按 96 DPI 的绝对坐标写死，缩放由下面的 Scale-Controls 统一处理。
# 如果让 WinForms 再做一次 Font 自动缩放，控件会被二次放大（125% 时内容比窗口高
# 1/4，底部"屏幕抓取/摄像头"分组被切掉、点不着）——所以这里明确关掉。
$form.AutoScaleMode = [System.Windows.Forms.AutoScaleMode]::None
$form.ClientSize = New-Object System.Drawing.Size(660, 940)
# 布局按 96 DPI 设计；进程是 DPI 感知的，必须让 WinForms 按比例缩放整个布局，
# 否则在 125% 屏幕上控件按原始像素渲染 -> 文字塞不下（"启用"被截成"后"）。

$form.StartPosition = 'CenterScreen'
$form.AllowDrop = $true
$form.FormBorderStyle = 'FixedSingle'
$form.MaximizeBox = $false
$form.ShowInTaskbar = $true
$form.Add_Shown({
    # DPI 感知后这里应是物理分辨率（1920x1080）；若还是 1536x864 说明 DPI 没生效
    $sbNow = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    Log ("窗口按 {0}x{1} 显示；抓屏会临时切 DPI 感知，按物理分辨率抓" -f $sbNow.Width, $sbNow.Height)
    Log ("窗口尺寸: {0}x{1}（AutoScale 后）" -f $form.Width, $form.Height)
    # 诊断：Show 之后控件的真实位置（用来确认布局有没有被二次缩放）
    $camB = if ($script:grpCam) { [string]$script:grpCam.Bounds } else { 'n/a' }
    Log ("  实际布局: client={0} pic={1} shot={2} cam={3}" -f $form.ClientSize, $pic.Bounds, $grpShot.Bounds, $camB)
    if ($script:grpCam) {
        $pt = $script:grpCam.PointToScreen((New-Object System.Drawing.Point(0, 0)))
        Log ("  grpCam 屏幕坐标 {0},{1}；表单 {2}；工作区 {3}" -f $pt.X, $pt.Y, $form.Bounds, [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea)
    }
    $form.Activate()
    $form.BringToFront()
})

$picW = $W * $SCALE
$picH = $H * $SCALE

$pic = New-Object System.Windows.Forms.PictureBox
$pic.Location = New-Object System.Drawing.Point(14, 14)
$pic.Size = New-Object System.Drawing.Size($picW, $picH)
$pic.BorderStyle = 'FixedSingle'
$pic.SizeMode = 'Zoom'
$pic.BackColor = [System.Drawing.Color]::Black
$pic.AllowDrop = $true
$form.Controls.Add($pic)

$lblPreview = New-Object System.Windows.Forms.Label
$lblPreview.Text = "128x160 预览（${SCALE}x 放大）"
$lblPreview.Location = New-Object System.Drawing.Point(14, 344)
$lblPreview.Size = New-Object System.Drawing.Size(260, 20)
$form.Controls.Add($lblPreview)

$lblInfo = New-Object System.Windows.Forms.Label
$lblInfo.Text = '未载入图片'
$lblInfo.Location = New-Object System.Drawing.Point(14, 364)
$lblInfo.Size = New-Object System.Drawing.Size(270, 34)
$form.Controls.Add($lblInfo)

$lblAnim = New-Object System.Windows.Forms.Label
$lblAnim.Text = ''
$lblAnim.Location = New-Object System.Drawing.Point(14, 400)
$lblAnim.Size = New-Object System.Drawing.Size(260, 20)
$form.Controls.Add($lblAnim)

$lblTip = New-Object System.Windows.Forms.Label
$lblTip.Text = "使用顺序：`r`n1) 选图/拖图  2) 选缩放  3) 板子进 func>display>`r`n4) 点发送或播放"
$lblTip.Location = New-Object System.Drawing.Point(14, 428)
$lblTip.Size = New-Object System.Drawing.Size(270, 30)
$form.Controls.Add($lblTip)

$chkTop = New-Object System.Windows.Forms.CheckBox
$chkTop.Text = '窗口置顶'
$chkTop.Location = New-Object System.Drawing.Point(14, 462)
$chkTop.Size = New-Object System.Drawing.Size(120, 24)
$chkTop.Checked = $true
$chkTop.Add_CheckedChanged({ $form.TopMost = $chkTop.Checked })
$form.Controls.Add($chkTop)
$form.TopMost = $true


# ---- 色彩补偿（面板偏冷时用；量化成 RGB332 之前对 R/B 做增益）----
$grpColor = New-Object System.Windows.Forms.GroupBox
$grpColor.Text = '色彩补偿（面板偏冷时）'
$grpColor.Location = New-Object System.Drawing.Point(14, 494)
$grpColor.Size = New-Object System.Drawing.Size(266, 312)
$form.Controls.Add($grpColor)

$chkColor = New-Object System.Windows.Forms.CheckBox
$chkColor.Text = '启用'
$chkColor.Location = New-Object System.Drawing.Point(6, 14)
$chkColor.Size = New-Object System.Drawing.Size(56, 22)
$chkColor.Checked = $true
$grpColor.Controls.Add($chkColor)

$btnGainReset = New-Object System.Windows.Forms.Button
$btnGainReset.Text = '复位'
$btnGainReset.Location = New-Object System.Drawing.Point(196, 12)
$btnGainReset.Size = New-Object System.Drawing.Size(60, 24)
$grpColor.Controls.Add($btnGainReset)

# 四条滑条：R 增益 / B 增益 / gamma / 亮度；拖动时实时更新预览
$tbR      = New-Object System.Windows.Forms.TrackBar
$tbB      = New-Object System.Windows.Forms.TrackBar
$tbG      = New-Object System.Windows.Forms.TrackBar
$tbBright = New-Object System.Windows.Forms.TrackBar

$lblRTitle = New-Object System.Windows.Forms.Label
$lblRTitle.Text = 'R'
$lblRTitle.Location = New-Object System.Drawing.Point(6, 36)
$lblRTitle.Size = New-Object System.Drawing.Size(14, 18)
$grpColor.Controls.Add($lblRTitle)
$tbR.Location = New-Object System.Drawing.Point(22, 32)
$tbR.Size = New-Object System.Drawing.Size(180, 22)
$tbR.Minimum = 50
$tbR.Maximum = 150
$tbR.TickFrequency = 10
$tbR.Value = 108
$grpColor.Controls.Add($tbR)
$lblRVal = New-Object System.Windows.Forms.Label
$lblRVal.Text = '1.08'
$lblRVal.Location = New-Object System.Drawing.Point(206, 36)
$lblRVal.Size = New-Object System.Drawing.Size(50, 18)
$grpColor.Controls.Add($lblRVal)

$lblBTitle = New-Object System.Windows.Forms.Label
$lblBTitle.Text = 'B'
$lblBTitle.Location = New-Object System.Drawing.Point(6, 80)
$lblBTitle.Size = New-Object System.Drawing.Size(14, 18)
$grpColor.Controls.Add($lblBTitle)
$tbB.Location = New-Object System.Drawing.Point(22, 76)
$tbB.Size = New-Object System.Drawing.Size(180, 22)
$tbB.Minimum = 50
$tbB.Maximum = 150
$tbB.TickFrequency = 10
$tbB.Value = 92
$grpColor.Controls.Add($tbB)
$lblBVal = New-Object System.Windows.Forms.Label
$lblBVal.Text = '0.92'
$lblBVal.Location = New-Object System.Drawing.Point(206, 80)
$lblBVal.Size = New-Object System.Drawing.Size(50, 18)
$grpColor.Controls.Add($lblBVal)

$lblGTitle = New-Object System.Windows.Forms.Label
$lblGTitle.Text = 'gamma'
$lblGTitle.Location = New-Object System.Drawing.Point(2, 124)
$lblGTitle.Size = New-Object System.Drawing.Size(44, 18)
$grpColor.Controls.Add($lblGTitle)
$tbG.Location = New-Object System.Drawing.Point(46, 120)
$tbG.Size = New-Object System.Drawing.Size(156, 22)
$tbG.Minimum = 50
$tbG.Maximum = 250
$tbG.TickFrequency = 25
$tbG.Value = 100
$grpColor.Controls.Add($tbG)
$lblGVal = New-Object System.Windows.Forms.Label
$lblGVal.Text = '1.00'
$lblGVal.Location = New-Object System.Drawing.Point(206, 124)
$lblGVal.Size = New-Object System.Drawing.Size(50, 18)
$grpColor.Controls.Add($lblGVal)

$lblBrTitle = New-Object System.Windows.Forms.Label
$lblBrTitle.Text = '亮度'
$lblBrTitle.Location = New-Object System.Drawing.Point(2, 168)
$lblBrTitle.Size = New-Object System.Drawing.Size(40, 18)
$grpColor.Controls.Add($lblBrTitle)
$tbBright.Location = New-Object System.Drawing.Point(46, 164)
$tbBright.Size = New-Object System.Drawing.Size(156, 22)
$tbBright.Minimum = -64
$tbBright.Maximum = 64
$tbBright.TickFrequency = 16
$tbBright.Value = 0
$grpColor.Controls.Add($tbBright)
$lblBrVal = New-Object System.Windows.Forms.Label
$lblBrVal.Text = '0'
$lblBrVal.Location = New-Object System.Drawing.Point(206, 168)
$lblBrVal.Size = New-Object System.Drawing.Size(50, 18)
$grpColor.Controls.Add($lblBrVal)

$tbR.Add_Scroll({ $lblRVal.Text = ($tbR.Value / 100.0).ToString('0.00'); if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 } })
$tbB.Add_Scroll({ $lblBVal.Text = ($tbB.Value / 100.0).ToString('0.00'); if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 } })
$tbG.Add_Scroll({ $lblGVal.Text = ($tbG.Value / 100.0).ToString('0.00'); if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 } })
$tbBright.Add_Scroll({ $lblBrVal.Text = [string]$tbBright.Value; if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 } })

$tbBright.Add_Scroll({ $lblBrVal.Text = [string]$tbBright.Value; if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 } })

# 画质 / 帧率 开关（蓝色是显示质量，不属于色彩补偿，但放这里最省地方）
$chkDither = New-Object System.Windows.Forms.CheckBox
$chkDither.Text = '抖动(提画质)'
$chkDither.Location = New-Object System.Drawing.Point(6, 206)
$chkDither.Size = New-Object System.Drawing.Size(124, 20)
$chkDither.Checked = $false
$grpColor.Controls.Add($chkDither)

$chkHalfRes = New-Object System.Windows.Forms.CheckBox
$chkHalfRes.Text = '限制帧大小(降质提帧)'
$chkHalfRes.Location = New-Object System.Drawing.Point(132, 206)
$chkHalfRes.Size = New-Object System.Drawing.Size(132, 20)
$chkHalfRes.Checked = $false
$grpColor.Controls.Add($chkHalfRes)

$chkTrueColor = New-Object System.Windows.Forms.CheckBox
$chkTrueColor.Text = '真彩色 RGB565（帧大 2~3 倍，动图会很慢）'
$chkTrueColor.Location = New-Object System.Drawing.Point(6, 230)
$chkTrueColor.Size = New-Object System.Drawing.Size(254, 20)
$chkTrueColor.Checked = $false
$grpColor.Controls.Add($chkTrueColor)

$chkDither.Add_CheckedChanged({
    if ('LcdFrameEncoder' -as [type]) { [LcdFrameEncoder]::Dither = [bool]$chkDither.Checked }
    if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 }
})
$chkTrueColor.Add_CheckedChanged({
    if ('LcdFrameEncoder' -as [type]) { [LcdFrameEncoder]::V1 = [bool]$chkTrueColor.Checked }
    if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 }
})

$chkAuto = New-Object System.Windows.Forms.CheckBox
$chkAuto.Text = '自适应色深（变化小用RGB565，变化大用RGB332）'
$chkAuto.Location = New-Object System.Drawing.Point(6, 254)
$chkAuto.Size = New-Object System.Drawing.Size(254, 20)
$chkAuto.Checked = $false
$grpColor.Controls.Add($chkAuto)

$chkTile = New-Object System.Windows.Forms.CheckBox
$chkTile.Text = 'v4 图块增量（只传变化的 16x16 块，最快）'
$chkTile.Location = New-Object System.Drawing.Point(6, 278)
$chkTile.Size = New-Object System.Drawing.Size(254, 20)
$chkTile.Checked = $false
$grpColor.Controls.Add($chkTile)

$chkAuto.Add_CheckedChanged({
    if ('LcdAdaptiveEncoder' -as [type]) {
        [LcdAdaptiveEncoder]::Auto = [bool]$chkAuto.Checked
        [LcdAdaptiveEncoder]::Reset()
    }
    $script:useNewEnc = [bool]($chkAuto.Checked -or $chkTile.Checked)
    if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 }
})
$chkTile.Add_CheckedChanged({
    if ('LcdAdaptiveEncoder' -as [type]) {
        [LcdAdaptiveEncoder]::Tile = [bool]$chkTile.Checked
        [LcdAdaptiveEncoder]::Reset()
    }
    $script:useNewEnc = [bool]($chkAuto.Checked -or $chkTile.Checked)
    if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 }
})
$chkHalfRes.Add_CheckedChanged({
    if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 }
})

$chkColor.Add_CheckedChanged({ if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 } })
$btnGainReset.Add_Click({
    $tbR.Value = 100; $tbB.Value = 100; $tbG.Value = 100; $tbBright.Value = 0
    $lblRVal.Text = '1.00'; $lblBVal.Text = '1.00'; $lblGVal.Text = '1.00'; $lblBrVal.Text = '0'
    if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 }
})

# ---- 屏幕抓取（把电脑屏幕当前画面抓下来，按同样的缩放/量化/发送流程发出去）----
$grpShot = New-Object System.Windows.Forms.GroupBox
$grpShot.Text = '屏幕抓取'
$grpShot.Location = New-Object System.Drawing.Point(300, 662)
$grpShot.Size = New-Object System.Drawing.Size(340, 132)
$form.Controls.Add($grpShot)

$lblRegion = New-Object System.Windows.Forms.Label
$lblRegion.Text = '区域 x,y,w,h（空=全屏）'
$lblRegion.Location = New-Object System.Drawing.Point(6, 10)
$lblRegion.Size = New-Object System.Drawing.Size(328, 16)
$grpShot.Controls.Add($lblRegion)

$txtRegion = New-Object System.Windows.Forms.TextBox
$txtRegion.Text = ''
$txtRegion.Location = New-Object System.Drawing.Point(6, 28)
$txtRegion.Size = New-Object System.Drawing.Size(150, 24)
$grpShot.Controls.Add($txtRegion)

$btnGrab = New-Object System.Windows.Forms.Button
$btnGrab.Text = '发送'
$btnGrab.Location = New-Object System.Drawing.Point(162, 28)
$btnGrab.Size = New-Object System.Drawing.Size(62, 24)
$grpShot.Controls.Add($btnGrab)

$btnPickRect = New-Object System.Windows.Forms.Button
$btnPickRect.Text = '框选截图…'
$btnPickRect.Location = New-Object System.Drawing.Point(230, 28)
$btnPickRect.Size = New-Object System.Drawing.Size(104, 24)
$grpShot.Controls.Add($btnPickRect)

# 三个选项排在一起，别和上面的输入框/按钮挤在一起
# 连续抓屏：勾上后点"发送"或"框选截图"，按帧间隔循环抓取该区域并连续推送
$chkCont = New-Object System.Windows.Forms.CheckBox
$chkCont.Text = '连续抓屏（按帧间隔循环，停止按钮结束）'
$chkCont.Location = New-Object System.Drawing.Point(6, 60)
$chkCont.Size = New-Object System.Drawing.Size(328, 20)
$grpShot.Controls.Add($chkCont)

# 旧发送方式：不走 C# 后台线程，回到 UI 线程分块写。
# 用来对比"花屏"是发送时序的问题还是板子本身跟不上。
$chkLegacy = New-Object System.Windows.Forms.CheckBox
$chkLegacy.Text = '旧发送（UI 线程分块，遇到花屏可试）'
$chkLegacy.Location = New-Object System.Drawing.Point(6, 82)
$chkLegacy.Size = New-Object System.Drawing.Size(328, 20)
$chkLegacy.Checked = $true
$grpShot.Controls.Add($chkLegacy)

# 抓屏时把本窗口藏起来，避免把自己拍进去
$chkHideMe = New-Object System.Windows.Forms.CheckBox
$chkHideMe.Text = '抓屏时隐藏本窗口'
$chkHideMe.Location = New-Object System.Drawing.Point(6, 104)
$chkHideMe.Size = New-Object System.Drawing.Size(328, 20)
$chkHideMe.Checked = $true
$grpShot.Controls.Add($chkHideMe)

$chkLegacy.Add_CheckedChanged({
    $script:useLegacySend = [bool]$chkLegacy.Checked
    Log ("发送方式: " + $(if ($script:useLegacySend) { '旧（UI 线程分块）' } else { 'C# 后台线程' }))
})

$btnGrab.Add_Click({ Grab-ScreenAndSend })
$btnPickRect.Add_Click({
    $r = Select-ScreenRect
    if (-not $r) { Log '框选: 已取消'; return }
    $txtRegion.Text = "{0},{1},{2},{3}" -f $r.X, $r.Y, $r.Width, $r.Height
    Grab-RegionAndSend -rx $r.X -ry $r.Y -rw $r.Width -rh $r.Height
})

$form.Add_FormClosing({
    # 只发停止信号，绝不在这里 Close/Dispose 串口：
    # 端口归发送/播放处理器的 finally 单独所有。以前这里 Dispose 了端口，
    # 播放循环的 finally 再去碰 $sp.IsOpen 就会抛 ObjectDisposedException，
    # 异常从 finally 逃出去弹出被置顶窗口盖住的模态框 -> 窗口再也关不掉。
    $script:playing = $false
    try { if ($script:hasSender -and -not $script:useLegacySend) { [F103Port]::Stop() } } catch { }
    if ($script:sp -and $script:sp.IsOpen) {
        Log '窗口关闭中: 正在停止播放并释放串口...'
    }
})

$btnPick = New-Object System.Windows.Forms.Button
$btnPick.Text = '选择图片...'
$btnPick.Location = New-Object System.Drawing.Point(300, 14)
$btnPick.Size = New-Object System.Drawing.Size(120, 30)
$form.Controls.Add($btnPick)

$lblPath = New-Object System.Windows.Forms.Label
$lblPath.Text = '(也可以直接把图片拖进窗口)'
$lblPath.Location = New-Object System.Drawing.Point(300, 50)
$lblPath.Size = New-Object System.Drawing.Size(340, 34)
$lblPath.AutoEllipsis = $true
$form.Controls.Add($lblPath)

$grpFit = New-Object System.Windows.Forms.GroupBox
$grpFit.Text = '缩放方式'
$grpFit.Location = New-Object System.Drawing.Point(300, 90)
$grpFit.Size = New-Object System.Drawing.Size(340, 96)
$form.Controls.Add($grpFit)

$rbFit = New-Object System.Windows.Forms.RadioButton
$rbFit.Text = '完整(fit)'
$rbFit.Location = New-Object System.Drawing.Point(12, 28)
$rbFit.Size = New-Object System.Drawing.Size(96, 24)
$rbFit.Checked = $true
$grpFit.Controls.Add($rbFit)

$rbFill = New-Object System.Windows.Forms.RadioButton
$rbFill.Text = '铺满(fill)'
$rbFill.Location = New-Object System.Drawing.Point(112, 28)
$rbFill.Size = New-Object System.Drawing.Size(96, 24)
$grpFit.Controls.Add($rbFill)

$rbStretch = New-Object System.Windows.Forms.RadioButton
$rbStretch.Text = '拉伸'
$rbStretch.Location = New-Object System.Drawing.Point(212, 28)
$rbStretch.Size = New-Object System.Drawing.Size(96, 24)
$grpFit.Controls.Add($rbStretch)

$grpPort = New-Object System.Windows.Forms.GroupBox
$grpPort.Text = '串口（展示模式固件默认 2000000）'
$grpPort.Location = New-Object System.Drawing.Point(300, 194)
$grpPort.Size = New-Object System.Drawing.Size(340, 66)
$form.Controls.Add($grpPort)

$cmbPort = New-Object System.Windows.Forms.ComboBox
$cmbPort.DropDownStyle = 'DropDownList'
$cmbPort.Location = New-Object System.Drawing.Point(12, 26)
$cmbPort.Size = New-Object System.Drawing.Size(110, 24)
$grpPort.Controls.Add($cmbPort)

$btnRefresh = New-Object System.Windows.Forms.Button
$btnRefresh.Text = '刷新'
$btnRefresh.Location = New-Object System.Drawing.Point(130, 25)
$btnRefresh.Size = New-Object System.Drawing.Size(60, 26)
$grpPort.Controls.Add($btnRefresh)

$lblBaud = New-Object System.Windows.Forms.Label
$lblBaud.Text = '波特率'
$lblBaud.Location = New-Object System.Drawing.Point(200, 30)
$lblBaud.Size = New-Object System.Drawing.Size(50, 20)
$grpPort.Controls.Add($lblBaud)

# 波特率改成下拉档位（和固件的编译档位一一对应，避免手打错数字）
# 档位表必须和固件 display_mode.c 里的 disp_baud_table[] 顺序一致：
#   idx 0=921600  1=1152000  2=1500000  3=2000000
$script:baudTable   = @(921600, 1152000, 1500000, 2000000, 3000000)
$script:boardBaudFile = Join-Path $script:toolDir 'board_baud.txt'
$script:boardBaud   = 2000000      # 固件默认档；下面用文件记忆上次的值
try {
    if (Test-Path -LiteralPath $script:boardBaudFile) {
        $v = (Get-Content -LiteralPath $script:boardBaudFile -Raw).Trim()
        if ($script:baudTable -contains [int]$v) { $script:boardBaud = [int]$v }
    }
} catch { }
$script:baudHold    = $true        # 构造期间别触发同步

$cmbBaud = New-Object System.Windows.Forms.ComboBox
$cmbBaud.DropDownStyle = 'DropDownList'
$cmbBaud.Location = New-Object System.Drawing.Point(252, 27)
$cmbBaud.Size = New-Object System.Drawing.Size(80, 24)
foreach ($b in $script:baudTable) {
    [void]$cmbBaud.Items.Add($b)
}
if ($cmbBaud.Items -contains $Baud) {
    $cmbBaud.SelectedItem = $Baud
} else {
    $cmbBaud.SelectedItem = 2000000
}
$grpPort.Controls.Add($cmbBaud)

$grpAnim = New-Object System.Windows.Forms.GroupBox
$grpAnim.Text = '动图'
$grpAnim.Location = New-Object System.Drawing.Point(300, 266)
$grpAnim.Size = New-Object System.Drawing.Size(340, 78)
$form.Controls.Add($grpAnim)

$lblGap = New-Object System.Windows.Forms.Label
$lblGap.Text = '帧间隔'
$lblGap.Location = New-Object System.Drawing.Point(12, 24)
$lblGap.Size = New-Object System.Drawing.Size(50, 20)
$grpAnim.Controls.Add($lblGap)

$txtGap = New-Object System.Windows.Forms.TextBox
$txtGap.Text = '0'
$txtGap.Location = New-Object System.Drawing.Point(64, 21)
$txtGap.Size = New-Object System.Drawing.Size(50, 24)
$grpAnim.Controls.Add($txtGap)

$lblGapUnit = New-Object System.Windows.Forms.Label
$lblGapUnit.Text = 'ms（0=尽量快）'
$lblGapUnit.Location = New-Object System.Drawing.Point(118, 24)
$lblGapUnit.Size = New-Object System.Drawing.Size(110, 20)
$grpAnim.Controls.Add($lblGapUnit)

$chkLoop = New-Object System.Windows.Forms.CheckBox
$chkLoop.Text = '循环'
$chkLoop.Location = New-Object System.Drawing.Point(236, 22)
$chkLoop.Size = New-Object System.Drawing.Size(60, 24)
$chkLoop.Checked = $true
$grpAnim.Controls.Add($chkLoop)

$btnPlay = New-Object System.Windows.Forms.Button
$btnPlay.Text = '播放动图'
$btnPlay.Location = New-Object System.Drawing.Point(12, 46)
$btnPlay.Size = New-Object System.Drawing.Size(120, 26)
$btnPlay.Enabled = $false
$grpAnim.Controls.Add($btnPlay)

$btnStop = New-Object System.Windows.Forms.Button
$btnStop.Text = '停止'
$btnStop.Location = New-Object System.Drawing.Point(142, 46)
$btnStop.Size = New-Object System.Drawing.Size(80, 26)
$btnStop.Enabled = $false
$grpAnim.Controls.Add($btnStop)

$chkCompress = New-Object System.Windows.Forms.CheckBox
$chkCompress.Text = '压缩'
$chkCompress.Location = New-Object System.Drawing.Point(240, 47)
$chkCompress.Size = New-Object System.Drawing.Size(90, 24)
$chkCompress.Checked = $true
$grpAnim.Controls.Add($chkCompress)

$chkRotate = New-Object System.Windows.Forms.CheckBox
$chkRotate.Text = '旋转90°'
$chkRotate.Location = New-Object System.Drawing.Point(12, 58)
$chkRotate.Size = New-Object System.Drawing.Size(120, 24)
$chkRotate.Add_CheckedChanged({ if (-not $script:playing -and $script:srcImg) { Show-FrameAt 0 } })
$grpFit.Controls.Add($chkRotate)

$btnSend = New-Object System.Windows.Forms.Button
$btnSend.Text = '发送当前帧'
$btnSend.Location = New-Object System.Drawing.Point(300, 354)
$btnSend.Size = New-Object System.Drawing.Size(160, 36)
$btnSend.Enabled = $false
$form.Controls.Add($btnSend)

$btnSave = New-Object System.Windows.Forms.Button
$btnSave.Text = '保存当前帧...'
$btnSave.Location = New-Object System.Drawing.Point(470, 354)
$btnSave.Size = New-Object System.Drawing.Size(170, 36)
$btnSave.Enabled = $false
$form.Controls.Add($btnSave)

$progress = New-Object System.Windows.Forms.ProgressBar
$progress.Location = New-Object System.Drawing.Point(300, 398)
$progress.Size = New-Object System.Drawing.Size(340, 18)
$form.Controls.Add($progress)

$log = New-Object System.Windows.Forms.TextBox
$log.Location = New-Object System.Drawing.Point(300, 422)
$log.Size = New-Object System.Drawing.Size(340, 138)
$log.Multiline = $true
$log.ReadOnly = $true
$log.ScrollBars = 'Vertical'
$log.BackColor = [System.Drawing.Color]::White
$form.Controls.Add($log)

function Log {
    param([string]$msg)    $line = ("[{0}] {1}" -f (Get-Date -Format 'HH:mm:ss'), $msg)
    # 同时写文件：窗口万一卡死，日志还在，能看出卡在哪一步
    try { [System.IO.File]::AppendAllText($script:logFile, $line + "`r`n") } catch { }
    # 窗口可能在播放中途被关掉，任何控件访问都必须先确认没 Dispose
    if ($log.IsDisposed) { Write-Host $line; return }
    $log.AppendText($line + "`r`n")
}

function Refresh-Ports {
    $cmbPort.Items.Clear()
    # 端口列表变了（插拔板子）就丢掉 USB 识别缓存，避免把 COM 名复用给错的设备
    $script:usbPortCache.Clear()
    $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
    foreach ($p in $ports) { [void]$cmbPort.Items.Add($p) }
    if ($Port -and ($ports -contains $Port)) {
        $cmbPort.SelectedItem = $Port
    } elseif ($cmbPort.Items.Count -gt 0) {
        $cmbPort.SelectedIndex = 0
    }
}

function Get-FitMode {
    if ($rbFill.Checked)    { return 'fill' }
    if ($rbStretch.Checked) { return 'stretch' }
    return 'fit'
}

# 通知板子切换波特率：控制包 'L' 'F' 'B' idx 0x5A（和图像帧头不会混淆）
# 板子收到后立刻改自己的 BRR；两边速率对不上时，按一下板子按键退出再进
# display> 就回到固件默认档（2000000）。
function Sync-BoardBaud {
    param([switch]$Quiet, [switch]$Force)

    # USB 直连没有"板子波特率"这回事：CDC 的行编码参数被固件忽略，
    # 发 LFB..Z 只会白改一遍 USART2（板子根本没在用），所以直接跳过。
    $selPort = if ($cmbPort.SelectedItem) { [string]$cmbPort.SelectedItem } else { '' }
    if (Test-UsbCdcPort $selPort) {
        if (-not $Quiet) { Log 'USB CDC 直连：波特率参数无效，跳过切换' }
        return $true
    }

    $target = Get-BaudRate
    if (-not $Force -and $target -eq $script:boardBaud) { return $true }
    if ($script:playing) {
        if (-not $Quiet) { Log '改波特率: 播放中不能切，先点停止' }
        return $false
    }
    if (-not $cmbPort.SelectedItem) {
        if (-not $Quiet) { Log '改波特率: 先选串口' }
        return $false
    }
    $idx = [Array]::IndexOf($script:baudTable, $target)
    if ($idx -lt 0) {
        if (-not $Quiet) { Log ("改波特率: 不支持的档位 {0}" -f $target) }
        return $false
    }

    $port = [string]$cmbPort.SelectedItem
    $cmd = [byte[]]@(0x4C, 0x46, 0x42, [byte]$idx, 0x5A)

    # 先按"板子当前速率"发；若和默认档不同，再按 2000000 发一遍。
    # 这样板子被复位/重进展示模式（回到默认档）后也能对上，最多多发 5 个字节。
    $tryList = @($script:boardBaud)
    if ($script:boardBaud -ne 2000000) { $tryList += 2000000 }

    foreach ($b in $tryList) {
        $sp = $null
        try {
            $sp = New-Object System.IO.Ports.SerialPort($port, $b, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
            $sp.WriteTimeout = 1000
            $sp.Open()
            Start-Sleep -Milliseconds 60
            $sp.Write($cmd, 0, $cmd.Length)
            $sp.BaseStream.Flush()
            Start-Sleep -Milliseconds 120
        } catch {
            if (-not $Quiet) { Log ("改波特率: 在 {0} 上发送失败: {1}" -f $b, $_.Exception.Message) }
        } finally {
            if ($sp) { try { if ($sp.IsOpen) { $sp.Close() }; $sp.Dispose() } catch { } }
        }
    }

    $script:boardBaud = $target
    try { [System.IO.File]::WriteAllText($script:boardBaudFile, "$target") } catch { }
    Log ("板子波特率已切到 {0}（若随后画面不动，按一下板子按键退出再进 display> 复位）" -f $target)
    return $true
}

# 面板偏冷时的色彩补偿系数（量化成 RGB332 之前对 R/B 做增益）
function Get-ColorGain {
    # 返回 R增益、B增益、gamma、亮度
    $rg = 1.0; $bg = 1.0; $gm = 1.0; $br = 0
    # 返回 R增益、B增益、gamma、亮度（都来自滑条）
    $rg = $tbR.Value / 100.0
    $bg = $tbB.Value / 100.0
    $gm = $tbG.Value / 100.0
    $br = $tbBright.Value
    if ($rg -le 0) { $rg = 1.0 }
    if ($bg -le 0) { $bg = 1.0 }
    if ($gm -le 0.05) { $gm = 1.0 }
    if ($br -gt 64) { $br = 64 }
    if ($br -lt -64) { $br = -64 }
    return @($rg, $bg, $gm, $br)
}

# 抓屏幕 -> 走和"发图"完全同一条管线（缩放 + 色彩补偿 + RGB332/RLE）-> 发送
# 区域框填 "x,y,w,h"（可只写 x,y，表示从该点到屏幕右下角），留空 = 全屏。
# 抓指定区域 -> 走和"发图"完全同一条管线（缩放 + 色彩补偿 + RGB332/RLE）-> 发送
# 屏幕物理范围：临时把当前线程切成 DPI 感知，拿到的是真实分辨率（1920x1080），
# 而 UI 本身仍走系统缩放（界面不会因为 100% 渲染而被挤扁）。
function Get-ScreenRect {
    if ('F103Dpi' -as [type]) {
        $h = [F103Dpi]::PushAware()
        try { return (New-Object System.Drawing.Rectangle(0, 0, [F103Dpi]::ScreenW, [F103Dpi]::ScreenH)) }
        finally { [F103Dpi]::PopAware($h) }
    }
    return [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
}

function Grab-RegionAndSend {
    param([int]$rx, [int]$ry, [int]$rw, [int]$rh, [switch]$Quiet, [switch]$AllowDuringPlay, [switch]$NoLog, [int]$MaxBytes = 0)
    # 连续抓屏内部会把 playing 置真（为了复用"停止"按钮），此时必须放行；
    # 手动点按钮时仍然禁止在播放中抓屏，避免和播放抢串口。
    if ($script:playing -and -not $AllowDuringPlay) { Log '抓屏: 播放中不能抓'; return }

    # 抓屏时把本窗口藏起来（否则会把自己拍进画面）；连续抓屏模式由外层统一处理
    $hidSelf = $false
    if (-not $AllowDuringPlay -and $chkHideMe.Checked) {
        if ($form.Visible) {
            $form.Hide()
            Start-Sleep -Milliseconds 120
            [System.Windows.Forms.Application]::DoEvents()
        }
        $hidSelf = $true   # 不管是不是这里隐藏的，抓完都由这里恢复
    }
    $hctx = if ('F103Dpi' -as [type]) { [F103Dpi]::PushAware() } else { [IntPtr]::Zero }
    try {
        $sb = if ('F103Dpi' -as [type]) { New-Object System.Drawing.Rectangle(0, 0, [F103Dpi]::ScreenW, [F103Dpi]::ScreenH) } else { [System.Windows.Forms.Screen]::PrimaryScreen.Bounds }
        if ($rw -le 0 -or $rh -le 0) { Log '抓屏: 区域无效'; return }
        if ($rx -lt 0) { $rx = 0 }
        if ($ry -lt 0) { $ry = 0 }
        if ($rx + $rw -gt $sb.Width) { $rw = $sb.Width - $rx }
        if ($ry + $rh -gt $sb.Height) { $rh = $sb.Height - $ry }
        if ($rw -le 0 -or $rh -le 0) { Log '抓屏: 区域超出屏幕'; return }
    
        $bmp = New-Object System.Drawing.Bitmap($rw, $rh, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            # CopyFromScreen 没有 6 个 int 的重载，块尺寸必须传 System.Drawing.Size。
            # 锁屏时会抛异常，只提示，不影响其它功能
            $g.CopyFromScreen($rx, $ry, 0, 0, (New-Object System.Drawing.Size($rw, $rh)))
        } catch {
            Log ("抓屏失败: {0}（屏幕被锁定时抓不了）" -f $_.Exception.Message)
            $bmp.Dispose()
            return
        } finally {
            $g.Dispose()
        }
    } finally {
        if ('F103Dpi' -as [type] -and $hctx -ne [IntPtr]::Zero) { [F103Dpi]::PopAware($hctx) }
        if ($hidSelf -and -not $form.IsDisposed) { $form.Show(); $form.Activate() }
    }

    if (-not $NoLog) { Log ("抓屏: 区域 ({0},{1}) {2}x{3}（屏幕 {4}x{5}）" -f $rx, $ry, $rw, $rh, $sb.Width, $sb.Height) }

    # 替换当前图片，走和载入图片完全一样的渲染 + 编码路径
    if ($script:srcImg) { try { $script:srcImg.Dispose() } catch { } }
    $script:srcImg      = $bmp
    $script:gifDim      = $null
    $script:frameCount  = 1
    $script:frameDelays = @(0)
    $lblAnim.Text = '屏幕抓取'

    # 抓屏内容色阶多，RLE 压不动，帧可能大到板子收不下（收不下 -> 帧填不满 ->
    # 板子一直等，表现为"屏不动"，之后还会卡住直到重进 display>）。
    # 这里按波特率估一个安全上限，超了就一级级加重量化，直到能收下。
    $baudNow = Get-BaudRate
    # 安全上限：之前取 7KB 是按"帧太大被拒"的假设定的，后来实测证明那个假设错了
    # （动图平均 16036 B/帧在 2M 下正常播放，抓屏失败的真正原因是帧头 219x152）。
    # 现按实测放宽到 14KB（2M），质量阶梯因此很少需要降质。
    # 单次抓屏允许 14KB（2M）；连续抓屏由调用方传 -MaxBytes 收紧到 8KB，
    # 保证速率不会顶到链路极限（8KB x 13fps 约 104 KB/s，远低于 150 KB/s 上限）。
    # 上限放宽到 20KB：RGB332 一帧最大就是 128*160=20480 B，所以 20KB 等于"不降质"。
    # 依据：动图实测 16036 B/帧 在 2M 下正常播放，之前的 14KB 定得保守。
    # 调用方没给预算就不限制（真彩色 / 不勾"限制帧大小" 都是这种情况）
    $maxBytes = if ($MaxBytes -gt 0) { $MaxBytes } else { [int]::MaxValue }
    # 真彩色(RGB565)一帧固定约 40KB，且降质/降分辨率对它无效：直接放开上限
    if ('LcdFrameEncoder' -as [type]) { if ([LcdFrameEncoder]::V1) { $maxBytes = 0x7FFFFFFF } }

    # 质量阶梯：先保画质，装不下再逐级加重量化，最后才降分辨率（缩到 64/48/32 宽再放大）。
    # 屏幕内容的色阶太多，RLE 压不动，单帧能到 17KB；而板子 2M 下大约只能收 7KB，
    # 收不下就会丢字节 -> 帧填不满 -> 屏不动，还得重进 display> 才能恢复。
    $ladder = @(
        @(128, 0), @(128, 4), @(128, 3), @(128, 2),
        @(96, 2), @(64, 2), @(48, 2), @(32, 1)
    )
    # 量化级别"锁住"：每次从上次用的级别开始试，而不是每次都从 0 级贪心搜索。
    # 否则同一块区域会因画面复杂度的微小变化在 0 级和 4 级之间反复跳，
    # 表现就是"整体色调有时候突然变了"。
    $startLevels = if ($script:shotLevels -ne $null) { [int]$script:shotLevels } else { 0 }
    $usedLevels = $startLevels
    $usedRes = 128
    try {
        foreach ($step in $ladder) {
            if ($step[1] -lt $startLevels) { continue }   # 不往更轻的量化跳
            $script:lowResW = $step[0]
            $script:frameLevels = $step[1]
            Show-FrameAt 0
            $usedRes = $step[0]
            $usedLevels = $step[1]
            if ($script:frame.Length -le $maxBytes) { break }
        }
    } finally {
        $script:frameLevels = 0
        $script:lowResW = 0
    }
    # 采样亮度：抓到的如果本来就是暗画面，屏上看着就像"没显示"
    # 连续抓屏走 -NoLog，这段 320 次 GetPixel 纯属白烧（要几 ms/帧），直接跳过
    if ($script:convBmp -and -not $NoLog) {
        $sumL = 0.0; $nL = 0; $nBlack = 0
        for ($yy = 0; $yy -lt $H; $yy += 8) {
            for ($xx = 0; $xx -lt $W; $xx += 8) {
                $c = $script:convBmp.GetPixel($xx, $yy)
                $l = 0.299 * $c.R + 0.587 * $c.G + 0.114 * $c.B
                $sumL += $l; $nL++
                if ($l -lt 10) { $nBlack++ }
            }
        }
        $avgL = if ($nL -gt 0) { $sumL / $nL } else { 0 }
        if (-not $NoLog) { Log ("抓屏统计: 平均亮度 {0:N0}/255, 近黑像素 {1:N0}%" -f $avgL, (100.0 * $nBlack / [Math]::Max(1, $nL))) }
    }
    $script:shotLevels = $usedLevels   # 记住，下次从同一级别开始
    $limitNote = if ($maxBytes -ge 2000000000) { '不限' } else { ('上限约 {0} B' -f $maxBytes) }
    $resNote = if ($usedRes -lt 128) { ('{0} 宽+放大' -f $usedRes) } else { '原分辨率' }
    if (-not $NoLog) { Log ("抓屏完成: 编码后 {0} 字节（{1}，量化 {2} 级，{3}）" -f $script:frame.Length, $resNote, $usedLevels, $limitNote) }

    if ($script:frame.Length -gt $maxBytes * 1.4) {
        Log ("放弃发送: {0} B 远超安全上限 {1} B，发了也收不全，还会把板子卡住（需重进 display> 恢复）" -f $script:frame.Length, $maxBytes)
        Log '建议: 框选更小的区域，或把波特率降一档再试'
        return
    }
    if ($script:frame.Length -gt $maxBytes) {
        Log '警告: 这一帧偏大，板子可能收不全（屏不动/花屏）'
    }
    if ($Quiet) { return }
    if ($chkCont.Checked) { Start-ContinuousCapture -rx $rx -ry $ry -rw $rw -rh $rh; return }
    Send-CurrentFrame
}

# 按坐标框发：区域框留空 = 全屏；只写 x,y = 从该点到屏幕右下角
# 连续抓屏：同一块区域反复抓取并推送，直到点"停止"或关窗。
# 发送走已验证的 UI 线程分块路径（板子对这个节奏是好的）。
# 板子链路遥测（固件 display_mode.c：A5 05 flags backlog_lo backlog_hi ovf_lo ovf_hi，每 100ms 一帧）
# 目的：把"130 KB/s 是猜的"换成实测。积压峰值接近 DISP_RX_BUF(1536 B) 就说明快到顶，
# 溢出计数变大就说明已经丢字节（此时画面会出现错位/卡半帧，必须降速）。
$script:tlmBuf  = New-Object System.Collections.Generic.List[byte]
$script:tlmOvf  = 0
$script:tlmPeak = 0
$script:tlmLogT = Get-Date

function Read-BoardTelemetry {
    param($sp)

    if (-not $sp) { return }
    try { $n = $sp.BytesToRead } catch { return }
    if ($n -le 0) { return }
    $tmp = New-Object byte[] $n
    $got = 0
    try { $got = $sp.Read($tmp, 0, $n) } catch { return }
    for ($i = 0; $i -lt $got; $i++) { $script:tlmBuf.Add($tmp[$i]) }
    while ($script:tlmBuf.Count -ge 7) {
        if ($script:tlmBuf[0] -ne 0xA5 -or $script:tlmBuf[1] -ne 0x05) { $script:tlmBuf.RemoveAt(0); continue }
        $flag = $script:tlmBuf[2]
        $bl = [int]$script:tlmBuf[3] -bor ([int]$script:tlmBuf[4] -shl 8)
        $ov = [int]$script:tlmBuf[5] -bor ([int]$script:tlmBuf[6] -shl 8)
        $script:tlmBuf.RemoveRange(0, 7)
        if ($bl -gt $script:tlmPeak) { $script:tlmPeak = $bl }
        if ($flag -band 1) { $script:tlmOvf = $ov }
    }
    # 没对上帧头就丢掉旧字节，避免列表无限长大
    if ($script:tlmBuf.Count -gt 64) { $script:tlmBuf.RemoveRange(0, $script:tlmBuf.Count - 64) }
}

function Start-ContinuousCapture {
    param([int]$rx, [int]$ry, [int]$rw, [int]$rh)

    if (-not $cmbPort.SelectedItem) { Log '提示: 请选择串口'; return }
    # 单帧发送：把帧头版本 '2' 改成 '3'（v3 = 静态图），板子收到后会一直显示这一帧，
    # 不参与"空闲 N 秒恢复黑屏"的超时。动图播放仍用 '2'，超时照常生效。
    if ($script:frame -and $script:frame.Length -ge 4 -and [char]$script:frame[2] -eq '2') {
        $script:frame[2] = [byte][char]'3'
    }
    $portName = [string]$cmbPort.SelectedItem
    $baudRate = Get-BaudRate
    $gap = 0; [void][int]::TryParse($txtGap.Text, [ref]$gap)

    [void](Sync-BoardBaud -Quiet)
    $script:playing = $true
    Set-Busy $true
    # 连续抓屏期间保持色彩/画质控件可用：每帧都会重新读取参数，边抓边调立即生效
    try { $grpColor.Enabled = $true } catch { }
    $btnPlay.Enabled = $false
    $btnStop.Enabled = $true

    $sp = $null
    $n = 0
    $sentBytes = 0
    $sendMs = 0.0
    $tStart = Get-Date
    $tLastSend = Get-Date        # 增量传输保活用：上次真正发数据的时刻
    $tLog = Get-Date
    try {
        # 连续抓屏不再自动最小化：否则够不着画质/色彩控件；需要干净画面就把窗口挪出框选范围
        $sp = Open-Port $portName $baudRate
        $script:sp = $sp
        $script:tlmBuf.Clear()
        $script:tlmPeak = 0
        $script:tlmOvf = 0
        $script:tlmLogT = Get-Date
        # 快路径：Bilinear 缩放 + 预览每 3 帧刷一次（实测墙钟 102 KB/s vs 链路 215 KB/s，差的就是这块）
        $script:fastGrab = $true
        $script:pvTick = 0
        $isUsb = Test-UsbCdcPort $portName
        $linkBps = Get-LinkBytesPerSec $portName
        Log ("连续抓屏开始: ({0},{1}) {2}x{3} -> {4} @ {5}{6}, 间隔 {7} ms, 限速 {8:N0} B/s" -f `
            $rx, $ry, $rw, $rh, $portName, $baudRate,
            $(if ($isUsb) { ' (USB CDC 直连)' } else { '' }), $gap, $linkBps)

        while ($script:playing -and -not $form.IsDisposed) {
            $tFrame = Get-Date
            Read-BoardTelemetry $sp
            # 不再限制连续抓屏的帧大小：限制会触发质量阶梯降质，表现为"连续发送时颜色被压平、
            # 整体偏蓝"。改为帧大小自由增长，用下面的 130 KB/s 限速控制节奏（代价是帧率自动下降）。
            # 不勾 = 完全不限制（帧多大都直接发，绝不降质）；勾上 = 10KB 预算，超了自动降质
            $mb = if ($chkHalfRes.Checked) { [int]($script:cfg.SmallFrameBase * $linkBps / [double]$script:cfg.LinkBytesPerSec) } else { [int]::MaxValue }
            Grab-RegionAndSend -rx $rx -ry $ry -rw $rw -rh $rh -Quiet -AllowDuringPlay -NoLog -MaxBytes $mb
            # 只抓+编码
            if ($null -eq $script:frame) { break }
            if ($script:frame.Length -eq 0) {
                # v4 图块：画面没变，没有整帧要发。
                # 但板子有 5 秒空闲清屏，所以空闲超过 2 秒就补发一个 0 字节——
                # 固件收到任何字节都会刷新空闲计时，而 0x00 不会匹配帧头，会被直接忽略。
                if (((Get-Date) - $tLastSend).TotalSeconds -ge 2) {
                    try {
                        Send-Bytes -sp $sp -bytes ([byte[]]@(0)) -baudRate $baudRate -NoDrain -LinkBps $(if ($isUsb) { $linkBps } else { 0 })
                        $tLastSend = Get-Date
                    } catch { }
                }
                Start-Sleep -Milliseconds 5
                continue
            }
            try {
                $tSend0 = Get-Date
                Send-Bytes -sp $sp -bytes $script:frame -baudRate $baudRate -NoDrain -LinkBps $(if ($isUsb) { $linkBps } else { 0 })
                $sendMs += ((Get-Date) - $tSend0).TotalMilliseconds
            } catch {
                Log ("连续抓屏发送失败: {0}" -f $_.Exception.Message)
                break
            }
            $tLastSend = Get-Date
            $n++
            $sentBytes += $script:frame.Length
            # 限速：串口按实测 190 KB/s；USB 直连按 300 KB/s（板子 NAK 反压，不会再丢字节）。
            # 不限速会把串口那条链路喂爆（12.4KB/帧 x 14fps = 174 KB/s，板子收不全 -> 卡在半帧，
            # 之后连静态图都会被吞掉，必须重进 display> 才能恢复）。
            $needMs = ($script:frame.Length * 1000.0) / $linkBps
            $spentMs = ((Get-Date) - $tFrame).TotalMilliseconds
            $sleepMs = [int]($needMs - $spentMs)
            if ($sleepMs -gt 0) {
                Start-Sleep -Milliseconds $sleepMs
                [System.Windows.Forms.Application]::DoEvents()
            }
            if (((Get-Date) - $tLog).TotalSeconds -ge 2) {
                $secs = [Math]::Max(0.001, ((Get-Date) - $tStart).TotalSeconds)
                $avgB = if ($n -gt 0) { $sentBytes / $n } else { 0 }
                $effKB = if ($sendMs -gt 1) { ($sentBytes / 1024.0) / ($sendMs / 1000.0) } else { 0 }
                Log ("连续抓屏: {0} 帧, {1:F1}s, {2:F1} fps, 平均 {3:N0} B/帧(当前 {4:N0})，墙钟 {5:N0} KB/s，实测发送 {6:N0} KB/s" -f $n, $secs, ($n / $secs), $avgB, $script:frame.Length, ($sentBytes / 1024.0 / $secs), $effKB)
                $tLog = Get-Date
            }
            # 链路实测（板子回送）：老固件收不到遥测，这里会一直是 0/0
            if (((Get-Date) - $script:tlmLogT).TotalSeconds -ge 1) {
                $ringB = if ($isUsb) { 768 } else { 1536 }
                Log ("链路: 积压峰值 {0} B (RX 环 {1})，溢出累计 {2} B，限速 {3:N0} B/s" -f `
                    $script:tlmPeak, $ringB, $script:tlmOvf, $linkBps)
                $script:tlmLogT = Get-Date
                $script:tlmPeak = 0
            }
            if ($gap -gt 0) {
                $t0 = Get-Date
                while ($script:playing -and ((Get-Date) - $t0).TotalMilliseconds -lt $gap) {
                    Start-Sleep -Milliseconds 10
                    [System.Windows.Forms.Application]::DoEvents()
                }
            }
        }
        Log ("连续抓屏结束: 共 {0} 帧" -f $n)
    } catch {
        Log ("连续抓屏中断: {0}" -f $_.Exception.Message)
    } finally {
        try {
            if ($sp) {
                if ($sp.IsOpen) { try { $sp.BaseStream.Flush() } catch { }; $sp.Close() }
                $sp.Dispose()
            }
        } catch { }
        $script:sp = $null
        $script:playing = $false
        $script:fastGrab = $false
        try {
            if (-not $form.IsDisposed -and $form.WindowState -eq 'Minimized') { $form.WindowState = 'Normal' }
            if (-not $form.IsDisposed) { $btnStop.Enabled = $false; $btnPlay.Enabled = $true }
            Set-Busy $false
        } catch { }
    }
}

function Grab-ScreenAndSend {
    # 连续抓屏内部会把 playing 置真（为了复用"停止"按钮），此时必须放行；
    # 手动点按钮时仍然禁止在播放中抓屏，避免和播放抢串口。
    if ($script:playing) { Log '抓屏: 播放中不能抓'; return }
    # 必须用物理分辨率算"全屏"默认值：DPI 不感知的进程里 Screen.Bounds 只有 1536x864,
    # 直接拿它会只抓到物理屏左上角一块。
    $sb = Get-ScreenRect
    $rx = 0; $ry = 0; $rw = $sb.Width; $rh = $sb.Height
    $txt = $txtRegion.Text.Trim()
    if ($txt) {
        $nums = @($txt -split ',' | ForEach-Object { if ($_ -match '^\d+$') { [int]$_ } else { 0 } })
        if ($nums.Count -ge 2) {
            $rx = $nums[0]; $ry = $nums[1]
            if ($nums.Count -ge 3 -and $nums[2] -gt 0) { $rw = $nums[2] } else { $rw = $sb.Width - $rx }
            if ($nums.Count -ge 4 -and $nums[3] -gt 0) { $rh = $nums[3] } else { $rh = $sb.Height - $ry }
        }
    }
    Grab-RegionAndSend -rx $rx -ry $ry -rw $rw -rh $rh
}

# 框选截图：冻结整屏 -> 拖一个矩形 -> 返回 Rectangle（Esc/右键取消返回 $null）
# 从可见窗口里选一个作为"跟随目标"

function Select-ScreenRect {
    # 框选也要物理像素：临时切 DPI 感知，选区窗口设成物理分辨率，鼠标坐标也就是物理坐标
    # 关键：先把本窗口藏起来，再拍"冻结画面"，否则框选时看到的那张图里工具还在，
    # 而且你照着它框的区域和真正抓到的内容会不一致。
    $hidSelf = $false
    if ($chkHideMe.Checked -and $form.Visible) {
        $form.Hide()
        $hidSelf = $true
        Start-Sleep -Milliseconds 150
        [System.Windows.Forms.Application]::DoEvents()
    }

    $hctxSel = if ('F103Dpi' -as [type]) { [F103Dpi]::PushAware() } else { [IntPtr]::Zero }
    $sb = if ('F103Dpi' -as [type]) { New-Object System.Drawing.Rectangle(0, 0, [F103Dpi]::ScreenW, [F103Dpi]::ScreenH) } else { [System.Windows.Forms.Screen]::PrimaryScreen.Bounds }

    $shot = New-Object System.Drawing.Bitmap($sb.Width, $sb.Height, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($shot)
    try {
        $g.CopyFromScreen(0, 0, 0, 0, (New-Object System.Drawing.Size($sb.Width, $sb.Height)))
    } catch {
        Log ("框选失败: {0}（屏幕被锁定时抓不了）" -f $_.Exception.Message)
        $g.Dispose(); $shot.Dispose(); return $null
    } finally { $g.Dispose() }

    # 双缓冲窗体：拖动框选时不再重绘整张背景，避免闪屏
    $selCls = if ('F103BufferedForm' -as [type]) { 'F103BufferedForm' } else { 'System.Windows.Forms.Form' }
    $sel = New-Object $selCls
    $sel.FormBorderStyle = 'None'
    $sel.StartPosition = 'Manual'
    $sel.Bounds = $sb
    $sel.TopMost = $true
    $sel.ShowInTaskbar = $false
    $sel.Cursor = [System.Windows.Forms.Cursors]::Cross

    $script:selStart = $null
    $script:selRect  = New-Object System.Drawing.Rectangle(0, 0, 0, 0)
    $script:selOk    = $false

    $sel.Add_Paint({
        param($s, $e)
        $e.Graphics.DrawImage($shot, 0, 0)
        $dark = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(150, 0, 0, 0))
        $e.Graphics.FillRectangle($dark, 0, 0, $shot.Width, $shot.Height)
        $dark.Dispose()
        if ($script:selRect.Width -gt 0 -and $script:selRect.Height -gt 0) {
            $e.Graphics.DrawImage($shot, $script:selRect, $script:selRect, [System.Drawing.GraphicsUnit]::Pixel)
            $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::Lime, 2)
            $e.Graphics.DrawRectangle($pen, $script:selRect)
            $pen.Dispose()
            $font = New-Object System.Drawing.Font('Consolas', 12)
            $label = "{0},{1}  {2}x{3}" -f $script:selRect.X, $script:selRect.Y, $script:selRect.Width, $script:selRect.Height
            $e.Graphics.DrawString($label, $font, [System.Drawing.Brushes]::Lime, ($script:selRect.X + 6), ($script:selRect.Y + 6))
            $font.Dispose()
        } else {
            $font = New-Object System.Drawing.Font('Microsoft YaHei', 15)
            $e.Graphics.DrawString('按住左键拖出要发送的区域，Esc 取消', $font, [System.Drawing.Brushes]::White, 60, 60)
            $font.Dispose()
        }
    })
    $sel.Add_MouseDown({
        param($s, $e)
        if ($e.Button -eq [System.Windows.Forms.MouseButtons]::Left) {
            $script:selStart = $e.Location
            $script:selRect = New-Object System.Drawing.Rectangle($e.X, $e.Y, 0, 0)
            $s.Invalidate()
        } elseif ($e.Button -eq [System.Windows.Forms.MouseButtons]::Right) {
            $script:selOk = $false
            $s.Close()
        }
    })
    $sel.Add_MouseMove({
        param($s, $e)
        if ($script:selStart) {
            $x1 = [Math]::Min($script:selStart.X, $e.X)
            $y1 = [Math]::Min($script:selStart.Y, $e.Y)
            $script:selRect = New-Object System.Drawing.Rectangle($x1, $y1, [Math]::Abs($e.X - $script:selStart.X), [Math]::Abs($e.Y - $script:selStart.Y))
            $s.Invalidate()
        }
    })
    $sel.Add_MouseUp({
        param($s, $e)
        if ($e.Button -eq [System.Windows.Forms.MouseButtons]::Left -and $script:selStart) {
            $script:selOk = ($script:selRect.Width -ge 4 -and $script:selRect.Height -ge 4)
            $s.Close()
        }
    })
    $sel.Add_KeyDown({
        param($s, $e)
        if ($e.KeyCode -eq [System.Windows.Forms.Keys]::Escape) { $script:selOk = $false; $s.Close() }
    })

    # 主窗口是置顶的，先让开，否则会盖住选区窗口
    $wasTop = $form.TopMost
    $form.TopMost = $false
    try { [void]$sel.ShowDialog() } finally {
        $form.TopMost = $wasTop
        $sel.Dispose()
        $shot.Dispose()
        if ('F103Dpi' -as [type] -and $hctxSel -ne [IntPtr]::Zero) { [F103Dpi]::PopAware($hctxSel) }
        if ($hidSelf -and -not $form.IsDisposed) { $form.Show(); $form.Activate() }
        if (-not $form.IsDisposed) { $form.Activate() }
    }

    if ($script:selOk) { return $script:selRect }
    return $null
}

function Show-FrameAt {
    param([int]$index)

    if (-not $script:srcImg) { return }

    if ($script:frameCount -gt 1 -and $script:gifDim) {
        [void]$script:srcImg.SelectActiveFrame($script:gifDim, $index)
    }

    $fit = Get-FitMode

    # 连续抓屏时预览每 3 帧刷一次：重建位图 + PictureBox 重绘 + Label 文本都在 UI 线程上
    $wantPv = $true
    if ($script:fastGrab) {
        $script:pvTick++
        $wantPv = (($script:pvTick % 3) -eq 0)
    }

    if ($wantPv) {
        if ($script:pvBmp)   { $script:pvBmp.Dispose();   $script:pvBmp = $null }
        $pic.Image = $null
    }
    if ($script:convBmp) { $script:convBmp.Dispose(); $script:convBmp = $null }

    if ($chkRotate.Checked) {
        # 横屏：先按 160x128 横向排版，再整体顺时针转 90° 放进 128x160 画布。
        # 设备侧着拿看到的就是正的横屏画面，而且不裁切内容。
        $tmp = New-ConvertedBitmap -img $script:srcImg -fit $fit -TW $H -TH $W
        $script:convBmp = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $gr = [System.Drawing.Graphics]::FromImage($script:convBmp)
        $gr.Clear([System.Drawing.Color]::Black)
        $gr.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
        $gr.TranslateTransform($W, 0)
        $gr.RotateTransform(90)
        $gr.DrawImage($tmp, 0, 0, $H, $W)
        $gr.Dispose()
        $tmp.Dispose()
    } else {
        $script:convBmp = New-ConvertedBitmap -img $script:srcImg -fit $fit
    }
    if ($script:lowResW -gt 0 -and $script:lowResW -lt $W) {

        # 降分辨率再最近邻放大：画面变"块状"，但相邻像素重复 -> RLE 更省字节
        $sw = $script:lowResW
        $sh = [int]($sw * $H / $W)
        if ($sh -lt 1) { $sh = 1 }
        $small = New-Object System.Drawing.Bitmap($sw, $sh, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $gs = [System.Drawing.Graphics]::FromImage($small)
        $gs.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $gs.DrawImage($script:convBmp, (New-Object System.Drawing.Rectangle(0, 0, $sw, $sh)))
        $gs.Dispose()
        $big = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $gb = [System.Drawing.Graphics]::FromImage($big)
        $gb.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
        $gb.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
        $gb.DrawImage($small, (New-Object System.Drawing.Rectangle(0, 0, $W, $H)))
        $gb.Dispose()
        $small.Dispose()
        $script:convBmp.Dispose()
        $script:convBmp = $big
    }
    $gains          = Get-ColorGain
    $script:frame   = Get-FrameBytes -bmp $script:convBmp -compress $chkCompress.Checked -levels $script:frameLevels `
                                    -rGain $gains[0] -bGain $gains[1] -gamma $gains[2] -bright $gains[3]
    if ($wantPv) {
        $script:pvBmp   = New-PreviewBitmap -bmp $script:convBmp -scale $SCALE
        $pic.Image = $script:pvBmp

        $lblInfo.Text = ("源 {0}x{1}   缩放 {2}`r`n帧 {3}/{4}   字节 {5}" -f `
            $script:srcImg.Width, $script:srcImg.Height, $fit,
            ($index + 1), $script:frameCount, $script:frame.Length)
    }

    if ($script:playing) {
        $btnSend.Enabled = $false
    } else {
        $btnSend.Enabled = $true
        $btnSave.Enabled = $true
    }
}

function Get-Ffmpeg {
    $c = Get-Command ffmpeg -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    foreach ($p in @('D:\FormatFactory\ffmpeg.exe', 'C:\ffmpeg\bin\ffmpeg.exe', "$env:USERPROFILE\ffmpeg\bin\ffmpeg.exe")) {
        if (Test-Path -LiteralPath $p) { return $p }
    }
    return ''
}

# 只读文件头判断真实格式和是否动图（GDI+ 不认的格式要靠它兜底）
function Get-ImageInfo {
    param([string]$path)

    $res = @{ kind = 'other'; animated = $false; frames = 1 }

    try {
        $fs = [System.IO.File]::OpenRead($path)
        try {
            $len = [int][Math]::Min([int64]$fs.Length, 2MB)
            $buf = New-Object byte[] $len
            [void]$fs.Read($buf, 0, $len)
        } finally { $fs.Close() }
    } catch {
        return $res
    }

    if ($len -ge 14 -and $buf[0] -eq 0x47 -and $buf[1] -eq 0x49 -and $buf[2] -eq 0x46) {
        $res.kind = 'gif'
        $packed = $buf[10]
        $p = 13
        if ($packed -band 0x80) {
            $p += 3 * [int][Math]::Pow(2, ($packed -band 7) + 1)
        }
        $frames = 0
        while ($p -lt $len) {
            $b = $buf[$p]
            if ($b -eq 0x3B) { break }
            elseif ($b -eq 0x21) {
                $p += 2
                while ($p -lt $len -and $buf[$p] -ne 0) { $p += 1 + $buf[$p] }
                $p += 1
            }
            elseif ($b -eq 0x2C) {
                $frames++
                if ($p + 9 -ge $len) { break }
                $ip = $buf[$p + 9]
                $p += 10
                if ($ip -band 0x80) { $p += 3 * [int][Math]::Pow(2, ($ip -band 7) + 1) }
                $p += 1
                while ($p -lt $len -and $buf[$p] -ne 0) { $p += 1 + $buf[$p] }
                $p += 1
            } else { break }
        }
        $res.frames = [Math]::Max(1, $frames)
        $res.animated = ($frames -gt 1)
    }
    elseif ($len -ge 8 -and $buf[0] -eq 0x89 -and $buf[1] -eq 0x50 -and $buf[2] -eq 0x4E -and $buf[3] -eq 0x47) {
        $res.kind = 'png'
        for ($i = 8; $i -lt $len - 4; $i++) {
            if ($buf[$i] -eq 0x49 -and $buf[$i+1] -eq 0x44 -and $buf[$i+2] -eq 0x41 -and $buf[$i+3] -eq 0x54) { break }  # IDAT 前
            if ($buf[$i] -eq 0x61 -and $buf[$i+1] -eq 0x63 -and $buf[$i+2] -eq 0x54 -and $buf[$i+3] -eq 0x4C) {
                $res.animated = $true
                break
            }
        }
    }
    elseif ($len -ge 16 -and $buf[0] -eq 0x52 -and $buf[1] -eq 0x49 -and $buf[2] -eq 0x46 -and $buf[3] -eq 0x46 -and
            $buf[8] -eq 0x57 -and $buf[9] -eq 0x45 -and $buf[10] -eq 0x42 -and $buf[11] -eq 0x50) {
        $res.kind = 'webp'
        $scan = [Math]::Min($len, 1024)
        for ($i = 12; $i -lt $scan - 4; $i++) {
            if ($buf[$i] -eq 0x41 -and $buf[$i+1] -eq 0x4E -and $buf[$i+2] -eq 0x49 -and $buf[$i+3] -eq 0x4D) {
                $res.animated = $true
                break
            }
        }
    }
    return $res
}

function Convert-ToGif {
    param([string]$src, [string]$dst, [string]$kind = 'image', [int]$fps = 2)

    $ff = Get-Ffmpeg
    if (-not $ff) { return $false }

    if (Test-Path -LiteralPath $dst) { Remove-Item -LiteralPath $dst -Force -ErrorAction SilentlyContinue }

    if ($kind -eq 'video') {
        # 视频：截前 15 秒、按 fps 抽帧、缩放到 128x160 居中补黑边、去音轨
        $vf = "fps=$fps,scale=128:160:force_original_aspect_ratio=decrease,pad=128:160:(ow-iw)/2:(oh-ih)/2:color=black"
        $ffArgs = @('-y', '-loglevel', 'error', '-t', '15', '-i', $src, '-an', '-vf', $vf, '-loop', '0', $dst)
    } else {
        $ffArgs = @('-y', '-loglevel', 'error', '-i', $src, '-loop', '0', $dst)
    }

    $proc = Start-Process -FilePath $ff -ArgumentList $ffArgs -PassThru -WindowStyle Hidden
    while (-not $proc.HasExited) {
        Start-Sleep -Milliseconds 50
        [System.Windows.Forms.Application]::DoEvents()
    }
    return ($proc.ExitCode -eq 0 -and (Test-Path -LiteralPath $dst))
}

function Load-ImageFile {
    param([string]$path)

    $info = Get-ImageInfo $path
    Log ("格式: {0}, 动图: {1}, 检测帧数: {2}" -f $info.kind, $info.animated, $info.frames)

    $img = $null
    try {
        $img = [System.Drawing.Image]::FromFile($path)
    } catch {
        $img = $null
    }

    # GDI+ 打不开（例如 WebP），或者明明是多帧却只解出 1 帧：用 ffmpeg 转成 GIF 再加载
    $needFallback = $false
    if (-not $img) {
        $needFallback = $info.animated -or ($info.kind -eq 'webp')
    } else {
        try {
            if ($img.FrameDimensionsList.Count -gt 0) {
                $dim = New-Object System.Drawing.Imaging.FrameDimension($img.FrameDimensionsList[0])
                if ($info.animated -and $img.GetFrameCount($dim) -le 1) { $needFallback = $true }
            }
        } catch { }
    }

    if ($needFallback) {
        $tmp = Join-Path $env:TEMP 'img2lcd_anim.gif'
        if ($img) { $img.Dispose(); $img = $null }
        if (Convert-ToGif $path $tmp) {
            Log ("已用 ffmpeg 转成 GIF: {0}" -f $tmp)
            try { $img = [System.Drawing.Image]::FromFile($tmp) } catch { $img = $null }
        } else {
            Log ("这是 {0} 动图，系统绘图库不支持，也没找到可用的 ffmpeg；请另存为 GIF 再试。" -f $info.kind)
            return
        }
    }

    if (-not $img) {
        Log ("打不开这个文件（格式不支持或已损坏）")
        return
    }

    if ($script:srcImg) { $script:srcImg.Dispose() }
    $script:srcImg = $img
    $script:gifDim = $null
    $script:frameCount = 1
    $script:frameDelays = @()

    try {
        if ($img.FrameDimensionsList.Count -gt 0) {
            $script:gifDim = New-Object System.Drawing.Imaging.FrameDimension($img.FrameDimensionsList[0])
            $script:frameCount = $img.GetFrameCount($script:gifDim)
        }
    } catch {
        $script:frameCount = 1
    }

    if ($script:frameCount -gt 1) {
        $delays = New-Object 'System.Collections.Generic.List[int]'
        try {
            $prop = $img.GetPropertyItem(0x5100)
            for ($i = 0; $i -lt $script:frameCount; $i++) {
                $v = [BitConverter]::ToInt32($prop.Value, $i * 4)
                if ($v -le 0) { $v = 10 }
                [void]$delays.Add($v * 10)
            }
        } catch {
            for ($i = 0; $i -lt $script:frameCount; $i++) { [void]$delays.Add(100) }
        }
        $script:frameDelays = $delays.ToArray()
        $lblAnim.Text = "动图：{0} 帧" -f $script:frameCount
    } else {
        $script:frameDelays = @(0)
        $lblAnim.Text = '静态图'
    }

    $lblPath.Text = $path
    Show-FrameAt 0
    $btnPlay.Enabled = $true
    Log ("载入: {0} ({1}x{2}, {3} 帧)" -f (Split-Path $path -Leaf), $img.Width, $img.Height, $script:frameCount)
}

function Get-BaudRate {
    # 下拉档位：取当前选中的那一项，没选就用默认 2000000
    if ($cmbBaud.SelectedItem) {
        return [int]$cmbBaud.SelectedItem
    }
    return 2000000
}

function Open-Port {
    param([string]$portName, [int]$baudRate)

    $sp = New-Object System.IO.Ports.SerialPort($portName, $baudRate, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
    # 单次 Write 会阻塞 UI 线程；256B 一块在 921600 下只要 ~3ms，
    # 所以 1s 足够宽松，又能保证驱动真卡住时窗口最多僵 1s 就抛错收尾。
    $sp.WriteTimeout = 1000
    $sp.Open()
    Start-Sleep -Milliseconds 100
    return $sp
}

function Send-Bytes {
    param($sp, [byte[]]$bytes, [int]$baudRate, [switch]$NoDrain, [switch]$Cancellable, [int]$LinkBps = 0, $DrainPort = $null)

    # 用重叠 I/O（WriteAsync）发送，等待期间 DoEvents + Sleep(0) 让出时间片。
    # 同步 $sp.Write 会让 UI 线程卡在驱动调用里（实测单次最长 ~45ms），
    # 窗口最小化/被切走后消息队列泵不动，就会出现"拉不回来"。
    # 实测三种写法（COM8 @2M 连续发 8850B 帧、2 秒）：
    #   同步 Write      22.0 fps   UI 最大停顿 45.4ms
    #   WriteAsync 自旋 22.1 fps   UI 最大停顿 25.6ms
    #   WriteAsync+Sleep(1) 16.1 fps（粒度害的，不要用）
    #   WriteAsync+Sleep(0) 22.2 fps  UI 最大停顿 30.4ms  <- 采用这个
    # USB 直连（LinkBps>0）：整帧一次 Write。实测每 4KB 一次 WriteAsync 会被
    # usbser 的完成延迟卡住（19KB 帧只跑到 290 KB/s），而整帧写能让驱动把几十个
    # 64B 包排进管道（台架实测 440 KB/s）。串口仍按 4096 分块，节奏是原来调好的。
    $chunk = if ($LinkBps -gt 0) { [Math]::Max(4096, $bytes.Length) } else { 4096 }
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    # 关键：即使收到停止信号，也必须把这一帧完整发完。
    # 以前在帧中间就 return，板子会停在'这一帧还差 N 个像素'的状态，
    # 之后所有字节都被当成残留帧的像素吃掉 -> 表现为'发送成功但屏不动'，
    # 要等一帧更大的数据把残留填满，它才会自己恢复。
    for ($off = 0; $off -lt $bytes.Length; $off += $chunk) {
        $n = [Math]::Min($chunk, $bytes.Length - $off)
        $sw.Restart()

        # 非阻塞写入；等待期间持续泵消息，UI 不会被串口卡住
        $task = $sp.BaseStream.WriteAsync($bytes, $off, $n)
        while (-not $task.IsCompleted) {
            [System.Windows.Forms.Application]::DoEvents()
            [System.Threading.Thread]::Sleep(0)
            # 停播时也把当前块（乃至整帧）发完，不让板子停在半帧状态
            if ($sw.ElapsedMilliseconds -gt 1500) {
                throw (New-Object System.TimeoutException('串口写入超过 1500ms 未完成（驱动/USB 卡住）'))
            }
        }
        $sw.Stop()

        if ($task.IsFaulted) { throw $task.Exception.GetBaseException() }

        # 一块正常只要几 ms；超过 60ms 说明驱动/USB 卡了，记下来
        # （必须在抽摄像头数据之前统计，否则会把"抽数据"的时间算进"写"里）
        if ($sw.ElapsedMilliseconds -ge 60) {
            Log ("slow write: {0} ms for {1} B at offset {2} (frame {3} B)" -f `
                $sw.ElapsedMilliseconds, $n, $off, $bytes.Length)
        }

        # 摄像头与显示是同一个 CDC 时（摄像头口 = 显示口），发送这一帧会占满整条
        # 链路：分块之间把摄像头口的数据抽走，探针才不会因为 CDC 缓冲满而停发。
        if ($DrainPort -and (Get-Command Receive-CameraPending -ErrorAction SilentlyContinue)) {
            [void](Receive-CameraPending $DrainPort 4)
        }
        if (-not $form.IsDisposed) {
            $progress.Value = [int](100 * ($off + $n) / $bytes.Length)
        }
    }
    [System.Windows.Forms.Application]::DoEvents()
    # 播放路径(-NoDrain)不要每帧 Flush()：
    # SerialPort.BaseStream.Flush() 会等发送缓冲清空，等于把整整一帧的线路时间
    # 再串行等一遍 -> 每帧变成"线路时间 + 其它开销"，两者无法重叠。
    # 日志实测 1.5M 一帧 78.7ms（线路只需 60.6ms），差的 18ms 就是这个。
    if (-not $NoDrain) {
        $sp.BaseStream.Flush()
    }
    if ($Cancellable -and -not $script:playing) { return }

    if (-not $NoDrain) {
        # USB 直连按实测字节率算排空时间；串口仍按 10 bit/字节 折算
        $tmp = if ($LinkBps -gt 0) { $bytes.Length * 1000.0 / $LinkBps } else { $bytes.Length * 10.0 * 1000 / $baudRate }
        $waitMs = [int]$tmp + 900
        $t0 = Get-Date
        while (((Get-Date) - $t0).TotalMilliseconds -lt $waitMs) {
            Start-Sleep -Milliseconds 50
            [System.Windows.Forms.Application]::DoEvents()
        }
        if (-not $form.IsDisposed) { $progress.Value = 100 }
    }
}
function Set-Busy {
    param([bool]$busy)

    if ($form.IsDisposed) { return }
    $btnPick.Enabled = -not $busy
    # 播放用的是开播前的预编码缓存，播到一半改补偿系数不会生效，索性禁掉
$grpColor.Enabled = $true   # 播放/抓屏期间也允许调色彩，改了会自动重新编码
    if ($busy) {
        $btnSend.Enabled = $false
        $btnSave.Enabled = $false
    } else {
        $btnSend.Enabled = ($null -ne $script:frame)
        $btnSave.Enabled = ($null -ne $script:frame)
    }
}

# ---------------- 事件 ----------------

$btnPick.Add_Click({
    $dlg = New-Object System.Windows.Forms.OpenFileDialog
    $dlg.Filter = '图片/动图|*.png;*.jpg;*.jpeg;*.bmp;*.gif|所有文件|*.*'
    $wasTop = $form.TopMost
    $form.TopMost = $false
    try { $r = $dlg.ShowDialog($form) } finally { $form.TopMost = $wasTop }
    if ($r -eq 'OK') { Load-ImageFile $dlg.FileName }
})

$btnRefresh.Add_Click({
    Refresh-Ports
    Log ('串口: ' + (([System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object) -join ', '))
})

$rbFit.Add_CheckedChanged({ if (-not $script:playing) { Show-FrameAt 0 } })
$rbFill.Add_CheckedChanged({ if (-not $script:playing) { Show-FrameAt 0 } })
$rbStretch.Add_CheckedChanged({ if (-not $script:playing) { Show-FrameAt 0 } })

function Send-CurrentFrame {
    param([switch]$Force)

    if (-not $script:frame) { return }

    # 单帧图片：把 2(RGB332) 改成 3（静态图标记），板子 hold_forever=1，
    # 不会在 5 秒空闲后被清成默认提示画面。真彩色 v1 帧固件里本来就 hold，
    # 连续抓屏的第一帧由 Start-ContinuousCapture 自己处理，这里只管单发图片。
    if ($script:frame.Length -ge 4 -and [char]$script:frame[2] -eq '2' -and -not $script:playing) {
        $script:frame[2] = [byte][char]'3'
    }

    # 图块帧（'4'）单发时用 color 字节 bit7 打"静态"标记：板子保持画面，不被空闲清屏。
    if ($script:frame.Length -ge 4 -and [char]$script:frame[2] -eq '4' -and -not $script:playing) {
        $script:frame[3] = [byte]($script:frame[3] -bor 0x80)
    }
    if (-not $cmbPort.SelectedItem) {
        Log '提示: 请选择串口'; return
    }

    $portName = [string]$cmbPort.SelectedItem
    $baudRate = Get-BaudRate
    # 兜底：下拉框改档时已经发过命令，这里防止中途失同步（板子被复位等）
    [void](Sync-BoardBaud -Quiet)
    Set-Busy $true
    $sp = $null
    try {
        # 发帧前把帧头/结构打出来：抓屏帧和图片帧到底有没有区别，一看就知道
        if ($script:frame.Length -ge 8) {
            $fv = [char]$script:frame[2]; $fm = $script:frame[3]
            $fw = [int]$script:frame[4] -bor ([int]$script:frame[5] -shl 8)
            $fh = [int]$script:frame[6] -bor ([int]$script:frame[7] -shl 8)
            # 保险：帧头尺寸必须等于面板尺寸，否则固件会整帧丢弃（曾因参数名覆盖 $W/$H 踩过）
            # 例外：'4' 图块帧的第 4~7 字节是 图块数/长度/序号，不是宽高，不能按整帧校验。
            if ($fv -ne '4' -and (($fw -ne $W) -or ($fh -ne $H))) {
                Log ("拒绝发送: 帧头尺寸 {0}x{1} 与面板 {2}x{3} 不符（固件会丢弃整帧）" -f $fw, $fh, $W, $H)
                return
            }
            $info = ''
            if ($fv -eq '2' -and $fm -eq 1) {
                $pp = 8; $px = 0; $runs = 0; $zeroRuns = 0
                while ($pp + 1 -lt $script:frame.Length) {
                    $r = [int]$script:frame[$pp]; $px += $r; $runs++
                    if ($r -eq 0) { $zeroRuns++ }
                    $pp += 2
                }
                $info = ("runs={0} px={1} 期望={2} 零长run={3}" -f $runs, $px, ($fw * $fh), $zeroRuns)
            }
            Log ("帧头: {0} -> v{1} mode={2} {3}x{4} {5} B {6}" -f `
                (($script:frame[0..7] | ForEach-Object { $_.ToString('X2') }) -join ' '), $fv, $fm, $fw, $fh, $script:frame.Length, $info)
        }
        # 安全帧大小按链路缩放：USB 直连比 2 Mbps 串口宽得多，20 KB 的基准不再适用
        $isUsb = Test-UsbCdcPort $portName
        $linkBps = Get-LinkBytesPerSec $portName
        $limitWarn = [int]($script:cfg.SafeFrameBase * $linkBps / [double]$script:cfg.LinkBytesPerSec)
        $tag = if ($isUsb) { ' (USB CDC 直连)' } else { '' }
        if ($script:hasSender -and -not $script:useLegacySend) {
            # 打包版：串口读写全在 C# 后台线程，UI 线程不碰端口
            if (-not [F103Port]::Start($portName, $baudRate, 1000)) {
                throw ("打开串口失败: " + [F103Port]::LastError)
            }
            Log ("发送 {0} 字节 -> {1} @ {2}{3}" -f $script:frame.Length, $portName, $baudRate, $tag)
            if ($script:frame.Length -gt $limitWarn) {
                Log ("警告: 帧 {0} B 超过安全上限约 {1} B，板子可能收不全" -f $script:frame.Length, $limitWarn)
            }
            $jag = New-Object 'byte[][]' 1
            $jag[0] = [byte[]]$script:frame
            # USB 直连不限速：CDC 的 NAK 反压保证不丢字节
            $rateCap = if ($isUsb) { 0 } else { [int]($baudRate * $script:cfg.DrainRatio) }
            [F103Port]::Play($jag, 0, $false, $rateCap)
            $t0 = Get-Date
            while (-not $form.IsDisposed -and [F103Port]::Playing -and
                   ((Get-Date) - $t0).TotalMilliseconds -lt $script:cfg.SendTimeoutMs) {
                [System.Windows.Forms.Application]::DoEvents()
                Start-Sleep -Milliseconds 5
            }
            if ([F103Port]::Playing) { throw '发送超时（5s 未完成）' }
            $sErr = [F103Port]::LastError
            if ($sErr) { throw $sErr }
            Log '发送完成'
        } else {
            # 直接跑脚本（没有 F103Port）时的旧路径
            $sp = Open-Port $portName $baudRate
            $script:sp = $sp
            Log ("发送 {0} 字节 -> {1} @ {2}{3}" -f $script:frame.Length, $portName, $baudRate, $tag)
            if ($script:frame.Length -gt $limitWarn) {
                Log ("警告: 帧 {0} B 超过安全上限约 {1} B，板子可能收不全" -f $script:frame.Length, $limitWarn)
            }
            Send-Bytes -sp $sp -bytes $script:frame -baudRate $baudRate -LinkBps $(if ($isUsb) { $linkBps } else { 0 })
            Log '发送完成'
        }
    } catch {
        Log ("发送失败: {0}" -f $_.Exception.Message)
    } finally {
        try { if ($script:hasSender -and -not $script:useLegacySend) { [F103Port]::Stop() } } catch { }
        try {
            if ($sp) {
                if ($sp.IsOpen) { $sp.Close() }
                $sp.Dispose()
            }
        } catch {
            Write-Host ("[close port] " + $_.Exception.Message)
        }
        $script:sp = $null
        Set-Busy $false
    }
}

$btnSend.Add_Click({ Send-CurrentFrame })

# 打包版的播放：编码在 UI 线程做（一次性预编码），发送交给 C# 后台线程。
# UI 线程只做 DoEvents 轮询 + 偶尔重画预览，CPU 占用很低。
function Play-WithSender {
    param([string]$portName, [int]$baudRate, [int]$gap)

    $tStart = Get-Date
    $tLog = Get-Date

    Log ("播放开始: {0} 帧, 间隔 {1} ms, {2} @ {3}（后台线程发送）" -f `
        $script:frameCount, $gap, $portName, $baudRate)

    # 播放前把整段序列编码一次并缓存：GDI+ 渲染 + RGB332/RLE 编码是每帧最贵的一步
    if ($script:frameCount -gt 1) {
        Log ("pre-encoding {0} frames ..." -f $script:frameCount)
        $playBytes = New-Object 'object[]' $script:frameCount
        for ($k = 0; $k -lt $script:frameCount; $k++) {
            if ($form.IsDisposed) { break }
            Show-FrameAt $k
            $playBytes[$k] = $script:frame
        }
        $tot = 0
        foreach ($b in $playBytes) { if ($b) { $tot += $b.Length } }
        Log ("pre-encode done: {0} frames, {1} bytes" -f $script:frameCount, $tot)
        $script:encSig = '{0}|{1}|{2}|{3}|{4}|{5}' -f $tbR.Value, $tbB.Value, $tbG.Value, $tbBright.Value, $chkDither.Checked, $chkTrueColor.Checked
    } else {
        $playBytes = @($script:frame)
    }

    if (-not [F103Port]::Start($portName, $baudRate, 1000)) {
        throw ("打开串口失败: " + [F103Port]::LastError)
    }

    $jag = New-Object 'byte[][]' $script:frameCount
    for ($k = 0; $k -lt $script:frameCount; $k++) { $jag[$k] = [byte[]]$playBytes[$k] }
    $looping = [bool]$chkLoop.Checked

    # 链路理论上限：平均帧大小 * 10bit / 波特率。用来区分"工具慢"还是"链路/板子受限"。
    $sumB = 0
    for ($k = 0; $k -lt $script:frameCount; $k++) { if ($jag[$k]) { $sumB += $jag[$k].Length } }
    $avgB = if ($script:frameCount -gt 0) { $sumB / $script:frameCount } else { 0 }
    $isUsb = Test-UsbCdcPort $portName
    $linkBps = Get-LinkBytesPerSec $portName
    $wireMs = if ($linkBps -gt 0) { $avgB * 1000.0 / $linkBps } else { 0 }
    $theoFps = if (($wireMs + $gap) -gt 0) { 1000.0 / ($wireMs + $gap) } else { 0 }
    Log ("链路预算: 平均 {0:N0} B/帧, 线路 {1:N1} ms, 理论上限 ~{2:N1} fps @ {3}{4}" -f `
        $avgB, $wireMs, $theoFps, $baudRate, $(if ($isUsb) { ' (USB CDC 直连)' } else { '' }))

    # 限速：串口整速推送会让板子 RX 溢出（花屏），按波特率 * DrainRatio 给字节率上限；
    # USB 直连下板子用 CDC NAK 反压，不会丢字节（实测积压 0 / 溢出 0），不需要限速，
    # 限速反而把 300 KB/s 的链路压回 150 KB/s。rateCap = 0 表示整帧一次写出。
    $rateCap = if ($isUsb) { 0 } else { [int]($baudRate * $script:cfg.DrainRatio) }
    if ($isUsb) {
        Log '后台发送: USB CDC 直连，不限速（板子 NAK 反压不丢字节）'
    } else {
        Log ("后台发送限速: {0:N0} B/s（约 {1:N1} KB/s）" -f $rateCap, ($rateCap / 1024.0))
    }
    [F103Port]::Play($jag, $gap, $looping, $rateCap)

    $lastSent = -1
    $lastPreview = Get-Date
    while ($script:playing -and -not $form.IsDisposed -and [F103Port]::Playing) {
        [System.Windows.Forms.Application]::DoEvents()
        Start-Sleep -Milliseconds 40

        $sent = [F103Port]::FramesSent
        if ($sent -ne $lastSent) {
            $lastSent = $sent
            $den = [Math]::Max(1, $script:frameCount)
            if (-not $form.IsDisposed) {
                $pct = if ($looping) { 100.0 * ($sent % $den) / $den } else { 100.0 * $sent / $den }
                $progress.Value = [int][Math]::Min(100, [Math]::Max(0, $pct))
            }
            # 预览每 400ms 跟一次（每帧重画太费 GDI+）
            if (((Get-Date) - $lastPreview).TotalMilliseconds -ge 400) {
                Show-FrameAt ([int]($sent % $den))
                $lastPreview = Get-Date
            }
        }
        if (((Get-Date) - $tLog).TotalSeconds -ge 2) {
            $secs = [Math]::Max(0.001, ((Get-Date) - $tStart).TotalSeconds)
            Log ("playing: {0} frames, {1:F1}s, {2:F1} fps (链路理论上限 ~{3:F1} fps)" -f $sent, $secs, ($sent / $secs), $theoFps)
            $tLog = Get-Date
        }
        $err = [F103Port]::LastError
        if ($err) { throw $err }
    }

    $secs = [Math]::Max(0.001, ((Get-Date) - $tStart).TotalSeconds)
    $n = [F103Port]::FramesSent
    Log ("播放结束: 共 {0} 帧, {1:F1}s, {2:F1} fps" -f $n, $secs, ($n / $secs))
}

$btnPlay.Add_Click({
    if (-not $script:srcImg) { return }
    if (-not $cmbPort.SelectedItem) {
        Log '提示: 请选择串口'; return
    }

    $portName = [string]$cmbPort.SelectedItem
    $baudRate = Get-BaudRate
    $gap = 0
    [void][int]::TryParse($txtGap.Text, [ref]$gap)

    # 兜底：下拉框改档时已经发过命令，这里防止中途失同步（板子被复位等）
    [void](Sync-BoardBaud -Quiet)

    $script:playing = $true
    Set-Busy $true
    $btnPlay.Enabled = $false
    $btnStop.Enabled = $true

    # 打包版（dist\f103_tool.exe 里有 F103Port）：走后台线程发送，UI 完全不碰串口
    if ($script:hasSender -and -not $script:useLegacySend) {
        try {
            Play-WithSender -portName $portName -baudRate $baudRate -gap $gap
        } catch {
            Log ("播放中断: {0}" -f $_.Exception.Message)
        } finally {
            try { [F103Port]::Stop() } catch { }
            $script:playing = $false
            try {
                if (-not $form.IsDisposed) {
                    $btnStop.Enabled = $false
                    $btnPlay.Enabled = $true
                }
                Set-Busy $false
            } catch { }
        }
        return
    }

    $sp = $null
    try {
        $sp = Open-Port $portName $baudRate
        $script:sp = $sp
        Log ("播放开始: {0} 帧, 间隔 {1} ms, {2} @ {3}" -f `
            $script:frameCount, $gap, $portName, $baudRate)

        $i = 0
        $sent = 0
        $tStart = Get-Date
        $tLog = Get-Date

        # 播放前把整段序列编码一次并缓存：GDI+ 渲染 + RGB332/RLE 编码是每帧最贵的一步
        # （约 30ms），以前每帧都重做 -> 1.5M/2M 下工具自己成了瓶颈：
        # 日志实测 1.5M 只有 11.4fps（链路能供 17fps）、2M 只有 13.4fps（能供 22fps）。
        if ($script:frameCount -gt 1) {
            Log ("pre-encoding {0} frames ..." -f $script:frameCount)
            $playBytes = New-Object 'object[]' $script:frameCount
            for ($k = 0; $k -lt $script:frameCount; $k++) {
                if ($form.IsDisposed) { break }
                Show-FrameAt $k
                $playBytes[$k] = $script:frame
            }
            $tot = 0
            foreach ($b in $playBytes) { if ($b) { $tot += $b.Length } }
            Log ("pre-encode done: {0} frames, {1} bytes" -f $script:frameCount, $tot)
        } else {
            $playBytes = @($script:frame)
        }

        while ($script:playing) {
            # 窗口在播放中被关掉后不要再碰任何控件
            # 色彩/画质参数变了就立刻重新编码（播放中可调）
            $sigNow = '{0}|{1}|{2}|{3}|{4}|{5}' -f $tbR.Value, $tbB.Value, $tbG.Value, $tbBright.Value, $chkDither.Checked, $chkTrueColor.Checked
            if ($sigNow -ne $script:encSig) {
                $script:encSig = $sigNow
                for ($k2 = 0; $k2 -lt $script:frameCount; $k2++) {
                    if ($form.IsDisposed) { break }
                    Show-FrameAt $k2
                    $playBytes[$k2] = $script:frame
                }
                Log '色彩/画质参数变化 -> 已重新编码当前动图'
            }

            if ($form.IsDisposed) { break }

            # 预览每 8 帧重画一次就够（每帧 GDI+ 渲染 ~5ms，播放时没必要）；
            # 发送一律用预编码缓存
            if ($playBytes[$i]) {
                if (($sent % 8) -eq 0) { Show-FrameAt $i }
                $script:frame = $playBytes[$i]
            } else {
                Show-FrameAt $i
            }
            Send-Bytes -sp $sp -bytes $script:frame -baudRate $baudRate -NoDrain -Cancellable
            if (-not $script:playing) { break }

            # 默认按链路最高速度播放（GIF 自带延时通常比串口慢，忽略它；要限速用“帧间隔”）
            $waitMs = $gap

            $t0 = Get-Date
            while ($script:playing -and ((Get-Date) - $t0).TotalMilliseconds -lt $waitMs) {
                Start-Sleep -Milliseconds 20
                [System.Windows.Forms.Application]::DoEvents()
            }

            $sent++
            # 每 2 秒一行心跳：随时能看出工具还活着、发了多少帧、实际多少 fps
            if (((Get-Date) - $tLog).TotalSeconds -ge 2) {
                $secs = ((Get-Date) - $tStart).TotalSeconds
                Log ("playing: {0} frames, {1:F1}s, {2:F1} fps (stop / close window to break)" -f `
                    $sent, $secs, ($sent / [Math]::Max(0.001, $secs)))
                $tLog = Get-Date
            }

            $i++
            if ($i -ge $script:frameCount) {
                if ($chkLoop.Checked) {
                    $i = 0
                } else {
                    break
                }
            }
        }
        Log ("播放结束: 共 {0} 帧, {1:F1}s" -f $sent, ((Get-Date) - $tStart).TotalSeconds)
        try { $sp.BaseStream.Flush() } catch { }   # 最后一帧送完再走
    } catch {
        # 不要用 MessageBox：主窗口置顶，模态框会被盖住 -> 窗口关不掉
        Log ("播放中断: {0}" -f $_.Exception.Message)
        if ($_.Exception -is [System.TimeoutException]) {
            Log '提示: 串口写入超时(驱动/线缆卡住)。可重新插拔 USB 或降低波特率后重试'
        }
    } finally {
        # finally 里绝不能再抛异常，否则会变成 WinForms 未处理异常弹模态框
        try {
            if ($sp) {
                if ($sp.IsOpen) { $sp.Close() }
                $sp.Dispose()
            }
        } catch {
            Write-Host ("[close port] " + $_.Exception.Message)
        }
        $script:sp = $null
        $script:playing = $false
        try {
            if (-not $form.IsDisposed) {
                $btnStop.Enabled = $false
                $btnPlay.Enabled = $true
            }
            Set-Busy $false
        } catch { }
    }
})

$btnStop.Add_Click({
    $script:playing = $false
    try { if ($script:hasSender -and -not $script:useLegacySend) { [F103Port]::StopPlay() } } catch { }
    Log '停止请求...'
})

$btnSave.Add_Click({
    if (-not $script:frame) { return }
    $dlg = New-Object System.Windows.Forms.SaveFileDialog
    $dlg.Filter = '帧文件|*.bin|所有文件|*.*'
    $dlg.FileName = 'frame.bin'
    $wasTop = $form.TopMost
    $form.TopMost = $false
    try { $r = $dlg.ShowDialog($form) } finally { $form.TopMost = $wasTop }
    if ($r -eq 'OK') {
        [System.IO.File]::WriteAllBytes($dlg.FileName, $script:frame)
        Log ("已保存: {0}" -f $dlg.FileName)
    }
})

$form.Add_DragEnter({
    if ($_.Data.GetDataPresent([System.Windows.Forms.DataFormats]::FileDrop)) {
        $_.Effect = [System.Windows.Forms.DragDropEffects]::Copy
    }
})
$pic.Add_DragEnter({
    if ($_.Data.GetDataPresent([System.Windows.Forms.DataFormats]::FileDrop)) {
        $_.Effect = [System.Windows.Forms.DragDropEffects]::Copy
    }
})
$form.Add_DragDrop({
    $files = $_.Data.GetData([System.Windows.Forms.DataFormats]::FileDrop)
    if ($files -and $files.Count -gt 0) { Load-ImageFile $files[0] }
})
$pic.Add_DragDrop({
    $files = $_.Data.GetData([System.Windows.Forms.DataFormats]::FileDrop)
    if ($files -and $files.Count -gt 0) { Load-ImageFile $files[0] }
})

# ---------------- 启动 ----------------

# 用户手动改波特率下拉框 -> 通过串口通知板子切换
$cmbBaud.Add_SelectedIndexChanged({
    if ($script:baudHold) { return }
    Sync-BoardBaud
})

Refresh-Ports
$script:baudHold = $false        # 之后的改动才真的发命令
$log.Text = "LCD 图片/动图工具`r`n1) 选图或拖图  2) 选缩放  3) 进 func>display> 后发送/播放`r`n"
Log ("gui build {0}  ps {1}  {2}bit  log: {3}" -f $script:guiBuild,
    $PSVersionTable.PSVersion.ToString(),
    $(if ([Environment]::Is64BitProcess) { 64 } else { 32 }),
    $script:logFile)
Log ("串口波特率档位: 当前板子 = {0}，工具选择 = {1}" -f $script:boardBaud, (Get-BaudRate))

if ($Image -and (Test-Path -LiteralPath $Image)) {
    Load-ImageFile ((Resolve-Path -LiteralPath $Image).Path)
}

if ($SelfTest) {
    if ($script:frame) {
        Write-Output ("selftest: frames={0} bytes={1} preview={2}x{3}" -f $script:frameCount, $script:frame.Length, $script:pvBmp.Width, $script:pvBmp.Height)
        for ($k = 0; $k -lt [Math]::Min(3, $script:frameCount); $k++) {
            Show-FrameAt $k
            Write-Output ("  frame {0}: {1} bytes" -f $k, $script:frame.Length)
        }
    } else {
        Write-Output 'selftest: no image loaded'
    }
    if ($script:pvBmp)   { $script:pvBmp.Dispose() }
    if ($script:convBmp) { $script:convBmp.Dispose() }
    if ($script:srcImg)  { $script:srcImg.Dispose() }
    $form.Dispose()
    return
}

# ---- 摄像头数据源（OV7670 经探针 CDC，实时预览 + 转发到屏）----
# 实现在 tools\cam_source.ps1：这里只挂一个 "摄像头" 分组，其余逻辑都在那边，
# 免得把这个 2000 多行的主脚本再撑大。必须放在 Scale-Controls 之前，
# 这样新控件跟着一起做 DPI 缩放。
try {
    . (Join-Path $script:toolDir 'cam_source.ps1')
    Add-CameraSource $form
} catch {
    Write-Host ('摄像头分组加载失败: ' + $_.Exception.Message)
}

$uiScale = Get-UiScale
if ($uiScale -gt 1.001) {
    Log ("界面按 {0:P0} 缩放（{1:N0} DPI）" -f ($uiScale - 1.0), ($uiScale * 96))
}
Scale-Controls $form $uiScale

# 高 DPI（本机 125%）下 Scale-Controls 只放大子控件，表单本身还是 660x940，
# 结果内容比窗口还大：右边被切、底部点不着。这里按所有子控件的实际边界重算
# 窗口尺寸（宽度贴合内容、高度不超过工作区），内容现在已经排得下，不需要滚动条。
try {
    $maxR = 0; $maxB = 0
    foreach ($c in $form.Controls) {
        if ($null -eq $c) { continue }
        if ($c.Right  -gt $maxR) { $maxR = $c.Right }
        if ($c.Bottom -gt $maxB) { $maxB = $c.Bottom }
    }
    $wa = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
    $cw = [Math]::Min($maxR + 16, $wa.Width - 40)
    $ch = [Math]::Min($maxB + 16, $wa.Height - 40)
    if ($cw -lt 400) { $cw = 400 }
    if ($ch -lt 400) { $ch = 400 }
    $form.ClientSize = New-Object System.Drawing.Size($cw, $ch)
    Log ("窗口 {0}x{1}，内容 {2}x{3}" -f $cw, $ch, $maxR, $maxB)
    # 诊断：布局到底有没有被二次缩放，看这几行就够
    foreach ($nm in @('grpColor','grpShot')) {
        $ctl = Get-Variable -Name $nm -Scope 0 -ErrorAction SilentlyContinue
        if ($ctl -and $ctl.Value) {
            Log ("  {0}: {1}" -f $nm, $ctl.Value.Bounds)
        }
    }
    if ($script:grpCam) { Log ("  grpCam: {0}" -f $script:grpCam.Bounds) }
} catch {
    Write-Host ('窗口尺寸计算失败: ' + $_.Exception.Message)
}

$form.ShowDialog()

$script:playing = $false
if ($script:pvBmp)   { $script:pvBmp.Dispose() }
if ($script:convBmp) { $script:convBmp.Dispose() }
if ($script:srcImg)  { $script:srcImg.Dispose() }
