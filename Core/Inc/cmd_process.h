/*
 * cmd_process.h
 *
 *  Created on: 2026年3月18日
 *      Author: jt
 */

#ifndef INC_CMD_PROCESS_H_
#define INC_CMD_PROCESS_H_

#include "stdint.h"
#include "main.h"

extern uint8_t motor_tag;
extern uint8_t servo_tag;
extern uint8_t servo_sel;   /* 0 = servo1(PB8/CH3)，1 = servo2(PB9/CH4) */
extern uint8_t time_tag;
extern uint8_t time_count[3] ;
extern uint8_t time_count_tag ;

/* 建页确认：0xFFFF = 没有待确认的建页请求 */
extern uint16_t page_create_target;
extern uint8_t  page_create_choice;   /* 0 = Y, 1 = N */

HAL_StatusTypeDef tag_check();
void tag_reset();
HAL_StatusTypeDef cmd_process(uint32_t mask);
HAL_StatusTypeDef cmd_calculate(uint32_t mask);

void page_create_prompt(uint16_t target);
void page_create_toggle(void);
void page_create_commit(uint8_t yes);

/* 计算器编辑接口 */
void cal_reset(void);
void cal_push(char c);
void cal_pop(void);
uint8_t cal_is_empty(void);
const char *cal_text(void);
void cal_eval_and_print(void);

#endif /* INC_CMD_PROCESS_H_ */
