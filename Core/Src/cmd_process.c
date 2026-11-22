/*
 * cmd_process.c
 *
 *  Created on: 2026年3月18日
 *      Author: jt
 */

#include "cmd_process.h"
#include "stdint.h"
#include "aht20.h"
#include "string.h"
#include "encoder.h"
#include "stdio.h"
#include "printf.h"
#include "drv8833.h"
#include "servo.h"
#include "tim.h"
#include "rtc.h"
#include "cursor.h"
#include "usart.h"
#include "display_mode.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>

uint8_t motor_tag = 0;
uint8_t servo_tag = 0;
uint8_t servo_sel = 0;      /* 第三层选的舵机：0 = servo1，1 = servo2 */
uint8_t time_tag = 0;
static char calchar[30] = {0};

uint8_t time_count[3] = {};
uint8_t time_count_tag = 0;

/* 建页确认状态：0xFFFF = 没有待确认请求 */
uint16_t page_create_target = 0xFFFF;
uint8_t  page_create_choice = 0;   /* 0 = Y, 1 = N */

/* ---------- 建页确认提示（旋钮在 Y / N 之间选） ---------- */

static void page_create_draw(void)
{
	LCD_ClearArea(8, 120, 60, 12, CYAN);
	LCD_ShowString(8, 120, "Y",
	               page_create_choice == 0 ? YELLOW : WHITE, &afont12x8);
	LCD_ShowString(40, 120, "N",
	               page_create_choice == 1 ? YELLOW : WHITE, &afont12x8);
}

void page_create_prompt(uint16_t target)
{
	page_create_target = target;
	page_create_choice = 0;

	LCD_Printf("\nPage %d no exist", target);
	LCD_Printf("\nCreate to %d?", target);
	page_create_draw();
}

void page_create_toggle(void)
{
	page_create_choice = (page_create_choice == 0) ? 1 : 0;
	page_create_draw();
}

void page_create_commit(uint8_t yes)
{
	uint16_t target = page_create_target;

	if (target == 0xFFFF) {
		return;
	}
	page_create_target = 0xFFFF;
	LCD_ClearArea(8, 120, 60, 12, CYAN);

	if (yes && target < MAX_PAGES) {
		lcd_ctx.page_count = target + 1;   /* 中间没用过的页按空白页初始化 */

		if (lcd_ctx.current_page == 0) {
			LCD_Printf("\nCreated %d", target);    /* 先打印 */
			LCD_Pageto(target);                    /* 再跳转 */
		} else {
			/* 数据页上：先打印 -> 跳转 -> 把记录搬到草稿页 */
			uint16_t pg = lcd_ctx.current_page;
			uint16_t l  = lcd_ctx.current_line;
			uint8_t  p  = (uint8_t)lcd_ctx.current_line_pos;
			uint16_t c  = lcd_ctx.history_count;
			uint16_t h  = lcd_ctx.history_head;

			LCD_Printf("\nCreated %d", target);
			LCD_Pageto(target);
			LCD_MoveTailToDraft(pg, l, p, c, h);
		}
	} else {
		if (lcd_ctx.current_page == 0) {
			LCD_Printf("\nCancel");
		} else {
			uint16_t pg = lcd_ctx.current_page;
			uint16_t l  = lcd_ctx.current_line;
			uint8_t  p  = (uint8_t)lcd_ctx.current_line_pos;
			uint16_t c  = lcd_ctx.history_count;
			uint16_t h  = lcd_ctx.history_head;

			LCD_Printf("\nCancel");
			LCD_MoveTailToDraft(pg, l, p, c, h);
		}
	}
}

/*掩码从低位往高位填入，每位对应指令集合中的索引
 */

HAL_StatusTypeDef tag_check(){
	if(motor_tag == 0
			&& servo_tag ==0
			&& time_tag ==0
//			&&other_tag==0
			){
		return HAL_OK;
	}
	return HAL_ERROR;
}

void tag_reset(){
	motor_tag = 0;
	servo_tag = 0;
	cal_tag = 0;
	calchar[0] = '\0';
}

/* 某一页当前有多少行；当前页用实时值，其余页用保存值 */
static uint16_t page_lines_of(uint16_t page)
{
	if (page == lcd_ctx.current_page) {
		return lcd_ctx.history_count;
	}
	return lcd_ctx.page_line_count[page];
}

/* 把指定页的内容从 USART2 打印出来（func > print>） */
static void page_dump_to_uart(uint16_t page)
{
	char buf[96];
	int n;
	uint16_t count;

	if (page >= lcd_ctx.page_count || page_lines_of(page) == 0)
	{
		n = snprintf(buf, sizeof(buf), "\r\n=== Page %u: (empty) ===\r\n", (unsigned)page);
		HAL_UART_Transmit(&huart2, (uint8_t *)buf, (uint16_t)n, 100);
		return;
	}

	count = page_lines_of(page);

	if (page == 0)
	{
		n = snprintf(buf, sizeof(buf), "\r\n=== Page 0 (draft), %u lines ===\r\n",
		             (unsigned)count);
	}
	else
	{
		n = snprintf(buf, sizeof(buf), "\r\n=== Page %u, %u lines ===\r\n",
		             (unsigned)page, (unsigned)count);
	}
	HAL_UART_Transmit(&huart2, (uint8_t *)buf, (uint16_t)n, 100);

	for (uint16_t i = 0; i < count; i++)
	{
		n = snprintf(buf, sizeof(buf), "%02u| %s\r\n",
		             (unsigned)i,
		             lcd_ctx.history[page][i]);
		HAL_UART_Transmit(&huart2, (uint8_t *)buf, (uint16_t)n, 100);
	}

	const char *tail = "=== end ===\r\n";
	HAL_UART_Transmit(&huart2, (uint8_t *)tail, (uint16_t)strlen(tail), 100);
}

/* ---------- 表达式求值（+ - * / ^ 和括号，支持小数、一元负号） ---------- */

static int calc_is_op(char c)
{
	return (c == '+' || c == '-' || c == '*' || c == '/' || c == '^');
}

static int calc_priority(char op)
{
	switch (op) {
		case '+':
		case '-':
			return 1;
		case '*':
		case '/':
			return 2;
		case '^':
			return 3;
		default:
			return 0;
	}
}

/* 取两个操作数计算，成功返回 0 */
static int calc_apply(double *num, int *ntop, char op)
{
	double a, b, r;

	if (*ntop < 1) {
		return -1;
	}
	b = num[(*ntop)--];
	a = num[(*ntop)--];

	switch (op) {
		case '+': r = a + b; break;
		case '-': r = a - b; break;
		case '*': r = a * b; break;
		case '/':
			if (b == 0.0) {
				return -1;
			}
			r = a / b;
			break;
		case '^':
			r = pow(a, b);
			break;
		default:
			return -1;
	}
	if (r != r) {          /* NaN：例如 (-1)^0.5 */
		return -1;
	}
	num[++(*ntop)] = r;
	return 0;
}

/* 解析 "123" / "1.5" 这样的数字串，避免拖进整个 strtod（flash 太大） */
static double calc_parse_number(const char *s)
{
	double v = 0.0;
	double scale = 1.0;
	int frac = 0;

	for (; *s; s++) {
		if (*s == '.') {
			frac = 1;
		} else {
			if (frac) {
				scale *= 0.1;
				v += (double)(*s - '0') * scale;
			} else {
				v = v * 10.0 + (double)(*s - '0');
			}
		}
	}
	return v;
}

/* 解析并求值；成功返回 0，语法错 / 除零返回 -1 */
static int calc_eval(const char *expr, double *out)
{
	double num[20];
	char op[20];
	int ntop = -1;
	int otop = -1;
	int i = 0;
	int len = (int)strlen(expr);

	if (len == 0) {
		return -1;
	}

	while (i < len) {
		char c = expr[i];

		if (c == ' ') {
			i++;
			continue;
		}

		/* 数字（含小数点） */
		if ((c >= '0' && c <= '9') || c == '.') {
			char numstr[20];
			int j = 0;
			int dot = 0;

			while (i < len &&
			       ((expr[i] >= '0' && expr[i] <= '9') || expr[i] == '.')) {
				if (j >= (int)sizeof(numstr) - 1) {
					return -1;
				}
				if (expr[i] == '.' && ++dot > 1) {
					return -1;      /* 1.2.3 这类非法数字 */
				}
				numstr[j++] = expr[i++];
			}
			numstr[j] = '\0';

			if (++ntop >= (int)(sizeof(num) / sizeof(num[0]))) {
				return -1;
			}
			num[ntop] = calc_parse_number(numstr);
			continue;
		}

		if (c == '(') {
			if (++otop >= (int)sizeof(op)) {
				return -1;
			}
			op[otop] = c;
			i++;
			continue;
		}

		if (c == ')') {
			while (otop >= 0 && op[otop] != '(') {
				if (calc_apply(num, &ntop, op[otop--]) != 0) {
					return -1;
				}
			}
			if (otop < 0) {      /* 括号不配对 */
				return -1;
			}
			otop--;
			i++;
			continue;
		}

		if (calc_is_op(c)) {
			/* 一元负号：开头、( 之后、或另一个运算符之后 */
			if (c == '-' || c == '+') {
				int k = i - 1;

				while (k >= 0 && expr[k] == ' ') {
					k--;
				}
				if (k < 0 || expr[k] == '(' || calc_is_op(expr[k])) {
					if (c == '-') {
						if (++ntop >= (int)(sizeof(num) / sizeof(num[0]))) {
							return -1;
						}
						num[ntop] = 0;          /* 用 0 - x 实现负号 */
						if (++otop >= (int)sizeof(op)) {
							return -1;
						}
						op[otop] = '-';
					}
					i++;
					continue;
				}
			}

			while (otop >= 0 && op[otop] != '(' &&
			       calc_priority(op[otop]) >= calc_priority(c)) {
				if (calc_apply(num, &ntop, op[otop--]) != 0) {
					return -1;
				}
			}
			if (++otop >= (int)sizeof(op)) {
				return -1;
			}
			op[otop] = c;
			i++;
			continue;
		}

		return -1;   /* 非法字符 */
	}

	while (otop >= 0) {
		if (op[otop] == '(') {
			return -1;
		}
		if (calc_apply(num, &ntop, op[otop--]) != 0) {
			return -1;
		}
	}

	if (ntop != 0) {
		return -1;
	}
	*out = num[0];
	return 0;
}

/* 结果格式化：整数.两位小数，负数带符号（nano 库没有浮点 printf） */
static void calc_print_result(double r)
{
	char buf[32];
	const char *sign = (r < 0) ? "-" : "";
	double a = (r < 0) ? -r : r;
	long whole;
	long frac;

	if (a > 1.0e9) {           /* 超出 long 显示范围 */
		LCD_Printf("\n= Error");
		return;
	}

	whole = (long)a;
	frac = (long)((a - (double)whole) * 100.0 + 0.5);

	if (frac >= 100) {
		whole++;
		frac -= 100;
	}
	snprintf(buf, sizeof(buf), "= %s%ld.%02ld", sign, whole, frac);
	LCD_Printf("\n%s", buf);
}

/* ---------- 计算器编辑接口（main 的 cal 分支使用） ---------- */

void cal_reset(void)
{
	calchar[0] = '\0';
}

void cal_push(char c)
{
	size_t n = strlen(calchar);
	if (n < sizeof(calchar) - 1) {
		calchar[n] = c;
		calchar[n + 1] = '\0';
	}
}

void cal_pop(void)
{
	size_t n = strlen(calchar);
	if (n > 0) {
		calchar[n - 1] = '\0';
	}
}

uint8_t cal_is_empty(void)
{
	return (calchar[0] == '\0') ? 1 : 0;
}

const char *cal_text(void)
{
	return calchar;
}

void cal_eval_and_print(void)
{
	double r = 0.0;

	if (calc_eval(calchar, &r) == 0) {
		calc_print_result(r);
	} else {
		LCD_Printf("\n= Error");
	}
}

HAL_StatusTypeDef cmd_process(uint32_t mask){
	if (mask== 0x133){             //温度读取
		LCD_Printf(">>");
		float temperature = 0, humidity = 0;
		if (AHT20_Read(&temperature, &humidity) != HAL_OK) {
			LCD_Printf("\nAHT20 read error");
			return HAL_ERROR;
		}
		char message_temp[30];
		sprintf(message_temp, "temperature: %d`C", (int)temperature);
		LCD_Printf("\n%s",message_temp);
		return HAL_OK;
	}else
	if (mask== 0x233){             //湿度读取
		LCD_Printf(">>");
		float temperature = 0, humidity = 0;
		if (AHT20_Read(&temperature, &humidity) != HAL_OK) {
			LCD_Printf("\nAHT20 read error");
			return HAL_ERROR;
		}

		char message_hum[30];
		sprintf(message_hum, "humidity: %d%%", (int)humidity);
		LCD_Printf("\n%s",message_hum);
		return HAL_OK;
	}else
	if((mask & 0xFF) == 0x43){     //功能 > 打印 > 子菜单
		uint8_t sel = (uint8_t)((mask >> 8) & 0x0F);

		if (sel == 1) {            // cur：当前页
			LCD_Printf(">>");
			page_dump_to_uart(lcd_ctx.current_page);
			return HAL_OK;
		} else if (sel == 2) {     // all：所有有内容的页
			LCD_Printf(">>");
			for (uint16_t p = 0; p < lcd_ctx.page_count; p++) {
				if (page_lines_of(p) > 0) {
					page_dump_to_uart(p);
				}
			}
			return HAL_OK;
		} else if (sel >= 3) {     // 0~9：指定页
			LCD_Printf(">>");
			page_dump_to_uart((uint16_t)(sel - 3));
			return HAL_OK;
		}
		return HAL_ERROR;          // 还在选子菜单
	}else
	if(mask == 0x23){              /* 功能 > motor>：和 display 一样，选完直接生效，不用第三层 */
		LCD_Printf(">>");
		motor_tag = 1;
		return HAL_OK;
	}else
	if(mask == 0x123){             /* 旧的三层路径：保留兼容 */
		LCD_Printf(">>");
		motor_tag = 1;
		return HAL_OK;
	}else
	if(mask == 0x113){             /* 功能 > servo> > servo1 */
		LCD_Printf(">>");
		servo_sel = SERVO_CH1;
		servo_tag = 1;
		return HAL_OK;
	}else
	if(mask == 0x213){             /* 功能 > servo> > servo2 */
		LCD_Printf(">>");
		servo_sel = SERVO_CH2;
		servo_tag = 1;
		return HAL_OK;
	}else
	if(mask == 0x53){              //功能 > display >：屏幕展示模式
		LCD_Printf(">>");
		display_mode_request = 1;
		return HAL_OK;
	}
	else
	if(mask == 0x92){              //计算器求值
		double result = 0.0;

		if (calc_eval(calchar, &result) == 0) {
			calc_print_result(result);
		} else {
			LCD_Printf("\n= Error");
		}
		calchar[0] = '\0';
		return HAL_OK;
	}else
	if(mask == 0x31){
		LCD_Printf(">>");
		time_tag = 1;//
		LCD_ClearArea(8, 11, 12, 2, YELLOW);
		  RTC_TimeTypeDef sTime;



		  HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN);

;

		time_count[0]= sTime.Hours ;
		time_count[1]= sTime.Minutes;
		time_count[2]= sTime.Seconds;

		return HAL_OK;
	}
	//else if for (mask)
	return HAL_ERROR;
}

HAL_StatusTypeDef cmd_calculate(uint32_t mask){
	if((mask & 0x0F) == 0x2){          /* 只有 cal> 进入表达式编辑 */
		cal_tag = 1;

		if(strcmp(preview_cmd, "cal>") == 0){
			// 开始新的参数输入，清空 calchar
			calchar[0] = '\0';
			return HAL_OK;
		}

		if(strcmp(preview_cmd, "\\b") == 0){
			// 退格：删掉表达式最后一个字符；空串时直接忽略
			size_t len = strlen(calchar);
			if(len > 0) {
				calchar[len - 1] = '\0';
			}
			return HAL_OK;
		}

		if(strcmp(preview_cmd, ">") == 0){
			// 执行符本身不拼进表达式
			return HAL_OK;
		}

		// 防止 calchar 溢出：只有剩余空间足够时才拼接
		if (strlen(calchar) + strlen(preview_cmd) < sizeof(calchar)) {
			strcat(calchar, preview_cmd);
		}
		return HAL_OK;
	}
	else return HAL_OK;

}

//// 表达式计算器（支持 + - * / ^ 和括号）
//static double calculate_expression(const char* expr) {
//    // 使用栈进行中缀表达式求值
//    double num_stack[20];
//    char op_stack[20];
//    int num_top = -1;
//    int op_top = -1;
//
//    int i = 0;
//    int len = strlen(expr);
//
//    while (i < len) {
//        char c = expr[i];
//
//        // 跳过空格
//        if (c == ' ') {
//            i++;
//            continue;
//        }
//
//        // 如果是数字
//        if (isdigit(c) || c == '.') {
//            char num_str[20];
//            int j = 0;
//            while (i < len && (isdigit(expr[i]) || expr[i] == '.')) {
//                num_str[j++] = expr[i++];
//            }
//            num_str[j] = '\0';
//            num_stack[++num_top] = atof(num_str);
//            continue;
//        }
//
//        // 如果是左括号
//        if (c == '(') {
//            op_stack[++op_top] = c;
//            i++;
//            continue;
//        }
//
//        // 如果是右括号
//        if (c == ')') {
//            while (op_top >= 0 && op_stack[op_top] != '(') {
//                apply_operator(&num_stack, &num_top, op_stack[op_top--]);
//            }
//            op_top--; // 弹出 '('
//            i++;
//            continue;
//        }
//
//        // 如果是运算符
//        if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^') {
//            while (op_top >= 0 && op_stack[op_top] != '(' &&
//                   get_priority(op_stack[op_top]) >= get_priority(c)) {
//                apply_operator(&num_stack, &num_top, op_stack[op_top--]);
//            }
//            op_stack[++op_top] = c;
//            i++;
//            continue;
//        }
//
//        i++;
//    }
//
//    // 处理剩余的运算符
//    while (op_top >= 0) {
//        apply_operator(&num_stack, &num_top, op_stack[op_top--]);
//    }
//
//    return num_top >= 0 ? num_stack[num_top] : 0;
//}
//
//// 获取运算符优先级
//static int get_priority(char op) {
//    switch (op) {
//        case '+':
//        case '-':
//            return 1;
//        case '*':
//        case '/':
//            return 2;
//        case '^':
//            return 3;
//        default:
//            return 0;
//    }
//}
//
//// 应用运算符
//static void apply_operator(double* num_stack, int* num_top, char op) {
//    if (*num_top < 1) return;
//
//    double b = num_stack[(*num_top)--];
//    double a = num_stack[(*num_top)--];
//    double result = 0;
//
//    switch (op) {
//        case '+':
//            result = a + b;
//            break;
//        case '-':
//            result = a - b;
//            break;
//        case '*':
//            result = a * b;
//            break;
//        case '/':
//            if (b != 0) {
//                result = a / b;
//            }
//            break;
//        case '^':
//            result = pow(a, b);
//            break;
//    }
//
//    num_stack[++(*num_top)] = result;
//}
