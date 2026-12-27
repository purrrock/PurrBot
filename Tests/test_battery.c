/*
 * gcc -Wall -Wextra -Werror -DBATTERY_NO_HAL -IApp/Inc \
 *     Tests/test_battery.c App/Src/battery.c -o test_battery
 */
#include <assert.h>
#include <stdio.h>

#include "battery.h"
#include "log.h"

void log_printf(const char *fmt, ...) { (void)fmt; }

/* raw ≈ mV * 4095 * 33 / (3300 * 133) */
static uint16_t raw_for(uint16_t want_mv)
{
    return (uint16_t)((uint32_t)want_mv * 4095u * 33u / (3300u * 133u));
}

static void samples(uint16_t want_mv, int n, uint32_t *t)
{
    uint16_t r = raw_for(want_mv);

    while (n--) {
        battery_on_sample(r, *t);
        *t += 200;
    }
}

int main(void)
{
    uint32_t t = 0;

    assert(battery_mv_from_raw(0) == 0);
    /* ~7.4 V: raw около 2300 */
    assert(battery_mv_from_raw(raw_for(7400)) > 7300);
    assert(battery_mv_from_raw(raw_for(7400)) < 7500);

    battery_reset();
    samples(7400, 3, &t);
    assert(battery_level() == BATT_OK && !battery_off_request());

    samples(6600, 3, &t);
    assert(battery_level() == BATT_WARN && !battery_off_request());

    /* Короткая просадка (моторы) не считается разрядом. */
    samples(6300, BATTERY_LOW_CONFIRM - 1, &t);
    samples(6600, 1, &t);
    assert(battery_level() == BATT_WARN && !battery_off_request());

    samples(6300, BATTERY_LOW_CONFIRM, &t);
    assert(battery_level() == BATT_LOW && battery_off_request());

    /* До 7.0 В остаёмся LOW. */
    samples(6800, 5, &t);
    assert(battery_level() == BATT_LOW);

    /* Провал ниже 5 В не снимает LOW. */
    samples(4000, 5, &t);
    assert(battery_level() == BATT_LOW && battery_off_request());

    samples(7200, 3, &t);
    assert(battery_level() == BATT_OK && !battery_off_request());

    /* Плавающий вход / нет делителя. */
    samples(1000, 3, &t);
    assert(battery_level() == BATT_UNKNOWN && battery_mv() == 0);

    puts("battery: OK");
    return 0;
}
