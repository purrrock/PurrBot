#include "encoders.h"

#include <stddef.h>

#include "log.h"

static volatile uint32_t count[ENC_COUNT]; /* пишет прерывание */
static uint32_t snap[ENC_COUNT];
static uint32_t last_us[ENC_COUNT];
static volatile uint32_t period_us[ENC_COUNT]; /* между двумя последними */
static volatile uint32_t edge_ms[ENC_COUNT];   /* не трогается командами */
/* Последний импульс или старт движения: от этой отметки ждём следующий. */
static volatile uint32_t last_pulse_ms[ENC_COUNT];
static int16_t cmd[ENC_COUNT];
static int16_t speed[ENC_COUNT];
static bool pulsed[ENC_COUNT];
static volatile bool heard;
static uint32_t window_ms;
static uint32_t last_log_ms;
static bool log_quiet = true;

static int mag(int16_t value)
{
    return value < 0 ? -(int)value : (int)value;
}

void encoders_reset(uint32_t now_ms)
{
    for (int i = 0; i < ENC_COUNT; i++) {
        count[i] = snap[i] = last_us[i] = last_pulse_ms[i] = 0;
        period_us[i] = edge_ms[i] = 0;
        cmd[i] = speed[i] = 0;
        pulsed[i] = false;
    }
    heard = false;
    window_ms = last_log_ms = now_ms;
    log_quiet = true;
}

void encoders_on_edge(encoder_id_t id, uint32_t now_us, uint32_t now_ms)
{
    if ((unsigned)id >= ENC_COUNT) {
        return;
    }
    if (pulsed[id] && (uint32_t)(now_us - last_us[id]) < ENCODER_MIN_US) {
        return;
    }
    if (pulsed[id]) {
        period_us[id] = now_us - last_us[id];
    }
    edge_ms[id] = now_ms;
    pulsed[id] = true;
    heard = true;
    last_us[id] = now_us;
    last_pulse_ms[id] = now_ms;
    count[id]++;
}

void encoders_set_command(int16_t left, int16_t right, uint32_t now_ms)
{
    int16_t next[ENC_COUNT] = {left, right};

    for (int i = 0; i < ENC_COUNT; i++) {
        bool was = mag(cmd[i]) >= ENCODER_STALL_CMD;
        bool on = mag(next[i]) >= ENCODER_STALL_CMD;

        /* Новое движение отсчитывает заклинивание от этой команды. */
        if (on && !was) {
            last_pulse_ms[i] = now_ms;
        }
        cmd[i] = next[i];
    }
}

static void log_speed(uint32_t now_ms, bool changed)
{
    if (!changed) {
        log_quiet = true;
        return;
    }
    if (!log_quiet && (uint32_t)(now_ms - last_log_ms) < 500u) {
        return;
    }
    log_quiet = false;
    last_log_ms = now_ms;
    log_printf("enc L=%lu %+d/s R=%lu %+d/s\r\n",
               (unsigned long)count[ENC_LEFT], (int)speed[ENC_LEFT],
               (unsigned long)count[ENC_RIGHT], (int)speed[ENC_RIGHT]);
}

void encoders_update(uint32_t now_ms)
{
    if ((uint32_t)(now_ms - window_ms) < ENCODER_PERIOD_MS) {
        return;
    }
    uint32_t dt = now_ms - window_ms;
    bool changed = false;

    for (int i = 0; i < ENC_COUNT; i++) {
        uint32_t delta = count[i] - snap[i];
        int sign = cmd[i] > 0 ? 1 : (cmd[i] < 0 ? -1 : 0);
        uint32_t rate = delta * 1000u / dt;

        if (rate > 32767u) {
            rate = 32767u;
        }
        speed[i] = (int16_t)(sign * (int)rate);
        snap[i] = count[i];
        if (delta != 0u || speed[i] != 0) {
            changed = true;
        }
    }
    window_ms = now_ms;
    log_speed(now_ms, changed);
}

uint32_t encoders_count(encoder_id_t id)
{
    return (unsigned)id < ENC_COUNT ? count[id] : 0u;
}

int16_t encoders_speed(encoder_id_t id)
{
    return (unsigned)id < ENC_COUNT ? speed[id] : 0;
}

void encoders_sample(encoder_id_t id, uint32_t *pulses, uint32_t *period,
                     uint32_t *edge)
{
    /* Без запрета прерываний: перечитываем, если импульс пришёл посередине. */
    do {
        *pulses = count[id];
        *period = period_us[id];
        *edge = edge_ms[id];
    } while (*pulses != count[id]);
}

bool encoders_stalled(uint32_t now_ms)
{
    if (!heard) {
        return false;
    }
    for (int i = 0; i < ENC_COUNT; i++) {
        if (mag(cmd[i]) < ENCODER_STALL_CMD) {
            continue;
        }
        /*
         * Разность со знаком: импульс из прерывания может оказаться новее
         * now_ms, это не должно выглядеть как долгое молчание.
         */
        if ((int32_t)(now_ms - last_pulse_ms[i]) >= (int32_t)ENCODER_STALL_MS) {
            return true;
        }
    }
    return false;
}

#ifndef ENCODERS_NO_HAL
#include "main.h"

/*
 * Микросекунды из SysTick: клон Blue Pill не обязан иметь рабочий DWT.
 * Только для обработчика EXTI: приоритет SysTick ниже, поэтому перезагрузка
 * счётчика здесь остаётся «ожидающей» и uwTick не растёт.
 */
static uint32_t time_us(void)
{
    uint32_t ms = HAL_GetTick();
    uint32_t val = SysTick->VAL;

    if ((SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) != 0u) {
        ms++;
        val = SysTick->VAL;
    }
    uint32_t load = SysTick->LOAD + 1u;
    uint32_t us = (load - 1u - val) / (load / 1000u);

    return ms * 1000u + (us > 999u ? 999u : us);
}

void encoders_init(void)
{
    encoders_reset(HAL_GetTick());
    /*
     * CubeMX ставит EXTI приоритет 0. 5 — ниже USART; обработчик только считает.
     * Повторная генерация CubeMX это не ломает: приоритет ставится здесь.
     */
    HAL_NVIC_SetPriority(EXTI0_IRQn, 5, 0);
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(EXTI0_IRQn);
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    uint32_t us = time_us();
    uint32_t ms = HAL_GetTick();

    if (GPIO_Pin == L_WHEEL_SPD_Pin) {
        encoders_on_edge(ENC_LEFT, us, ms);
    } else if (GPIO_Pin == R_WHEEL_SPD_Pin) {
        encoders_on_edge(ENC_RIGHT, us, ms);
    }
}
#endif
