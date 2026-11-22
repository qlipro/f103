# cam_loss_test.ps1 - does the 4 KB default driver RX buffer drop camera bytes
# when the GUI is busy sending a frame to the board?
#
# Opens the probe port exactly like cam_source.ps1 does, reads for a while and
# then reconstructs frames the same way (header + 38400 bytes).  Between reads
# it deliberately stalls, imitating "the GUI thread is inside Send-Bytes".
#
#   powershell -NoProfile -File tools\cam_loss_test.ps1 -Port COM8 -Seconds 6 -StallMs 200 -ReadBuf 4096
#   powershell -NoProfile -File tools\cam_loss_test.ps1 -Port COM8 -Seconds 6 -StallMs 200 -ReadBuf 262144
param(
    [string]$Port = 'COM8',
    [int]$Seconds = 6,
    [int]$StallMs = 200,
    [int]$ReadBuf = 4096,
    [int]$WriteKb = 0
)

$HDR = [System.Text.Encoding]::ASCII.GetBytes("CAM DUMP 38400`r`n")
$FRAME = 38400

$sp = New-Object System.IO.Ports.SerialPort($Port, 115200, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
$sp.ReadBufferSize = $ReadBuf
$sp.ReadTimeout = 50
try { $sp.Open() } catch { "open failed: $($_.Exception.Message)"; exit 2 }

$ms = New-Object System.IO.MemoryStream
$buf = New-Object byte[] 262144
$deadline = (Get-Date).AddSeconds($Seconds)
$nextStall = (Get-Date).AddMilliseconds(300)
$totalBytes = 0
$stalls = 0

try {
    while ((Get-Date) -lt $deadline) {
        # 模仿"UI 线程正在发一帧"：整段时间完全不去读
        if ((Get-Date) -ge $nextStall) {
            if ($WriteKb -gt 0) {
                # 模仿工具在同一个 CDC 上"发一帧到屏"，占住 200~300 ms
                $wb = New-Object byte[] ($WriteKb * 1024)
                for ($z = 0; $z -lt $wb.Length; $z++) { $wb[$z] = 0x55 }
                try { $sp.Write($wb, 0, $wb.Length) } catch { }
            }
            Start-Sleep -Milliseconds $StallMs
            $stalls++
            $nextStall = (Get-Date).AddMilliseconds(300)
        }
        $n = $sp.BytesToRead
        if ($n -le 0) { Start-Sleep -Milliseconds 2; continue }
        if ($n -gt $buf.Length) { $n = $buf.Length }
        $got = $sp.Read($buf, 0, $n)
        if ($got -gt 0) { $ms.Write($buf, 0, $got); $totalBytes += $got }
    }
} finally { $sp.Close() }

$data = $ms.ToArray()
$ms.Dispose()

# --- reconstruct: header positions, then frame lengths (next header - current) ---
$pos = New-Object System.Collections.Generic.List[int]
$i = 0
while ($true) {
    $k = -1
    for ($j = $i; $j -le $data.Length - $HDR.Length; $j++) {
        if ($data[$j] -ne $HDR[0]) { continue }
        $ok = $true
        for ($m = 1; $m -lt $HDR.Length; $m++) { if ($data[$j + $m] -ne $HDR[$m]) { $ok = $false; break } }
        if ($ok) { $k = $j; break }
    }
    if ($k -lt 0) { break }
    $pos.Add($k)
    $i = $k + $HDR.Length + $FRAME
}
$spacing = @()
for ($q = 1; $q -lt $pos.Count; $q++) { $spacing += ($pos[$q] - $pos[$q - 1]) }

$short = ($spacing | Where-Object { $_ -lt ($HDR.Length + $FRAME) }).Count
$exact = ($spacing | Where-Object { $_ -eq ($HDR.Length + $FRAME) }).Count
$long  = ($spacing | Where-Object { $_ -gt ($HDR.Length + $FRAME) }).Count

"Port={0}  ReadBufferSize={1}  stall={2} ms every 300 ms" -f $Port, $ReadBuf, $StallMs
"read {0:N0} bytes in {1}s = {2:N0} B/s ({3:N0} KB/s); stalls={4}" -f $totalBytes, $Seconds, ($totalBytes / $Seconds), ($totalBytes / $Seconds / 1024), $stalls
"headers found: {0}" -f $pos.Count
"frame spacing  == 38416 : {0}" -f $exact
"frame spacing  <  38416 : {0}   <-- bytes were LOST inside these frames" -f $short
"frame spacing  >  38416 : {0}   <-- extra bytes (text report between frames, normal)" -f $long
if ($spacing.Count -gt 0) {
    $s = $spacing | Sort-Object
    "spacing min/median/max: {0} / {1} / {2}" -f $s[0], $s[[int]($s.Count / 2)], $s[$s.Count - 1]
}

