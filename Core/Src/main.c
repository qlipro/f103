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
char display_buf[16];  // 灞€閮ㄧ紦鍐插尯锛屼笉鍗犵敤鍏ㄥ眬鍐呭瓨
char uart_buffer[32];
float angle1 =0;
float angle2 =0;

//uint8_t

static int16_t last_position = 0;
static uint32_t last_rotate_time = 0;
static uint8_t timer_active = 0;        // 瀹氭椂鍣ㄦ槸鍚︽縺娲?

static uint32_t last_check = 0;

extern volatile uint8_t hour;
extern volatile uint8_t minute;
extern volatile uint8_t second;
extern volatile uint8_t time_update_flag;


static uint8_t mode = 0;
static uint8_t char_index = 0;
static uint8_t inpmode = 0;
static uint8_t last_inpmode = 0xFF;   // 涓婄數绗竴鍦堝己鍒跺埛鏂颁竴娆?
static uint8_t cmd_index = 0;
static uint8_t cmd_tag = 0;

static uint8_t cmd_level = 0;
static uint32_t mask = 0;

/* 姝ｅ紡椤典笂鐨勫懡浠よ褰曪細鎵ц鍚庢惉鍒拌崏绋块〉 */
static uint8_t  cmdlog_active = 0;
static uint16_t cmdlog_page;
static uint16_t cmdlog_line;
static uint16_t cmdlog_count;
static uint16_t cmdlog_head;
static uint8_t  cmdlog_pos;

// 棰勮鏄剧ず鍖哄煙鐨勪綅缃紙鍦ㄦ枃鏈涓婃柟锛?
#define PREVIEW_X   8
#define PREVIEW_Y   120
#define MODE_X      8
#define MODE_Y      25
/* USER CODE END PV */

/* ==================== 妯″紡0 鐨勫瓙鍒嗘敮鑿滃崟 ==================== */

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

/* 鍗曞嚮/鍙屽嚮鍒ゅ畾锛氱涓€娆＄偣鎸夊悗绛?400ms锛屾病绛夊埌绗簩娆℃墠寮€鑿滃崟 */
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
    /* 鍒楄〃鏄诞鍦ㄦ枃鏈尯涓婄殑锛屽叧鎺夊悗鎶婄洊浣忕殑鏂囧瓧鍘熸牱琛ュ洖鏉?*/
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

/* 鍙屽嚮蹇嵎閿細鍏夋爣鐩存帴璺冲埌褰撳墠椤垫枃鏈湯灏?*/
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

/* ==================== 鎹㈤〉鍒嗘敮 ==================== */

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
            /* 鎻愮ず鍏堣惤鍦ㄥ綋鍓嶆暟鎹〉锛屽啀鎼埌鑽夌椤碉紝淇濇寔椤甸潰骞插噣 */
            uint16_t pg = lcd_ctx.current_page;
            uint16_t l  = lcd_ctx.current_line;
            uint8_t  p  = (uint8_t)lcd_ctx.current_line_pos;
            uint16_t c  = lcd_ctx.history_count;
            uint16_t h  = lcd_ctx.history_head;

            page_create_prompt(target);      /* 璧?Y/N 纭寤洪〉 */
            LCD_MoveTailToDraft(pg, l, p, c, h);
        } else {
            page_create_prompt(target);
        }
    } else {
        LCD_Pageto(target);
        LCD_SyncCursor();
    }
}

/* ==================== 璁＄畻鍣細鏁板瓧 / 绗﹀彿涓ょ骇閫夋嫨 ==================== */

static uint8_t cal_sym_mode = 0;            /* 0=鏁板瓧閫夋嫨锛?=绗﹀彿閫夋嫨 */
static uint8_t cal_echo_start_valid = 0;
static uint16_t cal_echo_start_line;
static uint8_t cal_echo_start_pos;

static void cal_preview_draw(void)
{
    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8 * lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
    LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_cmd, YELLOW, &afont12x8);
}

/* 鐐规寜锛氭暟瀛楁ā寮?鈫?杩涚鍙锋ā寮忥紱绗﹀彿妯″紡 鈫?纭绗﹀彿 */
static void cal_token_click(void)
{
    timer_active = 0;          /* 鐐规寜鍙栨秷杩樻病鍒版椂闂寸殑 800ms 鎻愪氦 */

    if (!cal_sym_mode) {
        cal_sym_mode = 1;
        cmd_index = 0;
        strcpy(preview_cmd, cal_symbols[0]);
        cal_preview_draw();
        return;
    }

    if (strcmp(preview_cmd, "\\b") == 0) {
        /* 閫€鏍煎彧鍒犺〃杈惧紡瀛楃锛屼笉瓒婅繃 cal> */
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
        return;                    /* 杈撳嚭缁撴灉鍗崇粨鏉熻绠?*/
    } else {
        LCD_Printf("%s", preview_cmd);
        cmd_calculate(mask);       /* 杩藉姞鍒?calchar */
    }

    /* 鍥炲埌鏁板瓧閫夋嫨 */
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

/* 鍏夋爣瀛愬垎鏀細鍙Щ鍔ㄥ厜鏍囷紝涓嶄慨鏀规枃鏈?*/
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

/* 灞曠ず妯″紡閫€鍑哄悗锛氭仮澶嶈儗鏅€佹枃鏈澶栨銆佹鏂囥€佹ā寮忚銆侀瑙堝拰鐘舵€佽 */
static void ui_restore_after_display(void)
{
    char buf[24];

    LCD_Clear(CYAN);

    /* 涓?LCD_InitContext 閲岀殑澶栨淇濇寔涓€鑷?*/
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

    /* 灞曠ず妯″紡鐨勬敹甯х粺璁★紙NE/FE/ORE/RX 婧㈠嚭锛変笉鍐嶆樉绀哄湪鐣岄潰涓婏紱
     * 璁℃暟浠嶇劧鍦?display_mode.c 閲屾寔缁粺璁★紝闇€瑕佹椂鎶婁笅闈㈠嚑琛屾斁寮€鍗冲彲锛?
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
  /* USER CODE BEGIN 2 */
  LCD_Init();
  for(uint16_t i=0x0000;i<CYAN;i+=((0x01<<6)+0X01)){
  LCD_Clear_DMA(i);
  }LCD_WaitForDMA();
  LCD_Clear(CYAN);

  DRV8833_Init();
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
        // 棣栨杩愯锛岃缃垵濮嬫椂闂?
        RTC_TimeTypeDef sTime = {0};


        sTime.Hours = 11;
        sTime.Minutes = 50;
        sTime.Seconds = 0;
        HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);



        // 鍐欏叆鏍囧織锛屼笅娆′笉浼氶噸缃?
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
  LCD_Bench();                 // 涓存椂锛氬埛灞忔€ц兘娴嬮噺锛岀粨鏋滀粠 USART2 杈撳嚭
  LCD_Clear(CYAN);             // 娴嬪畬娓呭睆锛屾仮澶嶅師鏈夊紑鏈虹敾闈?
  LCD_InitContext(55, 5, &afont12x8, WHITE, BLACK);
#endif

  LCD_Printf(" hello, A&B\n");


  // 鏄剧ず妯″紡鎻愮ず
  LCD_ShowString(8, 25, "Mode: letters", GREEN, &afont8x6);

  // 鏄剧ず鍒濆棰勮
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
	  /* ==================== 灞忓箷灞曠ず妯″紡锛堜紭鍏堝鐞嗭級 ==================== */
	  if (display_mode_request) {
	      display_mode_request = 0;
	      timer_active = 0;
	      Display_Enter();
	      continue;
	  }
	  if (Display_IsActive()) {
	      if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	          HAL_Delay(20);                       // 娑堟姈
	          if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	              Display_Exit();
	              ui_restore_after_display();
	              /* 灞曠ず鏈熼棿缂栫爜鍣ㄥ彲鑳借杞繃锛氶€€鍑烘椂鎶婁綅缃熀鍑嗗悓姝ユ帀 */
	              last_position = (int16_t)(__HAL_TIM_GET_COUNTER(&htim1) / 3);
	              last_rotate_time = HAL_GetTick();
	              timer_active = 0;
	              while (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	                  HAL_Delay(10);               // 绛夋澗鎵?
	              }
	          }
	      } else {
	          Display_Poll();                      // 鏀跺抚澶?/ 鎼儚绱?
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
			    //鍏夋爣闂儊澶勭悊
      if (!menu_active) {
          LCD_CursorBlink();   // 鍒楄〃娴湪鏂囨湰鍖轰笂鏃跺埆璁╁厜鏍囦笅鍒掔嚎鐢诲埌鍒楄〃閲?
      }

	    // 鏄剧ず鍏夋爣浣嶇疆淇℃伅锛堣皟璇曠敤锛?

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
	    // ===== 鏄剧ず褰撳墠 inpmode锛堝彧鍦ㄥ彉鍖栨椂鍒锋柊锛岄伩鍏嶆瘡鍦堝崰 2ms锛?=====
	    if (inpmode != last_inpmode) {
	        last_inpmode = inpmode;
	        char mode_buf[30]={};
	        sprintf(mode_buf, "inpmode:%d", inpmode);
	        LCD_ShowString(8, 145, mode_buf, RED, &afont8x6);
	    }


	    // ==================== 1. 璇诲彇缂栫爜鍣ㄤ綅缃?====================
	    int16_t current_position = (int16_t)__HAL_TIM_GET_COUNTER(&htim1)/3;
//	    char a[20];
//	    sprintf(a,"%02d",current_position);
//	    LCD_ShowString(8, 125, a, RED, &afont8x6);
//	    if(time_tag==1){
//
//	    }
	    // ==================== 2. 妫€娴嬬紪鐮佸櫒鏃嬭浆 ====================
	    if (current_position != last_position) {
	    	HAL_Delay(20);
	    	if (current_position != last_position) {
	        int8_t direction = (current_position > last_position) ? 1 : -1;
	        last_position = current_position;
	        if (page_create_target != 0xFFFF) {
	            page_create_toggle();          // 寤洪〉鎻愮ず锛氭棆閽彧鍦?Y / N 涔嬮棿鍒?
	        } else if (page_select_active) {
	            page_select_rotate(direction); // 鎹㈤〉鍒嗘敮锛氭棆閽€夐〉鍙?
	        } else if (menu_pending) {
	            menu_pending = 0;              // 鍗曞嚮鍚庣珛鍒绘棆杞細鐩存帴寮€鑿滃崟骞剁户缁浆
	            menu_open();
	            menu_rotate(direction);
	        } else if (menu_active) {
	            menu_rotate(direction);        // 鍒嗘敮鑿滃崟锛氭棆閽湪鍒楄〃閲岀Щ鍔ㄩ珮浜?
	        } else if(inpmode==0){
	            if (cursor_active) {
	                cursor_move(direction);    // 鍏夋爣瀛愬垎鏀細鍙Щ鍔ㄥ厜鏍?
	            } else {
	        // 鏇存柊瀛楃绱㈠紩
	        int len = strlen(charset[mode]);
	        char_index = (char_index + len + direction) % len;

	        // 娓呴櫎涔嬪墠鐨勯瑙?
	        LCD_ClearArea(PREVIEW_X, PREVIEW_Y,8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);


	        // 鏄剧ず褰撳墠閫変腑鐨勫瓧绗﹂瑙?
	        if (mode == 4) {
	            // 鎺у埗瀛楃妯″紡锛氭樉绀洪瑙堟枃鏈?
	            LCD_ShowString(PREVIEW_X, PREVIEW_Y,
	                          ctrl_preview[char_index],
	                          RED, &afont12x8);
	        } else {
	            // 鏅€氬瓧绗︽ā寮忥細鏄剧ず瀛楃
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

	        	}

	        	if(time_tag == 1){
	        		RTC_TimeTypeDef sTime;

	        		{
	        			int mod = (time_count_tag == 0) ? 24 : 60;
	        			int value = (int)time_count[time_count_tag] + direction;
	        			value = (value % mod + mod) % mod;  // 璐熸暟鍙栨ā浼氬緱鍒拌礋鍊硷紝鍏堣ˉ涓€涓懆鏈熷啀鍙栨ā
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
	        	    /* 璁＄畻鍣細鏁板瓧杞紝鐐规寜鍚庡垏绗﹀彿琛?*/
	        	    current_list = cal_sym_mode ? cal_symbols : cal_digits;
	        	} else {
	        	    current_list = get_command_set_by_mask(mask);
	        	}

	        	    // 璁＄畻閫夊畾鎸囦护闆嗙殑澶у皬
	        	    int list_size = 0;
	        	    if (current_list) {
	        	        while (current_list[list_size] != NULL) {
	        	            list_size++;
	        	        }
	        	    }

	        	    // 鏇存柊绱㈠紩
	        	    if (list_size > 0) {
	        	        cmd_index = (cmd_index + list_size + direction) % list_size;
	        	    }

	        	    // 娓呴櫎棰勮鍖哄煙
	        	    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);

	        	    // 澶嶅埗閫変腑鐨勬寚浠ゅ埌preview_cmd
	        	    if (current_list && list_size > 0) {

	        	        strcpy(preview_cmd, current_list[cmd_index]);

	        	    }
	        	LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_cmd,
	        		                          YELLOW, &afont12x8);
	        	}
	        }
	        // 鏇存柊璁℃椂鍣?
	        last_rotate_time = HAL_GetTick();
	        timer_active = 1;  // 鍚姩800ms璁℃椂
	    }
	    }
	    // ==================== 3. 妫€娴嬫ā寮忓垏鎹㈡寜閽?====================
	    // PA10 鐭寜鍒囨崲妯″紡
	    if (page_create_target != 0xFFFF &&
	        HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	        // 寤洪〉纭杩囩▼涓寜鎸夐敭 = 鍙栨秷锛屼笉鍒囨崲妯″紡
	        HAL_Delay(20);
	        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	            page_create_commit(0);
	            while (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	                HAL_Delay(10);
	            }
	        }
	    } else if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	        HAL_Delay(20);  // 娑堟姈

	        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	            // 绛夊緟鎸夐挳閲婃斁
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
	        		if (time_count_tag >= 2) {
	        		    /* 调完“秒”了：短按直接退出时间模式，不再循环回“时” */
	        		    time_tag = 0;
	        		    time_count_tag = 0;
	        		    LCD_RefreshDisplay();
	        		    LCD_SyncCursor();
	        		} else {
	        		    time_count_tag++;
	        		}
	        	}
	        	LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
	            uint32_t pressTime = 0;
	            int longPressHandled = 0;  // 鏍囪鏄惁宸茬粡澶勭悊杩囬暱鎸?
	            uint32_t startTime = HAL_GetTick();  // 璁板綍寮€濮嬫椂闂?
	            while (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	                HAL_Delay(10);
	                pressTime = HAL_GetTick() - startTime;

					// 妫€娴嬮暱鎸夛紙渚嬪1000ms = 1绉掞級
					if (pressTime >= 800 && !longPressHandled) {
						if(time_tag==1){time_tag=0;}
						longPressHandled = 1;
						menu_pending = 0;
						if (cal_tag == 1) {
						    /* 闀挎寜锛氱粨鏉熸湰娆¤绠楋紝璁板綍鎼崏绋块〉 */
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
						    page_select_cancel();      // 闀挎寜閫€鍑烘崲椤碉紝涓嶅垏妯″紡
						} else {
						if (menu_active) {
						    menu_close();
						}
						LCD_RefreshDisplay();// 纭繚鍏夋爣浣嶇疆姝ｇ‘
				        LCD_SyncCursor();
						// ===== 闀挎寜鎿嶄綔锛氬垏鎹㈣緭鍏ユā寮忥紙瀛楃妯″紡 / 鍛戒护妯″紡锛?====

						 inpmode = (inpmode + 1) % 2;

						// 鏄剧ず鎻愮ず淇℃伅
						LCD_ClearArea(PREVIEW_X, PREVIEW_Y,8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
						LCD_ShowString(8, 130, "Input Mode Changed", YELLOW, &afont8x6);
						HAL_Delay(500);
						LCD_ClearArea(8, 130, 120, 8, CYAN);

						if(inpmode==1){
							/* 鍛戒护浠庨〉闈㈡湯灏惧紑濮嬶紝閬垮厤鎻掕繘宸叉湁鏂囨湰涓棿 */
							lcd_ctx.current_line = lcd_ctx.history_count - 1;
							lcd_ctx.current_line_pos =
							    (uint8_t)strlen(lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line]);
							LCD_SyncCursor();
							if (lcd_ctx.current_page == 0) {
								LCD_Printf("\n");
							}
						} else {
						    /* 鍥炲埌瀛楃妯″紡锛氭妸瀛楃棰勮琛ュ洖鏉?*/
						    preview_draw();
						}
						}
					}
	            }
	            if (!longPressHandled) {
	                if (page_select_active) {
	                    page_select_confirm();   // 鎹㈤〉锛氱偣鎸夌‘璁?
	                } else if (inpmode == 1 && cal_tag == 1) {
	                    cal_token_click();       // 璁＄畻鍣細鐐规寜杩涚鍙?/ 纭绗﹀彿
	                } else if (menu_active) {
	                    menu_confirm();      // 鑿滃崟閲岀偣鎸夛細鐩存帴纭
	                } else if (inpmode == 0) {
	                    if (menu_pending) {
	                        // 绗簩娆＄偣鎸?= 鍙屽嚮锛氬厜鏍囪烦鍒版枃鏈湯灏?
	                        menu_pending = 0;
	                        cursor_to_end();
	                    } else {
	                        // 绗竴娆＄偣鎸夛細绛?400ms 鍒ゆ柇鏄笉鏄弻鍑?
	                        menu_pending = 1;
	                        menu_pending_tick = HAL_GetTick();
	                    }
	                }
	                // 閲嶇疆璁℃椂鍣?
	                last_rotate_time = HAL_GetTick();
	            }
	        }
	    }

	    // 鍗曞嚮鍚?400ms 鍐呮病鏈夌浜屾鐐规寜 鈫?鎵撳紑鍒嗘敮鑿滃崟
	    if (menu_pending &&
	        (HAL_GetTick() - menu_pending_tick > DOUBLE_CLICK_MS) &&
	        inpmode == 0 && !page_select_active && page_create_target == 0xFFFF) {
	        menu_pending = 0;
	        menu_open();
	    }

	    // ==================== 4. 800ms瓒呮椂妫€娴?====================
	    // 濡傛灉鏃嬭浆鍚?00ms娌℃湁鎿嶄綔锛岃嚜鍔ㄨ緭鍑哄綋鍓嶅瓧绗?
	    if (timer_active && (HAL_GetTick() - last_rotate_time > 800)) {
	    	if (page_create_target != 0xFFFF) {
	    	    // 寤洪〉纭锛氬拰 inpmode0 涓€鏍凤紝鍋?800ms 璁╁綋鍓嶉€夋嫨鐢熸晥
	    	    page_create_commit(page_create_choice == 0);
	    	} else if (menu_active) {
	    	    /* 鍒嗘敮鑿滃崟閲屼笉鑷姩纭锛岀瓑涓嬩竴娆＄偣鎸?*/
	    	} else if (page_select_active) {
	    	    /* 鎹㈤〉閫夋嫨閲屼笉鑷姩杈撳嚭瀛楃 */
	    	} else if (inpmode == 0 && !cursor_active){
				if (mode == 4) {
					// 鎺у埗瀛楃妯″紡锛氭墽琛屾帶鍒跺姛鑳?
					char ctrl_ch = charset[4][char_index];

					// 鎵ц鎺у埗瀛楃
					LCD_Printf("%c", ctrl_ch);


				} else {
					// 鏅€氬瓧绗︽ā寮忥細杈撳嚭褰撳墠瀛楃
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
						// 璁颁笅鍛戒护寮€濮嬩綅缃紝鎵ц鍚庢妸杩欐璁板綍鎼埌鑽夌椤?
						cmdlog_page  = lcd_ctx.current_page;
						cmdlog_line  = lcd_ctx.current_line;
						cmdlog_pos   = (uint8_t)lcd_ctx.current_line_pos;
						cmdlog_count = lcd_ctx.history_count;
						cmdlog_head  = lcd_ctx.history_head;
						cmdlog_active = 1;
						LCD_Printf("\n");   // 璁板綍浠庢柊琛屽紑濮嬶紝闅忓悗涓€璧锋惉璧?
					}
					if(strcmp(preview_cmd, "cal>") == 0){
						LCD_Printf("%s", preview_cmd);  /* 椤甸潰涓婄暀 cal> 鍓嶇紑 */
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
	        timer_active = 0;  // 鍋滄璁℃椂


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
