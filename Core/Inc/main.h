/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#define STM32F103xB
#include "stm32f1xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define KEY_Pin GPIO_PIN_10
#define KEY_GPIO_Port GPIOA
#ifdef USE_USB_CDC
/* USB build (standard F103 board): PA11/PA12 belong to the USB PHY now, so the
 * panel's RST/DC moved off PB4/PB3.  PB4=NJTRST and PB3=JTDO are JTAG pins: an
 * SWD reset can drive them before MX_GPIO_Init() runs, which left the panel
 * uninitialised (white screen) until a full power cycle.  RST/DC now sit on
 * PB12/PB14: plain GPIO, next to the SPI2 pins, never touched by SWD/JTAG. */
#define RST_Pin GPIO_PIN_12
#define RST_GPIO_Port GPIOB
#define DC_Pin GPIO_PIN_14
#define DC_GPIO_Port GPIOB
#else
#define RST_Pin GPIO_PIN_11
#define RST_GPIO_Port GPIOA
#define DC_Pin GPIO_PIN_12
#define DC_GPIO_Port GPIOA
#endif
#define CS_Pin GPIO_PIN_15
#define CS_GPIO_Port GPIOA

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
