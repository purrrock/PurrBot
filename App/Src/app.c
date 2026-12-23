/* Управление из терминала и с пульта, реакция на бампер и PIR, звуки. */
#include "app.h"

#include <stdbool.h>
#include <string.h>

#include "buzzer.h"
#include "inputs.h"
#include "iwdg.h"
#include "log.h"
#include "main.h"
#include "motors.h"

/* Без новых команд моторы останавливаются. */
#define COMMAND_TIMEOUT_MS 1000u
#define HEARTBEAT_MS       500u
#define SPEED_STEP         100
/* PurrBot сам пищит через случайное время из этого диапазона. */
#define SQUEAK_MIN_MS      15000u
#define SQUEAK_MAX_MS      45000u
/* Реакция на удар: замереть, отъехать, отвернуть. */
#define BUMP_PAUSE_MS      200u
#define BUMP_BACK_MS       500u
#define BUMP_TURN_MS       400u
/* SR602 не слушаем после включения и сразу после остановки. */
#define PIR_WARMUP_MS      10000u
#define PIR_QUIET_MS       5000u

static int16_t speed = 600;
static bool driving;
/* Кто сейчас управляет моторами. */
static enum { SRC_TERMINAL, SRC_REMOTE, SRC_BUMP } source;
static enum { BUMP_IDLE, BUMP_PAUSE, BUMP_BACK, BUMP_TURN } bump_phase;
static uint32_t bump_start;
static bool bump_left, bump_right;
/* После стопа или удара пульт ждёт, пока отпустят все кнопки. */
static bool remote_locked = true;
static int remote_left, remote_right;
static uint32_t last_command;
static uint32_t last_stop;
static uint32_t last_blink;
static bool muted;
static uint32_t last_squeak;
static uint32_t squeak_delay = 2000u; /* первый писк вскоре после старта */
static uint32_t rnd;

static void drive(int left_dir, int right_dir)
{
    motors_set((int16_t)(left_dir * speed), (int16_t)(right_dir * speed));
    driving = true;
    last_command = HAL_GetTick();
    log_printf("drive L=%d R=%d\r\n", left_dir * speed, right_dir * speed);
}

static void stop(const char *reason)
{
    motors_stop();
    if (driving) {
        last_stop = HAL_GetTick();
    }
    driving = false;
    bump_phase = BUMP_IDLE;
    remote_locked = true;
    log_printf("stop: %s\r\n", reason);
}

static bool bumper_pressed(void)
{
    return inputs_active(IN_BUMP_LEFT) || inputs_active(IN_BUMP_RIGHT);
}

/* Команда с терминала или пульта: бампер важнее. */
static bool move(int left_dir, int right_dir)
{
    if (bump_phase != BUMP_IDLE) {
        log_printf("busy: bump reaction\r\n");
        return false;
    }
    if (left_dir + right_dir > 0 && bumper_pressed()) {
        log_printf("blocked: bumper pressed\r\n");
        return false;
    }
    drive(left_dir, right_dir);
    return true;
}

static void bump_next(uint32_t now)
{
    bump_start = now;
    switch (bump_phase) {
    case BUMP_PAUSE:
        bump_phase = BUMP_BACK;
        drive(-1, -1);
        break;
    case BUMP_BACK:
        bump_phase = BUMP_TURN;
        /* Отворачиваем от удара; удар с обеих сторон — вправо. */
        if (bump_right && !bump_left) {
            drive(-1, 1);
        } else {
            drive(1, -1);
        }
        break;
    default:
        stop("bump reaction done");
        buzzer_play(SOUND_HAPPY);
        break;
    }
}

static void update_bumper(uint32_t pressed, uint32_t now)
{
    if (pressed & (IN_BIT(IN_BUMP_LEFT) | IN_BIT(IN_BUMP_RIGHT))) {
        bump_left = inputs_active(IN_BUMP_LEFT);
        bump_right = inputs_active(IN_BUMP_RIGHT);
        stop("bumper");
        source = SRC_BUMP;
        bump_phase = BUMP_PAUSE;
        bump_start = now;
        buzzer_play(bump_left && bump_right ? SOUND_SCARED : SOUND_SURPRISED);
        return;
    }

    static const uint32_t duration[] = {
        [BUMP_PAUSE] = BUMP_PAUSE_MS,
        [BUMP_BACK] = BUMP_BACK_MS,
        [BUMP_TURN] = BUMP_TURN_MS,
    };
    if (bump_phase != BUMP_IDLE && now - bump_start >= duration[bump_phase]) {
        bump_next(now);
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
    if (driving || bump_phase != BUMP_IDLE || now < PIR_WARMUP_MS
        || now - last_stop < PIR_QUIET_MS) {
        log_printf("pir: ignored\r\n");
        return;
    }
    log_printf("pir: motion\r\n");
    if (!muted && !buzzer_busy()) {
        buzzer_play(SOUND_SURPRISED);
    }
}

static int clamp_dir(int v)
{
    return v > 0 ? 1 : (v < 0 ? -1 : 0);
}

/* D0 — вперёд, D1 — назад, D2 — влево, D3 — вправо. Едем, пока держат. */
static void update_remote(void)
{
    int go = inputs_active(IN_REMOTE_D0) - inputs_active(IN_REMOTE_D1);
    int turn = inputs_active(IN_REMOTE_D3) - inputs_active(IN_REMOTE_D2);
    int left = clamp_dir(go + turn);
    int right = clamp_dir(go - turn);
    bool released = !inputs_active(IN_REMOTE_D0) && !inputs_active(IN_REMOTE_D1)
                    && !inputs_active(IN_REMOTE_D2) && !inputs_active(IN_REMOTE_D3);

    if (released) {
        remote_locked = false;
    }
    if (remote_locked) {
        return;
    }

    if (left == 0 && right == 0) {
        if (driving && source == SRC_REMOTE) {
            stop("remote released");
        }
        return;
    }

    if (driving && source == SRC_REMOTE && left == remote_left && right == remote_right) {
        return;
    }
    if (move(left, right)) {
        source = SRC_REMOTE;
        remote_left = left;
        remote_right = right;
    } else {
        remote_locked = true;
    }
}

static void terminal_move(int left_dir, int right_dir)
{
    if (driving && source == SRC_REMOTE) {
        log_printf("busy: remote\r\n");
        return;
    }
    if (move(left_dir, right_dir)) {
        source = SRC_TERMINAL;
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
    } else if (c != '\0' && strchr("wsadqe+-pm1234", c) != NULL) {
        log_printf("%c Ok\r\n", c);
    }

    switch (c) {
    case 'w': terminal_move(1, 1); break;
    case 's': terminal_move(-1, -1); break;
    case 'a': terminal_move(-1, 1); break;
    case 'd': terminal_move(1, -1); break;
    case 'q': terminal_move(1, 0); break; /* только левый мотор */
    case 'e': terminal_move(0, 1); break; /* только правый мотор */
    case ' ': stop("command"); break;
    case '+':
    case '-':
        speed += (c == '+') ? SPEED_STEP : -SPEED_STEP;
        if (speed > MOTORS_MAX) speed = MOTORS_MAX;
        if (speed < SPEED_STEP) speed = SPEED_STEP;
        log_printf("speed=%d\r\n", speed);
        break;
    case 'p':
    case '1': buzzer_play(SOUND_SQUEAK); break;
    case '2': buzzer_play(SOUND_SURPRISED); break;
    case '3': buzzer_play(SOUND_SCARED); break;
    case '4': buzzer_play(SOUND_HAPPY); break;
    case 'm':
        muted = !muted;
        log_printf("auto squeak %s\r\n", muted ? "off" : "on");
        break;
    default:
        log_printf("unknown command\r\n"
                   "w/s a/d q/e - move, space - stop, +/- - speed, "
                   "p - squeak, 1-4 - sounds, m - mute\r\n");
        break;
    }
}

void app_init(void)
{
    __HAL_DBGMCU_FREEZE_IWDG(); /* не сбрасывать МК на точке останова */

    bool wdg_reset = __HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST);
    __HAL_RCC_CLEAR_RESET_FLAGS();

    motors_init();
    buzzer_init();
    inputs_init();
    rnd = HAL_GetUIDw0() | 1u; /* у каждой платы свой ряд, не ноль */
    log_printf("\r\nPurrBot start%s\r\n", wdg_reset ? " (after watchdog reset)" : "");
}

void app_loop(void)
{
    uint32_t now = HAL_GetTick();

    uint32_t pressed = inputs_update();

    int c = log_getc();
    if (c >= 0) {
        handle_command(c);
    }

    update_bumper(pressed, now);
    update_remote();

    if (driving && motors_fault()) {
        stop("driver fault");
    }
    if (driving && source == SRC_TERMINAL && HAL_GetTick() - last_command >= COMMAND_TIMEOUT_MS) {
        stop("timeout");
    }
    update_pir(pressed);

    if (!muted && !buzzer_busy() && now - last_squeak >= squeak_delay) {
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
