#include "inputs.h"

#include "log.h"
#include "main.h"

#define BUMP_DEBOUNCE_MS   20u
#define IR_DEBOUNCE_MS     20u
/*
 * Дребезг пульта под вопросом: 0 — фильтр выключен. Если в логе на одно
 * нажатие приходит несколько on/off с разницей в десятки мс, поставить 20–50.
 */
#define REMOTE_DEBOUNCE_MS 0u

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    GPIO_PinState active_level;
    uint32_t debounce_ms;
    const char *name;
} config_t;

static const config_t config[IN_COUNT] = {
    [IN_BUMP_LEFT]  = {L_BUMP_GPIO_Port, L_BUMP_Pin, GPIO_PIN_RESET, BUMP_DEBOUNCE_MS, "bump L"},
    [IN_BUMP_RIGHT] = {R_BUMP_GPIO_Port, R_BUMP_Pin, GPIO_PIN_RESET, BUMP_DEBOUNCE_MS, "bump R"},
    [IN_REMOTE_D0]  = {REMOTE_D0_GPIO_Port, REMOTE_D0_Pin, GPIO_PIN_SET, REMOTE_DEBOUNCE_MS, "remote D0"},
    [IN_REMOTE_D1]  = {REMOTE_D1_GPIO_Port, REMOTE_D1_Pin, GPIO_PIN_SET, REMOTE_DEBOUNCE_MS, "remote D1"},
    [IN_REMOTE_D2]  = {REMOTE_D2_GPIO_Port, REMOTE_D2_Pin, GPIO_PIN_SET, REMOTE_DEBOUNCE_MS, "remote D2"},
    [IN_REMOTE_D3]  = {REMOTE_D3_GPIO_Port, REMOTE_D3_Pin, GPIO_PIN_SET, REMOTE_DEBOUNCE_MS, "remote D3"},
    [IN_PIR]        = {PIR_GPIO_Port, PIR_Pin, GPIO_PIN_SET, 0u, "pir"},
    /* LM393: 0 - есть препятствие. Отключённый датчик читается как "свободно". */
    [IN_IR_LEFT]    = {IR_LEFT_GPIO_Port, IR_LEFT_Pin, GPIO_PIN_RESET, IR_DEBOUNCE_MS, "ir L"},
    [IN_IR_CENTER]  = {IR_CENTER_GPIO_Port, IR_CENTER_Pin, GPIO_PIN_RESET, IR_DEBOUNCE_MS, "ir C"},
    [IN_IR_RIGHT]   = {IR_RIGHT_GPIO_Port, IR_RIGHT_Pin, GPIO_PIN_RESET, IR_DEBOUNCE_MS, "ir R"},
};

static struct {
    bool raw;
    bool state;
    uint32_t changed;
} input[IN_COUNT];

static bool read_raw(input_t id)
{
    return HAL_GPIO_ReadPin(config[id].port, config[id].pin) == config[id].active_level;
}

void inputs_init(void)
{
    for (input_t id = 0; id < IN_COUNT; id++) {
        input[id].raw = input[id].state = read_raw(id);
        input[id].changed = HAL_GetTick();
    }
}

uint32_t inputs_update(void)
{
    uint32_t pressed = 0;
    uint32_t now = HAL_GetTick();

    for (input_t id = 0; id < IN_COUNT; id++) {
        bool raw = read_raw(id);
        if (raw != input[id].raw) {
            input[id].raw = raw;
            input[id].changed = now;
        }
        if (raw != input[id].state && now - input[id].changed >= config[id].debounce_ms) {
            input[id].state = raw;
            if (raw) {
                pressed |= IN_BIT(id);
            }
            log_printf("[%lu] %s %s\r\n", (unsigned long)now, config[id].name,
                       raw ? "on" : "off");
        }
    }
    return pressed;
}

bool inputs_active(input_t id)
{
    return input[id].state;
}
