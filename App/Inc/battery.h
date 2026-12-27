#ifndef BATTERY_H
#define BATTERY_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Делитель 100 кОм (к батарее) / 33 кОм (к GND) на PA4 (ADC1 IN4).
 * Калибровка после мультиметра: BATTERY_CAL_NUM / BATTERY_CAL_DEN.
 */

/*
 * 1 - только после пайки делителя. Без него PA4 висит в воздухе и может
 * показывать «севшую» батарею: робот встанет и попросит выключить Orange Pi.
 */
#ifndef BATTERY_SENSE
#define BATTERY_SENSE       0
#endif

#define BATTERY_R_TOP_KOHM  100u
#define BATTERY_R_BOT_KOHM  33u
#define BATTERY_VREF_MV     3300u
#define BATTERY_ADC_MAX     4095u
#define BATTERY_CAL_NUM     1u
#define BATTERY_CAL_DEN     1u

#define BATTERY_PRESENT_MV  5000u /* ниже — батарея не подключена */
#define BATTERY_WARN_MV     6800u /* предупреждение */
#define BATTERY_STOP_MV     6400u /* стоп и off_req */
#define BATTERY_RECOVER_MV  7000u /* снова ехать только отсюда */
#define BATTERY_CONFIRM     3u    /* подрядных отсчётов */
/*
 * Для LOW отсчётов больше (3 с): просадка от моторов не должна выключать
 * Orange Pi, это необратимо до перезапуска робота.
 */
#define BATTERY_LOW_CONFIRM 15u
#define BATTERY_SAMPLE_MS   200u

typedef enum {
    BATT_UNKNOWN = 0, /* не измеряется */
    BATT_OK,
    BATT_WARN,
    BATT_LOW,
} battery_level_t;

void battery_init(void);
void battery_reset(void);
void battery_poll(uint32_t now_ms);

/* Для тестов без АЦП. */
uint16_t battery_mv_from_raw(uint16_t raw);
void battery_on_sample(uint16_t raw, uint32_t now_ms);

uint16_t battery_mv(void);
battery_level_t battery_level(void);
bool battery_off_request(void);

#endif
