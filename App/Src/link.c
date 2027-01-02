#include "link.h"

#include <stdbool.h>
#include <stdio.h>

#include "battery.h"
#include "buzzer.h"
#include "encoders.h"
#include "goal.h"
#include "imu.h"
#include "inputs.h"
#include "log.h"
#include "main.h"
#include "proto.h"
#include "safety.h"
#include "tof.h"
#include "tail.h"
#include "usart.h"
#ifdef PURRBOT_BRAIN_GUARD
#include "brain.h"
#endif

#define TELEMETRY_MS 50u
#define ALARM_MS     60000u
#define RX_SIZE      256u /* степень двойки не обязательна */

static uint8_t rx_byte;
static volatile uint8_t rx[RX_SIZE];
static volatile uint16_t rx_head; /* пишет прерывание */
static uint16_t rx_tail;          /* читает главный цикл */
static proto_parser_t parser;
static char tx[PROTO_MAX_FRAME + 1];
static uint8_t tx_seq;
static uint32_t last_telemetry;
static bool powered = true;

static void receive(void)
{
    /* Если уже принимаем, HAL вернёт HAL_BUSY, это нормально. */
    (void)HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart1) {
        return;
    }
    uint16_t next = (uint16_t)((rx_head + 1u) % RX_SIZE);
    if (next != rx_tail) { /* переполнение: байт теряется, кадр отсеет CRC */
        rx[rx_head] = rx_byte;
        rx_head = next;
    }
    receive();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart1) {
        receive();
    }
}

#ifdef PURRBOT_BRAIN_GUARD
static void set_power(bool on)
{
    if (on == powered) {
        return;
    }
    powered = on;
    if (on) {
        HAL_GPIO_WritePin(BRAIN_OFF_GPIO_Port, BRAIN_OFF_Pin, GPIO_PIN_RESET);
        MX_USART1_UART_Init();
        rx_tail = rx_head;
        parser.len = 0;
        receive();
    } else {
        /* Сначала линии в аналоговый режим, чтобы не питать плату через них. */
        GPIO_InitTypeDef gpio = {0};

        HAL_UART_Abort(&huart1);
        HAL_UART_DeInit(&huart1);
        gpio.Pin = BRAIN_TX_Pin | BRAIN_RX_Pin;
        gpio.Mode = GPIO_MODE_ANALOG;
        HAL_GPIO_Init(BRAIN_TX_GPIO_Port, &gpio);
        HAL_GPIO_WritePin(BRAIN_OFF_GPIO_Port, BRAIN_OFF_Pin, GPIO_PIN_SET);
    }
    log_printf("brain power %s\r\n", on ? "on" : "off");
}

static void guard_update(uint32_t now)
{
    static const char *const names[] = {
        "boot", "ok", "silent", "restart", "FAILED", "shutdown", "off",
    };
    static brain_state_t shown = BRAIN_BOOT;
    static uint32_t last_alarm;

    brain_update(now);
    brain_state_t s = brain_state();

    if (s != shown) {
        shown = s;
        log_printf("brain: %s\r\n", names[s]);
        if (s != BRAIN_OK && safety_moving() && safety_source() == SRC_BRAIN) {
            safety_stop("brain silent");
        }
        if (s != BRAIN_OK) {
            tail_off();
        }
        last_alarm = now - ALARM_MS; /* первый сигнал сразу */
    }
    if (s == BRAIN_FAILED && now - last_alarm >= ALARM_MS) {
        last_alarm = now;
        buzzer_play(SOUND_SCARED); /* "позови хозяина" */
    }
    set_power(brain_powered());
}
#endif

static void handle(const msg_t *m)
{
    switch (m->type) {
    case MSG_MOTORS:
#ifdef PURRBOT_BRAIN_GUARD
        if (brain_state() != BRAIN_OK) {
            break;
        }
#endif
        if (m->left != 0 || m->right != 0) {
            goal_cancel(); /* ручная езда важнее цели */
            safety_drive(SRC_BRAIN, m->left, m->right);
        } else if (!goal_active() && safety_moving()
                   && safety_source() == SRC_BRAIN) {
            safety_stop("brain");
        }
        break;
    case MSG_STOP:
        safety_hold_brain(false); /* "СТОП" на телефоне: хозяин у управления */
        goal_cancel();
        if (safety_moving() || safety_reacting()) {
            safety_stop("brain");
        }
        break;
    case MSG_SOUND:
        /* Номера в кадре идут в порядке sound_t; клавиша m на них не влияет. */
        buzzer_play((sound_t)(m->sound - 1));
        break;
    case MSG_TAIL:
#ifdef PURRBOT_BRAIN_GUARD
        if (brain_state() != BRAIN_OK) {
            break;
        }
#endif
        tail_set(m->tail);
        break;
    case MSG_TURN:
    case MSG_MOVE:
#ifdef PURRBOT_BRAIN_GUARD
        if (brain_state() != BRAIN_OK) {
            break;
        }
#endif
        if (m->type == MSG_TURN) {
            goal_turn((uint8_t)m->id, m->value, true, HAL_GetTick());
        } else {
            goal_move((uint8_t)m->id, m->value, m->speed, true, HAL_GetTick());
        }
        break;
    case MSG_HEARTBEAT:
        if (m->state == 1) {
            goal_heartbeat(HAL_GetTick());
        }
#ifdef PURRBOT_BRAIN_GUARD
        brain_heartbeat(m->seq, m->state, HAL_GetTick());
#endif
        break;
    }
}

/* "-" - нет датчика; пусто впереди - TOF_FAR_MM. */
static void tof_field(char *out, size_t size, tof_id_t id)
{
    int mm = tof_mm(id);

    if (!tof_present(id)) {
        snprintf(out, size, "-");
    } else {
        snprintf(out, size, "%d", mm < 0 || mm > TOF_FAR_MM ? TOF_FAR_MM : mm);
    }
}

static void send_telemetry(void)
{
    char body[PROTO_MAX_FRAME];
    unsigned bumpers = (inputs_active(IN_BUMP_LEFT) ? 1u : 0u)
                     | (inputs_active(IN_BUMP_RIGHT) ? 2u : 0u);
    unsigned ir = (inputs_active(IN_IR_LEFT) ? 1u : 0u)
                | (inputs_active(IN_IR_CENTER) ? 2u : 0u)
                | (inputs_active(IN_IR_RIGHT) ? 4u : 0u)
                | tof_obstacles(); /* те же биты: левый, центр, правый */
    char source = '-';

    if (huart1.gState != HAL_UART_STATE_READY) {
        return; /* прошлый кадр ещё уходит */
    }
    if (safety_reacting()) {
        source = 'B';
    } else if (safety_moving() && safety_source() == SRC_BRAIN) {
        source = 'O';
    } else if (safety_moving() && safety_source() == SRC_REMOTE) {
        source = 'R';
    }
    char yaw[8] = "-"; /* нет датчика или ещё не откалиброван */
    if (imu_calibrated()) {
        snprintf(yaw, sizeof yaw, "%ld", (long)imu_heading_cdeg());
    }
    char tof[TOF_COUNT][8];
    for (int i = 0; i < TOF_COUNT; i++) {
        tof_field(tof[i], sizeof tof[i], (tof_id_t)i);
    }
    snprintf(body, sizeof body, "%u,T,%u,%u,%u,%lu,%lu,%c,%u,%u,%u,%u,%s,%u,%u,%u,%u,%d,%d,%s,%s,%s",
             (unsigned)tx_seq++, bumpers, safety_fault() ? 1u : 0u,
             (unsigned)battery_mv(),
             (unsigned long)encoders_count(ENC_LEFT),
             (unsigned long)encoders_count(ENC_RIGHT),
             source,
             battery_off_request() ? 1u : 0u,
             inputs_active(IN_PIR) ? 1u : 0u, ir, (unsigned)imu_posture(), yaw,
             safety_brain_held() ? 1u : 0u, safety_stalled() ? 1u : 0u,
             (unsigned)goal_id(), (unsigned)goal_status(), goal_done(),
             PROTO_VERSION, tof[TOF_LEFT], tof[TOF_CENTER], tof[TOF_RIGHT]);
    size_t len = proto_frame(tx, sizeof tx, body);
    if (len > 0) {
        (void)HAL_UART_Transmit_IT(&huart1, (uint8_t *)tx, (uint16_t)len);
    }
}

void link_init(void)
{
#ifdef PURRBOT_BRAIN_GUARD
    brain_init(HAL_GetTick());
    log_printf("brain guard on\r\n");
#endif
    receive();
}

void link_update(void)
{
    uint32_t now = HAL_GetTick();
    msg_t msg;

    while (rx_tail != rx_head) {
        char c = (char)rx[rx_tail];
        rx_tail = (uint16_t)((rx_tail + 1u) % RX_SIZE);
        if (proto_feed(&parser, c, &msg)) {
            handle(&msg);
        }
    }
#ifdef PURRBOT_BRAIN_GUARD
    guard_update(now);
#endif
    if (powered) {
        receive(); /* страховка: приём мог остановиться после ошибки */
        if (now - last_telemetry >= TELEMETRY_MS) {
            last_telemetry = now;
            send_telemetry();
        }
    }
}
