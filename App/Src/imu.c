/* Курс и положение робота по отсчётам MPU-6050. Без HAL. */
#include "imu.h"

#include <stdlib.h>

#define G            IMU_ACCEL_1G
#define DPS(x)       ((x) * IMU_GYRO_X10 / 10) /* град/с -> LSB */

/* Калибровка: столько отсчётов подряд без движения. */
#define CAL_SAMPLES  100
#define CAL_SPREAD   DPS(3)  /* размах каждой оси гироскопа */
#define CAL_MAX_BIAS DPS(25) /* по даташиту ноль уходит до +-20 град/с */

/* Пороги подобраны на глаз, проверить на полу. */
#define LIFT_ACCEL   (G / 4)   /* вертикаль отличается от 1 g на 0,25 g */
#define LIFT_RATE    DPS(60)   /* крен или тангаж */
#define LIFT_MS      80u
#define TILT_MS      100u
#define REST_ACCEL   (G * 15 / 100)
#define REST_RATE    DPS(10)
#define REST_MS      2000u
#define MAX_STEP_MS  100u      /* дольше - пропуск, не интегрируем */

static bool started;
static uint32_t last_ms;
static int32_t ax_f, ay_f, az_f; /* сглаженное ускорение */
static int32_t one_g = G;        /* показания az на ровном полу */

static int cal_count;
static int32_t cal_sum[3], cal_az;
static int16_t cal_min[3], cal_max[3];
static bool calibrated;
static int32_t bias[3];          /* LSB * CAL_SAMPLES */

static int64_t yaw;              /* LSB * CAL_SAMPLES * мс */
static imu_posture_t posture;
static uint32_t lift_ms, tilt_ms, rest_ms;

static int16_t word(const uint8_t *p)
{
    return (int16_t)(uint16_t)((p[0] << 8) | p[1]);
}

void imu_decode(const uint8_t frame[IMU_FRAME_SIZE], imu_sample_t *s)
{
    s->ax = word(&frame[0]);
    s->ay = word(&frame[2]);
    s->az = word(&frame[4]);
    s->gx = word(&frame[8]);
    s->gy = word(&frame[10]);
    s->gz = word(&frame[12]);
}

void imu_reset(void)
{
    started = false;
    calibrated = false;
    cal_count = 0;
    one_g = G;
    bias[0] = bias[1] = bias[2] = 0;
    yaw = 0;
    posture = IMU_LEVEL;
    lift_ms = tilt_ms = rest_ms = 0;
}

/* Квадрат косинуса угла к вертикали не меньше num/den, и Z смотрит вверх. */
static bool within(int num, int den)
{
    int64_t z2 = (int64_t)az_f * az_f;
    int64_t all = (int64_t)ax_f * ax_f + (int64_t)ay_f * ay_f + z2;

    return az_f > 0 && z2 * den >= all * num;
}

static void calibrate(const imu_sample_t *s, int32_t az)
{
    const int16_t g[3] = {s->gx, s->gy, s->gz};
    bool still = true;

    for (int i = 0; i < 3; i++) {
        if (cal_count == 0) {
            cal_sum[i] = 0;
            cal_min[i] = cal_max[i] = g[i];
        }
        if (g[i] < cal_min[i]) cal_min[i] = g[i];
        if (g[i] > cal_max[i]) cal_max[i] = g[i];
        if (cal_max[i] - cal_min[i] > CAL_SPREAD || abs(g[i]) > CAL_MAX_BIAS) {
            still = false;
        }
    }
    if (!still) {
        cal_count = 0; /* шевельнули - заново */
        return;
    }
    if (cal_count == 0) cal_az = 0;
    for (int i = 0; i < 3; i++) cal_sum[i] += g[i];
    cal_az += az;
    if (++cal_count < CAL_SAMPLES) {
        return;
    }
    for (int i = 0; i < 3; i++) bias[i] = cal_sum[i];
    /* Смещение акселерометра учитываем, только если стоим на колёсах. */
    int32_t mean = cal_az / CAL_SAMPLES;
    if (abs(mean - G) <= G * 15 / 100) one_g = mean;
    calibrated = true;
}

/* Копит время, пока условие выполняется. true - набралось limit. */
static bool held(uint32_t *ms, bool condition, uint32_t dt, uint32_t limit)
{
    if (!condition) {
        *ms = 0;
    } else if (*ms < limit) {
        *ms += dt;
    }
    return *ms >= limit;
}

void imu_update(const imu_sample_t *s, uint32_t now_ms)
{
    int32_t az = IMU_UP_SIGN * s->az;
    uint32_t dt = started ? now_ms - last_ms : 0;

    last_ms = now_ms;
    if (dt > MAX_STEP_MS) {
        dt = 0;
        cal_count = 0;
    }
    if (!started) {
        started = true;
        ax_f = s->ax;
        ay_f = s->ay;
        az_f = az;
    } else {
        ax_f += (s->ax - ax_f) / 4;
        ay_f += (s->ay - ay_f) / 4;
        az_f += (az - az_f) / 4;
    }

    if (!calibrated) {
        calibrate(s, az);
    } else {
        yaw += (int64_t)(IMU_UP_SIGN * (s->gz * CAL_SAMPLES - bias[2])) * dt;
    }

    int32_t rate_x = abs(s->gx - bias[0] / CAL_SAMPLES);
    int32_t rate_y = abs(s->gy - bias[1] / CAL_SAMPLES);
    int32_t rate_z = abs(s->gz - bias[2] / CAL_SAMPLES);

    bool tilted = !within(3, 4); /* 30 градусов */
    bool moved = abs(az_f - one_g) > LIFT_ACCEL
                 || rate_x > LIFT_RATE || rate_y > LIFT_RATE;
    bool tilt_long = held(&tilt_ms, tilted, dt, TILT_MS);
    bool move_long = held(&lift_ms, moved, dt, LIFT_MS);

    if (tilt_long) {
        posture = az_f < -G / 2 ? IMU_FLIPPED : IMU_TILTED;
    } else if (move_long && posture == IMU_LEVEL) {
        posture = IMU_LIFTED;
    }

    /* Отпускаем, только когда ровно и неподвижно достаточно долго. */
    bool rest = posture != IMU_LEVEL && calibrated
                && within(933, 1000) /* 15 градусов */
                && abs(az_f - one_g) < REST_ACCEL && rate_x < REST_RATE
                && rate_y < REST_RATE && rate_z < REST_RATE;
    if (held(&rest_ms, rest, dt, REST_MS)) {
        posture = IMU_LEVEL;
        rest_ms = 0;
    }
}

bool imu_calibrated(void)
{
    return calibrated;
}

imu_posture_t imu_posture(void)
{
    return posture;
}

int32_t imu_yaw_cdeg(void)
{
    /* yaw * 100 / (65,5 LSB * CAL_SAMPLES * 1000 мс) */
    return (int32_t)(yaw / (IMU_GYRO_X10 * CAL_SAMPLES));
}

void imu_yaw_zero(void)
{
    yaw = 0;
}

int32_t imu_heading_cdeg(void)
{
    int32_t a = imu_yaw_cdeg() % 36000;

    if (a > 18000) a -= 36000;
    if (a <= -18000) a += 36000;
    return a;
}
