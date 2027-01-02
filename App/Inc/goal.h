#ifndef GOAL_H
#define GOAL_H

#include <stdbool.h>
#include <stdint.h>

#include "speed.h"

/*
 * Команды-цели: повернуть на угол (гироскоп), проехать расстояние
 * (энкодеры). Моторами управляет safety, как при обычной езде "мозга".
 */

#ifndef GOAL_WHEEL_MM
#define GOAL_WHEEL_MM   65
#endif
#ifndef GOAL_SLOTS
#define GOAL_SLOTS      20
#endif
#define GOAL_UM_PER_PULSE (GOAL_WHEEL_MM * 3142 / GOAL_SLOTS)
/* Скорость при команде 1000 с контуром скорости (speed.h). */
#define GOAL_MAX_MM_S   (SPEED_MAX_PPS * GOAL_UM_PER_PULSE / 1000)

#define GOAL_DEFAULT_CM_S 15
#define GOAL_MIN_CMD      300  /* ниже моторы могут не тронуться */
#define GOAL_TURN_CMD     400
#define GOAL_TURN_SLOW    300  /* последние GOAL_SLOW_CDEG */
#define GOAL_SLOW_CDEG    2500
/* Выбег: стоп чуть раньше цели. Подобрать на железе. */
#ifndef GOAL_TURN_LEAD_CDEG
#define GOAL_TURN_LEAD_CDEG 500
#endif
#ifndef GOAL_MOVE_LEAD_MM
#define GOAL_MOVE_LEAD_MM   10
#endif
#define GOAL_SETTLE_MS    300u  /* ждём выбег, потом сообщаем итог */
#define GOAL_LINK_MS      1000u /* цель "мозга" без пульса H дольше - стоп */
#define GOAL_NO_PULSE_MS  1500u
#define GOAL_MAX_MS       30000u
/* Сзади датчиков нет: дальше назад (и "до препятствия") не едем. */
#define GOAL_BACK_MAX_CM  100

typedef enum {
    GOAL_NONE,
    GOAL_RUNNING,
    GOAL_DONE,
    GOAL_BLOCKED,   /* препятствие или бампер */
    GOAL_STALL,     /* заклинило или нет импульсов */
    GOAL_CANCELLED, /* другая команда, пульт, подняли, пропал "мозг" */
    GOAL_TIMEOUT,
    GOAL_NO_SENSOR, /* поворот без откалиброванного MPU-6050 */
    GOAL_REJECTED,  /* недопустимая команда: назад дальше GOAL_BACK_MAX_CM */
} goal_status_t;

/* deg: плюс - против часовой; 0 - отменить текущую цель. */
void goal_turn(uint8_t id, int deg, bool from_brain, uint32_t now);
/* cm: минус - назад; cm_s: 0 - по умолчанию. */
void goal_move(uint8_t id, int cm, int cm_s, bool from_brain, uint32_t now);
void goal_heartbeat(uint32_t now);
void goal_cancel(void); /* остановить, если цель выполняется */
void goal_update(uint32_t now);

bool goal_active(void);
uint8_t goal_id(void);
goal_status_t goal_status(void);
int goal_done(void); /* градусы или сантиметры, со знаком */

#endif
