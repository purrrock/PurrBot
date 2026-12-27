/* Модель шины с тремя VL53L0X: адреса, XSHUT, пропажа и пороги. */
#include <assert.h>
#include <stdio.h>

#include "log.h"
#include "tof.h"
#include "vl53l0x.h"

typedef struct {
    bool fitted, enabled, started;
    uint8_t addr;
    uint16_t mm;
    uint8_t status;
} chip_t;

static chip_t chip[TOF_COUNT];
static uint32_t now;

void log_printf(const char *fmt, ...) { (void)fmt; }
void vl_delay_ms(uint32_t ms) { (void)ms; }

static bool awake(int i)
{
    return chip[i].fitted && (i == TOF_CENTER || chip[i].enabled);
}

/* Датчик по адресу; два на одном адресе - ошибка проверяемой логики. */
static chip_t *at(uint8_t addr)
{
    chip_t *found = NULL;

    for (int i = 0; i < TOF_COUNT; i++) {
        if (awake(i) && chip[i].addr == addr) {
            assert(found == NULL);
            found = &chip[i];
        }
    }
    return found;
}

void vl_xshut(vl_xshut_t side, bool enable)
{
    int i = side == VL_XSHUT_LEFT ? TOF_LEFT : TOF_RIGHT;

    chip[i].enabled = enable;
    if (!enable) {
        chip[i].addr = 0x29;
        chip[i].started = false;
    }
}

bool vl_probe(uint8_t addr) { return at(addr) != NULL; }

bool vl_set_address(uint8_t addr, uint8_t new_addr)
{
    chip_t *c = at(addr);

    if (!c) return false;
    assert(at(new_addr) == NULL);
    c->addr = new_addr;
    return true;
}

bool vl_start(uint8_t addr)
{
    chip_t *c = at(addr);

    if (!c) return false;
    c->started = true;
    return true;
}

int vl_read(uint8_t addr, uint16_t *mm, uint8_t *status)
{
    chip_t *c = at(addr);

    if (!c) return -1;
    if (!c->started) return 0;
    *mm = c->mm;
    *status = c->status;
    return 1;
}

static void run(uint32_t ms)
{
    while (ms--) {
        tof_update(++now, true);
    }
}

static void power_on(void)
{
    for (int i = 0; i < TOF_COUNT; i++) {
        chip[i] = (chip_t){.fitted = true, .addr = 0x29, .mm = 1000, .status = 11};
    }
}

static void check_all(void)
{
    for (int i = 0; i < TOF_COUNT; i++) {
        assert(tof_present((tof_id_t)i));
    }
    assert(chip[TOF_LEFT].addr == 0x30 && chip[TOF_RIGHT].addr == 0x31
           && chip[TOF_CENTER].addr == 0x32);
}

int main(void)
{
    power_on();
    tof_init(now);
    run(10);
    check_all();

    /* Перезагрузка STM32 без снятия питания: центр уже на 0x32. */
    tof_init(now);
    run(10);
    check_all();

    /* Пороги: два измерения подряд, гистерезис, замедление. */
    assert(tof_obstacles() == 0 && tof_speed_percent() == 100);
    chip[TOF_CENTER].mm = 275;
    run(30);
    assert(tof_speed_percent() == 70 && tof_obstacles() == 0);
    chip[TOF_CENTER].mm = 100;
    run(10);
    assert(tof_obstacles() == 0); /* одно измерение - мало */
    run(20);
    assert(tof_obstacles() == 2 && tof_speed_percent() == 40);
    chip[TOF_CENTER].mm = 170;
    run(50);
    assert(tof_obstacles() == 2); /* гистерезис */
    chip[TOF_CENTER].mm = 8190;
    chip[TOF_CENTER].status = 4;
    run(30);
    assert(tof_obstacles() == 0 && tof_mm(TOF_CENTER) == -1);

    /* Центральный сбросился по питанию и вернулся на 0x29. */
    chip[TOF_CENTER] = (chip_t){.fitted = true, .addr = 0x29, .mm = 1000, .status = 11};
    run(TOF_STALE_MS + 2 * TOF_RETRY_MS);
    check_all();

    /* Просадка питания: сбросились все сразу. */
    for (int i = 0; i < TOF_COUNT; i++) {
        chip[i].addr = 0x29;
        chip[i].started = false;
        chip[i].fitted = false;
    }
    run(TOF_STALE_MS + 20);
    assert(!tof_present(TOF_LEFT) && !tof_present(TOF_CENTER));
    for (int i = 0; i < TOF_COUNT; i++) {
        chip[i].fitted = true;
    }
    run(2 * TOF_RETRY_MS);
    check_all();

    /* Без центрального боковые работают; без датчиков ход не запрещён. */
    power_on();
    chip[TOF_CENTER].fitted = false;
    tof_init(now);
    run(10);
    assert(tof_present(TOF_LEFT) && tof_present(TOF_RIGHT) && !tof_present(TOF_CENTER));
    chip[TOF_LEFT].fitted = chip[TOF_RIGHT].fitted = false;
    run(TOF_STALE_MS + 20);
    assert(tof_obstacles() == 0 && tof_speed_percent() == 100);

    puts("tof: OK");
    return 0;
}
