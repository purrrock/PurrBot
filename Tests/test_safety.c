/*
 * Тесты App/Src/safety.c на компьютере:
 * gcc -Wall -Wextra -ITests -IApp/Inc Tests/test_safety.c App/Src/safety.c App/Src/tail.c -o test_safety
 */
#include <assert.h>
#include <stdio.h>

#include "battery.h"
#include "buzzer.h"
#include "encoders.h"
#include "inputs.h"
#include "log.h"
#include "main.h"
#include "motors.h"
#include "safety.h"
#include "tail.h"
#include "tim.h"
#include "tof.h"

TIM_HandleTypeDef htim1;
static uint32_t tick;
static bool in[IN_COUNT];
static int left, right, limit = 70;
static bool fault;

uint32_t HAL_GetTick(void) { return tick; }
bool inputs_active(input_t id) { return in[id]; }
void motors_set(int16_t l, int16_t r) { left = l; right = r; }
void motors_stop(void) { left = right = 0; }
bool motors_fault(void) { return fault; }
void motors_set_limit(int percent) { limit = percent; }
int motors_limit(void) { return limit; }
void buzzer_play(sound_t sound) { (void)sound; }
void log_printf(const char *fmt, ...) { (void)fmt; }
static bool stalled;
static battery_level_t battery = BATT_OK;
bool encoders_stalled(uint32_t now_ms) { (void)now_ms; return stalled; }
battery_level_t battery_level(void) { return battery; }
static unsigned tof_bits;
static int tof_percent = 100;
unsigned tof_obstacles(void) { return tof_bits; }
int tof_speed_percent(void) { return tof_percent; }

static void run(uint32_t ms)
{
    while (ms--) {
        tick++;
        safety_update(0);
    }
}

/*
 * Хвост виляет, пока приходят команды, что бы ни делали моторы.
 * Возвращает размах импульса за ms миллисекунд.
 */
static uint32_t wag(uint32_t ms)
{
    uint32_t lo = 100000u, hi = 0;

    tail_set(TAIL_WAG);

    while (ms--) {
        if (tick % 100u == 0) tail_set(TAIL_WAG);
        run(1);
        tail_update();
        if (htim1.compare < lo) lo = htim1.compare;
        if (htim1.compare > hi) hi = htim1.compare;
    }
    assert(lo >= 1000u && hi <= 2000u);
    return hi - lo;
}

static void test_tail(void)
{
    tail_init();
    assert(htim1.compare == 0);
    assert(wag(700) == 800);

    /* Пульт едет и останавливается. */
    safety_remote_released();
    assert(safety_drive(SRC_REMOTE, 100, 100));
    assert(wag(700) == 800);
    safety_stop("test");
    assert(wag(700) == 800);

    /* Вся реакция на удар. */
    in[IN_BUMP_LEFT] = true;
    safety_update(IN_BIT(IN_BUMP_LEFT));
    in[IN_BUMP_LEFT] = false;
    assert(safety_reacting() && wag(700) == 800);
    assert(wag(700) == 800);
    assert(!safety_reacting());

    /* Без команд: середина, потом импульсов нет. */
    for (int i = 0; i < 600; i++) { run(1); tail_update(); }
    assert(htim1.compare == 1500);
    for (int i = 0; i < 300; i++) { run(1); tail_update(); }
    assert(htim1.compare == 0);

    tail_set(TAIL_FLICK);
    tail_update();
    assert(htim1.compare == 1900);
    tail_off();
    assert(htim1.compare == 0);
}

static void test_lifted(void)
{
    run(2000);
    safety_stop("test");
    safety_remote_released();
    assert(safety_drive(SRC_REMOTE, 100, 100));
    safety_set_lifted(true, "lifted");
    assert(!safety_moving() && left == 0 && right == 0);

    /* Никто не может ехать, в том числе назад и на месте. */
    safety_remote_released();
    assert(!safety_drive(SRC_REMOTE, -100, -100));
    assert(!safety_drive(SRC_TERMINAL, -100, 100));
    assert(!safety_drive(SRC_BRAIN, 500, 500));

    /* Бампер в руках не запускает отъезд. */
    in[IN_BUMP_LEFT] = true;
    safety_update(IN_BIT(IN_BUMP_LEFT));
    in[IN_BUMP_LEFT] = false;
    run(2000);
    assert(!safety_reacting() && left == 0);

    /* Поставили: сами не поехали, пульт - только после отпускания. */
    safety_set_lifted(false, "level");
    assert(!safety_moving() && left == 0);
    assert(!safety_drive(SRC_REMOTE, 100, 100));
    safety_remote_released();
    assert(safety_drive(SRC_REMOTE, 100, 100));

    /* Подняли посреди реакции на удар. */
    in[IN_BUMP_RIGHT] = true;
    safety_update(IN_BIT(IN_BUMP_RIGHT));
    in[IN_BUMP_RIGHT] = false;
    safety_set_lifted(true, "lifted");
    run(2000);
    assert(!safety_reacting() && !safety_moving() && left == 0);
    safety_set_lifted(false, "level");
}

int main(void)
{
    /* Терминал: стоп через 1 с; смена скорости не продлевает команду. */
    assert(safety_drive(SRC_TERMINAL, 100, 100));
    assert(left == 600 && right == 600);
    run(900);
    safety_change_speed(100);
    assert(left == 700 && right == 700);
    run(100);
    assert(!safety_moving() && left == 0);

    /* Стоя смена скорости и потолка не запускает моторы. */
    safety_change_speed(-100);
    safety_toggle_limit();
    assert(limit == 100 && left == 0 && !safety_moving());
    safety_toggle_limit();
    assert(limit == 70);

    /* Пульт заблокирован, пока не отпустят кнопки; он выше терминала. */
    assert(!safety_drive(SRC_REMOTE, 100, 100));
    safety_remote_released();
    assert(safety_drive(SRC_REMOTE, 150, 50));
    assert(left == 900 && right == 300);
    assert(!safety_drive(SRC_TERMINAL, -100, -100));
    assert(left == 900);

    /* Залипшая кнопка: стоп через 5 с и повторно не стартуем. */
    run(5000);
    assert(!safety_moving());
    assert(!safety_drive(SRC_REMOTE, 150, 50));

    /* Бампер: пауза, назад, поворот от удара, стоп. */
    in[IN_BUMP_RIGHT] = true;
    safety_update(IN_BIT(IN_BUMP_RIGHT));
    assert(safety_reacting() && !safety_moving());
    assert(!safety_drive(SRC_TERMINAL, -100, -100));
    run(200);
    assert(left == -600 && right == -600);
    in[IN_BUMP_RIGHT] = false;
    run(500);
    assert(left == -600 && right == 600);
    run(400);
    assert(!safety_reacting() && !safety_moving());

    /* Бампер нажат: вперёд нельзя, назад можно. */
    in[IN_BUMP_LEFT] = true;
    assert(!safety_drive(SRC_TERMINAL, 100, 100));
    assert(safety_drive(SRC_TERMINAL, -100, -100));
    in[IN_BUMP_LEFT] = false;

    /* Авария драйвера. */
    fault = true;
    run(1);
    assert(!safety_moving() && safety_fault());

    fault = false;

    /* Orange Pi: полная шкала, ниже терминала и пульта, таймаут 500 мс. */
    assert(safety_drive(SRC_BRAIN, 1000, -250));
    assert(left == 1000 && right == -250 && !safety_fault());
    safety_change_speed(-100);
    assert(left == 1000 && right == -250 && !safety_fault());
    run(400);
    assert(safety_drive(SRC_BRAIN, 1000, -250));
    run(499);
    assert(safety_moving());
    run(1);
    assert(!safety_moving() && left == 0);
    assert(safety_drive(SRC_BRAIN, 300, 300));
    assert(safety_drive(SRC_TERMINAL, -100, -100));
    assert(!safety_drive(SRC_BRAIN, 300, 300));
    safety_stop("test");

    /* ИК: вперёд нельзя, назад и разворот можно. */
    assert(safety_drive(SRC_TERMINAL, 100, 100));
    in[IN_IR_LEFT] = true;
    run(1);
    assert(!safety_moving());
    assert(!safety_drive(SRC_TERMINAL, 100, 100));
    assert(safety_drive(SRC_TERMINAL, -100, 100));
    assert(safety_drive(SRC_TERMINAL, -100, -100));
    safety_stop("test");

    /* Отклонённая команда не оставляет прежнюю: назад, потом вперёд. */
    assert(safety_drive(SRC_TERMINAL, -100, -100));
    assert(!safety_drive(SRC_TERMINAL, 100, 100));
    assert(!safety_moving() && left == 0 && right == 0);
    /* Отказ низшему приоритету чужое движение не трогает. */
    assert(safety_drive(SRC_TERMINAL, -100, -100));
    assert(!safety_drive(SRC_BRAIN, 300, 300));
    assert(safety_moving());
    safety_stop("test");
    in[IN_IR_LEFT] = false;

    /* Пробел в терминале: "мозг" молчит, пока запрет не снимут. */
    safety_hold_brain(true);
    assert(safety_brain_held());
    assert(!safety_drive(SRC_BRAIN, 300, 300) && !safety_moving());
    safety_hold_brain(false);
    assert(safety_drive(SRC_BRAIN, 300, 300));
    safety_stop("test");
    safety_hold_brain(true);
    assert(safety_drive(SRC_TERMINAL, -100, -100));
    safety_stop("test");
    assert(safety_drive(SRC_BRAIN, 300, 300));
    safety_stop("test");

    /* Заклинивание: ту же команду "мозга" держим, другое направление можно. */
    assert(safety_drive(SRC_BRAIN, 500, 500));
    stalled = true;
    run(1);
    stalled = false;
    assert(!safety_moving() && left == 0 && right == 0);
    assert(safety_stalled());
    assert(!safety_drive(SRC_BRAIN, 400, 300) && !safety_moving());
    assert(safety_drive(SRC_BRAIN, -400, -400));
    assert(!safety_stalled());
    safety_stop("test");
    assert(safety_drive(SRC_BRAIN, 500, 500));
    stalled = true;
    run(1);
    stalled = false;
    run(4998);
    assert(!safety_drive(SRC_BRAIN, 500, 500));
    run(10);
    assert(safety_drive(SRC_BRAIN, 500, 500));
    safety_stop("test");

    /* Севшая батарея: никто не едет, бампер отъезд не запускает. */
    battery = BATT_LOW;
    assert(!safety_drive(SRC_TERMINAL, 100, 100));
    safety_update(IN_BIT(IN_BUMP_LEFT));
    assert(!safety_reacting() && !safety_moving());
    battery = BATT_OK;

    /* ToF: замедление только вперёд, близкое препятствие - стоп. */
    assert(safety_drive(SRC_BRAIN, 500, 500) && left == 500);
    tof_percent = 60;
    run(1);
    assert(left == 300 && right == 300);
    tof_percent = 100;
    run(1);
    assert(left == 500);
    tof_percent = 40;
    assert(safety_drive(SRC_BRAIN, -500, -500) && left == -500);
    safety_stop("test");
    assert(safety_drive(SRC_BRAIN, 500, 500) && left == 200);
    tof_bits = 2;
    run(1);
    assert(!safety_moving() && left == 0);
    assert(!safety_drive(SRC_BRAIN, 500, 500));
    assert(safety_drive(SRC_BRAIN, -400, 400));
    safety_stop("test");
    tof_bits = 0;
    tof_percent = 100;

    test_tail();
    test_lifted();
    puts("safety: OK");
    return 0;
}
