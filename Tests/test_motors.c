/*
 * Рампа разгона в App/Src/motors.c:
 * gcc -Wall -Wextra -ITests/motors -IApp/Inc Tests/test_motors.c App/Src/motors.c App/Src/speed.c -o test_motors
 */
#include <assert.h>
#include <stdio.h>

#include "encoders.h"
#include "log.h"
#include "motors.h"
#include "motors/tim.h" /* рядом лежит другой tim.h, для хвоста */

TIM_HandleTypeDef htim3;
static uint32_t tick;
static GPIO_PinState eep;

uint32_t HAL_GetTick(void) { return tick; }
GPIO_PinState HAL_GPIO_ReadPin(int port, int pin) { (void)port; (void)pin; return eep; }
void HAL_GPIO_WritePin(int port, int pin, GPIO_PinState s) { (void)port; (void)pin; eep = s; }
void log_printf(const char *fmt, ...) { (void)fmt; }
void encoders_set_command(int16_t l, int16_t r, uint32_t now) { (void)l; (void)r; (void)now; }
void encoders_sample(encoder_id_t id, uint32_t *p, uint32_t *per, uint32_t *edge)
{
    (void)id;
    *p = *per = *edge = 0;
}

/* Скважность левого мотора со знаком, в тиках таймера (полная - 3600 * 70 %). */
static int left(void)
{
    return (int)htim3.compare[0] - (int)htim3.compare[1];
}

static void run(uint32_t ms)
{
    while (ms--) {
        tick++;
        motors_update(tick);
    }
}

int main(void)
{
    const int full = 2520;

    motors_init();
    tick = 5000; /* долго стояли: первого скачка быть не должно */
    motors_set(1000, 1000);
    assert(left() == 0);
    run(10);
    assert(left() > 0 && left() < full / 10);
    run(MOTORS_RAMP_MS / 2 - 10);
    assert(left() > full * 4 / 10 && left() < full * 6 / 10);
    motors_set(1000, 1000); /* повтор команды не сбивает рампу */
    run(MOTORS_RAMP_MS / 2);
    assert(left() == full);

    /* Реверс проходит через ноль без скачка. */
    motors_set(-1000, -1000);
    int prev = left();
    for (int i = 0; i < 2 * MOTORS_RAMP_MS; i++) {
        run(1);
        assert(prev - left() >= 0 && prev - left() <= full / 10);
        prev = left();
    }
    assert(left() == -full);

    /* Стоп мгновенный, следующий старт снова с нуля. */
    motors_stop();
    assert(left() == 0 && eep == GPIO_PIN_RESET);
    motors_set(1000, 1000);
    assert(left() == 0);
    run(MOTORS_RAMP_MS + 10);
    assert(left() == full);

    puts("motors: ok");
    return 0;
}
