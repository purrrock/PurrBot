#ifndef SAFETY_H
#define SAFETY_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Единственное место, откуда управляют моторами.
 * Приоритет: подняли > авария драйвера и бампер > пульт > терминал > Orange Pi.
 */
typedef enum {
    SRC_BRAIN, /* Orange Pi */
    SRC_TERMINAL,
    SRC_REMOTE,
    SRC_BUMP, /* собственная реакция на удар */
} source_t;

/*
 * Движение. left/right — проценты от выбранной скорости со знаком
 * (100 — вся скорость). Для SRC_BRAIN это -1000..1000 от полной мощности.
 * false — команда отклонена. Если помешали бампер или препятствие, прежнее
 * движение тоже останавливается.
 */
bool safety_drive(source_t src, int left, int right);

/*
 * Робот поднят или перевёрнут: стоп и отказ всем источникам, пока не
 * вызовут с false. reason пишется в лог при остановке.
 */
void safety_set_lifted(bool on, const char *reason);
bool safety_lifted(void);

/* Остановить моторы и отменить реакцию на удар. */
void safety_stop(const char *reason);

/*
 * Не пускать команды Orange Pi: её поток M иначе сразу отменяет стоп из
 * терминала. Команда движения из терминала снимает запрет сама.
 */
void safety_hold_brain(bool on);
bool safety_brain_held(void);

/* Пульт после стопа или удара молчит, пока не отпустят все кнопки. */
void safety_remote_released(void);

/* Изменить скорость; сразу применяется к крутящимся моторам. */
void safety_change_speed(int delta);

/* Переключить потолок ШИМ: 70 % (батарея) / 100 % (стол, моторы от 5 В). */
void safety_toggle_limit(void);

/* Бампер, nFAULT и таймауты. pressed — результат inputs_update(). */
void safety_update(uint32_t pressed);

bool safety_moving(void);       /* моторы крутятся */
bool safety_fault(void);        /* был nFAULT, после него ещё не стартовали */
bool safety_stalled(void);      /* пауза после заклинивания при езде «мозга» */
bool safety_reacting(void);     /* идёт реакция на удар */
bool safety_blocked_ahead(void); /* бампер, ИК или ToF не пускают вперёд */
source_t safety_source(void);   /* кто управляет, если safety_moving() */
uint32_t safety_last_stop(void);

#endif
