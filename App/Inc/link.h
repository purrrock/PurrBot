#ifndef LINK_H
#define LINK_H

/* Обмен с Orange Pi по USART1 и управление её питанием. */
void link_init(void);
void link_update(void); /* из главного цикла */

#endif
