/* Регулятор на модели двух моторов разной силы. */
#include <assert.h>
#include <stdio.h>

#include "speed.h"

typedef struct {
    double gain;  /* доля номинальной скорости при той же команде */
    double pps, phase;
    uint32_t count, period_us, edge_ms;
    double edge_time;
    bool dead;    /* датчик молчит */
} motor_t;

static uint32_t now;

static void run(motor_t m[2], uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t++) {
        now++;
        for (int i = 0; i < 2; i++) {
            int out = speed_output((encoder_id_t)i);
            double want = (out < 0 ? -out : out) * m[i].gain * SPEED_MAX_PPS / 1000.0;

            m[i].pps += (want - m[i].pps) / 80.0; /* инерция около 80 мс */
            m[i].phase += m[i].pps / 1000.0;
            if (m[i].phase >= 1.0) {
                m[i].phase -= 1.0;
                if (!m[i].dead) {
                    m[i].period_us = (uint32_t)((now - m[i].edge_time) * 1000);
                    m[i].edge_time = now;
                    m[i].edge_ms = now;
                    m[i].count++;
                }
            }
            if (now % SPEED_PERIOD_MS == 0) {
                speed_update((encoder_id_t)i, m[i].count, m[i].period_us,
                             m[i].edge_ms, now);
            }
        }
    }
}

static void target(int left, int right)
{
    speed_set_target(ENC_LEFT, (int16_t)left, now);
    speed_set_target(ENC_RIGHT, (int16_t)right, now);
}

static bool near(const motor_t *m, double command)
{
    double want = command * SPEED_MAX_PPS / 1000.0;

    return m->pps > want * 0.93 && m->pps < want * 1.07;
}

int main(void)
{
    motor_t m[2] = {{.gain = 1.25}, {.gain = 0.95}};

    speed_reset();
    target(600, 600);
    assert(speed_output(ENC_LEFT) == 600); /* старт - прямая связь */
    run(m, 3000);
    assert(near(&m[0], 600) && near(&m[1], 600));

    target(300, -300); /* реверс правого: контур сброшен */
    assert(speed_output(ENC_RIGHT) == -300);
    run(m, 4000);
    assert(near(&m[0], 300) && near(&m[1], 300));

    target(0, 0);
    assert(speed_output(ENC_LEFT) == 0 && speed_output(ENC_RIGHT) == 0);

    /* Датчик молчит с самого начала: команда как без регулятора. */
    motor_t broken[2] = {{.gain = 1.0, .dead = true}, {.gain = 1.0}};
    speed_reset();
    target(500, 500);
    run(broken, 2000);
    assert(speed_output(ENC_LEFT) == 500);

    /* Пропал на ходу: добавка ограничена. */
    broken[1].dead = true;
    run(broken, 3000);
    assert(speed_output(ENC_RIGHT) <= 500 + SPEED_CORR_MAX);

    /* Заклинило при полной команде: выход не выше 1000, знак сохраняется. */
    motor_t stuck[2] = {{.gain = 1.0}, {.gain = 1.0}};
    speed_reset();
    target(-1000, -1000);
    run(stuck, 1000);
    stuck[0].gain = 0;
    run(stuck, 3000);
    assert(speed_output(ENC_LEFT) == -1000);

    puts("speed: OK");
    return 0;
}
