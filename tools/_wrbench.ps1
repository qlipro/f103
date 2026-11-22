$sp = New-Object System.IO.Ports.SerialPort('COM8',2000000,'None',8,'One')
$sp.ReadTimeout=50; $sp.WriteTimeout=5000
$sp.Open()
$buf = New-Object byte[] 4096
for($i=0;$i -lt $buf.Length;$i++){ $buf[$i]=0x55 }

function Wait-Task($t){ while(-not $t.IsCompleted){ [System.Threading.Thread]::Sleep(0) } }

"--- A: WriteAsync, no reads ---"
foreach($k in 1..4){
  $sw=[System.Diagnostics.Stopwatch]::StartNew()
  $t=$sp.BaseStream.WriteAsync($buf,0,$buf.Length); Wait-Task $t; $sw.Stop()
  "  $($sw.ElapsedMilliseconds) ms"
}

"--- B: WriteAsync + read on another thread ---"
$stop=$false
$reader = { $p=$args[0]; $b=New-Object byte[] 65536; while(-not $script:stopR){ if($p.BytesToRead -gt 0){ [void]$p.Read($b,0,[Math]::Min($p.BytesToRead,$b.Length)) } else { Start-Sleep -Milliseconds 1 } } }
$ps = [powershell]::Create(); [void]$ps.AddScript($reader).AddArgument($sp); $h=$ps.BeginInvoke()
foreach($k in 1..4){
  $sw=[System.Diagnostics.Stopwatch]::StartNew()
  $t=$sp.BaseStream.WriteAsync($buf,0,$buf.Length); Wait-Task $t; $sw.Stop()
  "  $($sw.ElapsedMilliseconds) ms"
}
$script:stopR=$true; Start-Sleep -Milliseconds 100; $ps.Stop(); $ps.Dispose()

"--- C: sync Write, no reads ---"
foreach($k in 1..4){
  $sw=[System.Diagnostics.Stopwatch]::StartNew(); $sp.Write($buf,0,$buf.Length); $sw.Stop()
  "  $($sw.ElapsedMilliseconds) ms"
}
$sp.Close()
