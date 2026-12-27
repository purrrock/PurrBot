/* Адреса, опрос и пороги трёх VL53L0X. Регистры - в vl53l0x.c. */
#include "tof.h"

#include "log.h"
#include "vl53l0x.h"

#define ADDR_DEFAULT 0x29u

typedef struct {
    bool present;
    bool blocked;
    uint8_t confirm;
    int mm; /* -1 - пусто */
    uint32_t fresh_ms;
} sensor_t;

static const uint8_t address[TOF_COUNT] = {
    [TOF_LEFT] = 0x30, [TOF_CENTER] = 0x32, [TOF_RIGHT] = 0x31};
static const char *const names[TOF_COUNT] = {"L", "C", "R"};

static sensor_t sensor[TOF_COUNT];
static uint32_t poll_ms, setup_ms;
static int next_setup;

static void forget(tof_id_t id)
{
    sensor[id] = (sensor_t){.mm = -1};
}

static vl_xshut_t xshut(tof_id_t id)
{
    return id == TOF_LEFT ? VL_XSHUT_LEFT : VL_XSHUT_RIGHT;
}

void tof_init(uint32_t now_ms)
{
    vl_xshut(VL_XSHUT_LEFT, false);
    vl_xshut(VL_XSHUT_RIGHT, false);
    for (int i = 0; i < TOF_COUNT; i++) {
        forget((tof_id_t)i);
    }
    poll_ms = now_ms;
    setup_ms = now_ms - TOF_RETRY_MS; /* первая попытка сразу */
    next_setup = 0;
}

/*
 * У центрального нет XSHUT, а на 0x29 после сброса просыпается любой. Поэтому
 * центральный уводим с 0x29 раньше, чем будим боковой: иначе оба получат
 * один адрес. Вызывать, когда боковые на 0x29 держатся в сбросе.
 */
static bool move_center_away(void)
{
    if (!vl_probe(ADDR_DEFAULT)) {
        return true;
    }
    forget(TOF_CENTER); /* был на 0x29 - значит, после сброса */
    return vl_set_address(ADDR_DEFAULT, address[TOF_CENTER]);
}

static void hold_missing_sides(void)
{
    if (!sensor[TOF_LEFT].present) {
        vl_xshut(VL_XSHUT_LEFT, false);
    }
    if (!sensor[TOF_RIGHT].present) {
        vl_xshut(VL_XSHUT_RIGHT, false);
    }
}

static bool setup(tof_id_t id)
{
    uint8_t addr = address[id];

    hold_missing_sides();
    vl_delay_ms(1);
    if (!move_center_away()) {
        return false;
    }
    if (id == TOF_CENTER) {
        return vl_probe(addr) && vl_start(addr);
    }
    vl_xshut(xshut(id), true);
    vl_delay_ms(5); /* загрузка датчика - до 1,2 мс */
    if (vl_probe(ADDR_DEFAULT) && vl_set_address(ADDR_DEFAULT, addr)
        && vl_start(addr)) {
        return true;
    }
    vl_xshut(xshut(id), false);
    return false;
}

static void lose(tof_id_t id)
{
    log_printf("tof %s: lost\r\n", names[id]);
    forget(id);
    if (id != TOF_CENTER) {
        vl_xshut(xshut(id), false);
    }
}

static void measure(tof_id_t id, uint16_t raw, uint8_t status, uint32_t now_ms)
{
    sensor_t *s = &sensor[id];
    /* 11 - измерено уверенно; 8 и 10 - слишком близко. */
    bool object = (status == 11u || status == 8u || status == 10u)
                  && raw < TOF_FAR_MM;
    bool near = object && raw < TOF_STOP_MM;
    bool clear = !object || raw > TOF_CLEAR_MM;

    s->fresh_ms = now_ms;
    s->mm = object ? (int)raw : -1;
    if (s->blocked ? clear : near) {
        if (++s->confirm >= TOF_CONFIRM) {
            s->blocked = !s->blocked;
            s->confirm = 0;
            log_printf("tof %s: %s %d mm\r\n", names[id],
                       s->blocked ? "obstacle" : "clear", s->mm);
        }
    } else {
        s->confirm = 0;
    }
}

static void poll(uint32_t now_ms)
{
    for (int i = 0; i < TOF_COUNT; i++) {
        uint16_t raw = 0;
        uint8_t status = 0;

        if (!sensor[i].present) {
            continue;
        }
        int got = vl_read(address[i], &raw, &status);

        if (got > 0) {
            measure((tof_id_t)i, raw, status, now_ms);
        } else if (now_ms - sensor[i].fresh_ms >= TOF_STALE_MS) {
            lose((tof_id_t)i);
        }
    }
}

void tof_update(uint32_t now_ms, bool may_setup)
{
    if (now_ms - poll_ms >= TOF_POLL_MS) {
        poll_ms = now_ms;
        poll(now_ms);
    }
    if (!may_setup) {
        return;
    }
    /* Первый обход - подряд по проходам цикла, повторы - раз в TOF_RETRY_MS. */
    if (next_setup >= TOF_COUNT) {
        if (now_ms - setup_ms < TOF_RETRY_MS) {
            return;
        }
        next_setup = 0;
    }
    /* Центральный первым: он освобождает 0x29. */
    static const tof_id_t order[TOF_COUNT] = {TOF_CENTER, TOF_LEFT, TOF_RIGHT};
    tof_id_t id = order[next_setup++];

    setup_ms = now_ms;
    if (!sensor[id].present && setup(id)) {
        sensor[id].present = true;
        sensor[id].fresh_ms = now_ms;
        log_printf("tof %s: ok, addr 0x%02X\r\n", names[id], address[id]);
    }
}

bool tof_present(tof_id_t id)
{
    return sensor[id].present;
}

int tof_mm(tof_id_t id)
{
    return sensor[id].present ? sensor[id].mm : -1;
}

unsigned tof_obstacles(void)
{
    unsigned bits = 0;

    for (int i = 0; i < TOF_COUNT; i++) {
        if (sensor[i].present && sensor[i].blocked) {
            bits |= 1u << i;
        }
    }
    return bits;
}

int tof_speed_percent(void)
{
    int nearest = TOF_SLOW_MM;

    for (int i = 0; i < TOF_COUNT; i++) {
        int mm = tof_mm((tof_id_t)i);

        if (mm >= 0 && mm < nearest) {
            nearest = mm;
        }
    }
    if (nearest < TOF_STOP_MM) {
        nearest = TOF_STOP_MM;
    }
    int percent = TOF_MIN_PERCENT + (100 - TOF_MIN_PERCENT)
                  * (nearest - TOF_STOP_MM) / (TOF_SLOW_MM - TOF_STOP_MM);

    return percent / 10 * 10; /* ступенями: не дёргать моторы из-за шума */
}
