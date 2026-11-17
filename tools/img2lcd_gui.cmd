@echo off
rem 打开 LCD 图片转换/发送界面（默认串口 COM9，可在界面里改）
set "PORT=COM9"
start "" powershell -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "%~dp0img2lcd_gui.ps1" -Port %PORT%
