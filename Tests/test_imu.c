/*
 * Тесты App/Src/imu.c на компьютере:
 * gcc -Wall -Wextra -IApp/Inc Tests/test_imu.c App/Src/imu.c -o test_imu
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "imu.h"

#define G      IMU_ACCEL_1G
#define DPS(x) ((int16_t)((x) * IMU_GYRO_X10 / 10))
#define UP     (G * IMU_UP_SIGN)

static uint32_t tick;
static const imu_sample_t level = {0, 0, UP, 0, 0, 0};

static void feed(imu_sample_t s, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 10) {
        tick += 10;
        imu_update(&s, tick);
    }
}

/* Включили на полу: гироскоп с ненулевым нулём. */
static imu_sample_t boot(int16_t bx, int16_t by, int16_t bz)
{
    imu_sample_t s = level;

    s.gx = bx;
    s.gy = by;
    s.gz = bz;
    imu_reset();
    feed(s, 1200);
    assert(imu_calibrated() && imu_posture() == IMU_LEVEL);
    return s;
}

static void test_decode(void)
{
    const uint8_t frame[IMU_FRAME_SIZE] = {
        0x40, 0x00, 0xC0, 0x00, 0x00, 0x01, 0x12, 0x34,
        0xFF, 0xFF, 0x7F, 0xFF, 0x80, 0x00,
    };
    imu_sample_t s;

    imu_decode(frame, &s);
    assert(s.ax == 16384 && s.ay == -16384 && s.az == 1);
    assert(s.gx == -1 && s.gy == 32767 && s.gz == -32768);
}

static void test_yaw(void)
{
    imu_sample_t s = boot(DPS(3), DPS(-2), DPS(5));

    /* Стоим минуту: компенсированный ноль не уводит курс. */
    feed(s, 60000);
    assert(imu_yaw_cdeg() == 0);

    /* 90 град/с одну секунду против часовой, потом обратно два раза. */
    imu_sample_t turn = s;
    turn.gz = (int16_t)(s.gz + DPS(90) * IMU_UP_SIGN);
    feed(turn, 1000);
    assert(abs(imu_yaw_cdeg() - 9000) <= 10);
    turn.gz = (int16_t)(s.gz - DPS(90) * IMU_UP_SIGN);
    feed(turn, 2000);
    assert(abs(imu_yaw_cdeg() + 9000) <= 10);
    assert(imu_posture() == IMU_LEVEL); /* разворот - не подъём */

    /* Без заворота на 360. */
    imu_yaw_zero();
    turn.gz = (int16_t)(s.gz + DPS(180) * IMU_UP_SIGN);
    feed(turn, 4000);
    assert(abs(imu_yaw_cdeg() - 72000) <= 50);

    /* Для телеметрии - в пределах полуоборота. */
    assert(abs(imu_heading_cdeg()) <= 50);
    imu_yaw_zero();
    turn.gz = (int16_t)(s.gz + DPS(90) * IMU_UP_SIGN);
    feed(turn, 3000);
    assert(abs(imu_heading_cdeg() + 9000) <= 10);

    /* Пропуск в опросе не добавляет угол. */
    int32_t before = imu_yaw_cdeg();
    tick += 5000;
    feed(turn, 10);
    assert(imu_yaw_cdeg() == before);
}

static void test_calibration(void)
{
    imu_sample_t s = level;

    /* Пока крутят в руках, калибровки нет. */
    imu_reset();
    for (int i = 0; i < 300; i++) {
        s.gz = (i / 10) % 2 ? DPS(8) : DPS(-8);
        feed(s, 10);
    }
    assert(!imu_calibrated() && imu_yaw_cdeg() == 0);

    /* Ровное вращение быстрее возможного нуля - тоже не калибровка. */
    s.gz = DPS(40);
    feed(s, 3000);
    assert(!imu_calibrated());

    feed(level, 1100);
    assert(imu_calibrated());
}

static void test_lift(void)
{
    imu_sample_t s = boot(0, 0, 0);
    imu_sample_t up = s;

    /* Рывок вверх. */
    up.az = (int16_t)((G + G / 2) * IMU_UP_SIGN);
    feed(up, 200);
    assert(imu_posture() == IMU_LIFTED);

    /* Держат ровно, но рука дрожит: не отпускаем. */
    for (int i = 0; i < 100; i++) {
        imu_sample_t hand = s;
        hand.gx = (i / 25) % 2 ? DPS(15) : DPS(-15);
        feed(hand, 10);
    }
    assert(imu_posture() == IMU_LIFTED);

    /* Поставили: меньше 2 с мало, дальше отпускаем. */
    feed(s, 1500);
    assert(imu_posture() == IMU_LIFTED);
    feed(s, 1000);
    assert(imu_posture() == IMU_LEVEL);

    /* Падение. */
    up.az = 0;
    feed(up, 200);
    assert(imu_posture() != IMU_LEVEL);
}

static void test_noise(void)
{
    imu_sample_t s = boot(0, 0, 0);

    /* Тряска на ковре и короткие удары бампером. */
    for (int i = 0; i < 500; i++) {
        imu_sample_t n = s;
        n.az = (int16_t)((G + (i % 2 ? G * 2 / 5 : -G * 2 / 5)) * IMU_UP_SIGN);
        feed(n, 10);
    }
    assert(imu_posture() == IMU_LEVEL);
    imu_sample_t hit = s;
    hit.ax = 32000;
    feed(hit, 40);
    feed(s, 500);
    assert(imu_posture() == IMU_LEVEL);

    /* Коврик под углом 10 градусов. */
    s.ax = 2845;
    s.az = (int16_t)(16135 * IMU_UP_SIGN);
    feed(s, 3000);
    assert(imu_posture() == IMU_LEVEL);
}

static void test_tilt_flip(void)
{
    imu_sample_t s = boot(0, 0, 0);
    imu_sample_t t = s;

    t.ay = 11585; /* 45 градусов */
    t.az = (int16_t)(11585 * IMU_UP_SIGN);
    feed(t, 400);
    assert(imu_posture() == IMU_TILTED);

    imu_sample_t f = s;
    f.az = (int16_t)-UP;
    feed(f, 3000);
    assert(imu_posture() == IMU_FLIPPED);
    feed(s, 2600);
    assert(imu_posture() == IMU_LEVEL);

    /* Включили вверх ногами: стоп сразу, смещение g не запоминаем. */
    imu_reset();
    feed(f, 1500);
    assert(imu_calibrated() && imu_posture() == IMU_FLIPPED);
    feed(s, 2600);
    assert(imu_posture() == IMU_LEVEL);
}

int main(void)
{
    test_decode();
    test_yaw();
    test_calibration();
    test_lift();
    test_noise();
    test_tilt_flip();
    puts("imu: all tests passed");
    return 0;
}
