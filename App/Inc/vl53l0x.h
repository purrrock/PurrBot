#ifndef VL53L0X_H
#define VL53L0X_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Доступ к VL53L0X по I2C2 и к выводам XSHUT. Адреса 7-битные.
 * Логика трёх датчиков - в tof.c; в тестах эти функции подменяются.
 */
typedef enum { VL_XSHUT_LEFT, VL_XSHUT_RIGHT } vl_xshut_t;

void vl_xshut(vl_xshut_t side, bool enable); /* false - держать в сбросе */
void vl_delay_ms(uint32_t ms);
bool vl_probe(uint8_t addr);
bool vl_set_address(uint8_t addr, uint8_t new_addr);
bool vl_start(uint8_t addr); /* настройка и непрерывное измерение */

/*
 * 1 - новое измерение (status - код ST, 11 = уверенное), 0 - ещё не готово,
 * -1 - ошибка шины.
 */
int vl_read(uint8_t addr, uint16_t *mm, uint8_t *status);

#endif
