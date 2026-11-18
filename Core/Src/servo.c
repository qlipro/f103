/*
 * servo.c
 *
 * 见 servo.h。配置照搬 CYCBF 工程的 TIM4（50 Hz 舵机 PWM）。
 */
#include "servo.h"
#include "main.h"

TIM_HandleTypeDef hservo;

void Servo_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    TIM_OC_InitTypeDef oc = {0};

    __HAL_RCC_TIM4_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* PB8 -> TIM4_CH3, PB9 -> TIM4_CH4 */
    gpio.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);

    hservo.Instance = TIM4;
    hservo.Init.Prescaler = 720 - 1;          /* 72MHz/720 = 100kHz -> 10us/tick */
    hservo.Init.CounterMode = TIM_COUNTERMODE_UP;
    hservo.Init.Period = 2000 - 1;            /* 20ms -> 50Hz */
    hservo.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    hservo.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_PWM_Init(&hservo) != HAL_OK) {
        return;
    }

    oc.OCMode = TIM_OCMODE_PWM1;
    oc.Pulse = 150;                           /* 1.5ms 中位 */
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    HAL_TIM_PWM_ConfigChannel(&hservo, &oc, TIM_CHANNEL_3);
    HAL_TIM_PWM_ConfigChannel(&hservo, &oc, TIM_CHANNEL_4);

    HAL_TIM_PWM_Start(&hservo, TIM_CHANNEL_3);
    HAL_TIM_PWM_Start(&hservo, TIM_CHANNEL_4);
}

void Servo_SetPulseUs(uint16_t us)
{
    if (us < 500) {
        us = 500;
    }
    if (us > 2500) {
        us = 2500;
    }
    /* 1 tick = 10us，四舍五入 */
    uint16_t ticks = (uint16_t)((us + 5) / 10);
    __HAL_TIM_SET_COMPARE(&hservo, TIM_CHANNEL_3, ticks);
    __HAL_TIM_SET_COMPARE(&hservo, TIM_CHANNEL_4, ticks);
}

void Servo_SetPosition(uint16_t pos)
{
    if (pos > 200) {
        pos = 200;
    }
    Servo_SetPulseUs((uint16_t)(500 + pos * 10));   /* 500us .. 2500us */
}
