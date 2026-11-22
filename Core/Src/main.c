/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
/* USB CDC 版才需要 USB 设备栈；串口版不编译这些头文件。 */
#ifdef USE_USB_CDC
#include "usb_device.h"
#ifdef USE_USB_CDC
#include "usbd_cdc_if.h"
#endif
#endif
#include "dma.h"
#include "i2c.h"
#include "rtc.h"
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "LCD.h"
#include "aht20.h"
#include "stdio.h"

#include "printf.h"
#include "cursor.h"
#include "mystring.h"
#include "encoder.h"
#include "cmd_process.h"
#include "drv8833.h"
#include "servo.h"
#include "lcd_bench.h"
#include "display_mode.h"


#include <string.h>
#include <stdio.h>
#include <math.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define COUNT_MID 20
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
static uint32_t last_process_time = 0;
uint32_t last_display1 = 0;
uint32_t last_display2 = 0;
char display_buf[16];  // 显示用临时缓冲（全局，避免占 1.5 KB 栈）
char uart_buffer[32];
float angle1 =0;
float angle2 =0;

//uint8_t

static int16_t last_position = 0;
static uint32_t last_rotate_time = 0;
static uint8_t timer_active = 0;        // 定时器是否激活

static uint32_t last_check = 0;

extern volatile uint8_t hour;
extern volatile uint8_t minute;
extern volatile uint8_t second;
extern volatile uint8_t time_update_flag;


static uint8_t mode = 0;
static uint8_t char_index = 0;
static uint8_t inpmode = 0;
static uint8_t last_inpmode = 0xFF;   // 上电第一圈强制刷新一次
static uint8_t cmd_index = 0;
static uint8_t cmd_tag = 0;

static uint8_t cmd_level = 0;
static uint32_t mask = 0;

/* 舵机子模式：两路独立位置（0..200，每格 10us ≈ 1.8°）。
 * 上电 S1 = 0d（500us），S2 = 中位 90d（1.5ms）。
 * 不直接读 TIM1 计数：那个计数器同时给菜单导航用，绝对值没有物理意义，
 * 而且 16 位计数回绕时会跳。进入模式只同步一次基准，之后只按旋钮增量累加。 */
static int16_t servo_pos[2] = {0, 100};
static int16_t servo_enc_last = 0;       /* 进入 servo 时的编码器基准 */
static uint8_t servo_ui_shown = 0;
static uint8_t servo_log_on_exit = 0;    /* 在数据页进入：读数行退出时搬草稿页 */

/* 正式页上的命令记录：执行后搬到草稿页 */
static uint8_t  cmdlog_active = 0;
static uint16_t cmdlog_page;
static uint16_t cmdlog_line;
static uint16_t cmdlog_count;
static uint16_t cmdlog_head;
static uint8_t  cmdlog_pos;

// 预览显示区域的位置（在文本框上方）
#define PREVIEW_X   8
#define PREVIEW_Y   120
#define MODE_X      8
#define MODE_Y      25
/* USER CODE END PV */

/* ==================== 模式0 的子分支菜单 ==================== */

#define BRANCH_COUNT  7
#define MENU_X        72
#define MENU_Y        58
#define MENU_W        48
#define MENU_ROW      8

static const char *const branch_names[BRANCH_COUNT] = {
    "letters", "CAPS", "numbers", "symbols", "CTRL", "cursor", "page"
};

static uint8_t menu_active   = 0;
static uint8_t menu_index    = 0;
static uint8_t cursor_active = 0;

/* 单击/双击判定：第一次点按后等 400ms，没等到第二次才开菜单 */
#define DOUBLE_CLICK_MS  400
static uint8_t  menu_pending = 0;
static uint32_t menu_pending_tick = 0;

static void menu_draw(void)
{
    LCD_ClearArea(MENU_X, MENU_Y, MENU_W, BRANCH_COUNT * MENU_ROW, CYAN);
    for (uint8_t i = 0; i < BRANCH_COUNT; i++) {
        LCD_ShowString(MENU_X, (uint8_t)(MENU_Y + i * MENU_ROW),
                       branch_names[i],
                       (i == menu_index) ? YELLOW : WHITE, &afont8x6);
    }
}

static void menu_close(void)
{
    menu_active = 0;
    LCD_ClearArea(MENU_X, MENU_Y, MENU_W, BRANCH_COUNT * MENU_ROW, CYAN);
    /* 列表是浮在文本区上的，关掉后把盖住的文字原样补回来 */
    LCD_RefreshDisplay();
}

static void menu_open(void)
{
    menu_active = 1;
    menu_index = cursor_active ? 5 : mode;
    menu_draw();
}

static void menu_rotate(int8_t direction)
{
    menu_index = (uint8_t)((menu_index + BRANCH_COUNT + direction) % BRANCH_COUNT);
    menu_draw();
}

static void preview_draw(void)
{
    if (cursor_active) {
        return;
    }
    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8 * lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
    if (mode == 4) {
        LCD_ShowString(PREVIEW_X, PREVIEW_Y, ctrl_preview[char_index], RED, &afont12x8);
    } else {
        char preview_str[4] = "[ ]";
        preview_str[1] = charset[mode][char_index];
        LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_str, YELLOW, &afont12x8);
    }
}

/* servo 读数行：像读温湿度一样写进文本框，转旋钮时原地刷新这一行 */
static void servo_ui_draw(void)
{
    char buf[20];
    unsigned pos = (unsigned)servo_pos[servo_sel];
    unsigned deg = (pos * 9u + 5u) / 10u;

    snprintf(buf, sizeof(buf), "servo%u: %3ud",
             (unsigned)servo_sel + 1u, deg);
    LCD_SetCurrentLine(buf);
}

/* 双击快捷键：光标直接跳到当前页文本末尾 */
static void cursor_to_end(void)
{
    if (menu_active) {
        menu_close();
    }
    if (lcd_ctx.history_count < 1) {
        return;
    }
    lcd_ctx.current_line = lcd_ctx.history_count - 1;
    lcd_ctx.current_line_pos =
        (uint8_t)strlen(lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line]);
    LCD_SyncCursor();
    LCD_RefreshDisplay();
    preview_draw();
}

/* ==================== 换页分支 ==================== */

static uint8_t  page_select_active = 0;
static uint16_t page_select_target = 0;

static void page_select_restore_ui(void)
{
    LCD_ClearArea(MODE_X, MODE_Y, 80, 10, lcd_ctx.bg_color);
    LCD_ShowString(MODE_X, MODE_Y,
                   cursor_active ? "Mode: cursor" : mode_names[mode],
                   GREEN, &afont8x6);
    preview_draw();
}

static void page_select_draw(void)
{
    char buf[24];

    LCD_ClearArea(MODE_X, MODE_Y, 80, 10, lcd_ctx.bg_color);
    snprintf(buf, sizeof(buf), "Page %d/%d",
             page_select_target, lcd_ctx.page_count - 1);
    LCD_ShowString(MODE_X, MODE_Y, buf, YELLOW, &afont8x6);
}

static void page_select_enter(void)
{
    page_select_active = 1;
    page_select_target = lcd_ctx.current_page;
    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8 * lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
    page_select_draw();
}

static void page_select_rotate(int8_t direction)
{
    page_select_target = (uint16_t)((page_select_target + MAX_PAGES + direction) % MAX_PAGES);
    page_select_draw();
}

static void page_select_cancel(void)
{
    page_select_active = 0;
    page_select_restore_ui();
}

static void page_select_confirm(void)
{
    uint16_t target = page_select_target;

    page_select_active = 0;
    page_select_restore_ui();

    if (target >= lcd_ctx.page_count) {
        if (lcd_ctx.current_page != 0) {
            /* 提示先落在当前数据页，再搬到草稿页，保持页面干净 */
            uint16_t pg = lcd_ctx.current_page;
            uint16_t l  = lcd_ctx.current_line;
            uint8_t  p  = (uint8_t)lcd_ctx.current_line_pos;
            uint16_t c  = lcd_ctx.history_count;
            uint16_t h  = lcd_ctx.history_head;

            page_create_prompt(target);      /* 走 Y/N 确认建页 */
            LCD_MoveTailToDraft(pg, l, p, c, h);
        } else {
            page_create_prompt(target);
        }
    } else {
        LCD_Pageto(target);
        LCD_SyncCursor();
    }
}

/* ==================== 计算器：数字 / 符号两级选择 ==================== */

static uint8_t cal_sym_mode = 0;            /* 0=数字选择，1=符号选择 */
static uint8_t cal_echo_start_valid = 0;
static uint16_t cal_echo_start_line;
static uint8_t cal_echo_start_pos;

static void cal_preview_draw(void)
{
    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8 * lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
    LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_cmd, YELLOW, &afont12x8);
}

/* 点按：数字模式 → 进符号模式；符号模式 → 确认符号 */
static void cal_token_click(void)
{
    timer_active = 0;          /* 点按取消还没到时间的 800ms 提交 */

    if (!cal_sym_mode) {
        cal_sym_mode = 1;
        cmd_index = 0;
        strcpy(preview_cmd, cal_symbols[0]);
        cal_preview_draw();
        return;
    }

    if (strcmp(preview_cmd, "\\b") == 0) {
        /* 退格只删表达式字符，不越过 cal> */
        if (cal_echo_start_valid &&
            (lcd_ctx.current_line > cal_echo_start_line ||
             (lcd_ctx.current_line == cal_echo_start_line &&
              lcd_ctx.current_line_pos > cal_echo_start_pos))) {
            LCD_Printf("\b");
            cmd_calculate(mask);
        }
    } else if (strcmp(preview_cmd, ">") == 0) {
        LCD_Printf("%s", preview_cmd);

        cal_tag = 0;
        cmd_tag++;
        mask |= (0x09 << 4);
        if (cmd_process(mask) == HAL_OK) {
            if (cmdlog_active) {
                LCD_MoveTailToDraft(cmdlog_page, cmdlog_line, cmdlog_pos,
                                    cmdlog_count, cmdlog_head);
                cmdlog_active = 0;
            }
            if (lcd_ctx.current_page == 0) {
                LCD_Printf("\n");
            }
            cmd_tag = 0;
            cal_tag = 0;
            mask = 0;
            cmd_level = 0;
        }
        cal_sym_mode = 0;
        cal_echo_start_valid = 0;
        return;                    /* 输出结果即结束计算 */
    } else {
        LCD_Printf("%s", preview_cmd);
        cmd_calculate(mask);       /* 追加到 calchar */
    }

    /* 回到数字选择 */
    cal_sym_mode = 0;
    cmd_index = 0;
    strcpy(preview_cmd, cal_digits[0]);
    cal_preview_draw();
}

static void menu_confirm(void)
{
    if (menu_index < 5) {
        mode = menu_index;
        char_index = 0;
        cursor_active = 0;

        LCD_ClearArea(MODE_X, MODE_Y, 80, 10, lcd_ctx.bg_color);
        LCD_ShowString(MODE_X, MODE_Y, mode_names[mode], GREEN, &afont8x6);
        preview_draw();
    } else if (menu_index == 5) {
        cursor_active = 1;
        LCD_ClearArea(MODE_X, MODE_Y, 80, 10, lcd_ctx.bg_color);
        LCD_ShowString(MODE_X, MODE_Y, "Mode: cursor", GREEN, &afont8x6);
        LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8 * lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
        LCD_SyncCursor();
    } else {
        page_select_enter();
    }
    menu_close();
}

/* 光标子分支：只移动光标，不修改文本 */
static void cursor_move(int8_t direction)
{
    LCD_ClearArea(lcd_ctx.cursor_x,
                  lcd_ctx.cursor_y + lcd_ctx.font->h - 1,
                  lcd_ctx.font->w, 1,
                  lcd_ctx.bg_color);

    uint16_t current_line;
    uint8_t current_pos;
    uint8_t need_refresh = 0;
    uint16_t old_head = lcd_ctx.history_head;

    LCD_GetCursorPos(&current_line, &current_pos);

    if (direction > 0) {
        if (current_pos < lcd_ctx.max_charsperline) {
            current_pos++;
        } else if (current_line < lcd_ctx.history_count - 1) {
            current_line++;
            current_pos = 0;
        }
    } else {
        if (current_pos > 0) {
            current_pos--;
        } else if (current_line > 0) {
            current_line--;
            current_pos = strlen(lcd_ctx.history[lcd_ctx.current_page][current_line]);
        } else if (lcd_ctx.history_head > 0) {
            lcd_ctx.history_head--;
            current_line = lcd_ctx.history_head;
            current_pos = strlen(lcd_ctx.history[lcd_ctx.current_page][current_line]);
            need_refresh = 1;
        }
    }

    lcd_ctx.current_line = current_line;
    lcd_ctx.current_line_pos = current_pos;
    LCD_SyncCursor();

    if (need_refresh || lcd_ctx.history_head != old_head) {
        LCD_RefreshDisplay();
    }
}

/* 展示模式退出后：恢复背景、文本框外框、正文、模式行、预览和状态行 */
static void ui_restore_after_display(void)
{
    char buf[24];

    LCD_Clear(CYAN);

    /* 与 LCD_InitContext 里的外框保持一致 */
    LCD_ClearArea(6, (uint8_t)(lcd_ctx.start_y - 2),
                  (uint8_t)(lcd_ctx.width + 4),
                  (uint8_t)(lcd_ctx.height + 4), WHITE);
    LCD_ClearArea(X_MAX_PIXEL - 7, (uint8_t)(lcd_ctx.start_y - 1), 1,
                  (uint8_t)(lcd_ctx.height + 2), GRAY1);
    LCD_ClearArea(6, (uint8_t)(lcd_ctx.start_y - 2), 1,
                  (uint8_t)(lcd_ctx.height + 4), GRAY0);
    LCD_ClearArea(7, (uint8_t)(lcd_ctx.start_y + 1 + lcd_ctx.height),
                  (uint8_t)(lcd_ctx.width + 3), 1, GRAY2);

    LCD_RefreshDisplay();
    LCD_SyncCursor();

    LCD_ClearArea(MODE_X, MODE_Y, 80, 10, lcd_ctx.bg_color);
    LCD_ShowString(MODE_X, MODE_Y,
                   cursor_active ? "Mode: cursor" : mode_names[mode],
                   GREEN, &afont8x6);
    preview_draw();

    if (lcd_ctx.current_page > 0) {
        snprintf(buf, sizeof(buf), "Page: %d/%d",
                 lcd_ctx.current_page, lcd_ctx.page_count - 1);
        LCD_ShowString(8, 15, buf, CYAN, &afont8x6);
    }

    snprintf(buf, sizeof(buf), "inpmode:%d", inpmode);
    LCD_ShowString(8, 145, buf, RED, &afont8x6);

    /* 展示模式的收帧统计（NE/FE/ORE/RX 溢出）不再显示在界面上；
     * 计数仍然在 display_mode.c 里持续统计，需要时把下面几行放开即可：
     *
     *   uint32_t ne = 0, fe = 0, ore = 0, ovf = 0;
     *   Display_LineErrors(&ne, &fe, &ore, &ovf);
     *   snprintf(buf, sizeof(buf), "err n%lu f%lu o%lu v%luK", ...);
     *   LCD_ShowString(8, 136, buf, RED, &afont8x6);
     */
}

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* DWT 周期计数器：display_mode.c 的剖析计数（USB 版）靠它量耗时。 */
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  /* USER CODE BEGIN SysInit */
  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  __HAL_RCC_BKP_CLK_ENABLE();
  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_I2C1_Init();
  MX_SPI2_Init();
  MX_TIM1_Init();
  MX_TIM2_Init();
  MX_USART2_UART_Init();
  MX_RTC_Init();
  /* USB CDC 版：初始化 USB 设备栈（display 链路）；串口版没有这一步。 */
#ifdef USE_USB_CDC
  MX_USB_DEVICE_Init();
#endif
  /* USER CODE BEGIN 2 */
  LCD_Init();
  for(uint16_t i=0x0000;i<CYAN;i+=((0x01<<6)+0X01)){
  LCD_Clear_DMA(i);
  }LCD_WaitForDMA();
  LCD_Clear(CYAN);

  DRV8833_Init();
  Servo_Init();
  int count = 0;
  int speed = 0;

  if(AHT20_Init(&hi2c1)==HAL_OK){
    LCD_ShowString(8, 14, "AHT20 is ready", RED, &afont8x6);
  }else{
    LCD_ShowString(8, 14, "AHT20 not found", RED, &afont8x6);
  }
  HAL_Delay(200);
LCD_ClearArea(8, 14, 100, 8, CYAN);
  HAL_TIM_Base_Start_IT(&htim2);
//  char buf[16];
//	sprintf(buf, "%02d:%02d:%02d", hour, minute, second);
//	  LCD_ClearArea(0, 0, 8 * 8, 8, CYAN);
//	LCD_ShowString(0, 0, buf, YELLOW, &afont8x6);

    if(HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1) != 0xA5A5)
    {
        // 首次运行，设置初始时间
        RTC_TimeTypeDef sTime = {0};


        sTime.Hours = 11;
        sTime.Minutes = 50;
        sTime.Seconds = 0;
        HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);



        // 写入标志，下次不会重置
        HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, 0xA5A5);
        LCD_ShowString(0, 50, "First boot", YELLOW,  &afont8x6);
                HAL_Delay(200);
                LCD_ClearArea(0, 50, 100, 8, CYAN);
    }else
    {
        LCD_ShowString(0, 50, "RTC OK", GREEN, &afont8x6);
        HAL_Delay(100);
        LCD_ClearArea(0, 50, 80, 8, CYAN);
    }


  HAL_TIM_Encoder_Start(&htim1, TIM_CHANNEL_ALL);
  last_process_time = HAL_GetTick();

  LCD_InitContext(55, 5, &afont12x8, WHITE, BLACK);

#if LCD_BENCH
  LCD_Bench();                 // 临时：刷屏性能测量，结果从 USART2 输出
  LCD_Clear(CYAN);             // 测完清屏，恢复原有开机画面
  LCD_InitContext(55, 5, &afont12x8, WHITE, BLACK);
#endif

  LCD_Printf(" hello, A&B\n");


  // 显示模式提示
  LCD_ShowString(8, 25, "Mode: letters", GREEN, &afont8x6);

  // 显示初始预览
  char preview_buf[20];
  sprintf(preview_buf, "[%c]", charset[mode][char_index]);
  LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_buf, YELLOW, &afont12x8);

//  uint16_t current_line;
//  uint8_t current_pos;
//  uint16_t past_line ;
//  uint8_t past_pos;
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
#ifdef USE_USB_CDC
    /* 每圈无条件重挂 CDC OUT 端点：只在 Display_Poll 里调用的话，
     * rxPaused=1 时退出 display 模式就再也挂不上，只能拔插 USB。 */
    CDC_RxPoll();
#endif
	  /* ==================== 屏幕展示模式（优先处理） ==================== */
	  if (display_mode_request) {
	      display_mode_request = 0;
	      timer_active = 0;
	      Display_Enter();
	      continue;
	  }
	  if (Display_IsActive()) {
	      if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	          HAL_Delay(20);                       // 消抖
	          if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	              Display_Exit();
	              ui_restore_after_display();
	              /* 展示期间编码器可能被转过：退出时把位置基准同步掉 */
	              last_position = (int16_t)(__HAL_TIM_GET_COUNTER(&htim1) / 3);
	              last_rotate_time = HAL_GetTick();
	              timer_active = 0;
	              while (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	                  HAL_Delay(10);               // 等松手
	              }
	          }
	      } else {
	          Display_Poll();                      // 收帧头 / 搬像素
	      }
	      continue;
	  }

	  if(time_update_flag)
	          {
	              time_update_flag = 0;

	  RTC_TimeTypeDef sTime;



	  HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN);





	  char buf[50];
	  sprintf(buf, "%02d:%02d:%02d",
			  sTime.Hours, sTime.Minutes, sTime.Seconds);
	  if(time_tag == 0){
	  LCD_ShowString(8, 4, buf, YELLOW, &afont8x6);
	  }
	          }
//	    float temperature, humidity;
//		AHT20_Read(&temperature, &humidity);
//		char message_temp[30];
//		sprintf(message_temp, "temperature: %.01f ", temperature);
//		LCD_ShowString_DMA(8,44,message_temp,BLUE,&afont8x6);
//		LCD_WaitForDMA();
			    //光标闪烁处理
      if (!menu_active) {
          LCD_CursorBlink();   // 列表浮在文本区上时别让光标下划线画到列表里
      }

	    // 显示光标位置信息（调试用）

//	    LCD_GetCursorPos(&current_line, &current_pos);
//
//	    char pos_buf[30];
//	    sprintf(pos_buf, "L:%d P:%d", current_line, current_pos);
//
//	    LCD_ShowString_DMA(8,35, pos_buf, GREEN, &afont8x6);
//	    if(current_pos!=past_pos || current_line!=past_line){
//	    LCD_ClearArea(0, 35, 65, 8, CYAN);
//	    LCD_ShowString_DMA(8,35, pos_buf, GREEN, &afont8x6);
//	    past_line=current_line;
//	    past_pos=current_pos;
//	    }LCD_WaitForDMA();
	    // ===== 显示当前 inpmode（只在变化时刷新，避免每圈占 2ms） =====
	    if (inpmode != last_inpmode) {
	        last_inpmode = inpmode;
	        char mode_buf[30]={};
	        sprintf(mode_buf, "inpmode:%d", inpmode);
	        LCD_ShowString(8, 145, mode_buf, RED, &afont8x6);
	    }


	    // ==================== 1. 读取编码器位置 ====================
	    int16_t current_position = (int16_t)__HAL_TIM_GET_COUNTER(&htim1)/3;

	    /* servo 进入/退出：进入时只同步一次编码器基准（之后只算增量），
	     * 并把读数行写进文本框（在数据页上进入时，退出由按键处理搬去草稿页）。 */
	    if (servo_tag && !servo_ui_shown) {
	        servo_ui_shown = 1;
	        servo_enc_last = current_position;
	        Servo_SetPosition(servo_sel, (uint16_t)servo_pos[servo_sel]);
	        servo_log_on_exit = (lcd_ctx.current_page != 0);
	        if (servo_log_on_exit) {
	            cmdlog_page  = lcd_ctx.current_page;
	            cmdlog_line  = lcd_ctx.current_line;
	            cmdlog_pos   = (uint8_t)lcd_ctx.current_line_pos;
	            cmdlog_count = lcd_ctx.history_count;
	            cmdlog_head  = lcd_ctx.history_head;
	            cmdlog_active = 1;
	            LCD_Printf("\n");
	        }
	        servo_ui_draw();
	    } else if (!servo_tag && servo_ui_shown) {
	        servo_ui_shown = 0;
	        if (!servo_log_on_exit) {
	            LCD_Printf("\n");      /* 结束读数行，光标回到新行 */
	        }
	        servo_log_on_exit = 0;
	    }
//	    char a[20];
//	    sprintf(a,"%02d",current_position);
//	    LCD_ShowString(8, 125, a, RED, &afont8x6);
//	    if(time_tag==1){
//
//	    }
	    // ==================== 2. 检测编码器旋转 ====================
	    if (current_position != last_position) {
	    	HAL_Delay(20);
	    	if (current_position != last_position) {
	        int8_t direction = (current_position > last_position) ? 1 : -1;
	        last_position = current_position;
	        if (page_create_target != 0xFFFF) {
	            page_create_toggle();          // 建页提示：旋钮只在 Y / N 之间切
	        } else if (page_select_active) {
	            page_select_rotate(direction); // 换页分支：旋钮选页号
	        } else if (menu_pending) {
	            menu_pending = 0;              // 单击后立刻旋转：直接开菜单并继续转
	            menu_open();
	            menu_rotate(direction);
	        } else if (menu_active) {
	            menu_rotate(direction);        // 分支菜单：旋钮在列表里移动高亮
	        } else if(inpmode==0){
	            if (cursor_active) {
	                cursor_move(direction);    // 光标子分支：只移动光标
	            } else {
	        // 更新字符索引
	        int len = strlen(charset[mode]);
	        char_index = (char_index + len + direction) % len;

	        // 清除之前的预览
	        LCD_ClearArea(PREVIEW_X, PREVIEW_Y,8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);


	        // 显示当前选中的字符预览
	        if (mode == 4) {
	            // 控制字符模式：显示预览文本
	            LCD_ShowString(PREVIEW_X, PREVIEW_Y,
	                          ctrl_preview[char_index],
	                          RED, &afont12x8);
	        } else {
	            // 普通字符模式：显示字符
	            char preview_str[4] = "[ ]";
	            preview_str[1] = charset[mode][char_index];
	            LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_str,
	                          YELLOW, &afont12x8);
	        }
	            }
	        }
	        else if(inpmode==1){

	        	if(motor_tag == 1){
	        		  count = __HAL_TIM_GET_COUNTER(&htim1);
	        		  if (count > 60000){
	        			  count = 0;
	        			  __HAL_TIM_SET_COUNTER(&htim1, 0);
	        		  }else if (count > COUNT_MID * 2){
	        			  count = COUNT_MID * 2;
	        			  __HAL_TIM_SET_COUNTER(&htim1, COUNT_MID * 2);
	        		  }

	        		  if (count < COUNT_MID){
	        			  speed = (COUNT_MID - count) * 100 / COUNT_MID;
	        			  DRV8833_Backward(speed);
	        		  }else{
	        			  speed = (count - COUNT_MID) * 100 / COUNT_MID;
	        			  DRV8833_Forward(speed);
	        		  }
	        	}

	        	if(servo_tag == 1){
	        	    /* 独立位置：只累加旋钮增量（计数器回绕/异常跳变不算） */
        	    int16_t delta = current_position - servo_enc_last;
        	    servo_enc_last = current_position;
        	    if (delta > 50 || delta < -50) delta = 0;
        	    servo_pos[servo_sel] += delta;
        	    if (servo_pos[servo_sel] < 0)   servo_pos[servo_sel] = 0;
        	    if (servo_pos[servo_sel] > 200) servo_pos[servo_sel] = 200;
        	    Servo_SetPosition(servo_sel, (uint16_t)servo_pos[servo_sel]);
        	    servo_ui_draw();
        	}


	        	if(time_tag == 1){
	        		/* time 子模式：旋钮改时/分/秒，改完立即写 RTC */
	        		RTC_TimeTypeDef sTime;

	        		{
	        			int mod = (time_count_tag == 0) ? 24 : 60;
	        			int value = (int)time_count[time_count_tag] + direction;
	        			value = (value % mod + mod) % mod;  // 负数取模会得到负值，先补一个周期再取模
	        			time_count[time_count_tag] = (uint8_t)value;
	        		}
	        		sTime.Hours=time_count[0];
	        		sTime.Minutes=time_count[1];
	        		sTime.Seconds=time_count[2];

	        		HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);

	        		  char buf[50];
	        		  sprintf(buf, "%02d:%02d:%02d",
	        				  sTime.Hours, sTime.Minutes, sTime.Seconds);

	        		  LCD_ShowString(8, 4, buf, YELLOW, &afont8x6);
	        		  if(time_count_tag<3){
	        		  LCD_ClearArea(8+time_count_tag*18, 11, 12, 1, YELLOW);}
	        		  else{}


	        	}
	        	if(tag_check()==HAL_OK){
	        	const char** current_list = NULL;
	        	if (cal_tag == 1) {
	        	    /* 计算器：数字轮，点按后切符号表 */
	        	    current_list = cal_sym_mode ? cal_symbols : cal_digits;
	        	} else {
	        	    current_list = get_command_set_by_mask(mask);
	        	}

	        	    // 计算选定指令集的大小
	        	    int list_size = 0;
	        	    if (current_list) {
	        	        while (current_list[list_size] != NULL) {
	        	            list_size++;
	        	        }
	        	    }

	        	    // 更新索引
	        	    if (list_size > 0) {
	        	        cmd_index = (cmd_index + list_size + direction) % list_size;
	        	    }

	        	    // 清除预览区域
	        	    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);

	        	    // 复制选中的指令到preview_cmd
	        	    if (current_list && list_size > 0) {

	        	        strcpy(preview_cmd, current_list[cmd_index]);

	        	    }
	        	LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_cmd,
	        		                          YELLOW, &afont12x8);
	        	}
	        }
	        // 更新计时器
	        last_rotate_time = HAL_GetTick();
	        timer_active = 1;  // 启动800ms计时
	    }
	    }
	    // ==================== 3. 检测模式切换按钮 ====================
	    // PA10 短按切换模式
	    if (page_create_target != 0xFFFF &&
	        HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	        // 建页确认过程中按按键 = 取消，不切换模式
	        HAL_Delay(20);
	        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	            page_create_commit(0);
	            while (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	                HAL_Delay(10);
	            }
	        }
	    } else if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	        HAL_Delay(20);  // 消抖

	        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	            // 等待按钮释放
	        	if (cmdlog_active && cal_tag == 0) {
	        		LCD_MoveTailToDraft(cmdlog_page, cmdlog_line, cmdlog_pos,
	        		                    cmdlog_count, cmdlog_head);
	        		cmdlog_active = 0;
	        	}
	        	if (cal_tag == 0) {
	        	    tag_reset();
	        	}
	        	DRV8833_Brake();
	        	if (cal_tag == 0) {
	        	    mask = 0;
	        	    cmd_tag = 0;
	        	    cmd_level = 0;
	        	}
	        	if(time_tag==1){
	        		/* 点按依次切换 时 -> 分 -> 秒，第三段改完退出时间编辑 */
	        		if (time_count_tag >= 2) {
	        		    time_tag = 0;
	        		    time_count_tag = 0;
	        		    LCD_ClearArea(8, 11, 48, 2, CYAN);
	        		    LCD_RefreshDisplay();
	        		    LCD_SyncCursor();
	        		} else {
	        		    time_count_tag++;
	        		}
	        	}
	        	LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
	            uint32_t pressTime = 0;
	            int longPressHandled = 0;  // 标记是否已经处理过长按
	            uint32_t startTime = HAL_GetTick();  // 记录开始时间
	            while (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	                HAL_Delay(10);
	                pressTime = HAL_GetTick() - startTime;

					// 检测长按（例如1000ms = 1秒）
					if (pressTime >= 800 && !longPressHandled) {
						if(time_tag==1){time_tag=0;}
						longPressHandled = 1;
						menu_pending = 0;
						if (cal_tag == 1) {
						    /* 长按：结束本次计算，记录搬草稿页 */
						    if (cmdlog_active) {
						        LCD_MoveTailToDraft(cmdlog_page, cmdlog_line, cmdlog_pos,
						                            cmdlog_count, cmdlog_head);
						        cmdlog_active = 0;
						    }
						    tag_reset();
						    mask = 0;
						    cmd_tag = 0;
						    cmd_level = 0;
						    cal_sym_mode = 0;
						    cal_echo_start_valid = 0;
						}
						if (page_select_active) {
						    page_select_cancel();      // 长按退出换页，不切模式
						} else {
						if (menu_active) {
						    menu_close();
						}
						LCD_RefreshDisplay();// 确保光标位置正确
				        LCD_SyncCursor();
						// ===== 长按操作：切换输入模式（字符模式 / 命令模式）=====

						 inpmode = (inpmode + 1) % 2;

						// 显示提示信息
						LCD_ClearArea(PREVIEW_X, PREVIEW_Y,8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
						LCD_ShowString(8, 130, "Input Mode Changed", YELLOW, &afont8x6);
						HAL_Delay(500);
						LCD_ClearArea(8, 130, 120, 8, CYAN);

						if(inpmode==1){
							/* 命令从页面末尾开始，避免插进已有文本中间 */
							lcd_ctx.current_line = lcd_ctx.history_count - 1;
							lcd_ctx.current_line_pos =
							    (uint8_t)strlen(lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line]);
							LCD_SyncCursor();
							if (lcd_ctx.current_page == 0) {
								LCD_Printf("\n");
							}
						} else {
						    /* 回到字符模式：把字符预览补回来 */
						    preview_draw();
						}
						}
					}
	            }
	            if (!longPressHandled) {
	                if (page_select_active) {
	                    page_select_confirm();   // 换页：点按确认
	                } else if (inpmode == 1 && cal_tag == 1) {
	                    cal_token_click();       // 计算器：点按进符号 / 确认符号
	                } else if (menu_active) {
	                    menu_confirm();      // 菜单里点按：直接确认
	                } else if (inpmode == 0) {
	                    if (menu_pending) {
	                        // 第二次点按 = 双击：光标跳到文本末尾
	                        menu_pending = 0;
	                        cursor_to_end();
	                    } else {
	                        // 第一次点按：等 400ms 判断是不是双击
	                        menu_pending = 1;
	                        menu_pending_tick = HAL_GetTick();
	                    }
	                }
	                // 重置计时器
	                last_rotate_time = HAL_GetTick();
	            }
	        }
	    }

	    // 单击后 400ms 内没有第二次点按 → 打开分支菜单
	    if (menu_pending &&
	        (HAL_GetTick() - menu_pending_tick > DOUBLE_CLICK_MS) &&
	        inpmode == 0 && !page_select_active && page_create_target == 0xFFFF) {
	        menu_pending = 0;
	        menu_open();
	    }

	    // ==================== 4. 800ms超时检测 ====================
	    // 如果旋转后800ms没有操作，自动输出当前字符
	    if (timer_active && (HAL_GetTick() - last_rotate_time > 800)) {
	    	if (page_create_target != 0xFFFF) {
	    	    // 建页确认：和 inpmode0 一样，停 800ms 让当前选择生效
	    	    page_create_commit(page_create_choice == 0);
	    	} else if (menu_active) {
	    	    /* 分支菜单里不自动确认，等下一次点按 */
	    	} else if (page_select_active) {
	    	    /* 换页选择里不自动输出字符 */
	    	} else if (inpmode == 0 && !cursor_active){
				if (mode == 4) {
					// 控制字符模式：执行控制功能
					char ctrl_ch = charset[4][char_index];

					// 执行控制字符
					LCD_Printf("%c", ctrl_ch);


				} else {
					// 普通字符模式：输出当前字符
					char ch = charset[mode][char_index];
					LCD_Printf("%c", ch);


				}
	    	}
	    	else if (inpmode == 1){
	    		if(tag_check()==HAL_OK && !(cal_tag == 1 && cal_sym_mode)){
					if(cal_tag == 0){
	//	    		cmd_mode_index [cmd_level]= cmd_index;
					mask|=ENCODE_MODE(cmd_level,cmd_index+1);
					}
				if(cmd_calculate(mask) == HAL_OK){
					if (lcd_ctx.current_page != 0 && !cmdlog_active) {
						// 记下命令开始位置，执行后把这段记录搬到草稿页
						cmdlog_page  = lcd_ctx.current_page;
						cmdlog_line  = lcd_ctx.current_line;
						cmdlog_pos   = (uint8_t)lcd_ctx.current_line_pos;
						cmdlog_count = lcd_ctx.history_count;
						cmdlog_head  = lcd_ctx.history_head;
						cmdlog_active = 1;
						LCD_Printf("\n");   // 记录从新行开始，随后一起搬走
					}
					if(strcmp(preview_cmd, "cal>") == 0){
						LCD_Printf("%s", preview_cmd);  /* 页面上留 cal> 前缀 */
						cal_sym_mode = 0;
						cmd_index = 0;
						cal_echo_start_line = lcd_ctx.current_line;
						cal_echo_start_pos  = lcd_ctx.current_line_pos;
						cal_echo_start_valid = 1;
					}
					else if(strcmp(preview_cmd, "\\b") == 0){
						LCD_Printf("\b");
					}
					else{LCD_Printf("%s",preview_cmd);}
					if(strcmp(preview_cmd, ">") == 0){
						cal_tag = 0;
						cmd_tag++;
						mask |= (0x09<<4);
					}
					}

					if(cal_tag == 0){
					cmd_tag++;
					cmd_level++;
					}

					if(cmd_process(mask) == HAL_OK){
						if (cmdlog_active) {
							LCD_MoveTailToDraft(cmdlog_page, cmdlog_line, cmdlog_pos,
							                    cmdlog_count, cmdlog_head);
							cmdlog_active = 0;
						}
						if (lcd_ctx.current_page == 0) {
							LCD_Printf("\n");
						}
						cmd_tag = 0;
						cal_tag = 0;
						mask = 0;
						cmd_level = 0;
					}else if(cmd_tag == 3){
						if (cmdlog_active) {
							LCD_MoveTailToDraft(cmdlog_page, cmdlog_line, cmdlog_pos,
							                    cmdlog_count, cmdlog_head);
							cmdlog_active = 0;
						}
						if (lcd_ctx.current_page == 0) {
							LCD_Printf(">>");
							LCD_Printf("\n");
						}
						cmd_tag = 0;
						cal_tag = 0;
						mask = 0;
						cmd_level = 0;
					}
	    		}
	    	}
	        timer_active = 0;  // 停止计时


	    }
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE|RCC_OSCILLATORTYPE_LSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.LSEState = RCC_LSE_ON;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_RTC;
  PeriphClkInit.RTCClockSelection = RCC_RTCCLKSOURCE_LSE;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
