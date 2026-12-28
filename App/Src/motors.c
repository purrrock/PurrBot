#include "motors.h"

#include "encoders.h"
#include "log.h"
#include "main.h"
#include "speed.h"
#include "tim.h"

/* Моторы 6 В, батарея до 8,4 В: по умолчанию не более 70 % ШИМ. */
static uint32_t limit_percent = 70u;
static bool closed_loop = MOTORS_CLOSED_LOOP;
static int16_t target[ENC_COUNT];
static uint32_t pid_last, pid_log;
static uint32_t wake_ms; /* когда драйвер разбужен */

/* DRV8833 после nSLEEP=1 просыпается до 1 мс, nFAULT в это время не смотрим. */
#define MOTORS_WAKE_MS 5u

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

static void write_pwm(void)
{
    int16_t left = closed_loop ? speed_output(ENC_LEFT) : target[ENC_LEFT];
    int16_t right = closed_loop ? speed_output(ENC_RIGHT) : target[ENC_RIGHT];

    set_channel(TIM_CHANNEL_1, TIM_CHANNEL_2, left);
    set_channel(TIM_CHANNEL_3, TIM_CHANNEL_4, right);
}

static void set_targets(int16_t left, int16_t right)
{
    uint32_t now = HAL_GetTick();

    target[ENC_LEFT] = left;
    target[ENC_RIGHT] = right;
    speed_set_target(ENC_LEFT, left, now);
    speed_set_target(ENC_RIGHT, right, now);
}

void motors_set(int16_t left, int16_t right)
{
    set_targets(left, right);
    write_pwm();
    if (HAL_GPIO_ReadPin(MOTORS_EEP_GPIO_Port, MOTORS_EEP_Pin) == GPIO_PIN_RESET) {
        wake_ms = HAL_GetTick();
        HAL_GPIO_WritePin(MOTORS_EEP_GPIO_Port, MOTORS_EEP_Pin, GPIO_PIN_SET);
    }
    encoders_set_command(left, right, HAL_GetTick());
}

void motors_stop(void)
{
    HAL_GPIO_WritePin(MOTORS_EEP_GPIO_Port, MOTORS_EEP_Pin, GPIO_PIN_RESET);
    set_targets(0, 0);
    write_pwm();
    encoders_set_command(0, 0, HAL_GetTick());
}

void motors_update(uint32_t now_ms)
{
    if (now_ms - pid_last < SPEED_PERIOD_MS) {
        return;
    }
    pid_last = now_ms;
    if (!closed_loop || (target[ENC_LEFT] == 0 && target[ENC_RIGHT] == 0)) {
        return;
    }
    for (int i = 0; i < ENC_COUNT; i++) {
        uint32_t pulses, period, edge;

        encoders_sample((encoder_id_t)i, &pulses, &period, &edge);
        speed_update((encoder_id_t)i, pulses, period, edge, now_ms);
    }
    write_pwm();
    if (now_ms - pid_log >= 500u) {
        pid_log = now_ms;
        log_printf("pid L %d/%d out=%d R %d/%d out=%d\r\n",
                   speed_measured(ENC_LEFT), target[ENC_LEFT],
                   speed_output(ENC_LEFT), speed_measured(ENC_RIGHT),
                   target[ENC_RIGHT], speed_output(ENC_RIGHT));
    }
}

bool motors_toggle_closed_loop(void)
{
    closed_loop = !closed_loop;
    /* Контур начинает заново, моторы не трогаем, если стоят. */
    int16_t left = target[ENC_LEFT], right = target[ENC_RIGHT];

    speed_reset();
    set_targets(left, right);
    if (left != 0 || right != 0) {
        write_pwm();
    }
    return closed_loop;
}

bool motors_fault(void)
{
    /* В режиме сна выход nFAULT не показателен. */
    if (HAL_GPIO_ReadPin(MOTORS_EEP_GPIO_Port, MOTORS_EEP_Pin) == GPIO_PIN_RESET) {
        return false;
    }
    if (HAL_GetTick() - wake_ms < MOTORS_WAKE_MS) {
        return false;
    }
    return HAL_GPIO_ReadPin(MOTORS_ULT_GPIO_Port, MOTORS_ULT_Pin) == GPIO_PIN_RESET;
}
