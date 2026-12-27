#ifndef MPU6050_H
#define MPU6050_H

#include <stdbool.h>
#include <stdint.h>

#include "imu.h"

#define MPU6050_WHO_AM_I 0x68u

/* Тонкая обёртка над I2C2. Вся математика - в imu.c. */

/*
 * Проверить WHO_AM_I и настроить датчик. who - что прочитано (0, если нет
 * ответа); у настоящего MPU-6050 это 0x68.
 */
bool mpu6050_init(uint8_t *who);

/* Прочитать один отсчёт. false - ошибка шины. */
bool mpu6050_read(imu_sample_t *s);

#endif
