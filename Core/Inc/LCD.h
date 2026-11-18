/*
 * LCD.h
 *
 *  Created on: Feb 18, 2026
 *      Author: jt
 */

#ifndef INC_LCD_H_
#define INC_LCD_H_

#include <stdint.h>
#include "font.h"
#include "cursor.h"

//typedef enum {
//    LCD_IDLE,
//    LCD_CLEARING,
//    LCD_ERROR
//} LCD_State_t;

// LCD.h 涓畾涔塂MA鎿嶄綔绫诲瀷
typedef enum {
    DMA_OP_NONE = 0,
    DMA_OP_CLEAR,      // 娓呭睆
    DMA_OP_STRING,     // 鏄剧ず瀛楃涓?
	DMA_OP_STRING_BG,  // 甯﹁儗鏅壊鐨勫瓧绗︿覆
    DMA_OP_IMAGE,      // 鏄剧ず鍥剧墖
    DMA_OP_MENU,        // 鑿滃崟缁樺埗
    DMA_OP_WIFI_LINE        // 鏂板锛歐IFI琛屼紶杈?,閫傞厤wifi.c
} DMA_Operation_t;




extern volatile uint8_t dma_clear_active;  // 姝ｅ湪DMA浼犺緭
extern volatile DMA_Operation_t dma_current_op;
extern void (*dma_callback)(void);

//extern LCD_State_t lcd_state;
//extern uint16_t lcd_clear_color;
extern volatile uint8_t dma_busy ;
extern volatile uint8_t dma_clear_active;  // 娓呭睆杩涜涓爣蹇?

#define RED  	0xF800
#define GREEN	0x07E0
#define BLUE 	0x001F
#define WHITE	0xFFFF
#define BLACK	0x0000
#define YELLOW  0xFFE0
#define GRAY0   0xEF7D   	//鐏拌壊0 3165 00110 001011 00101
#define GRAY1   0x8410      	//鐏拌壊1      00000 000000 00000
#define GRAY2   0x4208
#define CYAN    0x07FF
#define MAGENTA 0xF81F
#define ORANGE  0xFD20

#define RST_SET1()  HAL_GPIO_WritePin(RST_GPIO_Port, RST_Pin, GPIO_PIN_SET)
#define RST_SET0()  HAL_GPIO_WritePin(RST_GPIO_Port, RST_Pin, GPIO_PIN_RESET)
#define DC_SET1()  HAL_GPIO_WritePin(DC_GPIO_Port, DC_Pin, GPIO_PIN_SET)
#define DC_SET0()  HAL_GPIO_WritePin(DC_GPIO_Port, DC_Pin, GPIO_PIN_RESET)

//纭欢NSS锛孲PI_NSS_HARD_OUTPUT妯″紡鑷姩鎺у埗CS寮曡剼锛屼笉闇€瑕乬pio妯℃嫙
#define CS_SET1()  HAL_GPIO_WritePin(CS_GPIO_Port, CS_Pin, GPIO_PIN_SET)
#define CS_SET0()  HAL_GPIO_WritePin(CS_GPIO_Port, CS_Pin, GPIO_PIN_RESET)

#define X_MAX_PIXEL	        128
#define Y_MAX_PIXEL	        160

/* 共享 DMA 暂存区：开机清屏动画和展示模式的分带刷新不会同时运行，
 * 时间上互斥，合并成一块用，省 2 KB RAM。 */
extern uint8_t lcd_scratch[2][X_MAX_PIXEL * 8 * 2];

void LCD_WriteCmd(uint8_t cmd);
void LCD_WriteData(uint8_t data);
void LCD_WriteData2(uint16_t data);
void LCD_Init(void);

void set_window(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1);
void set_pixel(uint8_t x, uint8_t y, uint16_t color);

void LCD_Clear(uint16_t color);
void LCD_Clear_DMA(uint16_t color);
void LCD_DMA_Continue(void);
uint8_t LCD_IsDMABusy(void);
void LCD_WaitForDMA(void);
void LCD_ClearArea(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color);
/* 鍥惧潡澧為噺鍒锋柊鐢細寮€绐楀彛 鈫?杩炵画娴佸紡鍐?RGB565 澶х鍍忕礌 鈫?缁撴潫 */
void LCD_BeginWindow(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1);
void LCD_StreamPixels(const uint8_t *data, uint16_t bytes);
void LCD_EndWindow(void);

//void LCD_Clear_NonBlocking(uint16_t color);
//void LCD_Process(void);

void LCD_ShowString(uint8_t x, uint8_t y, const char *str, uint16_t color, const ASCIIFont *font);
void LCD_ShowStringBG(uint8_t x, uint8_t y, const char *str,
                    uint16_t fg_color, uint16_t bg_color,
                    const ASCIIFont *font);
#endif /* INC_LCD_H_ */
