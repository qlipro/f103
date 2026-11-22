# 项目约定与踩坑记录（改代码前必读）

> 本文件里的每条规则都对应一次真实事故。改固件或工具前先读一遍，
> 尤其是最后的「不要再犯」清单。

## 一、串口协议（`L F <ver> ...`）

| ver | 含义 | 说明 |
|---|---|---|
| `'1'` | v1 RGB565 整帧 | 单张图；收到即 `hold_forever = 1` |
| `'2'` | v2 RGB332 整帧 | `mode`：0=raw，1=RLE；动图/抓屏用 |
| `'3'` | 同 `'2'`，但**保持显示** | 单帧静态图，豁免空闲恢复；工具在连续抓屏首帧会把 `'2'` 改成 `'3'` |
| `'4'` | 图块增量 | 头：`color, tile_cnt, len_lo, len_hi, seq`；每块：`tx, ty, enc, len_lo, len_hi, payload` |

`'4'` 帧的 `color` 字节：**bit0 = 颜色**（0=RGB332，1=RGB565），**bit7 = 静态标记**
（单张图片，板子 `hold_forever=1`，不被空闲清屏；连续抓屏不带这一位）。

**硬性要求**：新增版本字节前，必须同时 grep 两端确认没被占用：

```
grep "frame\[2\]" tools/img2lcd_gui.ps1
grep "hdr\[2\] ==" Core/Src/display_mode.c
```

图块曾经错误地占用了 `'3'`，导致连续抓屏第一帧（会被改成 `'3'`）被当成图块解析，板子直接乱套。

## 二、硬件事实（不要再试错）

- **STM32F103 的 USART 没有 OVER8**：CR1 bit15 是保留位，只有 16 倍过采样。
  USART2（APB1 = 36 MHz）上限 = 36 / 16 = **2.25 Mbps**。
- 2 Mbps 是两端都整除的最佳档（固件 BRR=18，探针 BRR=42）。
- 按 F4 的 OVER8 写 BRR 会让**所有档位速率减半**，连 2M 都不通。
- 探针（STM32F411 free-dap）的 UART 桥在 **USART2 = PA2/PA3**；
  PA9 是 `OTG_FS_VBUS`，且有 BSP 代码会把它改回输入，不要拿来当 UART。

## 三、模式退出逻辑（display / motor / servo 必须一致）

退出一个"功能模式"时，只恢复屏幕和串口是不够的，必须像 motor 那样：

```c
tag_reset();          // 清模式标签
mask = 0;             // 回到根菜单
cmd_tag = 0;
cmd_level = 0;
last_position = (int16_t)(__HAL_TIM_GET_COUNTER(&htim1) / 3);  // 编码器基准
last_rotate_time = HAL_GetTick();
timer_active = 0;
while (KEY 仍按下) HAL_Delay(10);   // 等松手
```

只做屏幕恢复、不做 `mask/cmd_tag/cmd_level` 清零的症状：
**退出后旋钮/按键像空转，必须重启才能用。**

`Display_Exit()` 里还要做到：

- 有上限地等 SPI：`while (!spi_ready() && ++guard < 2000000u) {}`（无上限会死机）；
- 清 `tile_* / streaming / rle_state / left_bytes / hold_forever / at_default` 等半截状态；
- 排空 USART 残留字节并清 NE/FE/ORE；
- 最后才 `uart_set_baud(115200)`（顺序：先停 DMA，再改波特率）。

## 四、工具端（PowerShell）

- `tools/img2lcd_gui.ps1` 是 **UTF-8 带 BOM**。
  编辑时不能丢 BOM，否则 PowerShell 5.1 按 ANSI 解析：中文变乱码、脚本报语法错。
- `tools/launcher/build.ps1` 必须保持**纯 ASCII**。
- **0 字节 ≠ 失败**：图块模式下"画面没变"会返回空数组。调用方必须写成

  ```powershell
  if ($null -eq $script:frame) { break }                    # 真没抓到
  if ($script:frame.Length -eq 0) { Start-Sleep -Milliseconds 5; continue }  # 没变化
  ```

  把空数组当"抓帧失败"会导致连续抓屏自己退出。
- **空数组返回会被吞**：PowerShell 里 `return $arr`（空数组）等于"没有输出"，
  调用方拿到的是 `$null`。函数要返回可能为空的数组时必须写 `return ,($arr)`，
  否则调用方的 `if ($null -eq $x)` 会把"画面没变化"误判成抓帧失败。
- **C# 编码器已独立成文件**：`tools/enc/encoder.cs`、`tools/enc/adaptive.cs`。
  `img2lcd_gui.ps1` 启动时用 `Get-Content -Raw` 读它们（只在 `powershell -File` 直接跑时用，
  打包版 exe 已在编译期把类型编进去）；`build.ps1` 也直接读这两个文件。
  **改编码器就改 .cs，不要再往 .ps1 里塞 here-string。**
- **可调参数集中在 `$script:cfg`**（链路速率、安全帧大小、发送超时、排空比例），
  不要再往代码里写 130000 / 20000 / 0.075 这类数字。
- 打包前先关掉正在运行的 `dist\f103_tool.exe`，否则 exe 被占用无法替换。

## 五、验证方法（改完必须跑）

- **编码器**：从 `.ps1` 抽出 C# → `Add-Type` → 用合成的 128×160 BGRA 调 `Build`，
  逐字节检查帧头、图块头、总长度、颜色标志位。
- **固件**：`Debug` 目录 `make -j8 all` → `arm-none-eabi-objcopy -O binary` →
  `py -m pyocd load -t stm32f103c8 -f 1M Debug\f103.bin`；
  烧完读回 `0x08000000`，首字应为 `0x20005000`（初始 SP）。
- **协议/帧率**：`tools\tile_test.ps1`（v4 图块）。

## 六、不要再犯

1. 复用版本字节（`'3'` 被图块抢走 → 静态图失效、连续抓屏全乱）。
2. 给 F103 加 OVER8（所有档位减半，2M 也不通）。
3. 把"无变化"当"失败"（连续抓屏自己退出）。
4. 模式退出不重置 `mask/cmd_tag/cmd_level`（退出后不能继续输入）。
5. `while (!spi_ready())` 不设上限（退出时可能死机）。
6. 改 `.ps1` 丢掉 UTF-8 BOM（中文全乱、语法报错）。新增带中文的 `.ps1` 也必须带 BOM
   （`cam_source.ps1` 曾漏 BOM，PowerShell 5.1 下直接语法错）。
7. 用打包版测试新功能（`dist\f103_tool.exe` 里是编译期快照，必须重新打包）。
8. 没确认外设/位/引脚是否存在就写驱动（F1 没有 OVER8；PA9 是 VBUS；PA13/PA14 是 SWD）。
9. **把 C 源文件按 GBK 打开/保存**。2026-11-20 修过一次：`display_mode.c` 被反复
   UTF-8↔GBK 转码，膨胀到 1.37 MB、整文件乱码；`main.c` / `LCD.c` 也有 5 层左右的
   乱码。现在所有 `.c/.h` 都是 **UTF-8（无 BOM）**，编辑器一律按 UTF-8 打开；
   看到 `闂傚倸...` 或整行几千字符，说明又转码了，别保存，先从 git 恢复。
10. **串口版用 `-O0` 编译**。`-O0` 完全不优化，代码膨胀到**超出 64 KB Flash 1716 B、
    链接直接失败**，且 RAM（栈/`.bss`）也更大。串口版一律 `-Os -flto`，详见 10.3。

## 七、栈只有 1.5 KB：禁止大局部数组

链接脚本 _Min_Stack_Size = 0x400，加上未使用的 heap 也只有约 1.5 KB。

LCD_Clear() 原来用 `uint8_t d[X_MAX_PIXEL*8*2]`（2048 B）的栈数组，
每次清屏都会把栈压进 .bss，踩掉 newlib 的 `__sf`（stdio 文件表）。
症状：**界面的框能画出来，但所有文字消失**（文字要经 sprintf/snprintf 排版）。
已改成 256 B 分块写。

同类地雷（**2026-11-18 已全部清理**：`LCD_ReadLine`/`LCD_ShowString_DMA`/`LCD_ShowStringBG_DMA` 已删除，
`LCD_Bench` 收进 `#if LCD_BENCH`；再次新增类似函数时按分块处理，不要用 static 顶——RAM 很紧）：

当时清理掉的两处（留档，别再加回来）：

- `LCD_ReadLine()`：`uint8_t buf[h*X_MAX_PIXEL*3]`，最大 4,608 B
- `LCD_ShowString_DMA()`：`uint8_t lcd_buffer[2048]`（把栈数组交给 DMA 后立刻返回，本身就是错的）

规则：**局部数组不超过 256 B**；需要整屏缓冲就分块写。
"画面正常但没有文字"优先怀疑栈溢出踩了 stdio。

## 八、其它已踩过的坑

1. **`Send-CurrentFrame` 的尺寸校验不能套在 `'4'` 图块帧上**。
   图块帧第 4~7 字节是 图块数/长度/序号，按宽高解析会得到 76x60160 这种值，
   直接触发"拒绝发送"。校验写成 `if ($fv -ne '4' -and (尺寸不符))`。

2. **单张图片三种协议的"保持"标记各不相同**：
   - RGB332 整帧：工具把 `'2'` 改成 `'3'`（固件 `hold_forever=1`）
   - 真彩色 v1：固件本来就对 `'1'` 置 `hold_forever=1`，工具不用改
   - 图块 `'4'`：工具把 color 字节 bit7 置 1，固件解析时 `hdr[3] & 0x01` 取颜色、
     `hdr[3] & 0x80` 取保持

3. **pyOCD 偶发 `SWD/JTAG communication failure (No ACK)`**：重试一次即可，
   不要据此判断板子坏了（本次就是重试后正常，读回 `0x20005000`）。

4. **改 C 文件不要用 `IndexOf("\r\n}")` 找函数结尾**：函数体内有缩进的 `}` 会提前命中，
   曾把 `Display_Poll` 整个删掉（文件从 1140 行变 873 行）。要么按行号 + 括号匹配，
   要么用唯一的小片段替换。

5. **`LCD_ShowString_DMA` 把栈数组交给 DMA 后立刻返回**：即使不溢出，
   DMA 读到的是函数返回后的栈内容。改成分块/静态缓冲后才是安全的。

## 九、动手前先确认"这个外设真的存在"

写任何外设代码前，按下面四步确认，缺一不可：

1. **型号 / 参考手册**：这个外设、这个寄存器位真的存在吗？
   - 例：STM32F103 的 USART **没有 OVER8**（CR1 bit15 是保留位），只有 16 倍过采样，
     上限 = fPCLK/16（USART2 在 APB1=36 MHz，最大 2.25 Mbps）。
     按 F4 的经验写 OVER8，会把所有档位的实际速率减半，连 2M 都不通。

2. **头文件 / 宏**：HAL 或 CMSIS 头里有没有对应宏？没有就别硬写魔数位，
   先翻手册确认位定义再写。
   - 例：F1 的 HAL 头里没有 `USART_CR1_OVER8`，当时硬写 `(1<<15)` 就是没查。

3. **引脚复用**：这个脚是不是已经被别的功能占了？先看 `board.h`、`*_MspInit()`、
   CubeMX 的 GPIO 配置，再决定用哪个脚。
   - 例：探针的 PA9 是 `OTG_FS_VBUS`，BSP 会把它重新配成输入；PA13/PA14 是 SWD。

4. **时钟可达性**：外设挂在哪条总线、PCLK 多少、分频后能不能到目标值。
   - 例：USART2 在 APB1(36 MHz)，16 倍过采样上限 2.25 Mbps，3 Mbps 在 F103 上不可能。

**验证手段**：写完先读回寄存器确认（CR1/BRR/CR3/GPIOx->MODER 等），
不要只看代码"应该生效"。本次探针串口完全没数据，就是 `HAL_UART_Init` 那段块没执行，
读回 CR1 才发现 TE/RE 根本没置位。

## 十、本机可用工具（烧录 / ffmpeg / 编译）

### 10.1 DAPLink 烧录（STM32F103）

- 探针：`free-dap stm32f411blackpill CMSIS-DAP`，Unique ID `3492387F3233`，
  USB VID:PID `0d28:0204`（就是本项目自己编译的 free-dap 固件）。
- pyOCD **不在系统 PATH**，装在：`C:\Users\jt\AppData\Local\Temp\pyocd_pkg`（0.46.0）。
  - 用前先设 `$env:PYTHONPATH="C:\Users\jt\AppData\Local\Temp\pyocd_pkg"`，再 `py -m pyocd ...`；
  - 该目录在 TEMP 下，**需要 danger-full-access 权限**。在 workspace-write 下 Python 读不到包，
    会报 `No module named pyocd.__main__`——**不是包坏了，是权限**；
  - 如果 TEMP 被清理，重装：`py -m pip install --target "$env:TEMP\pyocd_pkg" pyocd`（需联网）。

烧录流程：

```powershell
# 1) 编译（在 Debug 目录）
$makeBin="C:\ST\STM32CubeIDE_1.19.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.make.win32_2.2.200.202604021615\tools\bin"
$env:PATH="$makeBin;$env:PATH"
Push-Location C:\Users\jt\Desktop\stm\f103\Debug; make -j8 all; Pop-Location

# 2) 转 bin / hex
$oc="C:\ST\STM32CubeCLT_1.20.0\GNU-tools-for-STM32\bin\arm-none-eabi-objcopy.exe"
& $oc -O binary Debug\f103.elf Debug\f103.bin
& $oc -O ihex   Debug\f103.elf Debug\f103.hex

# 3) 烧录（需 danger-full-access）
$env:PYTHONPATH="C:\Users\jt\AppData\Local\Temp\pyocd_pkg"
py -m pyocd load -t stm32f103c8 -f 1M Debug\f103.bin

# 4) 校验：读回向量表首字应为 0x20005000
py -m pyocd commander -t stm32f103c8 -f 1M -c "read32 0x08000000"
```

常见问题：

- `SWD/JTAG communication failure (No ACK)` / `Target not detected`：**重试一次即可**，
  多半是板子还在忙上一次烧录，不是坏了。
- `No module named pyocd.__main__`：先检查是不是没给 danger-full-access。
- 烧录/验证前先关掉正在运行的 `dist\f103_tool.exe`（它占着串口，会挡住你连板子看效果）。

### 10.2 ffmpeg

- **不在 PATH**，实际可执行文件是 **`D:\FormatFactory\ffmpeg.exe`**（Format Factory 自带，7.1）。
- `tools\img2lcd_gui.ps1` 的 `Get-Ffmpeg` 查找顺序：PATH → `D:\FormatFactory\ffmpeg.exe`
  → `C:\ffmpeg\bin\ffmpeg.exe` → `%USERPROFILE%\ffmpeg\bin\ffmpeg.exe`。
- 直接调用：`& 'D:\FormatFactory\ffmpeg.exe' -i 输入.mp4 ...`
- 同目录**没有 ffprobe**，要探测媒体信息就用 `ffmpeg -i`。

### 10.3 编译工具链

- make：`C:\ST\STM32CubeIDE_1.19.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.make.win32_2.2.200.202604021615\tools\bin`
- GCC / objcopy / nm / size：`C:\ST\STM32CubeCLT_1.20.0\GNU-tools-for-STM32\bin`
- 构建目录 `Debug`，产物 `Debug\f103.elf` / `.bin` / `.hex`；
  全量重编：删掉 `Debug\**\*.o` 再 `make -j8 all`。

**编译选项：一律用 `-Os -flto`，不要用 `-O0`**（2026-11-21 实测）：

- **Flash**：`-O0` 完全不优化（不内联、不常量折叠、不删死代码），串口版**直接超出
  64 KB Flash 1716 字节、链接失败，根本装不下**；`-Os -flto` 只要
  `text 38564 + data 336 ≈ 38.9 KB`，代码量约为 `-O0` 的 1/1.7。
- **RAM**：同样 `-Os -flto` 更省。`-O0` 局部变量不合并、栈帧大、`.bss` 更大；
  `-Os -flto` 有跨文件内联 + 死代码删除（`-flto` 是链接期优化），栈和 `.bss` 都更小。
- **`-O0` 唯一的价值是好调试**（变量不被优化、单步直观），代价是又大又费 RAM。
  只有需要单步调试、且确认代码能塞进 64 KB 时，才临时切 `-O0`。
- **改编译选项后 make 不会自动重编**（make 只认时间戳），必须删掉 `*.o` 全量重编，
  否则新选项不生效。

### 10.4 屏幕模拟器（tools\sim，设备侧）

不接屏时用它看工具发来的画面，并提供虚拟编码器。**固件不用改**，模拟器吃的就是工具发的协议。

- `tools\sim\lcd_sim.cs`：协议解码 + 128x160 帧缓冲（支持 v1 / v2 / RLE / `'3'` / `'4'` 图块，
  规则与第一节完全一致）；
- `tools\sim\lcd_sim.ps1`：WinForms 界面 = 屏幕 + 虚拟编码器（旋钮 + 按钮）+ 两个串口。

运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\sim\lcd_sim.ps1
# 指定端口：-Port COM9 -Baud 2000000 -EncPort COM10
# 自检（解码器）：-SelfTest
```

**串口怎么接**：工具 → 模拟器 需要一对虚拟串口（com0com / Virtual Serial Port Driver）。
本机现状：`COM8 = \Device\USBSER000`（探针），`COM9 = \Device\Serial2`（主板原生串口），
**不是一对**，所以要么装 com0com 建一对，要么给两边都加 TCP 传输（还没做）。

**虚拟编码器事件格式**（走"事件串口"，默认 115200，CRLF 结尾）：

| 事件 | 内容 |
|---|---|
| 旋钮顺时针一格 | `E:+1` |
| 旋钮逆时针一格 | `E:-1` |
| 按钮按下 | `B:1` |
| 按钮松开 | `B:0` |

旋钮操作：鼠标滚轮，或按住上下拖（18 px 一格）。

## 十一、链路实测与遥测（2026-11-18）

2 Mbps + free-dap 探针，连续抓屏实测（板子侧 `rx_overrun = 0`，`rx_count()` 长期 1~2 B）：

| 模式 | 每帧 | 帧率 | 吞吐 |
|---|---|---|---|
| 真彩色 v1 整帧 | 40,968 B | 4.3 fps | ~176 KB/s |
| 332 + RLE 抓屏 | ~10.4 KB | 13.3 fps | ~135 KB/s |

结论：

- **F103 不是瓶颈**：积压恒 ≈0、溢出恒 0，瓶颈在 PC → 探针 → USART2 这一段；
- 2 Mbps 物理上限 250 KB/s，所以真彩色整帧最多 6 fps —— 这是算术，不是调优能绕过的；
- 工具 `LinkBytesPerSec` 已从 130000 提到 **190000**（130000 时每帧白睡约 20 ms，直接吃掉 1/3 帧率）；
- 探针 `uart_bridge.c` 一次只搬 `CDC_TRANSFER_SIZE = 64` B，是下一个可挖的点（改 256/512 + 循环搬空，预期 +30%）；
- 想上 30 fps 只有两条路：**少发字节（`'4'` 图块只发变化块）** 或 **换更快链路（USB CDC 中转）**。

板子回送的链路遥测（固件 `display_mode.c` 的 `tlm_poll()`，每 100 ms 一帧，共 7 字节）：

```
A5 05 flags backlog_lo backlog_hi ovf_lo ovf_hi
      flags bit0 = 自上次上报以来 overrun 有增加
```

工具连续抓屏时每秒打一行 `链路: 积压峰值 … 溢出累计 …`：
**积压贴着 1536 = 板子快吃不下；溢出 >0 = 已经丢字节（画面会错位，必须降速）。**

统计口径：连续抓屏的 KB/s 必须用**累计字节**算（`$sentBytes`），
不能用“当前帧大小 × 帧数”——中途切模式会虚高（实测真彩色报出 307 KB/s，比 2 Mbps 理论上限还高 26%）。

## 十二、USB CDC 版固件（DebugUSB，2026-11-19 实测）

板子原生 USB（PA11/PA12）跑 USB 2.0 全速 CDC，PC 上枚举成"USB 串行设备"，
VID:PID = `0483:5740`（本机现在是 **COM10**）。**这一版不需要探针、不需要 USART2**，
12 Mbps 全速 + CDC 的 NAK 反压（不回 ACK 就是流控），所以不会因为"发太快"丢字节。

### 12.1 构建 / 烧录

`DebugUSB/` 是**独立的 CubeIDE 构建树**（与 `Debug/` 并列，互不影响）：

```powershell
$makeBin="C:\ST\STM32CubeIDE_1.19.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.make.win32_2.2.200.202604021615\tools\bin"
$gccBin="C:\ST\STM32CubeCLT_1.20.0\GNU-tools-for-STM32\bin"
$env:PATH="$makeBin;$gccBin;$env:PATH"
Push-Location DebugUSB; make -j8 all; Pop-Location

& "$gccBin\arm-none-eabi-objcopy.exe" -O binary DebugUSB\f103.elf DebugUSB\f103.bin
$env:PYTHONPATH="C:\Users\jt\AppData\Local\Temp\pyocd_pkg"
py -m pyocd load -t stm32f103c8 -f 1M DebugUSB\f103.bin
```

- **`-DUSE_USB_CDC` 写在 `DebugUSB/Core/Src/subdir.mk` 这类自动生成文件里**。
  用 CubeIDE 重新生成 makefile、或从 `Debug/` 拷构建文件，这个宏就没了 ——
  编译出来的固件会悄悄退回 USART2 版，但 ELF 照样成功。改完先
  `Select-String DebugUSB/Core/Src/subdir.mk USE_USB_CDC` 确认一下。
- `make all` 只产出 ELF，**不生成 bin**：烧之前记得手动 objcopy（否则烧的是上一次的旧 bin）。

### 12.2 固件侧改动（相对串口版）

- `usbd_cdc_if.c`：CDC 收到的字节直接塞进 `display_mode.c` 的 RX 环
  （`Display_UsbRx`），**解析器一行没改**；只有环里剩余空间 ≥64 B 才重新挂端点，
  否则让主机吃 NAK —— 这就是"不丢字节"的来源，别为了吞吐把它改成无条件 re-arm。
- `DISPLAY` 的 RX 环在 USB 版缩到 **768 B**（RAM 只剩约 1.9 KB 栈），
  连续抓屏工具日志里的"RX 环 768"就是它。
- 链路遥测（`A5 05 …`）改走 `CDC_Transmit_FS`，格式与串口版完全一致。
- `'B'`（改波特率）这类 USART 命令在 USB 版没有意义：工具已跳过，不会再发 `LFB..Z`。
- 资源账：`text 46548 / data 696 / bss 18864`，栈约 1.9 KB —— 继续加缓冲前先看这个数。

### 12.3 实测（2026-11-19，COM10，积压/溢出均 0）

| 模式 | 每帧 | 帧率 | 吞吐 |
|---|---|---|---|
| v2 RGB332 **raw**（照片） | 20,488 B | 11.0 fps | 220 KiB/s |
| v2 RGB332 **RLE**（色块图） | 4,858 B | **35.1 fps** | 167 KiB/s |
| v4 图块（64 块 rgb565，合成） | 33 KB | ~9.6 帧/s | 310 KiB/s |

对比第十一节的串口版（332+RLE 13.3 fps / 135 KB/s），RLE 抓屏宽到 **2.6 倍**；
此时瓶颈已经不是链路，而是**板子的取像素/刷屏路径**（220~310 KB/s 像素字节）。
纯解析不刷屏的上限约 **440 KiB/s**（`tools\usb_bench.ps1 -NoDraw`），
也就是说还有约一倍的余量留给"少发字节"的优化。

### 12.4 工具侧（`img2lcd_gui.ps1`）

- `Test-UsbCdcPort`：读注册表把 COM 名映射回 `VID_0483&PID_5740`（本机 WMI 被限制，
  查 `Win32_PnPEntity` 会 Access Denied，别再用 WMI）。
- USB 端口上：**跳过 `Sync-BoardBaud`**（波特率无意义）、**`rateCap = 0` 不限速**
  （`F103Port::WriteFrame` 直接整帧 `Write`，靠板子 NAK 反压）、
  连续抓屏的限速改用 `cfg.UsbBytesPerSec = 300000`（原来的 190 KB/s 会把 USB 压回 UART 水平）。
- 串口端口行为完全不变（UART 链路仍然必须限速，整速推会溢出花屏）。

### 12.5 验证脚本

```powershell
# 解析/链路上限（不刷屏，-NoDraw）与整帧压测（会刷屏）
powershell -NoProfile -File tools\usb_bench.ps1 -Port COM10 -Seconds 5
powershell -NoProfile -File tools\usb_bench.ps1 -Port COM10 -Seconds 5 -NoDraw

# 真实协议端到端：用 GUI 同一个编码器出 v2 帧，整速发 N 帧并读遥测
powershell -NoProfile -File tools\usb_frame_test.ps1 -Port COM10 -Frames 30 -Image tools\color_bars.png
```

判读：`overrun 0` 且 `backlog peak ≤ 64` 才叫"链路没问题"；overrun > 0 说明有字节被丢，画面会错位。

### 12.6 性能剖析（2026-11-19 02:15，带 DWT 计数器的固件）

在 `Display_Poll` 的解析循环和 `band_flush` 的等待环里加了 `DWT->CYCCNT` 计数（读 RAM 地址即可，不改协议），抓屏 6 秒实测：

| 指标 | 实测值 | 含义 |
|---|---|---|
| 解析循环耗时 | **1.11 µs/字节**（≈0.9 MB/s） | CPU 处理能力，还有 3 倍余量 |
| 分带 DMA 等待 | **0.2 µs/band，占比 0.0%** | 分带流水不是瓶颈（SPI 18 MHz 远快于解析） |
| 解析循环占空比 | **约 30%** | 70% 时间在等数据 → **瓶颈在 USB 传输** |
| 实际链路吞吐 | ~267 KB/s（19 KB/帧 @ 11.4 fps） | 工具每 4 KB 一次 `WriteAsync` 被完成延迟卡住 |

结论：**板和 SPI 都不是瓶颈，"每 4 KB 一次 WriteAsync" 才是**。同一个台架把整帧一次
写进去能到 440 KB/s（`tools\usb_frame_test.ps1` 就是整帧写）。

对应改动：`Send-Bytes` 在 USB 端口上（`-LinkBps > 0`）把 chunk 设成整帧长度，
一次写完；串口仍按 4096 分块（串口那套节奏是调好的，不要动）。

计数器地址（这一版固件，换固件要重新用 `arm-none-eabi-nm` 查）：
`dbg_cyc_loop=0x2000109C`、`dbg_cyc_wait=0x20000D14`、`dbg_bytes=0x200005DC`、`dbg_bands=0x20000D18`。
读法：`py -m pyocd commander -t stm32f103c8 -f 1M -c "read32 0x2000109C" ...`（**抓屏时也能读，SWD 不占串口**）。

### 12.7 面板 RST/DC 换脚（2026-11-19，PB4/PB3 → PB12/PB14）

USB 版原来把面板的 RST/DC 放在 **PB4(NJTRST)/PB3(JTDO)**，靠 `__HAL_AFIO_REMAP_SWJ_NOJTAG()`
把它们变成 GPIO。后果：**用 SWD 复位/烧录时，这两个脚在 `MX_GPIO_Init()` 之前仍归 JTAG**，
屏的硬复位脉冲落不到面板上；一旦面板被中断在半帧状态，连软复位（`0x01`）都救不回来，
**只有彻底断电（拔插 USB）才恢复**——表现为"一烧固件就白屏"。

现在改成 **RST = PB12、DC = PB14**（普通 GPIO，紧挨 SPI2 的 PB13/PB15，与 SWD/JTAG 无关）。
`PA15`(LCD CS) 仍是 JTDI，所以 `NOJTAG` 那条 remap 还要保留。

接线（USB 版）：`SCK=PB13  MOSI=PB15  CS=PA15  RST=PB12  DC=PB14`
（串口版仍是 `RST=PA11  DC=PA12  CS=PA15`，改脚只在 `#ifdef USE_USB_CDC` 分支里）。

### 12.8 USB 版代码隐患清单（2026-11-19 夜）

**已修：CDC OUT 端点可能永久不重挂**。`CDC_RxPoll()` 原来只在 `Display_Poll()` 里调用，
而 main 只在 `Display_IsActive()` 时调 `Display_Poll()`。所以一旦 `rxPaused=1`（环暂时满）
且此时退出 display 模式（按键 / 模式结束），端点就再也挂不上，主机写全部阻塞：
工具报"串口写入超时"→ 再打开就是"设备没有发挥作用"，**只能拔插 USB**。
修复：`main.c` 的 `while(1)` 开头无条件调 `CDC_RxPoll()`（仅 `USE_USB_CDC`）。

**软断开（USB->CNTR 的 PDWN 位）**：目的是让主机在 SWD 复位后重新枚举（否则复位太短，
主机保留旧地址，打开端口报"设备没有发挥作用"）。历史：`USBD_Init` 之前 30 ms 会停在 suspend；
`USBD_Start` 之后 100 ms 也报不行；**现在改成之后 200 ms/200 ms 再试**（`usb_device.c`）。
若设备仍停在 suspend（CNTR 的 FSUSP=1、COM 口消失），就把它撤掉，烧录后照旧物理拔插一次。

**待查（未修）**：

1. **栈余量**：`arm-none-eabi-nm` 显示 `__sf`（newlib stdio 文件表）在 `0x20004530`，
   距 `_estack`(0x20005000) 只有 **2456 B**；链接脚本预留的 heap+stack 只有 1536 B。
   任何深调用（`sprintf/vsnprintf`）都可能踩到 `__sf`，症状就是"画面在刷、文字全没"的白屏。
   查法：用 SWD 从 `_ebss` 到当前 SP 之间涂 `0xDEADBEEF`，跑一段时间再读回，看最深用到哪。
2. 遥测 `tlm_poll()` 把**栈数组** `uint8_t f[7]` 交给异步的 `CDC_Transmit_FS`；
   F1 的 HAL 是同步拷进 PMA，暂时安全，但建议改 `static`（和 §七 同一个教训）。
3. `band_reset()` 在帧首会丢掉"已排队但没启动"的 band（我加的，只影响一帧的 8 行，视觉问题）。

**白屏按现场实测是杜邦线接触问题**，不是固件：线一松就白屏/收不了，重插或压实就好。
固件侧的"进 display 重初始化面板"试过（`4feba40`），已按要求回滚，不再做这个自愈。

## 十三、舵机模式（两路 TIM4，2026-11-20）

- **通道**：S1 = PB8/TIM4_CH3，S2 = PB9/TIM4_CH4；PSC=719、ARR=1999 → 50 Hz，
  1 tick = 10 µs，脉宽 500..2500 µs。
- **入口**：`func > servo > servo1 / servo2`（mask `0x113` / `0x213`，第三层选路）。
  只驱动选中的一路，另一路保持最后位置；`servo_sel` 定义在 `cmd_process.c`。
- **位置**：`servo_pos[2]` 独立保存（0..200，100 = 1.5 ms 中位）。进模式只同步一次
  TIM1 编码器基准，之后按旋钮增量累加；退出再进不跳，TIM1 计数回绕也不跳
  （增量超过 ±50 视为回绕/异常，按 0 处理）。
- **显示**：像温湿度读数一样写进文本框——进入时新起一行 `servo1:  90d`
  （角度 = pos*0.9，0..180），转旋钮时用 `LCD_SetCurrentLine()` **原地刷新这一行**，
  不堆历史行。在数据页进入时，这一行记入 cmdlog，按键退出时和其它命令结果一样搬到草稿页。
- **退出**：按键 `tag_reset()` 清 `servo_tag`，PWM 保持最后位置（不抖回中位）。
- 两路 API：`Servo_SetPulseUs(ch, us)` / `Servo_SetPosition(ch, pos)`，
  `ch = SERVO_CH1(0) / SERVO_CH2(1)`。