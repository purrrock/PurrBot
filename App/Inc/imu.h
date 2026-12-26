#ifndef IMU_H
#define IMU_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Обработка отсчётов MPU-6050: ноль гироскопа, курс, "подняли / перевернули".
 * Без HAL и без шины. Модуль ставится горизонтально, чипом вверх;
 * поворот в плоскости пола значения не имеет.
 */
#define IMU_ACCEL_1G    16384 /* LSB на 1 g при диапазоне +-2 g */
#define IMU_GYRO_X10    655   /* LSB на 10 град/с при +-500 град/с */
#define IMU_FRAME_SIZE  14u   /* регистры 0x3B..0x48 */

/* Чип вверх: 1. Чип вниз (модуль приклеен снизу платформы): -1. */
#ifndef IMU_UP_SIGN
#define IMU_UP_SIGN 1
#endif

typedef struct {
    int16_t ax, ay, az;
    int16_t gx, gy, gz;
} imu_sample_t;

typedef enum {
    IMU_LEVEL,   /* стоит на колёсах */
    IMU_LIFTED,  /* подняли, уронили, схватили */
    IMU_TILTED,  /* наклон больше 30 градусов */
    IMU_FLIPPED, /* вверх ногами */
} imu_posture_t;

/* Разобрать кадр датчика: старший байт первым, температура пропускается. */
void imu_decode(const uint8_t frame[IMU_FRAME_SIZE], imu_sample_t *s);

/* Забыть всё, включая калибровку и курс. */
void imu_reset(void);

/* Очередной отсчёт, примерно раз в 10 мс. */
void imu_update(const imu_sample_t *s, uint32_t now_ms);

bool imu_calibrated(void);
imu_posture_t imu_posture(void);

/*
 * Курс в сотых долях градуса с конца калибровки, против часовой стрелки
 * (вид сверху) - плюс. Не заворачивается: два оборота - это 72000.
 */
int32_t imu_yaw_cdeg(void);
void imu_yaw_zero(void);

/* То же, свёрнутое в -17999..18000, для телеметрии. */
int32_t imu_heading_cdeg(void);

#endif
