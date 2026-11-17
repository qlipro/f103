@echo off
rem 把图片拖到这个文件上：转成 128x160 RGB565 并从串口发送。
rem 默认串口 COM9，可改成自己的。
set "PORT=COM9"
set "BAUD=2000000"

if "%~1"=="" (
    echo 用法: 把一张图片拖到 img2lcd.cmd 上
    pause
    exit /b 1
)

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0img2lcd.ps1" -Image "%~1" -Port %PORT% -Baud %BAUD%
echo.
pause