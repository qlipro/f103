/*
 * cursor_global.c
 *
 *  Created on: 2026年3月6日
 *      Author: jt
 */

// cursor_global.c
#include "cursor.h"

// 定义全局变量（只在一处定义）
// 注意：这里必须全零初始化，让整个结构体落到 .bss。
// 如果在这里写非零默认值（text_color/width 等），编译器会把带
// history[15][25][18] 的整个结构体放进 .data，flash 里白占 6.8KB。
// 默认值统一在 LCD_InitContext() 里设置。
LCD_Context lcd_ctx = {0};
