#include "buzzer.h"

#include <stddef.h>

#include "tim.h"

/* Нота: частота в Гц (0 — пауза) и длительность. {0, 0} — конец. */
typedef struct {
    uint16_t hz;
    uint16_t ms;
} note_t;

static const note_t squeak[] = {{4000, 70}, {0, 60}, {4000, 70}, {0, 0}};
static const note_t surprised[] = {{3000, 60}, {4500, 140}, {0, 0}};
static const note_t scared[] = {{5000, 40}, {0, 30}, {5000, 40}, {0, 30},
                                {5000, 40}, {0, 30}, {3500, 150}, {0, 0}};
static const note_t happy[] = {{3000, 70}, {0, 30}, {3600, 70}, {0, 30},
                               {4300, 110}, {0, 0}};

static const note_t *const sounds[SOUND_COUNT] = {
    [SOUND_SQUEAK] = squeak,
    [SOUND_SURPRISED] = surprised,
    [SOUND_SCARED] = scared,
    [SOUND_HAPPY] = happy,
};

static const note_t *note; /* NULL — молчим */
static uint32_t note_start;

static void tone(uint16_t hz)
{
    if (hz == 0) {
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 0u);
        return;
    }
    uint32_t period = 1000000u / hz;
    __HAL_TIM_SET_AUTORELOAD(&htim2, period - 1u);
    __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, period / 2u);
    /* Иначе при уменьшении периода счётчик может убежать до 65535. */
    __HAL_TIM_SET_COUNTER(&htim2, 0u);
}

void buzzer_init(void)
{
    tone(0);
    HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2);
}

void buzzer_play(sound_t sound)
{
    if ((unsigned)sound >= SOUND_COUNT) {
        return;
    }
    note = sounds[sound];
    note_start = HAL_GetTick();
    tone(note->hz);
}

bool buzzer_busy(void)
{
    return note != NULL;
}

void buzzer_update(void)
{
    if (note == NULL || HAL_GetTick() - note_start < note->ms) {
        return;
    }
    note++;
    note_start = HAL_GetTick();
    tone(note->hz);
    if (note->ms == 0) {
        note = NULL;
    }
}
