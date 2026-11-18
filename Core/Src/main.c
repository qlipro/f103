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
char display_buf[16];  // 鐏炩偓闁劎绱﹂崘鎻掑隘閿涘奔绗夐崡鐘垫暏閸忋劌鐪崘鍛摠
char uart_buffer[32];
float angle1 =0;
float angle2 =0;

//uint8_t

static int16_t last_position = 0;
static uint32_t last_rotate_time = 0;
static uint8_t timer_active = 0;        // 鐎规碍妞傞崳銊︽Ц閸氾附绺哄ú?

static uint32_t last_check = 0;

extern volatile uint8_t hour;
extern volatile uint8_t minute;
extern volatile uint8_t second;
extern volatile uint8_t time_update_flag;


static uint8_t mode = 0;
static uint8_t char_index = 0;
static uint8_t inpmode = 0;
static uint8_t last_inpmode = 0xFF;   // 娑撳﹦鏁哥粭顑跨閸﹀牆宸遍崚璺哄煕閺傞绔村▎?
static uint8_t cmd_index = 0;
static uint8_t cmd_tag = 0;

static uint8_t cmd_level = 0;
static uint32_t mask = 0;

/* 濮濓絽绱℃い鍏哥瑐閻ㄥ嫬鎳℃禒銈堫唶瑜版洩绱伴幍褑顢戦崥搴㈡儔閸掓媽宕忕粙鍧椼€?*/
static uint8_t  cmdlog_active = 0;
static uint16_t cmdlog_page;
static uint16_t cmdlog_line;
static uint16_t cmdlog_count;
static uint16_t cmdlog_head;
static uint8_t  cmdlog_pos;

// 妫板嫯顫嶉弰鍓с仛閸栧搫鐓欓惃鍕秴缂冾噯绱欓崷銊︽瀮閺堫剚顢嬫稉濠冩煙閿?
#define PREVIEW_X   8
#define PREVIEW_Y   120
#define MODE_X      8
#define MODE_Y      25
/* USER CODE END PV */

/* ==================== 濡€崇础0 閻ㄥ嫬鐡欓崚鍡樻暜閼挎粌宕?==================== */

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

/* 閸楁洖鍤?閸欏苯鍤崚銈呯暰閿涙氨顑囨稉鈧▎锛勫仯閹稿鎮楃粵?400ms閿涘本鐥呯粵澶婂煂缁楊兛绨╁▎鈩冨瀵偓閼挎粌宕?*/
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
    /* 閸掓銆冮弰顖涜癁閸︺劍鏋冮張顒€灏稉濠勬畱閿涘苯鍙ч幒澶婃倵閹跺﹦娲婃担蹇曟畱閺傚洤鐡ч崢鐔哥壉鐞涖儱娲栭弶?*/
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

/* 閸欏苯鍤箛顐ｅ祹闁款噯绱伴崗澶嬬垼閻╁瓨甯寸捄鍐插煂瑜版挸澧犳い鍨瀮閺堫剚婀亸?*/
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

/* ==================== 閹广垽銆夐崚鍡樻暜 ==================== */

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
            /* 閹绘劗銇氶崗鍫ｆ儰閸︺劌缍嬮崜宥嗘殶閹诡噣銆夐敍灞藉晙閹碱剙鍩岄懡澶岊焾妞ょ绱濇穱婵囧瘮妞ょ敻娼伴獮鎻掑櫍 */
            uint16_t pg = lcd_ctx.current_page;
            uint16_t l  = lcd_ctx.current_line;
            uint8_t  p  = (uint8_t)lcd_ctx.current_line_pos;
            uint16_t c  = lcd_ctx.history_count;
            uint16_t h  = lcd_ctx.history_head;

            page_create_prompt(target);      /* 鐠?Y/N 绾喛顓诲娲€?*/
            LCD_MoveTailToDraft(pg, l, p, c, h);
        } else {
            page_create_prompt(target);
        }
    } else {
        LCD_Pageto(target);
        LCD_SyncCursor();
    }
}

/* ==================== 鐠侊紕鐣婚崳顭掔窗閺佹澘鐡?/ 缁楋箑褰挎稉銈囬獓闁瀚?==================== */

static uint8_t cal_sym_mode = 0;            /* 0=閺佹澘鐡ч柅澶嬪閿?=缁楋箑褰块柅澶嬪 */
static uint8_t cal_echo_start_valid = 0;
static uint16_t cal_echo_start_line;
static uint8_t cal_echo_start_pos;

static void cal_preview_draw(void)
{
    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8 * lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
    LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_cmd, YELLOW, &afont12x8);
}

/* 閻愯瀵滈敍姘殶鐎涙膩瀵?閳?鏉╂稓顑侀崣閿嬆佸蹇ョ幢缁楋箑褰垮Ο鈥崇础 閳?绾喛顓荤粭锕€褰?*/
static void cal_token_click(void)
{
    timer_active = 0;          /* 閻愯瀵滈崣鏍ㄧХ鏉╂ɑ鐥呴崚鐗堟闂傚娈?800ms 閹绘劒姘?*/

    if (!cal_sym_mode) {
        cal_sym_mode = 1;
        cmd_index = 0;
        strcpy(preview_cmd, cal_symbols[0]);
        cal_preview_draw();
        return;
    }

    if (strcmp(preview_cmd, "\\b") == 0) {
        /* 闁偓閺嶇厧褰ч崚鐘恒€冩潏鎯х础鐎涙顑侀敍灞肩瑝鐡掑﹨绻?cal> */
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
        return;                    /* 鏉堟挸鍤紒鎾寸亯閸楀磭绮ㄩ弶鐔活吀缁?*/
    } else {
        LCD_Printf("%s", preview_cmd);
        cmd_calculate(mask);       /* 鏉╄棄濮為崚?calchar */
    }

    /* 閸ョ偛鍩岄弫鏉跨摟闁瀚?*/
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

/* 閸忓鐖ｇ€涙劕鍨庨弨顖ょ窗閸欘亞些閸斻劌鍘滈弽鍥风礉娑撳秳鎱ㄩ弨瑙勬瀮閺?*/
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

/* 鐏炴洜銇氬Ο鈥崇础闁偓閸戝搫鎮楅敍姘划婢跺秷鍎楅弲顖樷偓浣规瀮閺堫剚顢嬫径鏍攱閵嗕焦顒滈弬鍥モ偓浣鼓佸蹇氼攽閵嗕線顣╃憴鍫濇嫲閻樿埖鈧浇顢?*/
static void ui_restore_after_display(void)
{
    char buf[24];

    LCD_Clear(CYAN);

    /* 娑?LCD_InitContext 闁插瞼娈戞径鏍攱娣囨繃瀵旀稉鈧懛?*/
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

    /* 鐏炴洜銇氬Ο鈥崇础閻ㄥ嫭鏁圭敮褏绮虹拋鈽呯礄NE/FE/ORE/RX 濠с垹鍤敍澶夌瑝閸愬秵妯夌粈鍝勬躬閻ｅ矂娼版稉濠忕幢
     * 鐠佲剝鏆熸禒宥囧姧閸?display_mode.c 闁插本瀵旂紒顓犵埠鐠佲槄绱濋棁鈧憰浣规閹跺﹣绗呴棃銏犲殤鐞涘本鏂佸鈧崡鍐插讲閿?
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
        // 妫ｆ牗顐兼潻鎰攽閿涘矁顔曠純顔煎灥婵妞傞梻?
        RTC_TimeTypeDef sTime = {0};


        sTime.Hours = 11;
        sTime.Minutes = 50;
        sTime.Seconds = 0;
        HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);



        // 閸愭瑥鍙嗛弽鍥х箶閿涘奔绗呭▎鈥茬瑝娴兼岸鍣哥純?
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
  LCD_Bench();                 // 娑撳瓨妞傞敍姘煕鐏炲繑鈧嗗厴濞村鍣洪敍宀€绮ㄩ弸婊€绮?USART2 鏉堟挸鍤?
  LCD_Clear(CYAN);             // 濞村鐣〒鍛潌閿涘本浠径宥呭斧閺堝绱戦張铏规暰闂?
  LCD_InitContext(55, 5, &afont12x8, WHITE, BLACK);
#endif

  LCD_Printf(" hello, A&B\n");


  // 閺勫墽銇氬Ο鈥崇础閹绘劗銇?
  LCD_ShowString(8, 25, "Mode: letters", GREEN, &afont8x6);

  // 閺勫墽銇氶崚婵嗩潗妫板嫯顫?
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
	  /* ==================== 鐏炲繐绠风仦鏇犮仛濡€崇础閿涘牅绱崗鍫濐槱閻炲棴绱?==================== */
	  if (display_mode_request) {
	      display_mode_request = 0;
	      timer_active = 0;
	      Display_Enter();
	      continue;
	  }
	  if (Display_IsActive()) {
	      if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	          HAL_Delay(20);                       // 濞戝牊濮?
	          if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	              Display_Exit();
	              ui_restore_after_display();
	              /* 鐏炴洜銇氶張鐔兼？缂傛牜鐖滈崳銊ュ讲閼冲€燁潶鏉烆剝绻冮敍姘垛偓鈧崙鐑樻閹跺﹣缍呯純顔肩唨閸戝棗鎮撳銉﹀竴 */
	              last_position = (int16_t)(__HAL_TIM_GET_COUNTER(&htim1) / 3);
	              last_rotate_time = HAL_GetTick();
	              timer_active = 0;
	              while (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	                  HAL_Delay(10);               // 缁涘婢楅幍?
	              }
	          }
	      } else {
	          Display_Poll();                      // 閺€璺烘姎婢?/ 閹碱剙鍎氱槐?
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
			    //閸忓鐖ｉ梻顏嗗剨婢跺嫮鎮?
      if (!menu_active) {
          LCD_CursorBlink();   // 閸掓銆冨ù顔兼躬閺傚洦婀伴崠杞扮瑐閺冭泛鍩嗙拋鈺佸帨閺嶅洣绗呴崚鎺斿殠閻㈣鍩岄崚妤勩€冮柌?
      }

	    // 閺勫墽銇氶崗澶嬬垼娴ｅ秶鐤嗘穱鈩冧紖閿涘牐鐨熺拠鏇犳暏閿?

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
	    // ===== 閺勫墽銇氳ぐ鎾冲 inpmode閿涘牆褰ч崷銊ュ綁閸栨牗妞傞崚閿嬫煀閿涘矂浼╅崗宥嗙槨閸﹀牆宕?2ms閿?=====
	    if (inpmode != last_inpmode) {
	        last_inpmode = inpmode;
	        char mode_buf[30]={};
	        sprintf(mode_buf, "inpmode:%d", inpmode);
	        LCD_ShowString(8, 145, mode_buf, RED, &afont8x6);
	    }


	    // ==================== 1. 鐠囪褰囩紓鏍垳閸ｃ劋缍呯純?====================
	    int16_t current_position = (int16_t)__HAL_TIM_GET_COUNTER(&htim1)/3;
//	    char a[20];
//	    sprintf(a,"%02d",current_position);
//	    LCD_ShowString(8, 125, a, RED, &afont8x6);
//	    if(time_tag==1){
//
//	    }
	    // ==================== 2. 濡偓濞村绱惍浣告珤閺冨娴?====================
	    if (current_position != last_position) {
	    	HAL_Delay(20);
	    	if (current_position != last_position) {
	        int8_t direction = (current_position > last_position) ? 1 : -1;
	        last_position = current_position;
	        if (page_create_target != 0xFFFF) {
	            page_create_toggle();          // 瀵ゆ椽銆夐幓鎰仛閿涙碍妫嗛柦顔煎涧閸?Y / N 娑斿妫块崚?
	        } else if (page_select_active) {
	            page_select_rotate(direction); // 閹广垽銆夐崚鍡樻暜閿涙碍妫嗛柦顕€鈧銆夐崣?
	        } else if (menu_pending) {
	            menu_pending = 0;              // 閸楁洖鍤崥搴ｇ彌閸掔粯妫嗘潪顒婄窗閻╁瓨甯村鈧懣婊冨礋楠炲墎鎴风紒顓℃祮
	            menu_open();
	            menu_rotate(direction);
	        } else if (menu_active) {
	            menu_rotate(direction);        // 閸掑棙鏁懣婊冨礋閿涙碍妫嗛柦顔兼躬閸掓銆冮柌宀€些閸斻劑鐝禍?
	        } else if(inpmode==0){
	            if (cursor_active) {
	                cursor_move(direction);    // 閸忓鐖ｇ€涙劕鍨庨弨顖ょ窗閸欘亞些閸斻劌鍘滈弽?
	            } else {
	        // 閺囧瓨鏌婄€涙顑佺槐銏犵穿
	        int len = strlen(charset[mode]);
	        char_index = (char_index + len + direction) % len;

	        // 濞撳懘娅庢稊瀣閻ㄥ嫰顣╃憴?
	        LCD_ClearArea(PREVIEW_X, PREVIEW_Y,8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);


	        // 閺勫墽銇氳ぐ鎾冲闁鑵戦惃鍕摟缁楋箓顣╃憴?
	        if (mode == 4) {
	            // 閹貉冨煑鐎涙顑佸Ο鈥崇础閿涙碍妯夌粈娲暕鐟欏牊鏋冮張?
	            LCD_ShowString(PREVIEW_X, PREVIEW_Y,
	                          ctrl_preview[char_index],
	                          RED, &afont12x8);
	        } else {
	            // 閺咁噣鈧艾鐡х粭锔侥佸蹇ョ窗閺勫墽銇氱€涙顑?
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
	        			value = (value % mod + mod) % mod;  // 鐠愮喐鏆熼崣鏍佹导姘繁閸掓媽绀嬮崐纭风礉閸忓牐藟娑撯偓娑擃亜鎳嗛張鐔峰晙閸欐牗膩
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
	        	    /* 鐠侊紕鐣婚崳顭掔窗閺佹澘鐡ф潪顕嗙礉閻愯瀵滈崥搴″瀼缁楋箑褰跨悰?*/
	        	    current_list = cal_sym_mode ? cal_symbols : cal_digits;
	        	} else {
	        	    current_list = get_command_set_by_mask(mask);
	        	}

	        	    // 鐠侊紕鐣婚柅澶婄暰閹稿洣鎶ら梿鍡欐畱婢堆冪毈
	        	    int list_size = 0;
	        	    if (current_list) {
	        	        while (current_list[list_size] != NULL) {
	        	            list_size++;
	        	        }
	        	    }

	        	    // 閺囧瓨鏌婄槐銏犵穿
	        	    if (list_size > 0) {
	        	        cmd_index = (cmd_index + list_size + direction) % list_size;
	        	    }

	        	    // 濞撳懘娅庢０鍕潔閸栧搫鐓?
	        	    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);

	        	    // 婢跺秴鍩楅柅澶夎厬閻ㄥ嫭瀵氭禒銈呭煂preview_cmd
	        	    if (current_list && list_size > 0) {

	        	        strcpy(preview_cmd, current_list[cmd_index]);

	        	    }
	        	LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_cmd,
	        		                          YELLOW, &afont12x8);
	        	}
	        }
	        // 閺囧瓨鏌婄拋鈩冩閸?
	        last_rotate_time = HAL_GetTick();
	        timer_active = 1;  // 閸氼垰濮?00ms鐠佲剝妞?
	    }
	    }
	    // ==================== 3. 濡偓濞村膩瀵繐鍨忛幑銏″瘻闁?====================
	    // PA10 閻厽瀵滈崚鍥ㄥ床濡€崇础
	    if (page_create_target != 0xFFFF &&
	        HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	        // 瀵ゆ椽銆夌涵顔款吇鏉╁洨鈻兼稉顓熷瘻閹稿鏁?= 閸欐牗绉烽敍灞肩瑝閸掑洦宕插Ο鈥崇础
	        HAL_Delay(20);
	        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	            page_create_commit(0);
	            while (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	                HAL_Delay(10);
	            }
	        }
	    } else if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	        HAL_Delay(20);  // 濞戝牊濮?

	        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	            // 缁涘绶熼幐澶愭尦闁插﹥鏂?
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
	        		    /* 璋冨畬鈥滅鈥濅簡锛氱煭鎸夌洿鎺ラ€€鍑烘椂闂存ā寮忥紝涓嶅啀寰幆鍥炩€滄椂鈥?*/
	        		    time_tag = 0;
	        		    time_count_tag = 0;
	        		    /* 擦掉时间设定的光标：3 个字段各 12 宽、间距 18，从 x=8 起 */
	        		    LCD_ClearArea(8, 11, 48, 2, CYAN);
	        		    LCD_RefreshDisplay();
	        		    LCD_SyncCursor();
	        		} else {
	        		    time_count_tag++;
	        		}
	        	}
	        	LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
	            uint32_t pressTime = 0;
	            int longPressHandled = 0;  // 閺嶅洩顔囬弰顖氭儊瀹歌尙绮℃径鍕倞鏉╁洭鏆遍幐?
	            uint32_t startTime = HAL_GetTick();  // 鐠佹澘缍嶅鈧慨瀣闂?
	            while (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	                HAL_Delay(10);
	                pressTime = HAL_GetTick() - startTime;

					// 濡偓濞村鏆遍幐澶涚礄娓氬顩?000ms = 1缁夋帪绱?
					if (pressTime >= 800 && !longPressHandled) {
						if(time_tag==1){time_tag=0;}
						longPressHandled = 1;
						menu_pending = 0;
						if (cal_tag == 1) {
						    /* 闂€鎸庡瘻閿涙氨绮ㄩ弶鐔告拱濞喡ゎ吀缁犳绱濈拋鏉跨秿閹碱剝宕忕粙鍧椼€?*/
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
						    page_select_cancel();      // 闂€鎸庡瘻闁偓閸戠儤宕叉い纰夌礉娑撳秴鍨忓Ο鈥崇础
						} else {
						if (menu_active) {
						    menu_close();
						}
						LCD_RefreshDisplay();// 绾喕绻氶崗澶嬬垼娴ｅ秶鐤嗗锝団€?
				        LCD_SyncCursor();
						// ===== 闂€鎸庡瘻閹垮秳缍旈敍姘瀼閹广垼绶崗銉δ佸蹇ョ礄鐎涙顑佸Ο鈥崇础 / 閸涙垝鎶ゅΟ鈥崇础閿?====

						 inpmode = (inpmode + 1) % 2;

						// 閺勫墽銇氶幓鎰仛娣団剝浼?
						LCD_ClearArea(PREVIEW_X, PREVIEW_Y,8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
						LCD_ShowString(8, 130, "Input Mode Changed", YELLOW, &afont8x6);
						HAL_Delay(500);
						LCD_ClearArea(8, 130, 120, 8, CYAN);

						if(inpmode==1){
							/* 閸涙垝鎶ゆ禒搴ㄣ€夐棃銏℃汞鐏忔儳绱戞慨瀣剁礉闁灝鍘ら幓鎺曠箻瀹稿弶婀侀弬鍥ㄦ拱娑擃參妫?*/
							lcd_ctx.current_line = lcd_ctx.history_count - 1;
							lcd_ctx.current_line_pos =
							    (uint8_t)strlen(lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line]);
							LCD_SyncCursor();
							if (lcd_ctx.current_page == 0) {
								LCD_Printf("\n");
							}
						} else {
						    /* 閸ョ偛鍩岀€涙顑佸Ο鈥崇础閿涙碍濡哥€涙顑佹０鍕潔鐞涖儱娲栭弶?*/
						    preview_draw();
						}
						}
					}
	            }
	            if (!longPressHandled) {
	                if (page_select_active) {
	                    page_select_confirm();   // 閹广垽銆夐敍姘卞仯閹稿鈥樼拋?
	                } else if (inpmode == 1 && cal_tag == 1) {
	                    cal_token_click();       // 鐠侊紕鐣婚崳顭掔窗閻愯瀵滄潻娑氼儊閸?/ 绾喛顓荤粭锕€褰?
	                } else if (menu_active) {
	                    menu_confirm();      // 閼挎粌宕熼柌宀€鍋ｉ幐澶涚窗閻╁瓨甯寸涵顔款吇
	                } else if (inpmode == 0) {
	                    if (menu_pending) {
	                        // 缁楊兛绨╁▎锛勫仯閹?= 閸欏苯鍤敍姘帨閺嶅洩鐑﹂崚鐗堟瀮閺堫剚婀亸?
	                        menu_pending = 0;
	                        cursor_to_end();
	                    } else {
	                        // 缁楊兛绔村▎锛勫仯閹稿绱扮粵?400ms 閸掋倖鏌囬弰顖欑瑝閺勵垰寮婚崙?
	                        menu_pending = 1;
	                        menu_pending_tick = HAL_GetTick();
	                    }
	                }
	                // 闁插秶鐤嗙拋鈩冩閸?
	                last_rotate_time = HAL_GetTick();
	            }
	        }
	    }

	    // 閸楁洖鍤崥?400ms 閸愬懏鐥呴張澶岊儑娴滃本顐奸悙瑙勫瘻 閳?閹垫挸绱戦崚鍡樻暜閼挎粌宕?
	    if (menu_pending &&
	        (HAL_GetTick() - menu_pending_tick > DOUBLE_CLICK_MS) &&
	        inpmode == 0 && !page_select_active && page_create_target == 0xFFFF) {
	        menu_pending = 0;
	        menu_open();
	    }

	    // ==================== 4. 800ms鐡掑懏妞傚Λ鈧ù?====================
	    // 婵″倹鐏夐弮瀣祮閸?00ms濞屸剝婀侀幙宥勭稊閿涘矁鍤滈崝銊ㄧ翻閸戝搫缍嬮崜宥呯摟缁?
	    if (timer_active && (HAL_GetTick() - last_rotate_time > 800)) {
	    	if (page_create_target != 0xFFFF) {
	    	    // 瀵ゆ椽銆夌涵顔款吇閿涙艾鎷?inpmode0 娑撯偓閺嶅嚖绱濋崑?800ms 鐠佲晛缍嬮崜宥夆偓澶嬪閻㈢喐鏅?
	    	    page_create_commit(page_create_choice == 0);
	    	} else if (menu_active) {
	    	    /* 閸掑棙鏁懣婊冨礋闁插奔绗夐懛顏勫З绾喛顓婚敍宀€鐡戞稉瀣╃濞嗭紕鍋ｉ幐?*/
	    	} else if (page_select_active) {
	    	    /* 閹广垽銆夐柅澶嬪闁插奔绗夐懛顏勫З鏉堟挸鍤€涙顑?*/
	    	} else if (inpmode == 0 && !cursor_active){
				if (mode == 4) {
					// 閹貉冨煑鐎涙顑佸Ο鈥崇础閿涙碍澧界悰灞惧付閸掕泛濮涢懗?
					char ctrl_ch = charset[4][char_index];

					// 閹笛嗩攽閹貉冨煑鐎涙顑?
					LCD_Printf("%c", ctrl_ch);


				} else {
					// 閺咁噣鈧艾鐡х粭锔侥佸蹇ョ窗鏉堟挸鍤ぐ鎾冲鐎涙顑?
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
						// 鐠侀绗呴崨鎴掓姢瀵偓婵缍呯純顕嗙礉閹笛嗩攽閸氬孩濡告潻娆愵唽鐠佹澘缍嶉幖顒€鍩岄懡澶岊焾妞?
						cmdlog_page  = lcd_ctx.current_page;
						cmdlog_line  = lcd_ctx.current_line;
						cmdlog_pos   = (uint8_t)lcd_ctx.current_line_pos;
						cmdlog_count = lcd_ctx.history_count;
						cmdlog_head  = lcd_ctx.history_head;
						cmdlog_active = 1;
						LCD_Printf("\n");   // 鐠佹澘缍嶆禒搴㈡煀鐞涘苯绱戞慨瀣剁礉闂呭繐鎮楁稉鈧挧閿嬫儔鐠?
					}
					if(strcmp(preview_cmd, "cal>") == 0){
						LCD_Printf("%s", preview_cmd);  /* 妞ょ敻娼版稉濠勬殌 cal> 閸撳秶绱?*/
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
	        timer_active = 0;  // 閸嬫粍顒涚拋鈩冩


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
