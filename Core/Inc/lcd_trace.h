/*
 * lcd_trace.h
 *
 * 屏幕追踪（PC 端模拟屏用）
 * ---------------------------------
 * 定义 LCD_TRACE=1 时，LCD.c 里所有发给 ST7735S 的字节不再走 SPI，
 * 而是连同当时的 DC 电平一起打包，从 USART2 发出去（默认 2 Mbps）。
 * PC 端 tools\sim\lcd_sim.ps1 里的 ST7735S 模型按同样的命令语义还原画面，
 * 于是不接屏也能看到固件"点亮屏幕"的完整结果。
 *
 * 帧格式（每条 LCD_TRACE 记录）：
 *   A5 5A len_lo len_hi dc  data[len]
 *   dc: 0=命令(CS 期 DC=0)，1=数据
 */
#ifndef INC_LCD_TRACE_H_
#define INC_LCD_TRACE_H_

#include <stdint.h>

#ifndef LCD_TRACE
#define LCD_TRACE 0
#endif

#if LCD_TRACE
/* 初始化：把 USART2 切到 2 Mbps（与 PC 端模拟器一致） */
void LCD_Trace_Init(void);
/* 记录一次整块 SPI 写入 */
void LCD_Trace_Write(uint8_t dc, const uint8_t *data, uint16_t len);
#endif

#endif /* INC_LCD_TRACE_H_ */
