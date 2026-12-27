#include "battery.h"

#include "log.h"

static uint16_t mv;
static battery_level_t level = BATT_UNKNOWN;
static uint8_t low_n, warn_n, ok_n, absent_n;
static bool reported_absent;
static uint32_t last_log_ms;

static const char *const level_name[] = {
    [BATT_UNKNOWN] = "not measured",
    [BATT_OK] = "ok",
    [BATT_WARN] = "low warning",
    [BATT_LOW] = "LOW",
};

uint16_t battery_mv_from_raw(uint16_t raw)
{
    uint32_t top = BATTERY_R_TOP_KOHM + BATTERY_R_BOT_KOHM;
    uint32_t value;

    if (raw > BATTERY_ADC_MAX) {
        raw = BATTERY_ADC_MAX;
    }
    /* 64 бита: в CAL_NUM/DEN подставляют милливольты, в 32 бита не влезает. */
    value = (uint32_t)((uint64_t)raw * BATTERY_VREF_MV * top * BATTERY_CAL_NUM
            / ((uint64_t)BATTERY_ADC_MAX * BATTERY_R_BOT_KOHM * BATTERY_CAL_DEN));
    return value > 65535u ? 65535u : (uint16_t)value;
}

void battery_reset(void)
{
    mv = 0;
    level = BATT_UNKNOWN;
    low_n = warn_n = ok_n = absent_n = 0;
    reported_absent = false;
    last_log_ms = 0;
}

static void show(uint32_t now_ms)
{
    last_log_ms = now_ms;
    if (level == BATT_UNKNOWN) {
        log_printf("battery: not measured\r\n");
    } else {
        log_printf("battery %u mV %s\r\n", mv, level_name[level]);
    }
}

static void become(battery_level_t next, uint32_t now_ms)
{
    if (level == next) {
        return;
    }
    level = next;
    show(now_ms);
}

void battery_on_sample(uint16_t raw, uint32_t now_ms)
{
    uint16_t sample = battery_mv_from_raw(raw);

    /* LOW не снимается «пропажей» батареи: ниже 5 В это тоже разряд. */
    if (sample < BATTERY_PRESENT_MV && level != BATT_LOW) {
        low_n = warn_n = ok_n = 0;
        if (++absent_n < BATTERY_CONFIRM) {
            return;
        }
        mv = 0;
        if (level != BATT_UNKNOWN) {
            become(BATT_UNKNOWN, now_ms);
        } else if (!reported_absent) {
            reported_absent = true;
            show(now_ms);
        }
        return;
    }

    absent_n = 0;
    reported_absent = false;
    mv = sample;

    if (sample <= BATTERY_STOP_MV) {
        warn_n = ok_n = 0;
        if (++low_n >= BATTERY_LOW_CONFIRM) {
            become(BATT_LOW, now_ms);
        }
    } else if (level == BATT_LOW) {
        /* Между стопом и 7,0 В остаёмся севшими: иначе моторы включатся снова. */
        low_n = warn_n = 0;
        if (sample < BATTERY_RECOVER_MV) {
            ok_n = 0;
        } else if (++ok_n >= BATTERY_CONFIRM) {
            become(BATT_OK, now_ms);
        }
    } else if (sample <= BATTERY_WARN_MV) {
        low_n = ok_n = 0;
        if (++warn_n >= BATTERY_CONFIRM) {
            become(BATT_WARN, now_ms);
        }
    } else if (level == BATT_WARN && sample < BATTERY_RECOVER_MV) {
        low_n = warn_n = ok_n = 0;
    } else {
        low_n = warn_n = 0;
        if (++ok_n >= BATTERY_CONFIRM) {
            become(BATT_OK, now_ms);
        }
    }

    if (level != BATT_UNKNOWN && (uint32_t)(now_ms - last_log_ms) >= 30000u) {
        show(now_ms);
    }
}

uint16_t battery_mv(void)
{
    return mv;
}

battery_level_t battery_level(void)
{
    return level;
}

bool battery_off_request(void)
{
    return level == BATT_LOW;
}

#ifndef BATTERY_NO_HAL
#include "adc.h"

void battery_init(void)
{
    battery_reset();
    if (!BATTERY_SENSE) {
        log_printf("battery: sense off (BATTERY_SENSE=0)\r\n");
        return;
    }
    /* У F103 без калибровки отсчёт заметно врёт. */
    if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK) {
        log_printf("battery: adc calibration failed\r\n");
    }
}

void battery_poll(uint32_t now_ms)
{
    static uint32_t last;
    static bool primed;

    if (!BATTERY_SENSE) {
        return;
    }
    if (primed && (uint32_t)(now_ms - last) < BATTERY_SAMPLE_MS) {
        return;
    }
    primed = true;
    last = now_ms;
    if (HAL_ADC_Start(&hadc1) != HAL_OK) {
        return;
    }
    if (HAL_ADC_PollForConversion(&hadc1, 2) == HAL_OK) {
        battery_on_sample((uint16_t)HAL_ADC_GetValue(&hadc1), now_ms);
    }
    (void)HAL_ADC_Stop(&hadc1);
}
#endif
