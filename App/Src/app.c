/* Команды терминала и пульта, PIR, звуки. Моторами управляет safety. */
#include "app.h"

#include <stdbool.h>
#include <string.h>

#include "battery.h"
#include "buzzer.h"
#include "clock_fallback.h"
#include "encoders.h"
#include "goal.h"
#include "imu.h"
#include "inputs.h"
#include "iwdg.h"
#include "link.h"
#include "log.h"
#include "main.h"
#include "motors.h"
#include "mpu6050.h"
#include "safety.h"
#include "tail.h"
#include "tim.h"
#include "tof.h"

#define HEARTBEAT_MS       500u
#define SPEED_STEP         100
/* Автописк (включает m): пауза между писками, случайная из этого диапазона. */
#define SQUEAK_MIN_MS      15000u
#define SQUEAK_MAX_MS      45000u
/* SR602 не слушаем после включения и сразу после остановки. */
#define PIR_WARMUP_MS      10000u
#define PIR_QUIET_MS       5000u
#define IMU_PERIOD_MS      10u
#define IMU_RETRY_MS       2000u
#define IMU_MAX_ERRORS     5

static int remote_left, remote_right;
static uint32_t last_blink;
static bool auto_squeak; /* после старта выключен: не будить кота */
static uint32_t last_squeak;
static uint32_t squeak_delay = 2000u; /* первый писк сразу после включения */
static uint32_t rnd;
static bool imu_present;
static int imu_errors;
static uint32_t imu_last;
static uint8_t terminal_goal = 200; /* номера целей из терминала */

static void imu_start(void)
{
    static uint8_t unknown; /* о чужом чипе пишем один раз */
    uint8_t who;

    imu_present = mpu6050_init(&who);
    imu_errors = 0;
    if (imu_present) {
        imu_reset();
        log_printf("imu: WHO_AM_I=0x%02X ok, keep still\r\n", who);
    } else if (who != 0 && who != MPU6050_WHO_AM_I && who != unknown) {
        unknown = who;
        log_printf("imu: WHO_AM_I=0x%02X, expected 0x%02X\r\n", who,
                   MPU6050_WHO_AM_I);
    }
}

/*
 * Без датчика робот ездит как раньше (стол без MPU-6050). Если датчик
 * пропал на ходу - один раз стоп, потом запрет снимается.
 */
static void update_imu(void)
{
    static const char *const names[] = {"level", "lifted", "tilted", "flipped"};
    static imu_posture_t shown = IMU_LEVEL;
    static bool was_calibrated;
    uint32_t now = HAL_GetTick();
    imu_sample_t sample;

    if (now - imu_last < (imu_present ? IMU_PERIOD_MS : IMU_RETRY_MS)) {
        return;
    }
    imu_last = now;
    if (!imu_present) {
        imu_start(); /* молча, пока не ответит */
        shown = IMU_LEVEL;
        was_calibrated = false;
        return;
    }
    if (!mpu6050_read(&sample)) {
        if (++imu_errors >= IMU_MAX_ERRORS) {
            imu_present = false;
            imu_reset(); /* телеметрия не должна отдавать старое */
            log_printf("imu: lost\r\n");
            safety_stop("imu lost");
            safety_set_lifted(false, "");
        }
        return;
    }
    imu_errors = 0;
    imu_update(&sample, now);

    if (imu_calibrated() && !was_calibrated) {
        was_calibrated = true;
        log_printf("imu: calibrated\r\n");
    }
    imu_posture_t posture = imu_posture();
    if (posture != shown) {
        shown = posture;
        log_printf("imu: %s\r\n", names[posture]);
    }
    safety_set_lifted(posture != IMU_LEVEL, names[posture]);
}

static void print_imu(void)
{
    if (!imu_present) {
        log_printf("imu: absent\r\n");
        return;
    }
    int32_t yaw = imu_yaw_cdeg();
    long a = yaw < 0 ? -(long)yaw : (long)yaw;

    log_printf("imu: yaw=%s%ld.%02ld posture=%d cal=%d\r\n", yaw < 0 ? "-" : "",
               a / 100, a % 100, (int)imu_posture(), imu_calibrated() ? 1 : 0);
}

static void print_tof(void)
{
    static const char *const names[] = {"L", "C", "R"};

    for (int i = 0; i < TOF_COUNT; i++) {
        if (!tof_present((tof_id_t)i)) {
            log_printf("tof %s: absent\r\n", names[i]);
        } else {
            log_printf("tof %s: %d mm\r\n", names[i], tof_mm((tof_id_t)i));
        }
    }
}

/*
 * Движение кота (или человека) рядом. На ходу датчик видит движение самого
 * робота, поэтому реагируем только когда стоим.
 */
static void update_pir(uint32_t pressed)
{
    uint32_t now = HAL_GetTick();

    if (!(pressed & IN_BIT(IN_PIR))) {
        return;
    }
    if (safety_moving() || safety_reacting() || safety_lifted() || now < PIR_WARMUP_MS
        || now - safety_last_stop() < PIR_QUIET_MS) {
        log_printf("pir: ignored\r\n");
        return;
    }
    log_printf("pir: motion\r\n");
    if (!buzzer_busy()) {
        buzzer_play(SOUND_SURPRISED);
    }
}

/*
 * D2 — вперёд, D1 — назад, D3 — влево, D0 — вправо. Едем, пока держат.
 * Пульт передаёт только одну кнопку за раз, поворот — разворот на месте.
 */
static void update_remote(void)
{
    int left = 0, right = 0;

    if (inputs_active(IN_REMOTE_D2)) {
        left = 100;
        right = 100;
    } else if (inputs_active(IN_REMOTE_D1)) {
        left = -100;
        right = -100;
    } else if (inputs_active(IN_REMOTE_D3)) {
        left = -100;
        right = 100;
    } else if (inputs_active(IN_REMOTE_D0)) {
        left = 100;
        right = -100;
    }
    bool driving = safety_moving() && safety_source() == SRC_REMOTE;

    if (!inputs_active(IN_REMOTE_D0) && !inputs_active(IN_REMOTE_D1)
        && !inputs_active(IN_REMOTE_D2) && !inputs_active(IN_REMOTE_D3)) {
        safety_remote_released();
    }

    if (left == 0 && right == 0) {
        if (driving) {
            safety_stop("remote released");
        }
        return;
    }

    if (driving && left == remote_left && right == remote_right) {
        return;
    }
    if (safety_drive(SRC_REMOTE, left, right)) {
        remote_left = left;
        remote_right = right;
    }
}

/* xorshift32: простой генератор случайных чисел. */
static uint32_t random_next(void)
{
    rnd ^= rnd << 13;
    rnd ^= rnd >> 17;
    rnd ^= rnd << 5;
    return rnd;
}

static void handle_command(int c)
{
    if (c == '\r' || c == '\n') {
        return;
    }

    /* Эхо распознанной команды. */
    if (c == ' ') {
        log_printf("space Ok\r\n");
    } else if (c != '\0' && strchr("wsadqe+-vpm1234izctjlfbg", c) != NULL) {
        log_printf("%c Ok\r\n", c);
    }

    switch (c) {
    case 'w': safety_drive(SRC_TERMINAL, 100, 100); break;
    case 's': safety_drive(SRC_TERMINAL, -100, -100); break;
    case 'a': safety_drive(SRC_TERMINAL, -100, 100); break;
    case 'd': safety_drive(SRC_TERMINAL, 100, -100); break;
    case 'q': safety_drive(SRC_TERMINAL, 100, 0); break; /* только левый мотор */
    case 'e': safety_drive(SRC_TERMINAL, 0, 100); break; /* только правый мотор */
    /* Цели: поворот на 90, проезд 30 см, "до препятствия". */
    case 'j':
    case 'l':
        safety_hold_brain(false);
        goal_turn(++terminal_goal, c == 'j' ? 90 : -90, false, HAL_GetTick());
        break;
    case 'f':
    case 'b':
        safety_hold_brain(false);
        goal_move(++terminal_goal, c == 'f' ? 30 : -30, 0, false, HAL_GetTick());
        break;
    case 'g':
        safety_hold_brain(false);
        goal_move(++terminal_goal, 9999, 0, false, HAL_GetTick());
        break;
    case ' ':
        goal_cancel();
        safety_stop("command");
        safety_hold_brain(true);
        break;
    case '+': safety_change_speed(SPEED_STEP); break;
    case '-': safety_change_speed(-SPEED_STEP); break;
    case 'v': safety_toggle_limit(); break;
    case 'p':
    case '1': buzzer_play(SOUND_SQUEAK); break;
    case '2': buzzer_play(SOUND_SURPRISED); break;
    case '3': buzzer_play(SOUND_SCARED); break;
    case '4': buzzer_play(SOUND_HAPPY); break;
    case 'm':
        auto_squeak = !auto_squeak;
        log_printf("auto squeak %s\r\n", auto_squeak ? "on" : "off");
        break;
    case 'i': print_imu(); break;
    case 't': print_tof(); break;
    case 'c':
        log_printf("speed loop %s\r\n", motors_toggle_closed_loop() ? "on" : "off");
        break;
    case 'z':
        imu_yaw_zero();
        print_imu();
        break;
    default:
        log_printf("unknown command\r\n"
                   "w/s a/d q/e - move, space - stop, +/- - speed, "
                   "v - duty limit, p 1-4 - sounds, m - auto squeak, "
                   "i - imu, z - zero yaw, c - speed loop, t - tof, "
                   "j/l - turn 90, f/b - 30 cm, g - until obstacle\r\n");
        break;
    }
}

/*
 * PSC буферизован: без update event первый период пошёл бы со старым
 * значением. Вызывать до запуска таймера.
 */
static void set_tick_1us(TIM_HandleTypeDef *htim)
{
    __HAL_TIM_SET_PRESCALER(htim, SystemCoreClock / 1000000u - 1u);
    htim->Instance->EGR = TIM_EGR_UG;
    __HAL_TIM_CLEAR_FLAG(htim, TIM_FLAG_UPDATE); /* UG ставит UIF */
}

void app_init(void)
{
    __HAL_DBGMCU_FREEZE_IWDG(); /* не сбрасывать МК на точке останова */

    bool wdg_reset = __HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST);
    __HAL_RCC_CLEAR_RESET_FLAGS();

    /* TIM1 и TIM2 считают с шагом 1 мкс и на 72, и на 64 МГц (HSI). */
    set_tick_1us(&htim1);
    set_tick_1us(&htim2);

    encoders_init(); /* EXTI колёс, приоритет ниже UART */
    battery_init();
    motors_init();
    buzzer_init();
    tail_init();
    inputs_init();
    link_init();
    rnd = HAL_GetUIDw0() | 1u; /* у каждой платы свой ряд, не ноль */
    log_printf("\r\nPurrBot start%s\r\n", wdg_reset ? " (after watchdog reset)" : "");
    if (clock_hse_failed()) {
        log_printf("HSE failed, running on HSI 64 MHz\r\n");
    }
    tof_init(HAL_GetTick());
    imu_start();
    if (!imu_present) {
        log_printf("imu: not found\r\n");
    }
}

void app_loop(void)
{
    uint32_t now = HAL_GetTick();

    uint32_t pressed = inputs_update();

    int c = log_getc();
    if (c >= 0) {
        handle_command(c);
    }

    update_imu(); /* раньше команд движения этого прохода */
    tof_update(now, !safety_moving()); /* настройка датчика блокирует цикл */
    encoders_update(now);
    motors_update(now);
    battery_poll(now);
    {
        static battery_level_t batt_shown = BATT_UNKNOWN;
        battery_level_t batt = battery_level();
        if (batt != batt_shown) {
            if (batt == BATT_WARN) {
                buzzer_play(SOUND_SURPRISED);
            } else if (batt == BATT_LOW) {
                buzzer_play(SOUND_SCARED);
            }
            batt_shown = batt;
        }
    }
    safety_update(pressed);
    update_remote();
    link_update();
    goal_update(HAL_GetTick());
    tail_update();
    update_pir(pressed);

    if (auto_squeak && !buzzer_busy() && now - last_squeak >= squeak_delay) {
        last_squeak = now;
        squeak_delay = SQUEAK_MIN_MS + random_next() % (SQUEAK_MAX_MS - SQUEAK_MIN_MS);
        buzzer_play(SOUND_SQUEAK);
    }
    buzzer_update();

    if (now - last_blink >= HEARTBEAT_MS) {
        last_blink = now;
        HAL_GPIO_TogglePin(ONBOARD_LED_GPIO_Port, ONBOARD_LED_Pin);
    }

    HAL_IWDG_Refresh(&hiwdg);
}
