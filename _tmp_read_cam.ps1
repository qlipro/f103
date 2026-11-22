$deadline = (Get-Date).AddSeconds(300)
$found = $false
while ((Get-Date) -lt $deadline) {
  if ([System.IO.Ports.SerialPort]::GetPortNames() -contains 'COM8') { $found = $true; break }
  Start-Sleep -Milliseconds 300
}
if (-not $found) { Write-Output 'COM8 never appeared'; exit 1 }

Start-Sleep -Milliseconds 400
$sp = New-Object System.IO.Ports.SerialPort('COM8', 115200, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
$sp.ReadTimeout = 500
try { $sp.Open() } catch { Write-Output ('open failed: ' + $_.Exception.Message); exit 2 }

Write-Output ('--- COM8 opened ' + (Get-Date -Format 'HH:mm:ss') + ' ---')
$end = (Get-Date).AddSeconds(25)
$sb = New-Object System.Text.StringBuilder
while ((Get-Date) -lt $end) {
  try { $s = $sp.ReadExisting(); if ($s) { [void]$sb.Append($s) } } catch { }
  Start-Sleep -Milliseconds 100
}
$sp.Close()
$text = $sb.ToString()
if ($text.Length -eq 0) { Write-Output '(no data)' } else { Write-Output $text }
