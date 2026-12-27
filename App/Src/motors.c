#include "motors.h"

#include "encoders.h"
#include "main.h"
#include "tim.h"

/* Моторы 6 В, батарея до 8,4 В: по умолчанию не более 70 % ШИМ. */
static uint32_t limit_percent = 70u;

static void set_channel(uint32_t ch_fwd, uint32_t ch_rev, int16_t value)
{
    const uint32_t full = __HAL_TIM_GET_AUTORELOAD(&htim3) + 1u;
    int32_t v = value;

    if (v > MOTORS_MAX) {
        v = MOTORS_MAX;
    }
    if (v < -MOTORS_MAX) {
        v = -MOTORS_MAX;
    }

    uint32_t mag = (uint32_t)(v < 0 ? -v : v);
    uint32_t duty = full * limit_percent / 100u * mag / MOTORS_MAX;

    /* Slow decay: один вход постоянно 1, на другом инверсный ШИМ. */
    uint32_t fwd = 0, rev = 0;
    if (v > 0) {
        fwd = full;
        rev = full - duty;
    } else if (v < 0) {
        fwd = full - duty;
        rev = full;
    }
    __HAL_TIM_SET_COMPARE(&htim3, ch_fwd, fwd);
    __HAL_TIM_SET_COMPARE(&htim3, ch_rev, rev);
}

void motors_set_limit(int percent)
{
    if (percent >= 0 && percent <= 100) {
        limit_percent = (uint32_t)percent;
    }
}

int motors_limit(void)
{
    return (int)limit_percent;
}

void motors_init(void)
{
    motors_stop();
    HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_1);
    HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_2);
    HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_3);
    HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_4);
}

void motors_set(int16_t left, int16_t right)
{
    set_channel(TIM_CHANNEL_1, TIM_CHANNEL_2, left);
    set_channel(TIM_CHANNEL_3, TIM_CHANNEL_4, right);
    HAL_GPIO_WritePin(MOTORS_EEP_GPIO_Port, MOTORS_EEP_Pin, GPIO_PIN_SET);
    encoders_set_command(left, right, HAL_GetTick());
}

void motors_stop(void)
{
    HAL_GPIO_WritePin(MOTORS_EEP_GPIO_Port, MOTORS_EEP_Pin, GPIO_PIN_RESET);
    set_channel(TIM_CHANNEL_1, TIM_CHANNEL_2, 0);
    set_channel(TIM_CHANNEL_3, TIM_CHANNEL_4, 0);
    encoders_set_command(0, 0, HAL_GetTick());
}

bool motors_fault(void)
{
    /* В режиме сна выход nFAULT не показателен. */
    if (HAL_GPIO_ReadPin(MOTORS_EEP_GPIO_Port, MOTORS_EEP_Pin) == GPIO_PIN_RESET) {
        return false;
    }
    return HAL_GPIO_ReadPin(MOTORS_ULT_GPIO_Port, MOTORS_ULT_Pin) == GPIO_PIN_RESET;
}
