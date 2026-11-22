/*
 * LCD.c
 *
 * ST7735S 128x160 SPI 面板驱动：命令/数据、窗口、清屏（阻塞与 DMA 两种）、
 * ASCII 文字绘制，以及给图块/分带模式用的流式窗口接口。
 *
 * RAM 约束：局部数组一律 <= 256 B；整屏/整行的缓冲放 .bss（lcd_scratch），
 * 绝不放到栈上（1.5 KB 栈，整屏数组会踩掉 newlib 的 __sf，症状是"有框没字"）。
 */

#include "LCD.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "spi.h"
#include "font.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>


volatile uint8_t dma_busy = 0;
volatile uint8_t dma_clear_active = 0;

/* DMA 清屏的双缓冲：每块 8 行 = 128*8*2 = 2048 B。
 * display_mode.c 的分带缓冲也借用这两块（开机清屏和展示模式时间上互斥），
 * 所以不能改成局部数组。 */
uint8_t lcd_scratch[2][X_MAX_PIXEL * 8 * 2] __attribute__((aligned(4)));
static volatile uint16_t dma_current_line = 0;
static volatile uint16_t dma_total_lines = 0;

//static uint8_t lcd_buffer_ready = 0;

//static LCD_State_t lcd_state = LCD_IDLE;
//static uint16_t lcd_clear_color;
//static uint16_t lcd_current_line;
//static uint32_t lcd_line_start_time;
//static uint8_t lcd_buffer[X_MAX_PIXEL*8*2];

volatile DMA_Operation_t dma_current_op = DMA_OP_NONE;
static uint16_t dma_op_total = 0;
static uint16_t dma_op_current = 0;

 void (*dma_callback)(void) = NULL;  // 用户回调

void LCD_WriteCmd(uint8_t cmd) {
    DC_SET0();// 1. 拉低 D/CX 引脚 (命令模式)
    CS_SET0();// 2. 拉低 CSX 引脚 (使能)
    HAL_SPI_Transmit(&hspi2, &cmd, 1, HAL_MAX_DELAY);// 3. 通过SPI或并行总线发送命令字节
    CS_SET1();// 4. 拉高 CSX 引脚
}

void LCD_WriteData(uint8_t data) {
    // 用户需要实现:
	DC_SET1();// 1. 拉高 D/CX 引脚 (数据模式)
	CS_SET0();// 2. 拉低 CSX 引脚 (使能)
	HAL_SPI_Transmit(&hspi2, &data, 1, HAL_MAX_DELAY);// 3. 通过SPI或并行总线发送数据字节
	CS_SET1();// 4. 拉高 CSX 引脚
}

void LCD_WriteData2(uint16_t data) {
    // 用户需要实现:
	DC_SET1();// 1. 拉高 D/CX 引脚 (数据模式)
	CS_SET0();// 2. 拉低 CSX 引脚 (使能)
//	SPI_WriteByte(data);
	uint8_t d[2];
	 d[0] = data>>8;
	 d[1] = data;
	HAL_SPI_Transmit(&hspi2, d, 2, HAL_MAX_DELAY);// 3. 通过SPI或并行总线发送数据字节
	CS_SET1();// 4. 拉高 CSX 引脚
}

void LCD_WriteDataMulti(uint8_t *data, uint16_t len) {
	DC_SET1();     // 数据模式
	CS_SET0();     // 使能片选
    HAL_SPI_Transmit(&hspi2, data, len, HAL_MAX_DELAY);
    CS_SET1();
}




void LCD_Init(void){
	 // 硬件复位
	RST_SET0();
	HAL_Delay(10);
	RST_SET1();
	HAL_Delay(5);

	 // 软件复位
	LCD_WriteCmd(0x01);
	HAL_Delay(120);

	// 退出睡眠
	LCD_WriteCmd(0x11);
	HAL_Delay(120);

	// RGB565模式
	LCD_WriteCmd(0x3A);
	LCD_WriteData(0x05);

	// 面板装反了，MADCTL 用 180°（0xC0）；0x00 才是 0° 正常方向
	LCD_WriteCmd(0x36);
//	LCD_WriteData(0x00);
	LCD_WriteData(0xC0);
	// 常用配置：
	// 0x00 = 正常，RGB
	// 0x08 = 正常，BGR（某些模块需要）
	// 0xC0 = 旋转180度
	// 0x60 = 旋转90度
	// 0xA0 = 旋转270度

//	可选
//	//设置帧率
//	LCD_WriteCmd(0xB1);
//	LCD_WriteData(0x05);
//	LCD_WriteData(0x3A);
//	LCD_WriteData(0x3A);
//
//	//电源控制
//	LCD_WriteCmd(0xC0);
//	LCD_WriteData(0xA8);
//	LCD_WriteData(0x08);
//	LCD_WriteData(0x84);
//
//	LCD_WriteCmd(0xC1);
//	LCD_WriteData(0xC5);
//
//	LCD_WriteCmd(0xC2);
//	LCD_WriteData(0x0A);
//	LCD_WriteData(0x00);
//
//	LCD_WriteCmd(0xC3);
//	LCD_WriteData(0x8A);
//	LCD_WriteData(0x26);
//
//	LCD_WriteCmd(0xC4);
//	LCD_WriteData(0x8A);
//	LCD_WriteData(0xEE);
//
//	//VCOM
//	LCD_WriteCmd(0xC5);
//	LCD_WriteData(0x0F);
//	LCD_WriteData(0x0F);
//
//	LCD_WriteCmd(0xE0);
//	uint8_t gamma1[] = {0x02,0x1C,0x07,0x12,0x37,
//                      0x32,0x29,0x2D,0x29,0x25,
//			          0x2B,0x39,0x00,0x01,0x03,0x10};
//	LCD_WriteDataMulti(gamma1, 16);
//
//	LCD_WriteCmd(0xE1);
//	uint8_t gamma2[] = {0x03,0x1D,0x07,0x06,0x2E,
//            			0x2C,0x29,0x2D,0x2E,0x2E,
//						0x37,0x3F,0x00,0x00,0x02,0x10};
//	LCD_WriteDataMulti(gamma2, 16);

	// 开启显示
	LCD_WriteCmd(0x29);
	HAL_Delay(50);



}

//static
 void set_window(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1) {
	LCD_WriteCmd(0x2A);
	LCD_WriteData(0x00);
	LCD_WriteData(x0);
	LCD_WriteData(0x00);
	LCD_WriteData(x1);

	LCD_WriteCmd(0x2B);
	LCD_WriteData(0x00);
	LCD_WriteData(y0);
	LCD_WriteData(0x00);
	LCD_WriteData(y1);

	LCD_WriteCmd(0x2C);
}

void set_pixel(uint8_t x, uint8_t y, uint16_t color){
	set_window(x,y,x,y);
	LCD_WriteData2(color);
}

/* 阻塞清屏。只申请 256 B 栈缓冲、分块发，绝不要整屏数组：
 * 曾经用 uint8_t d[X_MAX_PIXEL*8*2]（2048 B）栈数组，清屏时把栈压进 .bss，
 * 踩掉 newlib 的 __sf -> 框能画出来但所有文字消失。 */
void LCD_Clear(uint16_t color){
	set_window(0, 0, X_MAX_PIXEL-1, Y_MAX_PIXEL-1);
	DC_SET1();     // 数据模式

	uint8_t d[256];
	uint8_t high = color >> 8;
	uint8_t low = color & 0xFF;
	for(uint16_t i=0; i<sizeof(d); i+=2) {
		d[i] = high;
		d[i+1] = low;
	}

	uint32_t left = (uint32_t)X_MAX_PIXEL * Y_MAX_PIXEL * 2u;

	CS_SET0();
	while(left > 0) {
		uint16_t chunk = (left > sizeof(d)) ? (uint16_t)sizeof(d) : (uint16_t)left;
		HAL_SPI_Transmit(&hspi2, d, chunk, 100);
		left -= chunk;
	}
	CS_SET1();
}

/* DMA 清屏：把整屏按 8 行一块、双缓冲连续发（lcd_scratch 轮流用）。
 * 回调 LCD_DMA_Continue() 由 spi.c 的 TxCplt 驱动，dma_clear_active 为完成标志。 */
void LCD_Clear_DMA(uint16_t color){
	// 如果上一次DMA清屏还在进行，等待完成
	while(dma_clear_active) {
		HAL_Delay(1);  // 短暂延时，避免死循环



	}
dma_current_op = DMA_OP_CLEAR;
		dma_callback = NULL;
	set_window(0, 0, X_MAX_PIXEL-1, Y_MAX_PIXEL-1);
	DC_SET1();     // 数据模式

	// 准备两个缓冲区（只做一次）
	uint8_t high = color >> 8;
	uint8_t low = color & 0xFF;

	for(uint16_t i = 0; i < X_MAX_PIXEL * 8 * 2; i += 2) {
		lcd_scratch[0][i] = high;
		lcd_scratch[0][i+1] = low;
		lcd_scratch[1][i] = high;
		lcd_scratch[1][i+1] = low;
	}

    // 初始化行计数器
    dma_current_line = 0;
    dma_total_lines = Y_MAX_PIXEL / 8;
    dma_clear_active = 1;
    dma_busy = 1;  // 使用原有的dma_busy标志

	CS_SET0();
	if(HAL_SPI_Transmit_DMA(&hspi2, lcd_scratch[0], X_MAX_PIXEL * 8 * 2) != HAL_OK) {
		// 如果启动失败，恢复状态
		CS_SET1();
		dma_clear_active = 0;
		dma_busy = 0;
		dma_current_op = DMA_OP_NONE;
	}
}

/**
 * @brief  DMA传输完成回调处理（由spi.c调用）
 */
void LCD_DMA_Continue(void) {
    if(!dma_clear_active) return;  // 不是DMA清屏模式

    dma_current_line++;

    if(dma_current_line < dma_total_lines) {
            uint8_t *next_buffer = lcd_scratch[dma_current_line % 2];
            if(HAL_SPI_Transmit_DMA(&hspi2, next_buffer, X_MAX_PIXEL * 8 * 2) != HAL_OK) {
                        // 如果启动失败，终止清屏
                        CS_SET1();
                        dma_clear_active = 0;
                        dma_busy = 0;
                    }
    }else {
		// 所有行发送完成
		CS_SET1();  // 最后才释放片选
		dma_clear_active = 0;
		dma_busy = 0;
	}
}

/**
 * @brief  查询DMA清屏是否完成
 * @return 1: 进行中, 0: 已完成
 */
uint8_t LCD_IsDMABusy(void) {
    return dma_clear_active;
}

/**
 * @brief  等待DMA清屏完成（如果需要同步）
 */
void LCD_WaitForDMA(void) {
    while(dma_clear_active) {
        HAL_Delay(1);
    }
}


/* 画一行 ASCII 文字（字库按 6x8 或 8x8 位图存）。前景色画 1 位，背景色画 0 位；
 * 256 B 分块写，超宽自动截断到屏宽。 */
static void LCD_DrawText(uint8_t x, uint8_t y, const char *str,
                    uint16_t fg_color, uint16_t bg_color,
                    const ASCIIFont *font) {
    uint8_t char_width = font->w;
    uint8_t char_height = font->h;
    uint8_t bytes_per_char = char_height;
    uint16_t len = strlen(str);
    uint16_t total_width = char_width * len;

    // 限制最大显示长度
    if (total_width > X_MAX_PIXEL) {
        len = X_MAX_PIXEL / char_width;
        total_width = char_width * len;
    }
    if (total_width == 0 || char_height == 0) {
        return;
    }

    uint8_t (*font_data)[bytes_per_char] = (uint8_t (*)[bytes_per_char])font->chars;
    uint8_t fg_high = (uint8_t)(fg_color >> 8), fg_low = (uint8_t)fg_color;
    uint8_t bg_high = (uint8_t)(bg_color >> 8), bg_low = (uint8_t)bg_color;

    // 设置窗口
    set_window(x, y, x + total_width - 1, y + char_height - 1);

    uint8_t chunk[256];
    uint16_t n = 0;

    DC_SET1();
    CS_SET0();

    // 行扫描填充
    for (uint8_t row = 0; row < char_height; row++) {
        for (uint16_t col = 0; col < total_width; col++) {
            uint8_t char_idx = col / char_width;
            uint8_t char_col = col % char_width;
            char ch = str[char_idx];
            if (ch < 32 || ch > 126) ch = '?';
            uint8_t row_data = font_data[ch - 32][row];
            uint8_t mask = (char_width == 6) ? (uint8_t)(0x40 >> char_col)
                                            : (uint8_t)(0x80 >> char_col);
            if (row_data & mask) { chunk[n++] = fg_high; chunk[n++] = fg_low; }
            else                 { chunk[n++] = bg_high; chunk[n++] = bg_low; }
            if (n >= sizeof(chunk)) {
                HAL_SPI_Transmit(&hspi2, chunk, n, HAL_MAX_DELAY);
                n = 0;
            }
        }
    }
    if (n > 0) {
        HAL_SPI_Transmit(&hspi2, chunk, n, HAL_MAX_DELAY);
    }
    CS_SET1();
}

/* 透明背景文字（背景按黑色画，面板上没有真正的透明通道）。 */
void LCD_ShowString(uint8_t x, uint8_t y, const char *str, uint16_t color, const ASCIIFont *font) {
    LCD_DrawText(x, y, str, color, 0x0000, font);
    }

/* 带背景色文字。 */
void LCD_ShowStringBG(uint8_t x, uint8_t y, const char *str,
                      uint16_t fg_color, uint16_t bg_color,
                      const ASCIIFont *font) {
    LCD_DrawText(x, y, str, fg_color, bg_color, font);
    }

/* 图块/流式写入用：设一次窗口，之后可多次 StreamPixels 连续填，最后 EndWindow。
 * 必须在 EndWindow 之前成对使用，否则 CS 一直拉低。 */
void LCD_BeginWindow(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1) {
    set_window(x0, y0, x1, y1);
    DC_SET1();
    CS_SET0();
            }

/* 在 BeginWindow 打开的窗口里继续写像素（RGB565 大端）。 */
void LCD_StreamPixels(const uint8_t *data, uint16_t bytes) {
    HAL_SPI_Transmit(&hspi2, (uint8_t *)data, bytes, HAL_MAX_DELAY);
    }

/* 关闭流式窗口（释放 CS）。 */
void LCD_EndWindow(void) {
    CS_SET1();
}

// 清除指定区域（比全屏清快得多）
void LCD_ClearArea(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color) {
    set_window(x, y, x + w - 1, y + h - 1);

    uint16_t pixels = w * h;
    uint8_t high = color >> 8;
    uint8_t low = color & 0xFF;

    // 使用较小的局部缓冲区
    uint8_t area_buf[64];  // 一次最多清32个像素
    for (uint16_t i = 0; i < sizeof(area_buf); i += 2) {
        area_buf[i] = high;
        area_buf[i+1] = low;
    }

    DC_SET1();
    CS_SET0();

    // 分批发送
    while (pixels > 0) {
        uint16_t send = (pixels > 32) ? 32 : pixels;
        HAL_SPI_Transmit(&hspi2, area_buf, send * 2, HAL_MAX_DELAY);
        pixels -= send;
    }

    CS_SET1();
}
