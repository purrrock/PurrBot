/* Заглушка tim.h для test_motors.c: четыре канала TIM3. */
#ifndef TIM_H
#define TIM_H

#include "main.h"

typedef struct {
    uint32_t compare[4];
} TIM_HandleTypeDef;

extern TIM_HandleTypeDef htim3;

#define TIM_CHANNEL_1 0
#define TIM_CHANNEL_2 1
#define TIM_CHANNEL_3 2
#define TIM_CHANNEL_4 3
#define __HAL_TIM_GET_AUTORELOAD(h) ((void)(h), 3599u)
#define __HAL_TIM_SET_COMPARE(h, ch, v) ((h)->compare[ch] = (v))
#define HAL_TIM_PWM_Start(h, ch) ((void)(h), (void)(ch))

#endif
