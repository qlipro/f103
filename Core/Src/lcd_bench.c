/*
 * lcd_bench.c
 *
 *  Created on: 2026年11月16日
 *      Author: jt
 *
 * 临时诊断代码：DWT->CYCCNT 测量刷屏耗时，结果经 USART2 输出。
 * 测完把 lcd_bench.h 里的 LCD_BENCH 改成 0 即可从固件里去掉。
 */

#include "lcd_bench.h"

#if LCD_BENCH
#include "LCD.h"
#include "printf.h"
#include "cursor.h"
#include "main.h"
#include "usart.h"
#include <stdio.h>
#include <string.h>

static char bench_line[96];

static void bench_send(const char *s)
{
    HAL_UART_Transmit(&huart2, (uint8_t *)s, (uint16_t)strlen(s), 100);
}

static void bench_print(const char *name, uint32_t value, const char *unit)
{
    snprintf(bench_line, sizeof(bench_line), "%-20s %8lu %s\r\n",
             name, (unsigned long)value, unit);
    bench_send(bench_line);
}

static uint32_t cycles_now(void)
{
    return DWT->CYCCNT;
}

static uint32_t to_us(uint32_t cycles)
{
    return cycles / (SystemCoreClock / 1000000U);
}

void LCD_Bench(void)
{
    uint32_t t0, us, cyc;
    char buf[50];

    /* --- 使能 DWT 周期计数器 --- */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    /* 自检：HAL_Delay(10) 应约为 720000 周期 */
    t0 = cycles_now();
    HAL_Delay(10);
    cyc = cycles_now() - t0;

    bench_send("\r\n=== LCD BENCH: SYSCLK 72MHz, SPI2 18MHz ===\r\n");
    bench_print("dwt_selftest", cyc, "cycles (expect ~720000 for 10ms)");
    if (cyc < 1000)
    {
        bench_send("DWT does not tick on this chip, bench aborted.\r\n");
        return;
    }

    /* 1. 全屏阻塞清屏 */
    t0 = cycles_now();
    LCD_Clear(CYAN);
    us = to_us(cycles_now() - t0);
    bench_print("clear_blocking", us, "us");
    bench_print("  -> fps", us ? (1000000UL / us) : 0, "fps");

    /* 2. 全屏 DMA 清屏（含等待完成） */
    t0 = cycles_now();
    LCD_Clear_DMA(CYAN);
    LCD_WaitForDMA();
    us = to_us(cycles_now() - t0);
    bench_print("clear_dma", us, "us");
    bench_print("  -> fps", us ? (1000000UL / us) : 0, "fps");

    /* 3. 一行 10 字符（8x6 字体）阻塞版 */
    t0 = cycles_now();
    LCD_ShowString(8, 40, "ABCDEFGHIJ", YELLOW, &afont8x6);
    us = to_us(cycles_now() - t0);
    bench_print("str10_blocking_8x6", us, "us");

    /* 4. 同样一行，DMA 版（含等待） */
    t0 = cycles_now();
    LCD_ShowString_DMA(8, 56, "ABCDEFGHIJ", YELLOW, &afont8x6);
    LCD_WaitForDMA();
    us = to_us(cycles_now() - t0);
    bench_print("str10_dma_8x6", us, "us");

    /* 5. LCD_Printf 一行 20 字符（12x8 字体，含背景） */
    t0 = cycles_now();
    LCD_Printf("0123456789ABCDEFGHIJ");
    us = to_us(cycles_now() - t0);
    bench_print("printf_20chars_12x8", us, "us");

    /* 6. 单字符 12x8（LCD_Printf 的原子单位） */
    t0 = cycles_now();
    LCD_ShowChar(8, 60, 'A', YELLOW, CYAN, &afont12x8);
    us = to_us(cycles_now() - t0);
    bench_print("showchar_12x8", us, "us");

    /* 7. 预览区大小 96x12 的局部清屏 */
    t0 = cycles_now();
    LCD_ClearArea(8, 120, 96, 12, CYAN);
    us = to_us(cycles_now() - t0);
    bench_print("cleararea_96x12", us, "us");

    /* 8. 主循环里每圈刷新 "inpmode" 行的等价开销 */
    snprintf(buf, sizeof(buf), "inpmode:0");
    t0 = cycles_now();
    LCD_ShowString_DMA(8, 145, buf, RED, &afont8x6);
    LCD_WaitForDMA();
    us = to_us(cycles_now() - t0);
    bench_print("loop_inpmode_line", us, "us");

    /* 9. 启动渐变单帧平均耗时（连测 4 帧） */
    t0 = cycles_now();
    for (uint16_t i = 0; i < 4; i++)
    {
        LCD_Clear_DMA((uint16_t)(i * 0x0410));
    }
    LCD_WaitForDMA();
    us = to_us(cycles_now() - t0) / 4;
    bench_print("gradient_frame_avg", us, "us");

    bench_send("=== bench done ===\r\n");
}

#endif /* LCD_BENCH */
