#include "buzzer.h"

#include <stdbool.h>

#include "tim.h"

#define BEEP_HZ  4000u /* большинство пьезо громче всего около 4 кГц */
#define BEEP_MS  70u
#define PAUSE_MS 60u

/* Шаги «Пи-Пи»: звук, пауза, звук. */
static const uint16_t steps_ms[] = {BEEP_MS, PAUSE_MS, BEEP_MS};
#define STEPS (sizeof steps_ms / sizeof steps_ms[0])

static uint32_t step = STEPS; /* STEPS — молчим */
static uint32_t step_start;

static void tone(bool on)
{
    uint32_t half = (__HAL_TIM_GET_AUTORELOAD(&htim2) + 1u) / 2u;
    __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, on ? half : 0u);
}

void buzzer_init(void)
{
    __HAL_TIM_SET_AUTORELOAD(&htim2, 1000000u / BEEP_HZ - 1u);
    tone(false);
    HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2);
}

void buzzer_squeak(void)
{
    step = 0;
    step_start = HAL_GetTick();
    tone(true);
}

void buzzer_update(void)
{
    if (step >= STEPS || HAL_GetTick() - step_start < steps_ms[step]) {
        return;
    }
    step++;
    step_start = HAL_GetTick();
    tone(step < STEPS && (step % 2u) == 0u); /* чётные шаги — звук */
}
