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
char display_buf[16];  // 闂佽绻掗崑鎰板磻閹剧粯鈷戞い鏂挎惈婵¤法绱掗幉瀣暤鐎规洘锕㈤獮鎾诲箳閹达附顔冮梻浣瑰缁嬫垶绺介弮鍌滅當濠㈣埖鍔曠涵鈧梺缁樏悘姘跺汲韫囨稒鐓曢煫鍥ь儏婵″ジ鏌ｉ宥呭⒋鐎规洘锕㈠畷銊╊敇閻樿櫕鍠?
char uart_buffer[32];
float angle1 =0;
float angle2 =0;

//uint8_t

static int16_t last_position = 0;
static uint32_t last_rotate_time = 0;
static uint8_t timer_active = 0;        // 闂佽姘﹂～澶屽枈瀹ュ拋娓婚柛宀€鍋涢梻顖炴煏婵犲繘妾粭鎴︽⒑閸涘﹦鍟查梻鍕缂傛捇宕崝?

static uint32_t last_check = 0;

extern volatile uint8_t hour;
extern volatile uint8_t minute;
extern volatile uint8_t second;
extern volatile uint8_t time_update_flag;


static uint8_t mode = 0;
static uint8_t char_index = 0;
static uint8_t inpmode = 0;
static uint8_t last_inpmode = 0xFF;   // 濠电偞鍨堕幐鎼佹晝閿曞倸鏋侀柛婵勫劤缁犳梹銇勯幋锝嗙《妞ゅ繘浜堕弻娑㈡晝閳ь剟鎮ч崱妤婂晠闂侇剙绉寸粈鍡涙偣閸濆嫭鎯堥柣鎾存礋閺岋繝宕掗悜鍡樻缂備焦姊瑰娆撳煝?
static uint8_t cmd_index = 0;
static uint8_t cmd_tag = 0;

static uint8_t cmd_level = 0;
static uint32_t mask = 0;

/* 婵犳鍠楃换鎰緤閻ｅ本顫曢柍鈺佸暔娴滄粓鏌涜箛鎾存喐闁荤喐鍔欓弻锝夊Ω閵夈儺浠奸梺瑙勬灱閸撴繄绮嬮幒妤€围闁割偒鍋勯弫褰掓偡濠婂懎顣兼繛娴嬫櫇濡叉劖瀵奸弶鎴狀吋閻熸粍鍨块妴渚€骞嬮敃鈧憴锕傚箹濞ｎ剙鐏柛搴㈡閺屾盯骞掗幘鎰佲偓婊呪偓瑙勬礀缁绘帞鍒掑▎鎾抽敜婵＄偛鐨烽崑?*/
static uint8_t  cmdlog_active = 0;
static uint16_t cmdlog_page;
static uint16_t cmdlog_line;
static uint16_t cmdlog_count;
static uint16_t cmdlog_head;
static uint8_t  cmdlog_pos;

// 濠碘槅鍋呭妯尖偓姘煎灦閿濈偛顓兼径濠傚挤闂佸憡鎸嗘担椋庨┏闂備礁鎲￠悧鏇㈠箹椤愶附鍋傛繛鍡樻尰閸庡秹鏌涢弴銊ょ敖缂佸顕槐鎾诲礃閹勭彲缂備浇椴搁悷鈺佺暦閻戣棄惟闁挎梻鏅埀顒夊櫍閺岋繝宕奸銏狀潽濡炪們鍨归鍡欑矙婢跺绡€闁告劏鏅濋崢鐢告⒑?
#define PREVIEW_X   8
#define PREVIEW_Y   120
#define MODE_X      8
#define MODE_Y      25
/* USER CODE END PV */

/* ==================== 婵犵妲呴崹顏堝焵椤掆偓绾绢厾娑甸埀? 闂備焦鐪归崝宀€鈧凹鍓熼幃鍝勨枎閹惧磭顦梺绯曞墲钃遍柡鍡樼矒閺屻倝骞愭惔锝囩厐閻?==================== */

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

/* 闂備礁鎲￠〃鍡椕洪弽顓炲惞?闂備礁鎲￠悷銉╂嚐椤栫偛鍚规い鏇楀亾鐎规洘宀告俊鍫曞川椤栨稒鐦為梻浣瑰缁嬫帒顫濋妸鈺婃晞闁搞儯鍔庨埢鏃堟煃瑜滈崜娆撳煝鎼淬劍鏅柛鏇ㄥ亗閸栨牠姊洪崷顓х劸妞わ富鍨堕獮鍐ㄎ旈崘顏堚攺?400ms闂備焦瀵х粙鎴﹀嫉椤掑嫭鍎夐柛娑卞灣妞瑰啿顭跨捄鐚村伐闁绘挸鍊荤槐鎺懳旀繝鍌氬箰缂備降鍔夐弲娑㈠煝鎼淬劌鐒洪柛鎰电厛閺嬧偓闁诲孩顔栭崰鎺楀磻閹剧粯鐓犻柟绋挎捣閻﹦鈧?*/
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
    /* 闂備礁鎲＄敮妤呫€冩径鎰ラ柛鎰靛枛閸欏﹥銇勯弽銊ь灱闁谎傜窔閺屾盯鏁傞崫鍕瀴闂佸搫顑呴崯鏉戭嚕閻㈠壊鏁嗛柍褜鍓涙禍鎼侇敍濞戞埃鏋栨繝鐢靛Т鐎氼參鎮鹃柆宥嗙叆婵炴垶顭堢€氫即鏌涘▍璇叉搐缁犲啿顭跨捄鐚存敾闁稿﹦鏁婚弻鐔烘崉閻氭潙濮涘┑鐐村絻閿曘儵骞忛崨鎵杸闁哄洨鍠撻弳鐘绘⒑閸濆嫬鈧煤閵堝鍋ょ憸鏂跨暦閵忋倖鍋勯柛婵勫劚椤ュ酣鏌ｉ悙瀵糕棨闁稿骸宕叅闁哄稁鍘肩痪?*/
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

/* 闂備礁鎲￠悷銉╂嚐椤栫偛鍚规い鏃囨硶閻も偓濡炪倖鍔х徊鐣岀矈瑜版帗鈷戞繛鍡樺劤濞呮瑧绱掗崣妯哄祮鐎规洘顨嗗鍕偓锝庡墮閻忛亶姊洪悜鈺傛珔闁宦板妿閺侇喚鈧潧鎲″畷澶愭煕閹邦厼绲婚柣鎾冲€婚幉鎼佹偋閸喎纰嶆繝鈷€鍛ｉ柕鍥у瀹曞綊顢曢敐鍥ｅ亾椤曗偓閺岋繝宕奸銏狀潽濠电姭鍋撴い鏍ㄧ矆閻?*/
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

/* ==================== 闂備胶鎳撶粻宥夊垂娴犲违濠㈣埖鍔曠粈鍡涙煕閳╁叐鎴﹀汲?==================== */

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
            /* 闂備礁婀辩划顖炲礉濡ゅ懎桅婵娉涚粈鍌炴煕椤愵剛绋婚柛搴濆嵆閺屾盯鏁傞崫鍕瀳缂傚倸绉撮澶婄暦濠婂喚鍚嬮柛鈩兩戦宥夋⒑绾拋鍤冮柛锝忕秮婵″瓨寰勯幇顓熸珫闁诲繒鍋犲Λ鍕疾濞嗘挻鐓欑痪鏉垮船婢ь噣鏌涢埡浣虹劯闁规枼鍓濆鍕暆婵犲嫬濮煎┑锛勫亼閸婃銆傞鐐潟婵犻潧娲ㄩ埞宥嗙節闂堟稒鎼愰柣锔诲枛椤啴濡堕崶銊︽瘓濠电偤妫块崡鎶芥偘椤曗偓楠炴捇骞掗幋鐐靛綆 */
            uint16_t pg = lcd_ctx.current_page;
            uint16_t l  = lcd_ctx.current_line;
            uint8_t  p  = (uint8_t)lcd_ctx.current_line_pos;
            uint16_t c  = lcd_ctx.history_count;
            uint16_t h  = lcd_ctx.history_head;

            page_create_prompt(target);      /* 闂?Y/N 缂備胶铏庨崣搴ㄥ窗濞戙埄鏁囬悹鍥ф▕閸ゅ牊绻涘顔荤暗闁?*/
            LCD_MoveTailToDraft(pg, l, p, c, h);
        } else {
            page_create_prompt(target);
        }
    } else {
        LCD_Pageto(target);
        LCD_SyncCursor();
    }
}

/* ==================== 闂佽崵濮崇欢銈囨閺囥垺鍋╁┑鐘宠壘闂傤垱銇勯鐔风缂佹劖顨婇弻鈩冩媴鐟欏嫮鍑￠梺?/ 缂傚倷鐒﹂〃鎰不閹达絻浜归柟绋挎捣閳绘棃鏌曢崼婵囧枠闁绘稒鎹囧娲敃閵忊晜效闁?==================== */

static uint8_t cal_sym_mode = 0;            /* 0=闂備浇妗ㄩ悞锕€顭垮鈧幃楦款樄闁哄苯鎳忓鍕偓锝庝憾娴犳挳姊?=缂傚倷鐒﹂〃鎰不閹达絻浜归柛褎顨嗛悞璇差熆鐠轰警鍎忔い?*/
static uint8_t cal_echo_start_valid = 0;
static uint16_t cal_echo_start_line;
static uint8_t cal_echo_start_pos;

static void cal_preview_draw(void)
{
    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8 * lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
    LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_cmd, YELLOW, &afont12x8);
}

/* 闂備胶绮崝姗€锝炴径灞稿亾閸偆鐭掗柡浣哥Т椤繈顢橀悢鍓插晙闂佽瀛╃粙鎺椼€冮崱姘殲闁?闂?闂佸搫顦弲婊呯矙閹炬椿鏁勫〒姘ｅ亾鐎规洩缍侀弻銊р偓锝呮缁€渚€顢氶敐鍫㈢杸闁靛／鍐偓璺ㄧ磽娴ｈ娈ｇ紒鐘冲灱閵囨劙宕归銉у枛閸ㄦ儳鐣烽崶鈺婃敤 闂?缂備胶铏庨崣搴ㄥ窗濞戙埄鏁囬柤濮愬€楃粻鏃堟煥閺囨浜鹃悷?*/
static void cal_token_click(void)
{
    timer_active = 0;          /* 闂備胶绮崝姗€锝炴径灞稿亾閸偆鐭掔€规洩缍佸浠嬪Ω椤喓鍎靛鍫曞煛閸嬪灚鍨块幆鈧柛娑欐綑缁€鍡涙煟濡も偓閻楀﹪藝瑜斿濠氬磼濮樼厧娈跺┑?800ms 闂備礁婀辩划顖炲礉閹烘埈娼?*/

    if (!cal_sym_mode) {
        cal_sym_mode = 1;
        cmd_index = 0;
        strcpy(preview_cmd, cal_symbols[0]);
        cal_preview_draw();
        return;
    }

    if (strcmp(preview_cmd, "\\b") == 0) {
        /* 闂傚倷绶￠崑鈧柛瀣崌閺屸€愁吋閸パ冧粯閻熸粍濡搁崶褏顦梺缁樕戞禍浠嬪焵椤掆偓閸燁垰顭囪箛娑樼畾鐟滃繒娑甸埀顒勬煟鎼淬垻鈯曟い銊ョ墦椤㈡牗绗熼埀顒勫极瀹ュ洣娌柤娴嬫櫇閹插綊鏌ｉ埄鍐ㄧ瑨闁挎洏鍔庨幑?cal> */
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
        return;                    /* 闂佸搫顦悧濠囧箰閹间礁鍚规い鎾跺Х绾惧ジ鏌熼幆褜鍤熷ù婊庡灦閺屾稑螖閳ь剛澹曢鐘插灊闁靛ň鏅涚痪褔鏌ｉ弮鈧鍧楀触閳ь剛绱?*/
    } else {
        LCD_Printf("%s", preview_cmd);
        cmd_calculate(mask);       /* 闂佸搫顦弲鐐参涢崟顒佸弿闁绘劕鎼粈?calchar */
    }

    /* 闂備焦鎮堕崕鎶藉磻濞戙垹鏄ョ€光偓閸曨偅鐎梺鍝勵槼濞夋洟骞楅悢鍏尖拺妞ゆ劑鍩勫Σ褰掓倵?*/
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

/* 闂備胶顭堢换鎰八囨导瀛樺亯闁挎繂娲犻崑鎾斥槈濞嗗繐顫岄梺鎼炲妼闁帮絽顕ｉ妸鈺婃晬闁靛牆娲ㄩ悰銉╂⒑閸涘﹦鎳愬ù婊呭仒缁ㄦ椽姊洪崨濠冪厽闁告柨鐭傚畷銏狀煥閸繂鍞ㄩ梺鎼炲劦椤ユ挾绮堟径濞炬闁规儳纾皬闂侀€涚┒閸旀垵顕ｉ妸褎鍠嗛柛鏇ㄥ墰閳ь剦鍣ｉ弻?*/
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

/* 闂佽绻掗崑鐐裁哄鍫澪︽慨姗嗗劦閻旂厧鐏崇€规洖娲ㄩ、鍛存⒒娓氬洤浜愰柛瀣崌閺屾盯骞嬪┑鍥ㄥ創闂佽鍠楅〃濠囧极瀹ュ拋娼╂い鎾寸箓閸ㄦ繃绻濋姀锝嗙【缂佸鍏樺畷鏇炍旈崨顓犳煣濡炪倖鐗楄彜闁稿鎸婚幏鍛喆閸曨厸鍋撻鈧弻锟犲醇椤愩垹顫銈冨灩椤戝棗顕ラ崟顖氬唨妞ゎ厽鍨堕弫閬嶆⒑闂堟稒顥欓柣鎺炵畵椤㈡顭ㄩ崼婵囶棟闂佹悶鍎崕顕€宕戦幘瀛樺濮捬勬尫缁€渚€顢氶敐鍫㈢杸婵ê鍚嬮弬鈧梻渚€娼уΛ鏃傛濮樿翰鈧倿鍩￠崘鈺佹瀭闂佸壊鍋呯换鍐偓姘叀閺岋絽螣閸喚鍘梺閫炲苯鍘告繛鏉戞喘閵?*/
static void ui_restore_after_display(void)
{
    char buf[24];

    LCD_Clear(CYAN);

    /* 濠?LCD_InitContext 闂傚倷鐒﹁ぐ鍐儔閻撳簶鏋旈柟瀵稿仜缁剁偤鏌″搴ｅ帥闁衡偓閸楃們搴ㄥ炊閵娧呯暫闁诲骸鐏氬鍦矙婢舵劕鐒垫い鎺戝閸?*/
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

    /* 闂佽绻掗崑鐐裁哄鍫澪︽慨姗嗗劦閻旂厧鐏崇€规洖娲ㄩ、鍛存⒑濮瑰洤濡奸悗姘煎弮瀵偊宕烽鐔告閻熸粌绻掗崚鎺楁惞鐟欏嫬顎涢梺瀹犳閹虫劗绮堥崙鐝?FE/ORE/RX 婵犵數濮嶆担鍝ヤ患闂佹悶鍊ら崣鍐极瀹ュ棗绶炲璺虹灱閹插綊姊洪崨濠傚缂佸娼ц灒濠㈣泛鐬奸惌鍡涙煕濠靛棗顏棅顒夊墴閺岋綁鏁愰崨顖滃姱濠电偠鍋愭晶妤冪矙婢跺绡€闊洦娲栭懓?
     * 闂佽崵濮崇拋鏌ュ礈濠靛姹查柣鏂挎憸椤╅鈧箍鍎卞ú銈嗘叏瑜旈弻?display_mode.c 闂傚倷鐒﹁ぐ鍐嫉椤掑倵鍋撻崹顐ｂ拻缂佽鲸甯￠、姗€鎮╅棃娑氬幏闂佽崵濮崇拋鎻捨ｉ崟顓燁潟婵犻潧顑嗛ˉ鍡涙煃瑜滈崜娑㈠箟閻楀牊濯撮悷娆忓濡差垶姊虹涵鍛【闁挎洩绲跨划顓㈠川鐎涙﹩妫冮梺闈涚箳婵潙鈻撻妶澶嬪仩婵炴垶蓱濠€浼存煛閸屾瑧顦︽い鏇秮閸┾偓妞ゆ帒瀚涵鈧梺鍛婂姈瑜板啰鎷嬮弻銉︾叆?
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

  /* USER CODE BEGIN DWT */
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  /* USER CODE END DWT */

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
#ifdef USE_USB_CDC
  /* USB FS device (CDC-ACM): replaces USART2 as the display link in this build. */
  MX_USB_DEVICE_Init();
#endif
  /* USER CODE BEGIN 2 */
  LCD_Init();
  for(uint16_t i=0x0000;i<CYAN;i+=((0x01<<6)+0X01)){
  LCD_Clear_DMA(i);
  }LCD_WaitForDMA();
  LCD_Clear(CYAN);

  DRV8833_Init();
  Servo_Init();                    // 閼稿灚婧€ PWM閿涘湵IM4, 50Hz, PB8/PB9閿?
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
        // 濠碘槅鍋撶徊楣冩偋濡ゅ拋鏁冮柛蹇撳悑娴溿倝鏌熼柇锕€鐏遍柡鈧禒瀣叆婵炴垶顭囬悞閿嬨亜閺冣偓濞叉粎妲愰弮鍫晩闁绘挸娴锋禒瀛樼節濞堝灝鏋涙い鎴濇椤啴宕掗悙绮规嫽?
        RTC_TimeTypeDef sTime = {0};


        sTime.Hours = 11;
        sTime.Minutes = 50;
        sTime.Seconds = 0;
        HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);



        // 闂備礁鎲￠崝鏍偡閵夆晛鐭楅柛鈩冪☉閸愨偓闂佹悶鍎滈崨顖ｅ晙闂備焦瀵х粙鎴炵附閺冨倻绠旈柛娑卞幐閺嬪酣鏌嶉妷銊ョ毢闁荤喐绻傞湁闁稿繒鍘ч崫娲煕閿濆懏鎲哥紒?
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
  LCD_Bench();                 // 濠电偞鍨堕幐鎼佹偤閵娿儺娓婚柛宀€鍋為弲顒佹叏濮楀棗澧柣鎾存礋閹﹢鎮欓懠顒傤唹闂侀€炲苯鍔柛鈩冾殔楠炲鈹戦悙瀛樼稇妞ゆ垵顦靛畷鍐裁洪鍛珫閻庡厜鍋撻柍褜鍓涢崚鎺楀Ω閳轰礁鍤戝┑鐘才堥崑鎾剁磼?USART2 闂佸搫顦悧濠囧箰閹间礁鍚?
  LCD_Clear(CYAN);             // 婵犵數鍋炲娆擃敄閸涘瓨鍋╂い鎺嗗亾闁靛棙甯″畷銊╊敇閻樺磭绉抽梻浣瑰缁嬫垿寮甸浣侯浄妞ゆ棁妫勭欢鐐碘偓骞垮劚閹冲酣寮閺岋繝宕煎┑鎰︾紓浣介哺閸ㄥ灝顕ｉ悽鍛婃優閻熸瑥瀚В搴ㄦ⒒?
  LCD_InitContext(55, 5, &afont12x8, WHITE, BLACK);
#endif

  LCD_Printf(" hello, A&B\n");


  // 闂備礁鎼€氼剚鏅舵禒瀣︽慨姗嗗劦閻旂厧鐏崇€规洖娲ㄩ、鍛存⒑閸︻厾甯涢柛鏃€顨婃俊?
  LCD_ShowString(8, 25, "Mode: letters", GREEN, &afont8x6);

  // 闂備礁鎼€氼剚鏅舵禒瀣︽慨妯挎硾缁€鍡樼節闂堟稒锛嶆繛鍏碱殔铻為柡澶婄仢椤忣剚銇?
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
    /* Re-arm the CDC OUT endpoint every loop: CDC_RxPoll() used to be called
       only from Display_Poll(), so leaving display mode with rxPaused set left
       the endpoint un-armed forever (host writes stall -> port wedged). */
    CDC_RxPoll();
#endif
	  /* ==================== 闂佽绻掗崑娑氭崲閹邦喚涓嶅瀣凹濞岊亪鏌￠崶鈺佇炲ù鐘崇⊕娣囧﹪顢涘璇蹭壕鐎规洖娲ㄩ、鍛存⒑閹稿海鈽夐柣妤€鎳愬Σ鎰邦敇閵忕姷顦ч梺鍓插亝缁诲秴危闁秵鐓熼柣鎰级閿涙梻绱?==================== */
	  if (display_mode_request) {
	      display_mode_request = 0;
	      timer_active = 0;
	      Display_Enter();
	      continue;
	  }
	  if (Display_IsActive()) {
	      if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	          HAL_Delay(20);                       // 婵犵數鍋為崹鐢告偋婵犲啯鍙?
	          if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	              Display_Exit();
	              ui_restore_after_display();
	              /* 闂佽绻掗崑鐐裁哄鍫澪︽慨妯挎硾鐎氬鏌ｉ弬鍨倯闁挎稓鍠撶槐鎾诲磼濞戞艾鈷堥梺缁樼墬缁挸鐣烽幎钘壩╅柕澶堝劥椤斿姊洪悡搴℃毐闁逞屽墰閸ｃ儱顭囬崼鏇炵骇闁绘垵妫楁晶鑼磼鐠囨彃鏆ｉ柡浣哥Т椤繈宕瑰☉妯瑰闂侀€炲苯澧寸€规洘鐟╅幃婊兾熷ú缁樞濋梻浣侯攰濞夋盯鏁冮敐鍥╃闁告侗鍨崇壕鐐亜閺冨洤浜归柛鐐姂閺屾盯骞嬪┑鍥舵闂佽鍠楅幐鎼侊綖閵忋倕唯闁挎洍鍋撶紒?*/
	              last_position = (int16_t)(__HAL_TIM_GET_COUNTER(&htim1) / 3);
	              last_rotate_time = HAL_GetTick();
	              timer_active = 0;
	              while (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
	                  HAL_Delay(10);               // 缂傚倷鐒︾粙鎴λ囬弶娆剧唵婵°倕鎳庣粻?
	              }
	          }
	      } else {
	          Display_Poll();                      // 闂備浇銆€閸嬫捇鎮归搹鐟板妺濠殿喖楠搁…?/ 闂備礁婀遍埛鍫ュ礈濞嗘挸纾挎慨妯块哺椤?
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
			    //闂備胶顭堢换鎰八囨导瀛樺亯闁挎繂顦伴埛鎺撱亜韫囨挻顥滈柛鎾卞妼椤法鎹勯崫鍕典紑闂?
      if (!menu_active) {
          LCD_CursorBlink();   // 闂備礁鎲＄敮妤呫€冩径鎰ラ柛鎰电厑瑜版帩鏁婇柛蹇氬閸氼偊姊洪崫鍕偓绋棵洪敃鈧敃銏″閺夋垹顦遍柡澶屽仦婢瑰棝鎮烽幇鐗堢厸闁告劦鍘界涵楣冩煕閳轰焦顥犻柟宄邦儔閸┾剝鎷呯粙鑳窡闂備礁鎼粔鏉懨洪敐鍥╃當闁告稒娼欑粈鍡涙煙閻戞ɑ鐓ユ繛鍫㈠█閺岋綁濮€閿濆骸娈梺绯曟櫅閻倸鐣峰顑╂棃宕熼埞鎯т壕闁告劦鍠楅悡?
      }

	    // 闂備礁鎼€氼剚鏅舵禒瀣︽慨妯挎硾缁€鍌氼熆鐠轰警鍎戦柛銊у帶闇夐柨婵嗘噽鑲栭梺姹囧€曞Λ娆戠矚闁秴鐒洪柛鎰屽懐顦ラ梻浣瑰缁嬫垿鎮ч幇鐗堝剭闁绘梻鍎ょ€氭岸鏌￠崶鈺佇ｉ柡鍡楃箻閺?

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
	    // ===== 闂備礁鎼€氼剚鏅舵禒瀣︽慨妯煎仺娴滃綊鏌熼幆褍鏆辨い?inpmode闂備焦瀵х粙鎴︽偋閸℃哎浜圭憸鏂跨暦閻戣棄惟闁靛鍎崇粔顕€姊洪崨濠勫闁绘顨呴—鍐磼閻愯尙顦梻浣哥仢椤戝棝鎮￠埀顒勬⒑閹稿海鈽夐柣顓炲€圭€靛ジ鍩￠崨顓狀槯閻庡箍鍎卞Λ娑樜ｉ妸鈺傜厱闁挎洍鍋撻柣妤€妫楅悾?2ms闂?=====
	    if (inpmode != last_inpmode) {
	        last_inpmode = inpmode;
	        char mode_buf[30]={};
	        sprintf(mode_buf, "inpmode:%d", inpmode);
	        LCD_ShowString(8, 145, mode_buf, RED, &afont8x6);
	    }


	    // ==================== 1. 闂佽崵濮村ú鈺咁敋瑜戦妵鎰板炊閳哄啰锛濋梺鍝勭▉閸嬪棝宕归幎鑺ョ厱闁挎繂鍟俊铏圭磽瀹ュ懏鍣界紒?====================
	    int16_t current_position = (int16_t)__HAL_TIM_GET_COUNTER(&htim1)/3;
//	    char a[20];
//	    sprintf(a,"%02d",current_position);
//	    LCD_ShowString(8, 125, a, RED, &afont8x6);
//	    if(time_tag==1){
//
//	    }
	    // ==================== 2. 婵犵妲呴崑鈧柛瀣尰缁绘盯寮堕幋顓炲壋缂備線纭告禍顏堝箚瀹ュ棙濯撮柛娑橈功瑜版粓姊洪崫鍕殭妞ゆ垵鐗嗛湁?====================
	    if (current_position != last_position) {
	    	HAL_Delay(20);
	    	if (current_position != last_position) {
	        int8_t direction = (current_position > last_position) ? 1 : -1;
	        last_position = current_position;
	        if (page_create_target != 0xFFFF) {
	            page_create_toggle();          // 闁诲海鍋ｉ崐鏍ь渻娴犲违濠㈣埖鍔曠粻鐢告煙闁箑鏋斿ù鐘崇洴閺屻劌鈽夊▎鎴殹濠碘槅鍋勫Λ婵嬪蓟閿曞偆鏁婇柣鎾冲闁款參姊?Y / N 濠电偞鍨堕弻銊╊敄婢跺á娑㈠锤濡も偓缁€?
	        } else if (page_select_active) {
	            page_select_rotate(direction); // 闂備胶鎳撶粻宥夊垂娴犲违濠㈣埖鍔曠粈鍡涙煕閳╁叐鎴﹀汲濠婂牊鐓ユ繛鎴炵懅椤ｅ弶淇婇銏☆棦闁哄矉绠撻、姘跺焵椤掑嫬鐒垫い鎺嗗亾妞わ妇鏁绘俊瀛樺緞閹邦剛鐓?
	        } else if (menu_pending) {
	            menu_pending = 0;              // 闂備礁鎲￠〃鍡椕洪弽顓炲惞妞ゆ洍鍋撶€规洏鍎查幆鏃堟晲閸パ呯С闂備礁鎲＄敮鐐靛垝椤栨娑㈠幢濡顫″銈嗗笒閿曪妇绮ｅΔ鍛厽闁宠桨鑳堕幗鐘绘偨椤栨稒缍戞い鏇秮閸┾偓妞ゆ帒瀚崵鏇熺節婵犲倸鏆欑紒鈧€ｎ偒娈介柣鎰絻椤ｆ娊鏌熼幘顕呮缂佽鲸甯￠、姗€鍩勯崘顏傚仏
	            menu_open();
	            menu_rotate(direction);
	        } else if (menu_active) {
	            menu_rotate(direction);        // 闂備礁鎲＄敮鎺懳涘▎鎾虫瀬妞ゆ洍鍋撻柟绛圭到椤劑宕橀妸褜妲归梻浣瑰缁嬫帞鍠婂鍛傛盯宕卞☉娆戝弮濡炪倖鏌ㄩ崥瀣叕椤掑嫭鐓曢柟鐑樻惄濞堟瑩鏌曢崱妤€鏆ｉ柡灞借嫰閻ｆ繈鍩€椤戣法鏄傞梻浣告啞閺岋綁宕濋幋锔藉仧妞ゆ梻鏅々?
	        } else if(inpmode==0){
	            if (cursor_active) {
	                cursor_move(direction);    // 闂備胶顭堢换鎰八囨导瀛樺亯闁挎繂娲犻崑鎾斥槈濞嗗繐顫岄梺鎼炲妼闁帮絽顕ｉ妸鈺婃晬闁靛牆娲ㄩ悰銉╂⒑閸涘﹦鎳愬ù婊呭仒缁ㄦ椽姊洪崨濠冪厽闁告柨鐭傚畷銏狀煥閸繂鍞?
	            } else {
	        // 闂備礁鎼ú銈夋偤閵娾晛钃熷┑鐘插閸嬫挸鈽夊▎妯荤暭濡炪倖鍨抽懗璺何ｉ幇鏉款潊闁绘鏁搁埞?
	        int len = strlen(charset[mode]);
	        char_index = (char_index + len + direction) % len;

	        // 婵犵數鍋為幐鎼佸箠濡　鏋嶉幖娣灮閳绘洟鎮楅敐搴濈盎妞ゃ倕鎳橀弻锝夊Ω閵夈儺浼冨銈忕岛閺呮繈骞?
	        LCD_ClearArea(PREVIEW_X, PREVIEW_Y,8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);


	        // 闂備礁鎼€氼剚鏅舵禒瀣︽慨妯煎仺娴滃綊鏌熼幆褍鏆辨い銈呮嚇濮婃椽顢曢姀鈺傂ラ梺鐓庣仛閸ㄥ潡骞嗛崘顔肩妞ゆ劑鍊栭幉鑽ょ磽娴ｈ娈ｇ紒鐘虫崌閵嗗倿鍩￠崘鈺佹瀭?
	        if (mode == 4) {
	            // 闂備胶顢婇惌鍥礃閵娧冨箑闂佽瀛╃粙鎺椼€冮崼銉晞濞达綀鍊介悢鐓庣伋鐎规洖娲ㄩ、鍛存⒑閹稿海鈯曠痪鏉跨Т铻ｅ璺虹灱閻棙绻涘顔绘喚闁哄棙娲熼幃宄扳枎韫囨洖顤€闂佸搫顑呴崯鏉戭嚕?
	            LCD_ShowString(PREVIEW_X, PREVIEW_Y,
	                          ctrl_preview[char_index],
	                          RED, &afont12x8);
	        } else {
	            // 闂備礁鎼幏瀣闯閿濆鐒垫い鎺嶆祰婢规﹢鏌ｉ埊娆忔噽缁犳棃鏌ㄩ弬鎹愬濞达絽澹婇崵鏇㈢叓閸ャ儱鍔ょ紒鎰殜閺岋繝宕熼鈶╂寖闂侀潧娲﹀銊╁焵椤掍胶鈯曟い銊ョ墦椤?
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
        	    /* 编码器每格 3 个计数；0..200 格映射到 500..2500us（照 CYCBF 的 TIM4 配置） */
        	    int16_t pos = (int16_t)(__HAL_TIM_GET_COUNTER(&htim1) / 3);
        	    if (pos < 0) pos = 0;
        	    if (pos > 200) pos = 200;
        	    Servo_SetPosition((uint16_t)pos);
        	}


	        	if(time_tag == 1){
	        		RTC_TimeTypeDef sTime;

	        		{
	        			int mod = (time_count_tag == 0) ? 24 : 60;
	        			int value = (int)time_count[time_count_tag] + direction;
	        			value = (value % mod + mod) % mod;  // 闂佽崵濮甸崝妤呭窗閹版澘姹查柣鏃傚帶閻鏌″搴ｅ帓濞达絿鎳撻杈ㄦ叏濮楀棗澧扮紒璁崇窔閺屾盯骞掗幘鎰佲偓婊呯磼閳ь剛鈧綆鍠栫壕鍦棯椤撱埄妫戠紒鈧径鎰厱闊洦鎸炬晶锝夋寠閻斿皝妲堥柟缁㈠灠娴滅偓绻涢幋鐐存儎濞存粍绮撻獮濠囧幢濞戞ê鐝橀梺缁樻煥閸㈡煡寮插▎鎾寸厱婵炲棙鍔楁晶顒勬嚉?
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
	        	    /* 闂佽崵濮崇欢銈囨閺囥垺鍋╁┑鐘宠壘闂傤垱銇勯鐔风缂佹劖顨婇弻鈩冩媴鐟欏嫮鍑￠梺鐑╁閸曨剙顫″銈嗘礀濡稓绮堟径鎰厽闁归偊鍨煎鎰版倵閸偆鐭掔€规洏鍎查幆鏃堝灳瀹曞洠鍋撻懖鈺冪＜婵°倕顑囬悾杈╂喐閹峰本纭堕柟?*/
	        	    current_list = cal_sym_mode ? cal_symbols : cal_digits;
	        	} else {
	        	    current_list = get_command_set_by_mask(mask);
	        	}

	        	    // 闂佽崵濮崇欢銈囨閺囥垺鍋╁┑鐘崇閻掕顭跨捄鐚村姛闁哄棔鍗抽弻鐔虹矙閹稿海鐓戦梺纭呯堪閸婃繂顫忛崸妤€骞㈡繛鍡樺姉閺嗙姵绻濋姀鐘靛灮闁告劦浜濋惁?
	        	    int list_size = 0;
	        	    if (current_list) {
	        	        while (current_list[list_size] != NULL) {
	        	            list_size++;
	        	        }
	        	    }

	        	    // 闂備礁鎼ú銈夋偤閵娾晛钃熷┑鐘插椤洟鏌曡箛鏇炐ョ紒?
	        	    if (list_size > 0) {
	        	        cmd_index = (cmd_index + list_size + direction) % list_size;
	        	    }

	        	    // 婵犵數鍋為幐鎼佸箠濡　鏋嶉幖鎼緛缁憋綁鏌涢弴銊ユ珮婵炲吋妫冮弻娑㈠冀瑜庨幆鍫ユ煟?
	        	    LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);

	        	    // 濠电姰鍨煎▔娑氱矓閹绢喖鏄ユ俊銈呮噺閻掕顭跨捄渚Ъ闁告﹩鍓熼弻锝夊Ω閵夈儺浠鹃柣搴＄仛绾板秶绮嬮幒妤€围闁告侗鍘鹃崢鎶猺eview_cmd
	        	    if (current_list && list_size > 0) {

	        	        strcpy(preview_cmd, current_list[cmd_index]);

	        	    }
	        	LCD_ShowString(PREVIEW_X, PREVIEW_Y, preview_cmd,
	        		                          YELLOW, &afont12x8);
	        	}
	        }
	        // 闂備礁鎼ú銈夋偤閵娾晛钃熷┑鐘插婵ジ鏌嶉埡浣告殲妞は佸洦鐓?
	        last_rotate_time = HAL_GetTick();
	        timer_active = 1;  // 闂備礁鎲￠崙褰掑垂閻楀牊鍙?00ms闂佽崵濮崇拋鏌ュ礈濠靛棭娓?
	    }
	    }
	    // ==================== 3. 婵犵妲呴崑鈧柛瀣尰缁绘盯寮堕幋顓炲壉闁煎灈鏅濋埀顒侇問閸犳牜鎹㈤幇鏉垮瀭闊洦绋戠粻鏌ユ煏韫囧ň鍋撳畷鍥ㄢ枎闂?====================
	    // PA10 闂備焦妞块崣搴ㄥ储閻ｅ备鍋撻崹顐ょ煉鐎规洘宀稿畷鍫曞Ω閵夈儳鍝庢繝纰樻閸亪鍩€椤掆偓绾绢厾娑甸埀?
	    if (page_create_target != 0xFFFF &&
	        HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	        // 闁诲海鍋ｉ崐鏍ь渻娴犲违濠㈣泛鏈崗婊勩亜閺冣偓椤戞瑩宕ラ崶顒€绾ч柍杞扮劍瀹告繈鏌嶇拠鎻掓倯缂佸顦甸、姗€鎮㈡搴⑩枎闂備礁婀遍…鍫ニ囬悽绋挎瀬?= 闂備礁鎲￠悷锕傛偋濡ゅ啰鐭撻柣鎴ｅГ閺咁剟鎮橀悙璺轰汗闁荤喐绻堥弻娑㈠箳閹寸偛顦╅悗瑙勬礃瑜板啳鐏掗梺鐐藉劚绾绢厾娑甸埀?
	        HAL_Delay(20);
	        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	            page_create_commit(0);
	            while (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	                HAL_Delay(10);
	            }
	        }
	    } else if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	        HAL_Delay(20);  // 婵犵數鍋為崹鐢告偋婵犲啯鍙?

	        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	            // 缂傚倷鐒︾粙鎴λ囬婊勵偨闁绘梻鍘х粻鏉款熆閼搁潧濮堥悘蹇ョ畵濮婃椽骞撻幒鐐存暰闂?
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
	        		    /* 闁荤姴顑呴崯顐︽偩椤掑嫬鐏虫繝濠傛媼濞硷繝鏌嶉妷锔剧畱缂侇煉绻濋弫宥咁潩鏉堚晛褰嬮梺鍦焾椤﹀崬煤閸ф绠抽柕澶嗘杹閸嬫捇鍩€椤掑嫬绀勯柣鎴炆戦ˇ褔姊婚崒姘辨憼閼垛晝鈧鍠栨蹇曟濠靛洨鈻旂€广儱鎳庨弲娆戔偓鐢稿亰娴滅偤鐛崱娑樼倞闁绘劏鏂侀崑鎾愁煥閸曨剦妲梺?*/
	        		    time_tag = 0;
	        		    time_count_tag = 0;
	        		    /* 闁瑰尅闄勭敮鈧柡鍐ㄧ埣濡法鎷嬮幆褏鏆伴柣銊ュ閸樻粓寮介崶椋庣獥3 濞戞搩浜滈悺褍鈻撻棃娑欏€?12 閻庣懓顫曢埀顑跨窔濡法鎹?18闁挎稑濂旂划?x=8 閻?*/
	        		    LCD_ClearArea(8, 11, 48, 2, CYAN);
	        		    LCD_RefreshDisplay();
	        		    LCD_SyncCursor();
	        		} else {
	        		    time_count_tag++;
	        		}
	        	}
	        	LCD_ClearArea(PREVIEW_X, PREVIEW_Y, 8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
	            uint32_t pressTime = 0;
	            int longPressHandled = 0;  // 闂備礁鎼粔鏉懨洪埡鍜佹晩闁搞儺鍓欓崣濠冦亜閺嶃劎顣查柛搴★功閳ь剝顫夐悺鏇犱焊濞嗘垵鍨濋柍鈺佸暙缁剁偤鏌涢弴銊ュ箺闁稿﹦鍋ゅ鍫曞煛娴ｇ懓鏋犻梺鍝勬娴滃爼鐛?
	            uint32_t startTime = HAL_GetTick();  // 闂佽崵濮抽悞锕€顭垮Ο鑲╃鐎广儱鎷嬮崵鏇㈡煃瑜滈崜姘跺箞閵娧€鍋撻敐搴′簼妞は佸洦鈷?
	            while (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_RESET) {
	                HAL_Delay(10);
	                pressTime = HAL_GetTick() - startTime;

					// 婵犵妲呴崑鈧柛瀣尰缁绘盯寮堕幋顓炲壎闂佸搫妫濇禍鍫曠嵁閹邦厼绶炴繛鎴炴皑椤︹晜绻涢幘纾嬪妞ゆ垵鎳橀妴?000ms = 1缂傚倷绀侀ˇ鎵暜椤忓棙顫?
					if (pressTime >= 800 && !longPressHandled) {
						if(time_tag==1){time_tag=0;}
						longPressHandled = 1;
						menu_pending = 0;
						if (cal_tag == 1) {
						    /* 闂傚倸鍊甸崑鎾绘煙缁嬪潡顎楅柣锕€顭烽弻銊モ槈濞嗘劗娈ょ紓渚囧枔閸旀垵顕ｉ崼鏇熷亜闁告稑锕ョ€氬啿鈹戦悙鍙夌仱闁靛牆楠搁幃浣虹磽娴ｅ搫校妞ゃ劍鍔楀Σ鎰攽閸喎顎涢梺鍝勵槼濞夋洜绮旈崸妤佺厵缁炬澘宕晶鑼偓瑙勬礀缁绘帞鍒掑▎鎾抽敜婵＄偛鐨烽崑?*/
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
						    page_select_cancel();      // 闂傚倸鍊甸崑鎾绘煙缁嬪潡顎楅柣锕€顭峰娲敃閻旇渹澹曢梻浣告啞閸ㄥ綊宕曢妶鍛殾闁告瑥顦禍婊呯棯閺夋妲虹紒鈧径濞炬闁规儳纾瓭闂佹悶鍔岀换鎰亽闂佺偨鍎辩壕顓犳兜閳?
						} else {
						if (menu_active) {
						    menu_close();
						}
						LCD_RefreshDisplay();// 缂備胶铏庨崣搴ㄥ窗閺囩姵宕叉慨妯挎硾缁€鍌氼熆鐠轰警鍎戦柛銊у帶闇夐柨婵嗘噽鑲栭梺姹囧€曞Λ妤咃綖閵忋倖鏅查柛銉岛閸?
				        LCD_SyncCursor();
						// ===== 闂傚倸鍊甸崑鎾绘煙缁嬪潡顎楅柣锕€顭烽弻鐔煎垂椤旀嫎锛勭磽瀹ュ棙顥堥柡浣哥Т椤繈顢楅埀顒勬倵婵傚憡鐓欐鐐茬仢閻忚京绱掓０婵嗗籍鐎规洘顨婃俊閿嬫弓濞达絽澹婇崵鏇㈢叓閸ャ儱鍔ょ紒鈧崟顖涘€垫繛鎴炵懐濞堟ɑ銇勯幋婊咁槮閾伙綁鏌嶉妷銉э紞缁绢厸鍋?/ 闂備礁鎲＄粙鎺楀垂濠靛绠柕鍫濇啒閻旂厧鐏崇€规洖娲ㄩ、鍛存⒑?====

						 inpmode = (inpmode + 1) % 2;

						// 闂備礁鎼€氼剚鏅舵禒瀣︽慨妯挎硾缁犵敻鏌熼柇锕€鏋斿ù鐘崇☉鑿愰柛銉到婢ф彃霉?
						LCD_ClearArea(PREVIEW_X, PREVIEW_Y,8*lcd_ctx.font->w, lcd_ctx.font->h, CYAN);
						LCD_ShowString(8, 130, "Input Mode Changed", YELLOW, &afont8x6);
						HAL_Delay(500);
						LCD_ClearArea(8, 130, 120, 8, CYAN);

						if(inpmode==1){
							/* 闂備礁鎲＄粙鎺楀垂濠靛绠柕鍫濇椤╃兘骞栧ǎ顒€濡搁柍褜鍓欓ˇ闈浳涢崘顔碱潊闁斥晛鍟惈姗€鏌ｈ箛鎾剁闁稿骸纾Σ鎰板箣閻愭潙寮块柣搴到婢у海绮堟径鎰拺妞ゆ巻鍋撻柣蹇旂箞瀹曘垽濡舵径濠勵唽闂佸湱鍎ゅú婊呯不閼姐倐鍋撻崷顓х劸鐎殿喛娉涢敃銏＄瑹閳ь剙顕ｉ鍕倞闁靛闄勭€氳櫕绻涢幋鐐存儎闁告瑥鍟灋?*/
							lcd_ctx.current_line = lcd_ctx.history_count - 1;
							lcd_ctx.current_line_pos =
							    (uint8_t)strlen(lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line]);
							LCD_SyncCursor();
							if (lcd_ctx.current_page == 0) {
								LCD_Printf("\n");
							}
						} else {
						    /* 闂備焦鎮堕崕鎶藉磻濞戙垹鏄ョ€光偓閳ь剟鍩€椤掍胶鈯曟い銊ョ墦椤㈡牗鎷呴懖婵堝枛閸ㄦ儳鐣烽崶鈺婃敤闂備焦瀵х粙鎺斿枈瀹ュ棔绻嗛柛婵勫劗閸嬫挸鈽夊▎妯荤暭濡炪倖鍨抽悞锕傛晬閹版澘绀嬫い鏇炴噺缂嶅矂鏌ｉ悙瀵糕棨闁稿骸宕叅闁哄稁鍘肩痪?*/
						    preview_draw();
						}
						}
					}
	            }
	            if (!longPressHandled) {
	                if (page_select_active) {
	                    page_select_confirm();   // 闂備胶鎳撶粻宥夊垂娴犲违濠㈣埖鍔栭弲顒佹叏濡搫鑸瑰ù鐙€鍨堕弻鐔虹矙濞嗙偓楔闂佺偨鍎查…鍥箯?
	                } else if (inpmode == 1 && cal_tag == 1) {
	                    cal_token_click();       // 闂佽崵濮崇欢銈囨閺囥垺鍋╁┑鐘宠壘闂傤垱銇勯鐔风缂佹劖顨婇弻锝夊箛椤栵絾缍堥柣搴＄仛缁秴顭囩拠娴嬫婵鍘ч崜銊╂⒑?/ 缂備胶铏庨崣搴ㄥ窗濞戙埄鏁囬柤濮愬€楃粻鏃堟煥閺囨浜鹃悷?
	                } else if (menu_active) {
	                    menu_confirm();      // 闂備礁鍚嬬€笛呭垝鐏炵晫鏆﹂柣鏂垮悑閻撳倻鈧厜鍋撻柍褜鍓熷畷鎴︽晲婢跺﹦顔囨繝銏ｅ煐缁嬫挾绮ｅΔ鍛厽闁宠桨鑳堕幗鐘绘偨椤栨凹鍤熸繛鎴犳暬椤㈡瑥鈻庨幆褎鍊?
	                } else if (inpmode == 0) {
	                    if (menu_pending) {
	                        // 缂傚倷鐒﹂〃蹇涘礂濞戞俺濮抽柍杞拌閺嬪酣鏌ㄥ☉妯侯仼濞寸媭鍨堕弻?= 闂備礁鎲￠悷銉╂嚐椤栫偛鍚规い鏇楀亾闁轰礁绉撮～婵嬵敆閳ь剛鏁妸鈺傜厸鐎广儱鎳忕粚鍧楁煟閹搭垳鐣电€规洘宀搁幃褔宕奸悢琛″亾椤曗偓閺岋繝宕奸銏狀潽濠电姭鍋撴い鏍ㄧ矆閻?
	                        menu_pending = 0;
	                        cursor_to_end();
	                    } else {
	                        // 缂傚倷鐒﹂〃蹇涘礂濞戞氨鍗氶柡澶嬪灍閺嬪酣鏌ㄥ☉妯侯仼濞寸媭鍨堕弻鐔虹矙濞嗙偓顎嗙紓浣介哺婢瑰棛鍒?400ms 闂備礁鎲＄敮鍥磹閺嶎厼钃熼柛銉墮閸欏﹥銇勯弽銊ф噮闁荤喐绻堥弻锟犲礋闂堟稓浠╅悗娈垮枛椤嘲鐣?
	                        menu_pending = 1;
	                        menu_pending_tick = HAL_GetTick();
	                    }
	                }
	                // 闂傚倷鐒﹁ぐ鍐矓閸洘鍋柛鈩冪懄婵ジ鏌嶉埡浣告殲妞は佸洦鐓?
	                last_rotate_time = HAL_GetTick();
	            }
	        }
	    }

	    // 闂備礁鎲￠〃鍡椕洪弽顓炲惞妞ゆ洍鍋撶€?400ms 闂備礁鎲￠崝鏇㈠箠韫囨稒鍎夐柛娑欐綑鐎氬顭跨捄铏圭劸闁稿孩鍨甸湁婵犲﹤鍟﹢鐗堛亜閹邦兙鍋㈤柟顔界懅閹叉挳宕熼銈嗏枎 闂?闂備胶鎳撻悘姘跺箰閸濄儲顫曢柟杈剧畱缁€鍡涙煕閳╁叐鎴﹀汲濠婂牊鐓犻柟绋挎捣閻﹦鈧?
	    if (menu_pending &&
	        (HAL_GetTick() - menu_pending_tick > DOUBLE_CLICK_MS) &&
	        inpmode == 0 && !page_select_active && page_create_target == 0xFFFF) {
	        menu_pending = 0;
	        menu_open();
	    }

	    // ==================== 4. 800ms闂佺儵鍓濈敮鎺楀箠韫囨搩娓婚柛灞绢嚤濞戙垹鐒垫い鎺嗗亾闂?====================
	    // 濠电姷顣介埀顒€鍟块埀顒€缍婇幃妯诲緞閹邦剛鐫勯柣搴秵閸樼晫绮婇鈧弻?00ms婵犵數鍋涙径鍥礈濠靛棴鑰垮〒姘ｅ亾妤犵偞鐟ラ濂稿礋椤撶姭鏋欓梻浣瑰缁嬫垿鎯屾笟鈧畷闈涱煥閸繄顦梺闈涱焾閸斿海绱欐繝姘厱闁瑰瓨绻冮幆鍫㈢磽瀹ュ拋鍎旂€规洘绮岄濂稿川椤栨稒鍠曠紓?
	    if (timer_active && (HAL_GetTick() - last_rotate_time > 800)) {
	    	if (page_create_target != 0xFFFF) {
	    	    // 闁诲海鍋ｉ崐鏍ь渻娴犲违濠㈣泛鏈崗婊勩亜閺冣偓椤戞瑩宕ラ崶顒佺叆婵炴垶鐟ㄦ竟姗€鏌?inpmode0 濠电偞鍨堕幐鎾磻閹剧粯鐓涚€广儱鎳庡▓鈺冪磼鏉堛劎绠炵€?800ms 闂佽崵濮崇拋鏌ュ疾濞戞氨绀婇悗锝庡枛缁€鍫⑩偓骞垮劚椤︻偊宕戦幘鏉戠窞閻庯綆浜舵禒鎾⒑濮瑰洤鐏柛鐘冲姍瀵?
	    	    page_create_commit(page_create_choice == 0);
	    	} else if (menu_active) {
	    	    /* 闂備礁鎲＄敮鎺懳涘▎鎾虫瀬妞ゆ洍鍋撻柟绛圭到椤劑宕橀妸褜妲归梻鍌欑劍瑜板啯绺介弮鍌滅當濠㈣埖鍔栭崵濠冦亜韫囨挸顏╃悮鐔虹磼缂併垹寮鹃柛鐘崇洴椤㈡ɑ绻濆顓熸珫閻庡厜鍋撻柍褜鍓熼幃娲箣閻愮鏋栭柣搴岛閺呮繈顢旀潏銊х闁糕槅鍘剧壕鍧楁煕鐎ｅ墎绉?*/
	    	} else if (page_select_active) {
	    	    /* 闂備胶鎳撶粻宥夊垂娴犲违濠㈣埖鍔栭悞璇差熆鐠轰警鍎忔い蹇嬪劦濮婃椽骞撻幒鎴缂備焦顨呴ˇ鐢稿箠濞戙埄鏁傞柛鏇ㄥ€ｅΔ鍛骇闁割偆鍠愮亸顓㈡煕閵堝骸骞橀柍褜鍓氱粙鎺椼€冮崼銉晞?*/
	    	} else if (inpmode == 0 && !cursor_active){
				if (mode == 4) {
					// 闂備胶顢婇惌鍥礃閵娧冨箑闂佽瀛╃粙鎺椼€冮崼銉晞濞达綀鍊介悢鐓庣伋鐎规洖娲ㄩ、鍛存⒑閹稿海鈯曠痪鏉跨У閺呭爼鎮剧仦鎯т粧闁诲繒鍋為崕铏濮椻偓閺屾盯骞掗弴鐔恒€愭繝娈垮枟閻╊垶骞?
					char ctrl_ch = charset[4][char_index];

					// 闂備礁婀遍悷鎶藉幢閳哄倹鏉搁梻浣侯攰閻洭宕橀妸褍骞€闂佽瀛╃粙鎺椼€冮崼銉晞?
					LCD_Printf("%c", ctrl_ch);


				} else {
					// 闂備礁鎼幏瀣闯閿濆鐒垫い鎺嶆祰婢规﹢鏌ｉ埊娆忔噽缁犳棃鏌ㄩ弬鎹愬濞达絽澹婇崵鏇㈢叓閸ャ儱鍔ょ紒鎰殜瀵爼宕奸悢绋跨闂佹悶鍊ら崣鈧柕鍥ㄥ姍楠炴﹢宕樺顔界€梺璇插缁嬫帡銆冮崼銉晞?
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
						// 闂佽崵濮崇欢姘躲€傞敂鍓х當闁告稒娼欏婵嬫煙鐎涙ê绗氬┑顔哄灮閳ь剚顔栭崰鎺楀磻閹炬枼鏀芥い鏃傗拡閸庡海绱撳鍛櫧缂佽鲸妫冮、姘跺幢濞嗘埈妲烽梻浣告贡閻熸娊宕遍埡鍌涙澑闂備礁鎲￠懝鍓р偓娑掓櫆娣囧﹪宕ㄦ繝鍐ф唉濠电偛妫欓崝锕傚船娴犲鍋ｅù锝堫潐缁惰尙绱撳鍛ф鐐寸墵椤㈡鍩€椤掑嫬鏄ョ€光偓閸曨剙娈ユ繝銏ｆ硾閻牓鎮為幆褜娓?
						cmdlog_page  = lcd_ctx.current_page;
						cmdlog_line  = lcd_ctx.current_line;
						cmdlog_pos   = (uint8_t)lcd_ctx.current_line_pos;
						cmdlog_count = lcd_ctx.history_count;
						cmdlog_head  = lcd_ctx.history_head;
						cmdlog_active = 1;
						LCD_Printf("\n");   // 闂佽崵濮抽悞锕€顭垮Ο鑲╃鐎广儱妫涢々鐑藉箹濞ｎ剙鐏柣鎾亾闂佽崵鍋炵粙鎴︽嚐椤栨粍顫曢柟瀵稿仦閸欏繘鎮楅敐鍛暢缂佲偓婢舵劖鈷掗柛娑卞幘缁犱即鏌熼绛嬫畷缂佸顦甸崺鈧い鎺戝€圭亸搴ㄦ⒑閸噮鍎愰柛搴㈡閹?
					}
					if(strcmp(preview_cmd, "cal>") == 0){
						LCD_Printf("%s", preview_cmd);  /* 濠碉紕鍋戦崐妤呭极鐠囧樊鐒介柣妤€鐗忛埢鏂库攽閻樻彃顏繛?cal> 闂備礁鎲￠幐鍝ョ矓閸撲焦顫?*/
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
	        timer_active = 0;  // 闂備胶顭堥鍡欏垝瀹ュ鏁嗘繛鎴炵婵ジ鏌嶉埡浣告殲妞?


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
