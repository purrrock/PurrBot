#ifndef INPUTS_H
#define INPUTS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    IN_BUMP_LEFT,
    IN_BUMP_RIGHT,
    IN_REMOTE_D0,
    IN_REMOTE_D1,
    IN_REMOTE_D2,
    IN_REMOTE_D3,
    IN_PIR,
    IN_IR_LEFT,
    IN_IR_CENTER,
    IN_IR_RIGHT,
    IN_COUNT
} input_t;

#define IN_BIT(id) (1u << (id))

/* Вызывать после MX_GPIO_Init(). */
void inputs_init(void);

/* Опросить входы. Возвращает биты IN_BIT() тех, что только что сработали. */
uint32_t inputs_update(void);

/* Текущее состояние после фильтра: true — нажато/есть сигнал. */
bool inputs_active(input_t id);

#endif
