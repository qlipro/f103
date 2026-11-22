# probe_flash.ps1 - wait for the free-dap probe to show up in DFU mode, then flash it.
#
# The STM32F411 ROM bootloader is only entered by hardware: BOOT0 held high while
# NRST is released.  There is no software way in (the free-dap application does
# not export a DFU runtime interface), so this script just waits for the
# 0483:DF11 device and then does the write.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\probe_flash.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\probe_flash.ps1 -TimeoutSec 300

param(
  [string]$Bin = "$PSScriptRoot\..\.probe-src\source\_build\stm32f411blackpill\free-dap.bin",
  [int]$TimeoutSec = 180,
  [string]$Programmer = 'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe'
)

if (-not (Test-Path $Bin)) { Write-Output "missing firmware: $Bin"; exit 2 }
if (-not (Test-Path $Programmer)) { Write-Output "missing programmer CLI: $Programmer"; exit 2 }

function Test-DfuPresent {
  $out = pnputil /enum-devices /connected 2>&1
  return [bool]($out | Select-String -SimpleMatch 'VID_0483&PID_DF11' -Quiet)
}

$deadline = (Get-Date).AddSeconds($TimeoutSec)
Write-Output ("waiting for DFU device (up to {0}s) ..." -f $TimeoutSec)
while (-not (Test-DfuPresent)) {
  if ((Get-Date) -ge $deadline) { Write-Output 'timeout: no DFU device appeared'; exit 3 }
  Start-Sleep -Milliseconds 500
}

Write-Output ("DFU device present at {0}, flashing {1}" -f (Get-Date -Format 'HH:mm:ss'), $Bin)
# 只等 0.5 s：设备的 WinUSB 一旦枚举就能连；等太久反而容易错过"手一抖又复位"的窗口。
Start-Sleep -Milliseconds 500

$sent = $false
for ($try = 1; $try -le 6 -and -not $sent; $try++) {
  if (-not (Test-DfuPresent)) {
    Write-Output "DFU device left before write (try $try)"
    Start-Sleep -Milliseconds 300
    continue
  }
  & $Programmer -c port=USB1 -w $Bin 0x08000000 -v 2>&1 | Select-Object -Last 12
  if ($LASTEXITCODE -eq 0) { $sent = $true; break }
  Write-Output ("write attempt {0} failed (exit {1}), retrying" -f $try, $LASTEXITCODE)
  Start-Sleep -Milliseconds 500
}
if (-not $sent) { Write-Output 'write failed: device never accepted the image'; exit 4 }

& $Programmer -c port=USB1 -s 0x08000000 2>&1 | Select-Object -Last 6
Write-Output 'flash done, application started'
