#ifndef BRAIN_H
#define BRAIN_H

#include <stdbool.h>
#include <stdint.h>

/* Контроль пульса "мозга" (Orange Pi). Только состояния и время, без HAL. */
typedef enum {
    BRAIN_BOOT,     /* ждём первый H */
    BRAIN_OK,
    BRAIN_SILENT,   /* H пропали */
    BRAIN_RESTART,  /* питание снято на 5 с */
    BRAIN_FAILED,   /* перезапуски не помогли */
    BRAIN_SHUTDOWN, /* получен H,0, даём выключиться */
    BRAIN_OFF,      /* выключен по просьбе */
} brain_state_t;

void brain_init(uint32_t now);
void brain_heartbeat(uint8_t seq, int state, uint32_t now);
void brain_update(uint32_t now);
brain_state_t brain_state(void);
bool brain_powered(void); /* false - питание Orange Pi должно быть снято */

#endif
