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
#define ONBOARD_LED_Pin GPIO_PIN_13
#define ONBOARD_LED_GPIO_Port GPIOC
#define TOF_XSHUT_L_Pin GPIO_PIN_14
#define TOF_XSHUT_L_GPIO_Port GPIOC
#define TOF_XSHUT_R_Pin GPIO_PIN_15
#define TOF_XSHUT_R_GPIO_Port GPIOC
#define L_WHEEL_SPD_Pin GPIO_PIN_0
#define L_WHEEL_SPD_GPIO_Port GPIOA
#define L_WHEEL_SPD_EXTI_IRQn EXTI0_IRQn
#define BUZZER_Pin GPIO_PIN_1
#define BUZZER_GPIO_Port GPIOA
#define LOG_TX_Pin GPIO_PIN_2
#define LOG_TX_GPIO_Port GPIOA
#define LOG_RX_Pin GPIO_PIN_3
#define LOG_RX_GPIO_Port GPIOA
#define BATTERY_LVL_Pin GPIO_PIN_4
#define BATTERY_LVL_GPIO_Port GPIOA
#define IR_LEFT_Pin GPIO_PIN_5
#define IR_LEFT_GPIO_Port GPIOA
#define L_MOTOR_IN1_Pin GPIO_PIN_6
#define L_MOTOR_IN1_GPIO_Port GPIOA
#define L_MOTOR_IN2_Pin GPIO_PIN_7
#define L_MOTOR_IN2_GPIO_Port GPIOA
#define R_MOTOR_IN3_Pin GPIO_PIN_0
#define R_MOTOR_IN3_GPIO_Port GPIOB
#define R_MOTOR_IN4_Pin GPIO_PIN_1
#define R_MOTOR_IN4_GPIO_Port GPIOB
#define GY_SCL_Pin GPIO_PIN_10
#define GY_SCL_GPIO_Port GPIOB
#define GY_SDA_Pin GPIO_PIN_11
#define GY_SDA_GPIO_Port GPIOB
#define MOTORS_EEP_Pin GPIO_PIN_12
#define MOTORS_EEP_GPIO_Port GPIOB
#define MOTORS_ULT_Pin GPIO_PIN_13
#define MOTORS_ULT_GPIO_Port GPIOB
#define L_BUMP_Pin GPIO_PIN_14
#define L_BUMP_GPIO_Port GPIOB
#define R_BUMP_Pin GPIO_PIN_15
#define R_BUMP_GPIO_Port GPIOB
#define TAIL_SERVO_Pin GPIO_PIN_8
#define TAIL_SERVO_GPIO_Port GPIOA
#define BRAIN_TX_Pin GPIO_PIN_9
#define BRAIN_TX_GPIO_Port GPIOA
#define BRAIN_RX_Pin GPIO_PIN_10
#define BRAIN_RX_GPIO_Port GPIOA
#define BRAIN_OFF_Pin GPIO_PIN_11
#define BRAIN_OFF_GPIO_Port GPIOA
#define REMOTE_D0_Pin GPIO_PIN_15
#define REMOTE_D0_GPIO_Port GPIOA
#define REMOTE_D1_Pin GPIO_PIN_3
#define REMOTE_D1_GPIO_Port GPIOB
#define REMOTE_D2_Pin GPIO_PIN_4
#define REMOTE_D2_GPIO_Port GPIOB
#define IR_CENTER_Pin GPIO_PIN_5
#define IR_CENTER_GPIO_Port GPIOB
#define R_WHEEL_SPD_Pin GPIO_PIN_6
#define R_WHEEL_SPD_GPIO_Port GPIOB
#define R_WHEEL_SPD_EXTI_IRQn EXTI9_5_IRQn
#define IR_RIGHT_Pin GPIO_PIN_7
#define IR_RIGHT_GPIO_Port GPIOB
#define PIR_Pin GPIO_PIN_8
#define PIR_GPIO_Port GPIOB
#define REMOTE_D3_Pin GPIO_PIN_9
#define REMOTE_D3_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
