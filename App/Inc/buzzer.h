#ifndef BUZZER_H
#define BUZZER_H

#include <stdbool.h>

typedef enum {
    SOUND_SQUEAK,    /* «Пи-Пи» */
    SOUND_SURPRISED, /* удивился */
    SOUND_SCARED,    /* испугался */
    SOUND_HAPPY,     /* доволен */
    SOUND_COUNT
} sound_t;

/* Пассивный пьезодинамик на PA1 (TIM2_CH2, счётчик 1 МГц). Не блокирует. */
void buzzer_init(void);

/* Начать звук; текущий прерывается. */
void buzzer_play(sound_t sound);

bool buzzer_busy(void);

/* Вызывать из главного цикла: переключает ноты и паузы. */
void buzzer_update(void);

#endif
