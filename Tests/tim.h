/* Заглушка tim.h для тестов на компьютере: только то, что нужно хвосту. */
#ifndef TIM_H
#define TIM_H

#include "main.h"

typedef struct {
    uint32_t compare;
} TIM_HandleTypeDef;

extern TIM_HandleTypeDef htim1;

#define TIM_CHANNEL_1 0u
#define __HAL_TIM_SET_COMPARE(h, ch, v) ((void)(ch), (h)->compare = (v))
#define HAL_TIM_PWM_Start(h, ch) ((void)(h), (void)(ch))

#endif
