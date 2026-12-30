#ifndef MOTORS_H
#define MOTORS_H

#include <stdbool.h>
#include <stdint.h>

#define MOTORS_MAX 1000 /* 100 % разрешённой мощности */

/* 1 - регулировать скорость по энкодерам сразу после старта (см. speed.h). */
#ifndef MOTORS_CLOSED_LOOP
#define MOTORS_CLOSED_LOOP 0
#endif

/*
 * Плавный разгон: за сколько мс команда меняется на MOTORS_MAX (реверс на
 * полном ходу - вдвое дольше). 0 - без рампы. motors_stop() всегда мгновенный.
 */
#ifndef MOTORS_RAMP_MS
#define MOTORS_RAMP_MS 250
#endif

void motors_init(void);

/* -MOTORS_MAX..MOTORS_MAX, знак задаёт направление, 0 — выбег. */
/* Моторы выходят на команду по рампе в motors_update(). */
void motors_set(int16_t left, int16_t right);

/* Потолок ШИМ в процентах; действует со следующего motors_set(). */
void motors_set_limit(int percent);
int motors_limit(void);

/* Из главного цикла: шаг рампы и ПИД. */
void motors_update(uint32_t now_ms);

/* Команда терминала 'c'. Возвращает новое состояние. */
bool motors_toggle_closed_loop(void);

/* Остановить и усыпить драйвер. */
void motors_stop(void);

/* true, если DRV8833 сообщает об аварии (nFAULT = 0). */
bool motors_fault(void);

#endif
