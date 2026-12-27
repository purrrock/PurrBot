#include "speed.h"

typedef struct {
    int16_t target;
    int32_t integ;     /* поправка от I, в 1/100000 единицы команды */
    int32_t corr;
    int32_t meas;
    uint32_t since_ms; /* начало движения в эту сторону */
    uint32_t last_ms;
    uint32_t base;     /* счётчик импульсов после SETTLE */
    bool settled;
    bool valid;        /* meas получена */
} wheel_t;

static wheel_t wheel[ENC_COUNT];

static int sign(int v)
{
    return (v > 0) - (v < 0);
}

static int32_t clamp(int32_t v, int32_t low, int32_t high)
{
    return v < low ? low : (v > high ? high : v);
}

void speed_reset(void)
{
    for (int i = 0; i < ENC_COUNT; i++) {
        wheel[i] = (wheel_t){0};
    }
}

void speed_set_target(encoder_id_t id, int16_t target, uint32_t now_ms)
{
    wheel_t *w = &wheel[id];

    if (sign(target) != sign(w->target)) {
        *w = (wheel_t){.since_ms = now_ms, .last_ms = now_ms};
    }
    w->target = target;
}

void speed_update(encoder_id_t id, uint32_t count, uint32_t period_us,
                  uint32_t edge_ms, uint32_t now_ms)
{
    wheel_t *w = &wheel[id];
    uint32_t dt = now_ms - w->last_ms;

    w->last_ms = now_ms;
    if (w->target == 0 || now_ms - w->since_ms < SPEED_SETTLE_MS) {
        return;
    }
    if (!w->settled) {
        w->settled = true;
        w->base = count;
        return;
    }
    /* Два импульса: тогда интервал целиком лежит внутри этого движения. */
    if (!w->valid && count - w->base < 2u) {
        return;
    }

    /* Колесо тормозит: молчание дольше интервала - скорость уже меньше. */
    uint32_t age_ms = (int32_t)(now_ms - edge_ms) > 0 ? now_ms - edge_ms : 0u;
    uint32_t age_us = age_ms > 1000u ? 1000000u : age_ms * 1000u;
    uint32_t p = period_us > age_us ? period_us : age_us;

    p = (uint32_t)clamp((int32_t)(p > 1000000u ? 1000000u : p),
                        ENCODER_MIN_US, 1000000);
    int32_t raw = (int32_t)(1000000000u / (p * (uint32_t)SPEED_MAX_PPS));
    raw = clamp(raw, 0, 2000);

    int32_t prev = w->valid ? w->meas : raw;
    w->meas = w->valid ? (w->meas + raw) / 2 : raw;
    w->valid = true;

    int32_t base = w->target < 0 ? -(int32_t)w->target : w->target;
    int32_t err = base - w->meas;
    int32_t out = base + w->corr;

    /* Anti-windup: в насыщении интеграл в ту же сторону не копим. */
    if (!((out >= 1000 && err > 0) || (out <= 0 && err < 0))) {
        dt = dt > 100u ? 100u : dt;
        w->integ = clamp(w->integ + SPEED_KI * err * (int32_t)dt,
                         -SPEED_CORR_MAX * 100000, SPEED_CORR_MAX * 100000);
    }

    int32_t d = dt ? SPEED_KD * (prev - w->meas) * 10 / (int32_t)dt : 0;

    w->corr = clamp(SPEED_KP * err / 100 + w->integ / 100000 + d,
                    -SPEED_CORR_MAX, SPEED_CORR_MAX);
}

int16_t speed_output(encoder_id_t id)
{
    const wheel_t *w = &wheel[id];
    int s = sign(w->target);
    int32_t base = w->target * s;

    /* Поправка не меняет направление мотора. */
    return (int16_t)(s * clamp(base + w->corr, 0, 1000));
}

int16_t speed_measured(encoder_id_t id)
{
    return (int16_t)wheel[id].meas;
}
