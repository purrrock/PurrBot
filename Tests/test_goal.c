/*
 * Тесты команд-целей вместе с настоящим safety.c:
 * gcc -Wall -Wextra -ITests -IApp/Inc Tests/test_goal.c App/Src/goal.c App/Src/safety.c -o test_goal
 */
#include <assert.h>
#include <stdio.h>

#include "battery.h"
#include "buzzer.h"
#include "encoders.h"
#include "goal.h"
#include "imu.h"
#include "inputs.h"
#include "log.h"
#include "motors.h"
#include "safety.h"
#include "tof.h"

static uint32_t tick;
static bool in[IN_COUNT];
static int left, right, limit = 70;
static int32_t yaw;
static bool calibrated = true, stalled, wheels_stuck;
static uint32_t pulses[ENC_COUNT], fraction[ENC_COUNT];

uint32_t HAL_GetTick(void) { return tick; }
bool inputs_active(input_t id) { return in[id]; }
void motors_set(int16_t l, int16_t r) { left = l; right = r; }
void motors_stop(void) { left = right = 0; }
bool motors_fault(void) { return false; }
void motors_set_limit(int percent) { limit = percent; }
int motors_limit(void) { return limit; }
void buzzer_play(sound_t sound) { (void)sound; }
void log_printf(const char *fmt, ...) { (void)fmt; }
bool encoders_stalled(uint32_t now_ms) { (void)now_ms; return stalled; }
uint32_t encoders_count(encoder_id_t id) { return pulses[id]; }
battery_level_t battery_level(void) { return BATT_OK; }
unsigned tof_obstacles(void) { return 0; }
int tof_speed_percent(void) { return 100; }
bool imu_calibrated(void) { return calibrated; }
int32_t imu_yaw_cdeg(void) { return yaw; }

/* Простая модель: команда 400 - 16 имп/с и около 80 град/с. */
static void run(uint32_t ms)
{
    while (ms--) {
        tick++;
        if (!wheels_stuck) {
            int v[ENC_COUNT] = {left, right};
            for (int i = 0; i < ENC_COUNT; i++) {
                fraction[i] += (uint32_t)(v[i] < 0 ? -v[i] : v[i]) * SPEED_MAX_PPS;
                pulses[i] += fraction[i] / 1000000u;
                fraction[i] %= 1000000u;
            }
        }
        if (tick % 10u == 0) yaw += (right - left) * 10 / 10;
        if (tick % 200u == 0) goal_heartbeat(tick);
        safety_update(0);
        goal_update(tick);
    }
}

int main(void)
{
    /* Поворот против часовой и по часовой. */
    goal_turn(1, 90, true, tick);
    assert(goal_status() == GOAL_RUNNING && left < 0 && right > 0);
    run(3000);
    assert(goal_status() == GOAL_DONE && goal_done() >= 84 && goal_done() <= 96);
    assert(left == 0 && !safety_moving());

    /* Повтор того же id ничего не запускает. */
    goal_turn(1, 90, true, tick);
    assert(!safety_moving());
    goal_turn(2, -45, true, tick);
    assert(left > 0 && right < 0);
    run(3000);
    assert(goal_status() == GOAL_DONE && goal_done() <= -39 && goal_done() >= -51);

    /* Проезд: 30 см вперёд и назад. */
    goal_move(3, 30, 0, true, tick);
    assert(left > 0 && right == left);
    run(6000);
    assert(goal_status() == GOAL_DONE && goal_done() >= 28 && goal_done() <= 32);
    goal_move(4, -20, 10, true, tick);
    assert(left < 0 && right == left);
    run(6000);
    assert(goal_status() == GOAL_DONE && goal_done() <= -18 && goal_done() >= -22);

    /* Назад вслепую далеко нельзя, в том числе "до препятствия". */
    goal_move(20, -9999, 0, true, tick);
    assert(goal_status() == GOAL_REJECTED && !safety_moving() && goal_done() == 0);
    goal_move(21, -(GOAL_BACK_MAX_CM + 1), 0, true, tick);
    assert(goal_status() == GOAL_REJECTED && !safety_moving());
    goal_move(22, -GOAL_BACK_MAX_CM, 0, true, tick);
    assert(goal_status() == GOAL_RUNNING && left < 0);
    goal_cancel();

    /* До препятствия. */
    goal_move(5, 9999, 0, true, tick);
    run(2000);
    in[IN_IR_CENTER] = true;
    run(500);
    assert(goal_status() == GOAL_BLOCKED && left == 0 && goal_done() > 20);
    goal_move(6, 10, 0, true, tick);
    assert(goal_status() == GOAL_BLOCKED);
    in[IN_IR_CENTER] = false;

    /* Заклинило: safety или нет импульсов. */
    goal_move(7, 100, 0, true, tick);
    stalled = true;
    run(1);
    stalled = false;
    run(500);
    assert(goal_status() == GOAL_STALL);
    wheels_stuck = true;
    goal_move(8, -100, 0, true, tick);
    run(2000);
    assert(goal_status() == GOAL_STALL && left == 0);
    wheels_stuck = false;

    /* Без гироскопа не поворачиваем. */
    calibrated = false;
    goal_turn(9, 90, true, tick);
    assert(goal_status() == GOAL_NO_SENSOR && left == 0);
    calibrated = true;

    /* Отмена, более приоритетный источник, молчание "мозга". */
    goal_turn(10, 360, true, tick);
    goal_cancel();
    assert(goal_status() == GOAL_CANCELLED && left == 0);
    goal_move(11, 100, 0, true, tick);
    assert(safety_drive(SRC_TERMINAL, -100, -100));
    run(500);
    assert(goal_status() == GOAL_CANCELLED && safety_source() == SRC_TERMINAL);
    safety_stop("test");
    goal_move(12, 500, 0, true, tick);
    for (int i = 0; i < 1500; i++) { /* пульса нет */
        tick++;
        if (i % 60 == 0) {
            pulses[0]++;
        }
        goal_update(tick);
    }
    assert(goal_status() == GOAL_CANCELLED && left == 0);

    puts("goal: OK");
    return 0;
}
