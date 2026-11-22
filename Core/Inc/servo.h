/*
 * servo.h
 *
 * 舵机 PWM（从 CYCBF 工程迁移的配置）
 * ---------------------------------
 * CYCBF 用的是 TIM4: PSC = 720-1, ARR = 2000-1
 *   72 MHz / 720 = 100 kHz  -> 1 tick = 10 us
 *   100 kHz / 2000 = 50 Hz  -> 周期 20 ms（标准舵机）
 *   脉宽 50..250 tick = 500..2500 us
 * CH3/CH4 对应 PB8/PB9（PB6/PB7 已被 I2C1 占用，CH3/CH4 正好空闲）。
 * 两路独立：SERVO_CH1 = PB8/CH3，SERVO_CH2 = PB9/CH4。
 */
#ifndef INC_SERVO_H_
#define INC_SERVO_H_

#include <stdint.h>

#define SERVO_CH1   0u      /* PB8 / TIM4_CH3 */
#define SERVO_CH2   1u      /* PB9 / TIM4_CH4 */

/* 初始化 TIM4 PWM（50 Hz），两路都输出中位 1.5 ms */
void Servo_Init(void);

/* 设置指定通道的脉宽（us），自动限幅到 500..2500 us */
void Servo_SetPulseUs(uint8_t ch, uint16_t us);

/* 按 0..200 的位置设脉宽：0 -> 500us，200 -> 2500us */
void Servo_SetPosition(uint8_t ch, uint16_t pos);

#endif /* INC_SERVO_H_ */
