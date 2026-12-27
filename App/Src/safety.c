/* Арбитраж управления моторами: приоритеты, бампер, аварии, таймауты. */
#include "safety.h"

#include "buzzer.h"
#include "inputs.h"
#include "log.h"
#include "main.h"
#include "motors.h"

/* Терминал: без новых команд моторы останавливаются. */
#define TERMINAL_TIMEOUT_MS 1000u
/*
 * Пульт: кнопка держится уровнем, «повторов» нет, поэтому ограничиваем
 * непрерывную езду одной командой. Защита от залипшего выхода и от
 * приёмника с защёлкой.
 */
#define REMOTE_TIMEOUT_MS   5000u
/* Orange Pi повторяет команду M каждые 20-50 мс. */
#define BRAIN_TIMEOUT_MS    500u
#define SPEED_MIN           100
/* Реакция на удар: замереть, отъехать, отвернуть. */
#define BUMP_PAUSE_MS       200u
#define BUMP_BACK_MS        500u
#define BUMP_TURN_MS        400u
#define DUTY_BATTERY        70
#define DUTY_BENCH          100

static int speed = 600;
static bool driving;
static source_t source;
static int cur_left, cur_right; /* проценты от speed; SRC_BRAIN: -1000..1000 */
static uint32_t last_command;
static uint32_t last_stop;
static bool fault_seen; /* усыплённый драйвер nFAULT не показывает */
static bool remote_locked = true;
static bool lifted;
static bool brain_held; /* пробел в терминале */
static enum { BUMP_IDLE, BUMP_PAUSE, BUMP_BACK, BUMP_TURN } bump_phase;
static uint32_t bump_start;
static bool bump_left, bump_right;

static int16_t duty(int percent)
{
    int v = source == SRC_BRAIN ? percent : speed * percent / 100;

    if (v > MOTORS_MAX) v = MOTORS_MAX;
    if (v < -MOTORS_MAX) v = -MOTORS_MAX;
    return (int16_t)v;
}

static void apply(void)
{
    motors_set(duty(cur_left), duty(cur_right));
    log_printf("drive L=%d R=%d\r\n", duty(cur_left), duty(cur_right));
}

static void start(source_t src, int left, int right)
{
    /* Повтор той же команды от Orange Pi только продлевает её. */
    if (src == SRC_BRAIN && driving && source == src && left == cur_left
        && right == cur_right) {
        last_command = HAL_GetTick();
        return;
    }
    source = src;
    cur_left = left;
    cur_right = right;
    driving = true;
    fault_seen = false;
    last_command = HAL_GetTick();
    apply();
}

void safety_stop(const char *reason)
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

void safety_set_lifted(bool on, const char *reason)
{
    bool was = lifted;

    lifted = on;
    if (on && !was) {
        safety_stop(reason);
    }
}

bool safety_lifted(void)
{
    return lifted;
}

static bool obstacle(void)
{
    return inputs_active(IN_IR_LEFT) || inputs_active(IN_IR_CENTER)
           || inputs_active(IN_IR_RIGHT);
}

bool safety_drive(source_t src, int left, int right)
{
    if (src == SRC_REMOTE && remote_locked) {
        return false;
    }
    /* Команды Orange Pi идут потоком: отказы для неё в лог не пишем. */
    bool quiet = src == SRC_BRAIN;

    if (src == SRC_TERMINAL) {
        brain_held = false; /* снова командуют из терминала */
    } else if (src == SRC_BRAIN && brain_held) {
        return false;
    }

    if (lifted) {
        if (!quiet) log_printf("blocked: lifted\r\n");
    } else if (bump_phase != BUMP_IDLE) {
        if (!quiet) log_printf("busy: bump reaction\r\n");
    } else if (driving && src < source) {
        if (!quiet) log_printf("busy: higher priority\r\n");
    } else if (left + right > 0
               && (inputs_active(IN_BUMP_LEFT) || inputs_active(IN_BUMP_RIGHT))) {
        /* Уже едущее вперёд останавливает safety_update() по фронту бампера. */
        if (!quiet) log_printf("blocked: bumper pressed\r\n");
        /* Прежнюю команду уже заменили: продолжать её нельзя. */
        if (driving) safety_stop("blocked");
    } else if (left + right > 0 && obstacle()) {
        /* Только вперёд: назад и разворот на месте разрешены. */
        if (!quiet) log_printf("blocked: obstacle ahead\r\n");
        if (driving) safety_stop("blocked");
    } else {
        start(src, left, right);
        return true;
    }
    if (src == SRC_REMOTE) {
        remote_locked = true;
    }
    return false;
}

void safety_hold_brain(bool on)
{
    if (on != brain_held) {
        brain_held = on;
        log_printf("brain %s\r\n", on ? "held" : "released");
    }
}

bool safety_brain_held(void)
{
    return brain_held;
}

void safety_remote_released(void)
{
    remote_locked = false;
}

void safety_change_speed(int delta)
{
    speed += delta;
    if (speed > MOTORS_MAX) speed = MOTORS_MAX;
    if (speed < SPEED_MIN) speed = SPEED_MIN;
    log_printf("speed=%d\r\n", speed);
    if (driving) {
        apply(); /* таймаут не продлеваем: это не команда движения */
    }
}

void safety_toggle_limit(void)
{
    int limit = motors_limit() == DUTY_BATTERY ? DUTY_BENCH : DUTY_BATTERY;

    motors_set_limit(limit);
    log_printf("duty limit %d%%%s\r\n", limit,
               limit == DUTY_BENCH ? " - bench 5 V only, not on battery!" : "");
    if (driving) {
        apply();
    }
}

static void bump_next(uint32_t now)
{
    bump_start = now;
    switch (bump_phase) {
    case BUMP_PAUSE:
        bump_phase = BUMP_BACK;
        start(SRC_BUMP, -100, -100);
        break;
    case BUMP_BACK:
        bump_phase = BUMP_TURN;
        /* Отворачиваем от удара; удар с обеих сторон — вправо. */
        if (bump_right && !bump_left) {
            start(SRC_BUMP, -100, 100);
        } else {
            start(SRC_BUMP, 100, -100);
        }
        break;
    default:
        safety_stop("bump reaction done");
        buzzer_play(SOUND_HAPPY);
        break;
    }
}

void safety_update(uint32_t pressed)
{
    static const uint32_t duration[] = {
        [BUMP_PAUSE] = BUMP_PAUSE_MS,
        [BUMP_BACK] = BUMP_BACK_MS,
        [BUMP_TURN] = BUMP_TURN_MS,
    };
    uint32_t now = HAL_GetTick();

    /* В руках бампер не запускает отъезд. */
    if (!lifted && (pressed & (IN_BIT(IN_BUMP_LEFT) | IN_BIT(IN_BUMP_RIGHT)))) {
        bump_left = inputs_active(IN_BUMP_LEFT);
        bump_right = inputs_active(IN_BUMP_RIGHT);
        safety_stop("bumper");
        bump_phase = BUMP_PAUSE;
        bump_start = now;
        buzzer_play(bump_left && bump_right ? SOUND_SCARED : SOUND_SURPRISED);
    } else if (bump_phase != BUMP_IDLE && now - bump_start >= duration[bump_phase]) {
        bump_next(now);
    }

    if (driving && cur_left + cur_right > 0 && obstacle()) {
        safety_stop("obstacle");
    }

    if (driving && motors_fault()) {
        fault_seen = true;
        safety_stop("driver fault");
    }

    /* HAL_GetTick() заново: команда могла прийти уже после now. */
    uint32_t age = HAL_GetTick() - last_command;
    if (driving && source == SRC_TERMINAL && age >= TERMINAL_TIMEOUT_MS) {
        safety_stop("timeout");
    } else if (driving && source == SRC_REMOTE && age >= REMOTE_TIMEOUT_MS) {
        safety_stop("remote limit, release the button");
    } else if (driving && source == SRC_BRAIN && age >= BRAIN_TIMEOUT_MS) {
        safety_stop("brain timeout");
    }
}

bool safety_moving(void)
{
    return driving;
}

bool safety_fault(void)
{
    return fault_seen;
}

bool safety_reacting(void)
{
    return bump_phase != BUMP_IDLE;
}

source_t safety_source(void)
{
    return source;
}

uint32_t safety_last_stop(void)
{
    return last_stop;
}
