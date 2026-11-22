# cam_source.ps1 - camera (OV7670 via the free-dap probe) as a display source.
#
# Dot-sourced by img2lcd_gui.ps1 after the UI is built, then Add-CameraSource
# $form adds the "摄像头" group.  The probe streams
#     "CAM DUMP 38400\r\n" + 160x120 RGB565 (high byte first)
# on its CDC port; we decode it, preview it, and push it through the SAME
# pipeline as a screen grab (128x160 + colour compensation + RGB332/RLE) to the
# display port selected in the main window.
#
# The decoding helper lives in enc\cam_decode.cs (Add-Type at load, the packaged
# exe has no type compiled in, so this always goes through Add-Type - it is a
# tiny class and costs a few ms once).

if (-not ('LcdCamDecoder' -as [type])) {
    try {
        $camCs = Get-Content -LiteralPath (Join-Path $script:toolDir 'enc\cam_decode.cs') -Raw -Encoding UTF8
        Add-Type -TypeDefinition $camCs -Language CSharp -ErrorAction Stop
    } catch {
        # 打包版把类型编进 exe 了，不会走到这里；直接跑 .ps1 时才需要 Add-Type。
        Log ('摄像头解码器编译失败(Add-Type): ' + $_.Exception.Message)
    }
}

$script:camOn        = $false
$script:probePortCache = @{}
$script:camRx        = New-Object LcdCamReceiver     # memcpy 环形接收缓冲（C#）
$script:camFrameBuf  = New-Object byte[] 38400       # 复用的整帧缓冲
$script:camReadBuf   = New-Object byte[] 65536       # 复用的串口读缓冲
$script:camFrameLen  = 38400
# 每帧编码后的字节预算。板子把一帧画到屏上的时间 ≈ 字节数 / 250 KB/s（实测串口
# 2 Mbps 版和 USB CDC 版都接近这个值：瓶颈是板子的解析/刷屏，不是链路），
# 24000 B 就要 96 ms —— 这 96 ms 里屏是被"从上往下重画"的，看到的撕裂就是它。
# 实测：RGB332 不量化 12~16 KB（48~64 ms）；R/G 再量化到 5 级只要 6.2 KB（25 ms），
# 而 RGB332 本身就只有 8/8/4 级，量化到 5/5/5 肉眼几乎看不出差别。
$script:camBudget    = 6500      # 目标字节数：约 26 ms 重绘
$script:camLadder    = @(1, 3, 4, 5, 6)   # 量化级阶梯：1=不量化；3~6 是实测"字节真的掉"的档
$script:camLadderIdx = 0         # 当前档位（索引 camLadder），按帧大小反馈调节
$script:camLevel     = 0         # 当前量化级（= camLadder[camLadderIdx]），只用于日志
$script:camBmp       = $null      # latest 128x160 converted frame (preview + encode)

function Test-ProbePort {
    # 探针的 CDC 是 0D28:0204（free-dap）；F103 是 0483:5740。摄像头口必须选前者，
    # 否则会去读 F103 的 USB（一帧都收不到）。
    param([string]$portName)
    if (-not $portName) { return $false }
    if ($script:probePortCache.ContainsKey($portName)) { return [bool]$script:probePortCache[$portName] }
    $isProbe = $false
    try {
        foreach ($vid in Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Enum\USB' -ErrorAction Stop) {
            if ($vid.PSChildName -notmatch '^VID_0D28&PID_0204') { continue }
            foreach ($inst in Get-ChildItem $vid.PSPath -ErrorAction SilentlyContinue) {
                $dp = Join-Path $inst.PSPath 'Device Parameters'
                $pn = (Get-ItemProperty -LiteralPath $dp -ErrorAction SilentlyContinue).PortName
                if ($pn -eq $portName) { $isProbe = $true; break }
            }
            if ($isProbe) { break }
        }
    } catch { }
    $script:probePortCache[$portName] = $isProbe
    return $isProbe
}

function Select-DefaultCameraPort {
    $all = @([System.IO.Ports.SerialPort]::GetPortNames())
    if ($all.Count -eq 0) { return '' }
    foreach ($p in $all) { if (Test-ProbePort $p) { return $p } }
    # 没有探针就退而求其次：别选 F103（0483:5740），那不是摄像头
    foreach ($p in $all) { if (-not (Test-UsbCdcPort $p)) { return $p } }
    return $all[0]
}

function New-CameraBitmap {
    param([byte[]]$rgb565)
    $bmp = New-Object System.Drawing.Bitmap(160, 120, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $rect = New-Object System.Drawing.Rectangle(0, 0, 160, 120)
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::WriteOnly,
                          [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $bgra = [LcdCamDecoder]::ToBgra($rgb565)
        [System.Runtime.InteropServices.Marshal]::Copy($bgra, 0, $data.Scan0, $bgra.Length)
    } finally {
        $bmp.UnlockBits($data)
    }
    return $bmp
}

function Add-CameraSource {
    param($form)

    $grp = New-Object System.Windows.Forms.GroupBox
    $grp.Text = '摄像头（OV7670 探针 CDC，160x120）'
    # 放在右列日志下方（日志已缩短到 138 px 给它腾位置），整窗内容不超过屏幕，
    # 不用滚动就能点到。
    $grp.Location = New-Object System.Drawing.Point(300, 566)
    $grp.Size = New-Object System.Drawing.Size(340, 96)
    $form.Controls.Add($grp)
    $script:grpCam = $grp

    $lblPort = New-Object System.Windows.Forms.Label
    $lblPort.Text = '摄像头口'
    $lblPort.Location = New-Object System.Drawing.Point(6, 20)
    $lblPort.Size = New-Object System.Drawing.Size(54, 20)
    $grp.Controls.Add($lblPort)

    $script:cmbCamPort = New-Object System.Windows.Forms.ComboBox
    $script:cmbCamPort.DropDownStyle = 'DropDownList'
    $script:cmbCamPort.Location = New-Object System.Drawing.Point(60, 18)
    $script:cmbCamPort.Size = New-Object System.Drawing.Size(76, 24)
    foreach ($p in [System.IO.Ports.SerialPort]::GetPortNames()) { [void]$script:cmbCamPort.Items.Add($p) }
    if ($script:cmbCamPort.Items.Count -gt 0) {
        $def = Select-DefaultCameraPort
        $i = if ($def) { $script:cmbCamPort.Items.IndexOf($def) } else { -1 }
        $script:cmbCamPort.SelectedIndex = if ($i -ge 0) { $i } else { 0 }
    }
    $grp.Controls.Add($script:cmbCamPort)

    $btnCamRefresh = New-Object System.Windows.Forms.Button
    $btnCamRefresh.Text = '刷新'
    $btnCamRefresh.Location = New-Object System.Drawing.Point(140, 17)
    $btnCamRefresh.Size = New-Object System.Drawing.Size(44, 24)
    $btnCamRefresh.Add_Click({
        $cur = $script:cmbCamPort.SelectedItem
        $script:cmbCamPort.Items.Clear()
        foreach ($p in [System.IO.Ports.SerialPort]::GetPortNames()) { [void]$script:cmbCamPort.Items.Add($p) }
        if ($cur) { $i = $script:cmbCamPort.Items.IndexOf($cur); if ($i -ge 0) { $script:cmbCamPort.SelectedIndex = $i } }
        if ($script:cmbCamPort.SelectedIndex -lt 0 -and $script:cmbCamPort.Items.Count -gt 0) { $script:cmbCamPort.SelectedIndex = 0 }
        Log '摄像头端口已刷新'
    })
    $grp.Controls.Add($btnCamRefresh)

    $script:chkCamForward = New-Object System.Windows.Forms.CheckBox
    $script:chkCamForward.Text = '转发到屏'
    $script:chkCamForward.Location = New-Object System.Drawing.Point(192, 19)
    $script:chkCamForward.Size = New-Object System.Drawing.Size(90, 22)
    $script:chkCamForward.Checked = $true
    $grp.Controls.Add($script:chkCamForward)

    $script:btnCamStart = New-Object System.Windows.Forms.Button
    $script:btnCamStart.Text = '开始监控'
    $script:btnCamStart.Location = New-Object System.Drawing.Point(6, 46)
    $script:btnCamStart.Size = New-Object System.Drawing.Size(84, 26)
    $grp.Controls.Add($script:btnCamStart)

    $script:btnCamStop = New-Object System.Windows.Forms.Button
    $script:btnCamStop.Text = '停止'
    $script:btnCamStop.Location = New-Object System.Drawing.Point(96, 46)
    $script:btnCamStop.Size = New-Object System.Drawing.Size(56, 26)
    $script:btnCamStop.Enabled = $false
    $grp.Controls.Add($script:btnCamStop)

    # 摄像头装歪/板子侧着放时把画面转过来；只影响预览和转发出去的那一帧，
    # 不动传感器配置，所以随时可切。
    $script:camRot = 0
    $script:btnCamRot = New-Object System.Windows.Forms.Button
    $script:btnCamRot.Text = '旋转 0°'
    $script:btnCamRot.Location = New-Object System.Drawing.Point(158, 46)
    $script:btnCamRot.Size = New-Object System.Drawing.Size(78, 26)
    $script:btnCamRot.Add_Click({
        $script:camRot = ($script:camRot + 90) % 360
        $script:btnCamRot.Text = ('旋转 {0}°' -f $script:camRot)
        Log ('摄像头画面旋转: {0}°' -f $script:camRot)
    })
    $grp.Controls.Add($script:btnCamRot)

    # 帧预算开关（默认开）：勾上 = 每帧 ≤6.5 KB、屏上重绘 ≈26 ms（帧越大，
    # 板子从收到画完的"接缝"扫过屏幕的时间越长，也就是越容易看到撕裂）；
    # 不勾 = 原始画质 12~16 KB，重绘 48~64 ms，但量化痕迹最少。
    $script:chkCamBudget = New-Object System.Windows.Forms.CheckBox
    $script:chkCamBudget.Text = '限帧6.5K'
    $script:chkCamBudget.Location = New-Object System.Drawing.Point(242, 49)
    $script:chkCamBudget.Size = New-Object System.Drawing.Size(92, 20)
    $script:chkCamBudget.Checked = $true
    $grp.Controls.Add($script:chkCamBudget)

    $script:lblCamStatus = New-Object System.Windows.Forms.Label
    $script:lblCamStatus.Text = '未启动'
    $script:lblCamStatus.Location = New-Object System.Drawing.Point(6, 74)
    $script:lblCamStatus.Size = New-Object System.Drawing.Size(328, 18)
    $grp.Controls.Add($script:lblCamStatus)

    $script:btnCamStart.Add_Click({ Start-CameraCapture })
    $script:btnCamStop.Add_Click({ Stop-CameraCapture })

    # PictureBox 默认不双缓冲：每帧换图时 Windows 会直接画到窗口上，
    # 能看到"上半新、下半旧"的接缝。用反射把 DoubleBuffered 打开。
    try {
        $prop = [System.Windows.Forms.Control].GetProperty('DoubleBuffered',
            [System.Reflection.BindingFlags]'Instance,NonPublic')
        if ($prop -and $pic) { $prop.SetValue($pic, $true) }
    } catch { }

    # 自测钩子：设 F103_CAM_AUTOSTART=1 启动工具时自动开始监控（打包版也能用），
    # 方便在没人点按钮的情况下量帧率和各段耗时。
    if ($env:F103_CAM_AUTOSTART -eq '1') {
        $script:camAutoTimer = New-Object System.Windows.Forms.Timer
        $script:camAutoTimer.Interval = 1500
        $script:camAutoTimer.Add_Tick({
            $script:camAutoTimer.Stop()
            Start-CameraCapture
        })
        $script:camAutoTimer.Start()
    }
}

function Stop-CameraCapture {
    $script:camOn = $false
    try { if ($script:btnCamStart) { $script:btnCamStart.Enabled = $true } } catch { }
    try { if ($script:btnCamStop)  { $script:btnCamStop.Enabled  = $false } } catch { }
}

function Set-CameraStatus {
    param([string]$text)
    try {
        if ($script:lblCamStatus -and -not $script:lblCamStatus.IsDisposed) { $script:lblCamStatus.Text = $text }
    } catch { }
}

# ---------------------------------------------------------------------------
# 摄像头这一路固定用 "RGB332 + RLE 整帧"，不让全局编码器的几个开关插手：
#   * Auto（自适应色深）在画面安静时会切成 RGB565 整帧 = 40,968 B -> 164 ms 重绘，
#     屏上是一条慢慢往下爬的接缝，而且帧率掉到 5~6 fps；
#   * v4 图块每个 16x16 块都要 set_window（实测约 1.3 ms），摄像头画面几乎每块
#     都变，80 块光窗口就 100 ms，比整帧还慢；
#   * Dither 会把 RLE 打散：实测同一帧 12 KB -> 20,488 B（等于不压缩）。
# 退出监控时把原状态原样恢复，不影响别的功能。
# ---------------------------------------------------------------------------
$script:camEncSaved = $null

function Enter-CameraEncoderMode {
    if (-not ('LcdAdaptiveEncoder' -as [type])) { return }
    if ($null -eq $script:camEncSaved) {
        $script:camEncSaved = @{
            UseNew   = [bool]$script:useNewEnc
            Auto     = [bool][LcdAdaptiveEncoder]::Auto
            Tile     = [bool][LcdAdaptiveEncoder]::Tile
            Force565 = [bool][LcdAdaptiveEncoder]::Force565
            Compress = [bool][LcdAdaptiveEncoder]::Compress
            Dither   = [bool][LcdAdaptiveEncoder]::Dither
        }
    }
    $script:useNewEnc        = $true
    $script:encDitherOverride = $false          # Get-FrameBytes 会读它，压过 Dither 复选框
    [LcdAdaptiveEncoder]::Auto     = $false
    [LcdAdaptiveEncoder]::Force565 = $false
    [LcdAdaptiveEncoder]::Compress = $true
    [LcdAdaptiveEncoder]::Tile     = $false
    [LcdAdaptiveEncoder]::Dither   = $false
    [LcdAdaptiveEncoder]::Reset()
}

function Exit-CameraEncoderMode {
    $script:encDitherOverride = $null
    if ($null -eq $script:camEncSaved) { return }
    $s = $script:camEncSaved
    $script:useNewEnc = $s.UseNew
    if ('LcdAdaptiveEncoder' -as [type]) {
        [LcdAdaptiveEncoder]::Auto     = $s.Auto
        [LcdAdaptiveEncoder]::Tile     = $s.Tile
        [LcdAdaptiveEncoder]::Force565 = $s.Force565
        [LcdAdaptiveEncoder]::Compress = $s.Compress
        [LcdAdaptiveEncoder]::Dither   = $s.Dither
        [LcdAdaptiveEncoder]::Reset()
    }
    $script:camEncSaved = $null
}

# 把摄像头口里已经排队的字节抽干，塞进接收环。
# 摄像头和显示共用探针 CDC 时（串口版；此时下行帧由 uart_bridge 转给 USART2），
# 发送一帧要占住 20~70 ms，这段时间如果不读，探针的 CDC 一满就停发 —— 实测帧率
# 会从 ~10 fps 掉到 6 fps。发送的每个分块之间调用它一次，读和发就能重叠。
# （USB 直连版是摄像头 COMx + 显示 COMy 两个口，发送在后台线程，仍会调用它。）
function Receive-CameraPending {
    param($spCam, [int]$maxReads = 16)
    if ($null -eq $spCam -or -not $spCam.IsOpen) { return 0 }
    $total = 0
    for ($k = 0; $k -lt $maxReads; $k++) {
        $n = $spCam.BytesToRead
        if ($n -le 0) { break }
        if ($n -gt $script:camReadBuf.Length) {
            $script:camReadBuf = New-Object byte[] ([Math]::Max($n, 65536))
        }
        $got = $spCam.Read($script:camReadBuf, 0, $n)
        if ($got -le 0) { break }
        $script:camRx.Push($script:camReadBuf, $got)
        $total += $got
    }
    return $total
}

function Start-CameraCapture {
    if ($script:camOn) { return }
    if (-not $script:cmbCamPort -or -not $script:cmbCamPort.SelectedItem) {
        Log '提示: 请选择摄像头串口'; return
    }

    $camName = [string]$script:cmbCamPort.SelectedItem
    $forward = [bool]$script:chkCamForward.Checked
    $dispName = ''
    if ($forward) {
        if ($cmbPort.SelectedItem) {
            $dispName = [string]$cmbPort.SelectedItem
        } else {
            # No display port picked yet: preview only instead of refusing, so
            # the camera can be checked before the board is even plugged in.
            Log '提示: 尚未选显示口，本次只做预览（选好"串口"后会同时转发到屏）'
            $forward = $false
        }
    }

    # --- camera side: read only ---
    $spCam = New-Object System.IO.Ports.SerialPort($camName, 115200, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
    # 驱动默认只有 4 KB 接收缓冲：摄像头 400 KB/s，工具发一帧屏要停 50 ms，
    # 这点缓冲 10 ms 就满。加大到 256 KB，读的一时跟不上也不至于丢字节。
    $spCam.ReadBufferSize = 262144
    $spCam.ReadTimeout = 100
    try { $spCam.Open() } catch {
        Log ('打开摄像头串口失败: ' + $_.Exception.Message); return
    }

    # --- display side: write only (same path as continuous screen capture) ---
    # 摄像头口和显示口可以是同一个 COM（探针 CDC 本来就是双向的：上行摄像头帧，
    # 下行显示帧由探针 uart_bridge 转发到 USART2）。同一个端口不能开两次，
    # 否则第二次 Open 直接"访问被拒绝"。
    $spDisp = $null
    $samePort = $false
    $baudRate = Get-BaudRate
    $isUsb = $false
    $linkBps = 0
    $useAsync = $false
    if ($forward) {
        $samePort = ($dispName -eq $camName)
        $isUsb = Test-UsbCdcPort $dispName
        $linkBps = Get-LinkBytesPerSec $dispName

        # 打包版有 C# 后台发送器：显示帧交给它，本线程继续读摄像头（读/发并行）。
        # 同口（探针 CDC 双工）不能给它，会重复打开。
        if (-not $samePort -and $script:hasSender -and -not $script:useLegacySend) {
            if ([F103Port]::Start($dispName, $baudRate, 1000)) {
                $useAsync = $true
                Log '显示口使用后台线程异步发送（读摄像头与发屏并行）'
            } else {
                Log ('后台发送器启动失败，退回同步发送: ' + [F103Port]::LastError)
            }
        }
        if ($samePort) {
            $spDisp = $spCam
            Log '显示口与摄像头口相同：同一 CDC 双向收发（下行帧由探针转发到 USART2）'
        } elseif (-not $useAsync) {
            try {
                [void](Sync-BoardBaud -Quiet)
                $spDisp = Open-Port $dispName $baudRate
            } catch {
                Log ('打开显示串口失败: ' + $_.Exception.Message)
                $spCam.Close(); return
            }
        } else {
            [void](Sync-BoardBaud -Quiet)
        }
    }

    $script:camOn = $true
    try { $script:btnCamStart.Enabled = $false } catch { }
    try { $script:btnCamStop.Enabled  = $true  } catch { }
    $script:camRx.Clear()
    $script:camLevel = 0
    $script:camLadderIdx = 0
    $script:camLastBytesIn = 0
    $script:camBmp = $null
    if ($env:F103_CAM_DUMP) {
        try { $script:camDumpStream = [System.IO.File]::Open($env:F103_CAM_DUMP, 'Create', 'Write', 'Read') } catch { $script:camDumpStream = $null }
    }
    $script:camRx.StartAutoRead($spCam)
    $script:camLastBytesIn = 0
    Enter-CameraEncoderMode
    Log ("摄像头监控开始: {0} -> {1}" -f $camName, $(if ($forward) { "$dispName @ $baudRate" } else { '仅预览' }))

    $gotFrames = 0
    $sentBytes = 0
    $t0 = Get-Date
    $tLog = Get-Date
    $lastPreview = Get-Date
    $tRead = 0.0; $tDec = 0.0; $tConv = 0.0; $tEnc = 0.0; $tSend = 0.0; $tPv = 0.0
    $loopCnt = 0; $idleCnt = 0; $tLoopStart = Get-Date; $evtTick = 0
    $lastFrameLen = 0; $lastRedrawMs = 0.0

    try {
        while ($script:camOn -and -not $form.IsDisposed) {
            $loopCnt++
            # 一次性把串口里已经排队的字节全部抽干（最多 16 次 Read）。
            # 每圈只读一次的话，读速率被"1 ms 睡眠 + DoEvents + 发送 50 ms"卡住，
            # 探针的 CDC 缓冲一满就停发 —— 实测这样只有 5 fps，而探针单独能发 10 fps。
            # 读串口由 LcdCamReceiver 的后台线程负责，UI 线程只在有空时来取整帧。
            # 这样 UI 偶尔卡 10~50 ms（预览重绘、编码、发屏）也不会漏掉摄像头字节。
            $bytesNow = $script:camRx.BytesIn
            $gotAny = ($bytesNow -ne $script:camLastBytesIn)
            $script:camLastBytesIn = $bytesNow

            # 把缓冲里所有完整帧都取出来再处理；每回合最多 3 帧，保证 UI 还能响应。
            # LcdCamReceiver 内部全是 memcpy + 线性扫描（原来的逐字节 Add + 每轮
            # ToArray 会把整条链路压到 ~1 fps）。
            $taken = 0
            while ($taken -lt 3 -and $script:camRx.TryTake($script:camFrameBuf)) {
                $taken++
                $payload = $script:camFrameBuf
                $gotFrames++
                # F103_CAM_DUMP=<file>: 把 GUI 实际拼出来的整帧原样落盘，用来在
                # 离线检查"摄像头 -> 电脑"这一段有没有拼接/丢行（只看数据，不看屏）。
                if ($script:camDumpStream) {
                    try { $script:camDumpStream.Write($payload, 0, $payload.Length) } catch { }
                }
                # 原来这里有个"撕裂嫌疑"判据（比较上/中/下三段的变化量是否均匀）。
                # 实测它把镜头里的正常运动（比如手在下半屏动）也当成撕裂，
                # 静止场景反而漏报，误报率比命中率高，已经删掉。
                # 真要判断撕裂，看下面日志里的"重绘 M ms"：>17 ms 就一定会看到接缝。

                $srcBmp = $null
                $conv = $null
                try {
                    $sw = [System.Diagnostics.Stopwatch]::StartNew()
                    $srcBmp = New-CameraBitmap $payload
                    switch ($script:camRot) {
                        90  { $srcBmp.RotateFlip([System.Drawing.RotateFlipType]::Rotate90FlipNone) }
                        180 { $srcBmp.RotateFlip([System.Drawing.RotateFlipType]::Rotate180FlipNone) }
                        270 { $srcBmp.RotateFlip([System.Drawing.RotateFlipType]::Rotate270FlipNone) }
                    }
                    $tDec += $sw.Elapsed.TotalMilliseconds; $sw.Restart()
                    $conv = New-ConvertedBitmap -img $srcBmp -fit 'fill'
                    $tConv += $sw.Elapsed.TotalMilliseconds; $sw.Restart()

                    # preview (throttled: rebuilding the Bitmap is the expensive part)
                    if (((Get-Date) - $lastPreview).TotalMilliseconds -ge 100) {
                        $lastPreview = Get-Date
                        try {
                            # 先建新图、赋给 PictureBox，**最后**才释放旧图。
                            # 原来先 Dispose 再赋值：这中间 PictureBox 还引用着旧图，
                            # 一次重绘就会画到已释放的位图 —— 预览里那层"撕裂/闪烁"
                            # 有一部分就是这么来的。
                            $oldPv = $script:camBmp
                            $script:camBmp = New-PreviewBitmap $conv $SCALE
                            $pic.Image = $script:camBmp
                            if ($oldPv) { $oldPv.Dispose() }
                        } catch { }
                    }
                    $tPv += $sw.Elapsed.TotalMilliseconds; $sw.Restart()

                    if ($forward -and $script:camOn) {
                        $g = Get-ColorGain
                        $useComp = [bool]$script:chkCompress.Checked
                        $budget = if ($script:chkCamBudget.Checked) { [int]$script:camBudget } else { 0 }

                        # 从上一帧选定的档位开始编；超预算就往上跳一档（最多再编一次），
                        # 远低于预算才往下退一档（避免量化级来回抖，画面会闪）。
                        $lv = $script:camLadder[$script:camLadderIdx]
                        $frame = Get-FrameBytes $conv $useComp $g[0] $g[1] $lv $g[2] $g[3]
                        if ($budget -gt 0 -and $frame -and $frame.Length -gt $budget -and
                            $script:camLadderIdx -lt ($script:camLadder.Count - 1)) {
                            $script:camLadderIdx++
                            $lv = $script:camLadder[$script:camLadderIdx]
                            $frame = Get-FrameBytes $conv $useComp $g[0] $g[1] $lv $g[2] $g[3]
                        } elseif ($budget -gt 0 -and $script:camLadderIdx -gt 0 -and $frame -and
                                  $frame.Length -lt [int]($budget * 0.6)) {
                            $script:camLadderIdx--       # 只用一帧的数据判断，下一帧才生效
                        }
                        $script:camLevel = $lv

                        if ($frame -and $frame.Length -gt 0) {
                            $lastFrameLen = $frame.Length
                            $lastRedrawMs = $frame.Length / 250.0   # 按 ~250 KB/s 刷屏吞吐折算
                        }
                        $tEnc += $sw.Elapsed.TotalMilliseconds; $sw.Restart()
                        if ($frame -and $frame.Length -gt 0) {
                            if ($useAsync -and -not [F103Port]::Playing) {
                                # 打包版：发到后台线程，本线程继续读摄像头。
                                # 同步 Send-Bytes 会占住 52 ms，这段时间读不到探针数据，
                                # 探针 CDC 一满就停发 —— 这就是 5.5 fps 的来源。
                                $jag = New-Object 'byte[][]' 1
                                $jag[0] = [byte[]]$frame
                                $rateCap = if ($isUsb) { 0 } else { [int]($baudRate * $script:cfg.DrainRatio) }
                                [F103Port]::Play($jag, 0, $false, $rateCap)
                                $sentBytes += $frame.Length
                            } else {
                                if (-not $useAsync) {
                                    # 同一个 CDC 收发时，把摄像头数据在分块之间抽走，
                                    # 发送期间探针不会因为 CDC 满而停发（帧率 6 -> ~10）。
                                    # 后台线程已经在读这个口，这里不能再读（两个读端会互相抢字节）
                                    Send-Bytes -sp $spDisp -bytes $frame -baudRate $baudRate -NoDrain `
                                        -LinkBps $(if ($isUsb) { $linkBps } else { 0 })
                                    $sentBytes += $frame.Length
                                }
                                # 异步模式下如果上一帧还在发，这一帧直接丢（不排队，避免延迟累积）
                            }
                            $tSend += $sw.Elapsed.TotalMilliseconds; $sw.Restart()
                        }
                    }
                } finally {
                    if ($conv)   { $conv.Dispose() }
                    if ($srcBmp) { $srcBmp.Dispose() }
                }
            }

            # DoEvents 每圈调一次太贵（实测把主循环压到 70 圈/秒，读数据被迫变成
            # 一顿一顿的，帧率只有 5.5）。改成每 4 圈一次，UI 仍然能响应（~50 ms）。
            $evtTick++
            if (($evtTick % 4) -eq 0) { [System.Windows.Forms.Application]::DoEvents() }

            if (((Get-Date) - $tLog).TotalSeconds -ge 1) {
                $tLog = Get-Date
                $dt = ((Get-Date) - $t0).TotalSeconds
                $fps = if ($dt -gt 0) { $gotFrames / $dt } else { 0 }
                Set-CameraStatus ("收 {0} 帧 / {1:N1} fps / 发 {2:N1} KB / 缓冲 {3} B" -f `
                    $gotFrames, $fps, ($sentBytes / 1024.0), $script:camRx.Buffered)
                # 性能剖析：每段耗时（毫秒/帧），用来定位"上传速度"卡在哪一段。
                # "重绘"= 这一帧按 ~250 KB/s 刷到屏上要多久，也就是屏被从上往下重画多久；
                # 面板一帧只有 16.7 ms，超过它屏上就一定会看到一条移动的接缝。
                if ($gotFrames -gt 0) {
                    Log ("摄像头 {0} 帧 {1:N1} fps；量化级 {11} 帧 {12} B ≈ 屏上重绘 {13:N1} ms；耗时/帧: 读 {2:N1} 解码 {3:N1} 缩放 {4:N1} 编码 {5:N1} 发送 {6:N1} 预览 {7:N1} ms；主循环 {8} 圈/秒（空闲 {9}，缓冲 {10} B，截断帧共 {14}）" -f `
                        $gotFrames, $fps, ($tRead / $gotFrames), ($tDec / $gotFrames), ($tConv / $gotFrames), `
                        ($tEnc / $gotFrames), ($tSend / $gotFrames), ($tPv / $gotFrames), $loopCnt, $idleCnt, $script:camRx.Buffered, $script:camLevel, $lastFrameLen, $lastRedrawMs, $script:camRx.Truncated)
                    $loopCnt = 0; $idleCnt = 0
                }
            }

            # 只有真的一点数据都没读到时才睡 1 ms（有数据时立刻下一圈，减少读的空窗）
            if (-not $gotAny -and $taken -eq 0) { $idleCnt++; Start-Sleep -Milliseconds 1 }
        }
    } catch {
        Log ('摄像头监控出错: ' + $_.Exception.Message)
    } finally {
        $script:camOn = $false
        $script:camRx.StopAutoRead()
        Exit-CameraEncoderMode
        if ($script:camDumpStream) { try { $script:camDumpStream.Close() } catch { }; $script:camDumpStream = $null }
        if ($useAsync) { try { [F103Port]::Stop() } catch { } }
        if (-not $samePort) {
            try { if ($spDisp) { if ($spDisp.IsOpen) { $spDisp.Close() }; $spDisp.Dispose() } } catch { }
        }
        try { if ($spCam.IsOpen) { $spCam.Close() }; $spCam.Dispose() } catch { }
        $script:camRx.Clear()
        try { $pic.Image = $null } catch { }
        Log ("摄像头监控结束: 收 {0} 帧, 发 {1:N1} KB" -f $gotFrames, ($sentBytes / 1024.0))
        Set-CameraStatus '已停止'
        try { if ($script:btnCamStart) { $script:btnCamStart.Enabled = $true } } catch { }
        try { if ($script:btnCamStop)  { $script:btnCamStop.Enabled  = $false } } catch { }
    }
}
