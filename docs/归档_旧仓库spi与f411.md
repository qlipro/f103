# 旧仓库归档：spi（spi3）与 f411spi（f411）

> 2026-12-03 归档。f103 是 2026-11 起的当前工程；下面两个仓库是 2026-03 的早期版本，
> 内容已被 f103 覆盖，只读保存，不再维护。

| 原目录 | GitHub 仓库 | 时期 | 提交数 | 说明 |
|---|---|---|---|---|
| `stm\spi3` | `qlipro/spi`（分支 `main`） | 2026-03-02 ~ 03-10 | 8 | 第一版 F103 + ST7735S 面板：字体/字符输入/AHT20/MPU6050 |
| `stm\f411` | `qlipro/f411spi`（分支 `master`） | 2026-03-19 | 2 | 移植到 F411CEU6（BlackPill）：舵机/编码器/DRV8833 |

## 归档做法

1. `spi3` 里 2026-03 起一直未提交的改动（临时输入缓冲、AHT20 初始化错误处理、
   printf 精简）已在归档前提交并推送：`06c1f38`。
2. f103 仓库新增两个**独立历史**分支（不并入 master，互不影响）：
   - `archive/spi` → `06c1f38`
   - `archive/f411` → `867209b`
3. GitHub 上 `qlipro/spi`、`qlipro/f411spi` 已设为 **Archived（只读）**。
4. 本地目录 `C:\Users\jt\Desktop\stm\spi3`、`...\f411` 原样保留（未被删除）。

## 查看方式

```powershell
git log archive/spi --oneline          # 7 条原始提交 + 1 条归档前 WIP
git show archive/spi:Core/Src/main.c   # 直接看某个文件的历史版本
git log archive/f411 --oneline
```

## f103 里没有、只存在于归档的内容

| 文件 | 用途 | f103 的替代 |
|---|---|---|
| `Core/Src/6050.c`、`Inc/6050.h`、`6050cfg.h` | MPU6050 加速度计驱动 | 未使用（改为 TIM1 编码器 + TIM4 舵机） |
| `Core/Src/adc.c`、`Inc/adc.h` | ADC 采样 | 未使用 |
| `Core/Src/cmd_field.c`、`Inc/cmd_field.h`（仅 spi3） | 早期命令字段输入 | `cmd_process.c` + `ui.c` + `mystring.c` |
| `spi3.ioc` / `f411.ioc` | 各自的 CubeMX 工程快照 | `f103.ioc`；F411 构建 `DebugF411/` 为手工维护，不依赖 .ioc |
| `STM32F411CEUX_RAM.ld`（仅 f411） | F411 把代码搬 RAM 的链接脚本实验 | 未采用 |
| `Core/Startup/startup_stm32f411ceux.s`（仅 f411） | F411 启动文件 | `Core/Startup/startup_stm32f411xe.s` |

其余源文件（LCD.c、printf.c、main.c、aht20.c、cursor*.c、font.c 等）在 f103 中均为**更新且更完整的版本**。
