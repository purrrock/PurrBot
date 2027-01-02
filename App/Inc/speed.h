#ifndef SPEED_H
#define SPEED_H

#include <stdbool.h>
#include <stdint.h>

#include "encoders.h"

/*
 * ПИД скорости, по контуру на колесо. Команда -1000..1000 задаёт скорость:
 * 1000 = SPEED_MAX_PPS импульсов/с. Выход = команда (прямая связь) + поправка
 * не больше ±SPEED_CORR_MAX. Пока нет свежих импульсов - только прямая связь.
 */

/*
 * Измерить на железе (Docs/Bringup.md): около 85 % скорости более слабого
 * колеса при команде 1000 с разрешённым пределом ШИМ, чтобы был запас.
 * 40 - предварительная оценка (около 41 см/с: диск 20 прорезей, колесо 65 мм).
 */
#ifndef SPEED_MAX_PPS
#define SPEED_MAX_PPS      40
#endif

/* Коэффициенты в сотых долях: 60 = 0,6. Ki - за секунду. */
#ifndef SPEED_KP
#define SPEED_KP           60
#endif
#ifndef SPEED_KI
#define SPEED_KI           150
#endif
#ifndef SPEED_KD
#define SPEED_KD           0     /* один датчик и мало прорезей: D шумит */
#endif

#define SPEED_PERIOD_MS    20u
#define SPEED_SETTLE_MS    150u  /* после старта и реверса датчику не верим */
#define SPEED_CORR_MAX     300   /* отказ датчика добавит не больше этого */

void speed_reset(void);

/* Новая команда. Смена направления или стоп сбрасывают контур. */
void speed_set_target(encoder_id_t id, int16_t target, uint32_t now_ms);

/*
 * Раз в SPEED_PERIOD_MS. count - счётчик импульсов, period_us - интервал
 * между двумя последними, edge_ms - время последнего.
 */
void speed_update(encoder_id_t id, uint32_t count, uint32_t period_us,
                  uint32_t edge_ms, uint32_t now_ms);

int16_t speed_output(encoder_id_t id);   /* что подать на мотор */
int16_t speed_measured(encoder_id_t id); /* в единицах команды, без знака */

#endif
