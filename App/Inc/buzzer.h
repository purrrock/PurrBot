#ifndef BUZZER_H
#define BUZZER_H

/* Пассивный пьезодинамик на PA1 (TIM2_CH2, счётчик 1 МГц). Не блокирует. */
void buzzer_init(void);

/* Начать «Пи-Пи». */
void buzzer_squeak(void);

/* Вызывать из главного цикла: переключает ноты и паузы. */
void buzzer_update(void);

#endif
