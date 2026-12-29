#ifndef ENCODERS_H
#define ENCODERS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Щелевые датчики на PA0 / PB6 (EXTI rising). Направление берётся из команды мотору.
 * Пока не было ни одного импульса, заклинивание не срабатывает — иначе
 * проверка моторов без дисков сама себя остановит.
 */

#define ENCODER_MIN_US    500u  /* короче — дребезг */
#define ENCODER_PERIOD_MS 100u  /* окно скорости */
#define ENCODER_STALL_MS  500u  /* молчание при команде → стоп */
#define ENCODER_STALL_CMD 200   /* |команда| от 20 % ШИМ */

typedef enum { ENC_LEFT = 0, ENC_RIGHT = 1, ENC_COUNT = 2 } encoder_id_t;

void encoders_init(void);
void encoders_reset(uint32_t now_ms);

/* Вызывать из motors_set / motors_stop: знак скорости и старт grace. */
void encoders_set_command(int16_t left, int16_t right, uint32_t now_ms);

void encoders_on_edge(encoder_id_t id, uint32_t now_us, uint32_t now_ms);
void encoders_update(uint32_t now_ms);

uint32_t encoders_count(encoder_id_t id);
int16_t encoders_speed(encoder_id_t id); /* импульсов/с со знаком команды */
bool encoders_stalled(uint32_t now_ms);

/* Согласованный снимок для регулятора скорости. */
void encoders_sample(encoder_id_t id, uint32_t *pulses, uint32_t *period,
                     uint32_t *edge);

#endif
