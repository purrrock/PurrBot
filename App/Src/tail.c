#include "tail.h"

#include <stdint.h>

#include "tim.h"

/* Импульс всегда в пределах 1000..2000 мкс или отсутствует. */
#define CENTER_US    1500
#define SWING_US     400
#define WAG_MS       600u  /* период виляния */
#define FLICK_MS     1200u /* период рывков */
#define FLICK_HALF   150u
#define SETTLE_MS    300u  /* дойти до середины и снять импульсы */

static int mode;
static uint32_t command_at, mode_at;

static void pulse(int us)
{
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, (uint32_t)us);
}

void tail_init(void)
{
    mode = TAIL_STILL;
    mode_at = HAL_GetTick() - SETTLE_MS;
    pulse(0);
    HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1); /* включает и MOE */
}

static void change(int next, uint32_t now)
{
    if (next != mode) { /* повтор той же команды не сбивает фазу */
        mode = next;
        mode_at = now;
    }
}

void tail_set(int next)
{
    if (next < TAIL_STILL || next > TAIL_FLICK) {
        return;
    }
    command_at = HAL_GetTick();
    change(next, command_at);
}

void tail_off(void)
{
    mode = TAIL_STILL;
    mode_at = HAL_GetTick() - SETTLE_MS;
    pulse(0);
}

void tail_update(void)
{
    uint32_t now = HAL_GetTick();

    if (mode != TAIL_STILL && now - command_at >= TAIL_TIMEOUT_MS) {
        change(TAIL_STILL, now);
    }
    uint32_t t = now - mode_at;

    if (mode == TAIL_WAG) {
        /* Треугольная волна: середина, край, середина, другой край. */
        int p = (int)((t + WAG_MS / 4u) % WAG_MS);
        int half = (int)WAG_MS / 2;
        int up = p < half ? p : (int)WAG_MS - p;
        pulse(CENTER_US - SWING_US + 2 * SWING_US * up / half);
    } else if (mode == TAIL_FLICK) {
        uint32_t p = t % FLICK_MS;
        pulse(p < FLICK_HALF ? CENTER_US + SWING_US
              : p < 2u * FLICK_HALF ? CENTER_US - SWING_US : CENTER_US);
    } else if (t < SETTLE_MS) {
        pulse(CENTER_US);
    } else {
        pulse(0);
        mode_at = now - SETTLE_MS; /* не ожить после переполнения счётчика */
    }
}
