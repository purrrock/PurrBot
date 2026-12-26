#ifndef TAIL_H
#define TAIL_H

/*
 * Хвост: сервопривод на PA8 (TIM1_CH1, счётчик 1 МГц, период 20 мс).
 * От моторов и safety не зависит: бампер и пульт его не перебивают.
 */
#define TAIL_STILL 0 /* замереть */
#define TAIL_WAG   1 /* плавно вилять */
#define TAIL_FLICK 2 /* короткие рывки с паузами */

/* Без новой команды хвост замирает. */
#define TAIL_TIMEOUT_MS 500u

void tail_init(void);
void tail_set(int mode);  /* повторять чаще TAIL_TIMEOUT_MS */
void tail_off(void);      /* сразу снять импульсы */
void tail_update(void);   /* из главного цикла */

#endif
