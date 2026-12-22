/* Шаги 0–1 плана: лог и проверка моторов из терминала. */
#include "app.h"

#include <stdbool.h>

#include "iwdg.h"
#include "log.h"
#include "main.h"
#include "motors.h"

/* Без новых команд моторы останавливаются. */
#define COMMAND_TIMEOUT_MS 1000u
#define HEARTBEAT_MS       500u
#define SPEED_STEP         100

static int16_t speed = 600;
static bool driving;
static uint32_t last_command;
static uint32_t last_blink;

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
    driving = false;
    log_printf("stop: %s\r\n", reason);
}

static void handle_command(int c)
{
    switch (c) {
    case 'w': drive(1, 1); break;
    case 's': drive(-1, -1); break;
    case 'a': drive(-1, 1); break;
    case 'd': drive(1, -1); break;
    case 'q': drive(1, 0); break; /* только левый мотор */
    case 'e': drive(0, 1); break; /* только правый мотор */
    case ' ': stop("command"); break;
    case '+':
    case '-':
        speed += (c == '+') ? SPEED_STEP : -SPEED_STEP;
        if (speed > MOTORS_MAX) speed = MOTORS_MAX;
        if (speed < SPEED_STEP) speed = SPEED_STEP;
        log_printf("speed=%d\r\n", speed);
        break;
    case '\r':
    case '\n': break;
    default:
        log_printf("w/s a/d q/e - move, space - stop, +/- - speed\r\n");
        break;
    }
}

void app_init(void)
{
    __HAL_DBGMCU_FREEZE_IWDG(); /* не сбрасывать МК на точке останова */

    bool wdg_reset = __HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST);
    __HAL_RCC_CLEAR_RESET_FLAGS();

    motors_init();
    log_printf("\r\nPurrBot start%s\r\n", wdg_reset ? " (after watchdog reset)" : "");
}

void app_loop(void)
{
    uint32_t now = HAL_GetTick();

    int c = log_getc();
    if (c >= 0) {
        handle_command(c);
    }

    if (driving && motors_fault()) {
        stop("driver fault");
    }
    if (driving && HAL_GetTick() - last_command >= COMMAND_TIMEOUT_MS) {
        stop("timeout");
    }

    if (now - last_blink >= HEARTBEAT_MS) {
        last_blink = now;
        HAL_GPIO_TogglePin(ONBOARD_LED_GPIO_Port, ONBOARD_LED_Pin);
    }

    HAL_IWDG_Refresh(&hiwdg);
}
