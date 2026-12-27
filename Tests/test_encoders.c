/*
 * gcc -Wall -Wextra -Werror -DENCODERS_NO_HAL -IApp/Inc \
 *     Tests/test_encoders.c App/Src/encoders.c -o test_encoders
 */
#include <assert.h>
#include <stdio.h>

#include "encoders.h"
#include "log.h"

void log_printf(const char *fmt, ...) { (void)fmt; }

int main(void)
{
    encoders_reset(0);

    /* Дребезг: интервал < 500 мкс отбрасывается. */
    encoders_on_edge(ENC_LEFT, 1000, 1);
    encoders_on_edge(ENC_LEFT, 1200, 1);
    assert(encoders_count(ENC_LEFT) == 1);
    encoders_on_edge(ENC_LEFT, 1600, 1);
    assert(encoders_count(ENC_LEFT) == 2);

    /* Скорость за 100 мс, знак из команды. */
    encoders_set_command(500, -500, 100);
    for (int i = 0; i < 5; i++) {
        encoders_on_edge(ENC_LEFT, 2000u + (uint32_t)i * 1000u, 100 + (uint32_t)i * 10);
        encoders_on_edge(ENC_RIGHT, 3000u + (uint32_t)i * 1000u, 100 + (uint32_t)i * 10);
    }
    encoders_update(200);
    assert(encoders_speed(ENC_LEFT) > 0);
    assert(encoders_speed(ENC_RIGHT) < 0);

    /* Пока не было импульсов — stall не срабатывает. */
    encoders_reset(0);
    encoders_set_command(500, 500, 0);
    assert(!encoders_stalled(1000));

    /* После импульса и молчания 500 мс при команде — stall. */
    encoders_on_edge(ENC_LEFT, 100, 10);
    encoders_set_command(500, 0, 10);
    assert(!encoders_stalled(400));
    assert(encoders_stalled(520));

    /* Слабая команда не включает stall. */
    encoders_reset(0);
    encoders_on_edge(ENC_LEFT, 100, 0);
    encoders_set_command(100, 0, 0);
    assert(!encoders_stalled(1000));

    /* Новая команда даёт grace. */
    encoders_reset(0);
    encoders_on_edge(ENC_LEFT, 100, 0);
    encoders_set_command(500, 0, 0);
    assert(encoders_stalled(600));
    encoders_set_command(0, 0, 700);
    encoders_set_command(500, 0, 700);
    assert(!encoders_stalled(1000));
    assert(encoders_stalled(1210));

    /* Импульс новее переданного времени - это не заклинивание. */
    encoders_reset(0);
    encoders_set_command(500, 0, 0);
    encoders_on_edge(ENC_LEFT, 1000000, 1001);
    assert(!encoders_stalled(1000));

    puts("encoders: OK");
    return 0;
}
