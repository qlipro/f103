# STM32F103 串口烧录方法

## 前提条件
- 目标芯片：STM32F103 系列
- 使用 UART1 (PA9/PA10)
- USB-TTL 模块必须是 3.3V 电平
- BOOT0 = 1
- BOOT1 = 0
- 板子断电后重新上电或复位后才进入 bootloader

## 接线
- USB-TTL TX -> PA10 (STM32 RX)
- USB-TTL RX -> PA9  (STM32 TX)
- USB-TTL GND -> STM32 GND

## 串口配置
- 波特率：115200
- 数据位：8
- 校验：EVEN
- 停止位：1
- 流控制：OFF

## 生成二进制文件
如果已经有 ELF 文件，可执行：
```powershell
arm-none-eabi-objcopy -O binary Debug/f103.elf Debug/f103.bin
```

## 烧录命令
在 PowerShell 中运行：
```powershell
& "C:\ST\STM32CubeIDE_1.19.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.win32_2.2.400.202601091506\tools\bin\STM32_Programmer_CLI.exe" -c port=COM14 br=115200 P=EVEN db=8 sb=1 fc=OFF -w Debug/f103.bin 0x08000000
```

> 如果你的串口不是 COM14，请把 `COM14` 替换成实际端口号。

## 烧录完成后
1. 将 BOOT0 设回 `0`
2. BOOT1 保持 `0`
3. 断电重上电或按复位键
4. MCU 会正常从 Flash 启动

## 备注
如果出现 `Timeout error occured while waiting for acknowledgement`，说明 MCU 没进入 bootloader，通常是 BOOT0/BOOT1、接线或电平问题。
如果出现 `Cannot open port`，说明该串口已被占用或端口名不对。