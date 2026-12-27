#ifndef TOF_H
#define TOF_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Три VL53L0X спереди. Без датчика (или пока он не ответил) ход не
 * запрещается. Порядок совпадает с битами поля ir в телеметрии.
 */
typedef enum { TOF_LEFT, TOF_CENTER, TOF_RIGHT, TOF_COUNT } tof_id_t;

#define TOF_STOP_MM      150  /* ближе - вперёд нельзя */
#define TOF_CLEAR_MM     180  /* дальше - снова можно */
#define TOF_SLOW_MM      400  /* ближе - замедляемся */
#define TOF_MIN_PERCENT  40   /* скорость у самой границы стопа */
#define TOF_FAR_MM       2000 /* дальше или неуверенно - «пусто» */
#define TOF_CONFIRM      2    /* измерений подряд для стопа и снятия */

#define TOF_POLL_MS      10u
#define TOF_STALE_MS     300u  /* нет данных - датчик потерян */
#define TOF_RETRY_MS     2000u

void tof_init(uint32_t now_ms);

/*
 * may_setup - можно ли настраивать датчики: настройка занимает десятки мс,
 * поэтому только когда моторы стоят, и не больше одного датчика за вызов.
 */
void tof_update(uint32_t now_ms, bool may_setup);

bool tof_present(tof_id_t id);
int tof_mm(tof_id_t id);        /* -1: нет датчика или пусто */
unsigned tof_obstacles(void);   /* биты 1 левый, 2 центр, 4 правый */
int tof_speed_percent(void);    /* для движения вперёд: 40..100 */

#endif
