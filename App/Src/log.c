#include "log.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#include "usart.h"

/* Кольцевой буфер передачи: log_printf() не ждёт UART. */
#define TX_SIZE 512u

static uint8_t tx[TX_SIZE];
static volatile uint16_t head;    /* пишет главный цикл */
static volatile uint16_t tail;    /* двигает прерывание */
static volatile uint16_t sending; /* длина куска в передаче, 0 — свободны */

/* Вызывать из прерывания или с запрещёнными прерываниями. */
static void send_next(void)
{
    if (sending != 0u || head == tail) {
        return;
    }
    uint16_t len = head > tail ? head - tail : TX_SIZE - tail;
    if (HAL_UART_Transmit_IT(&huart2, &tx[tail], len) == HAL_OK) {
        sending = len;
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart2) {
        return;
    }
    tail = (uint16_t)((tail + sending) % TX_SIZE);
    sending = 0u;
    send_next();
}

void log_printf(const char *fmt, ...)
{
    char buf[128];
    va_list args;

    va_start(args, fmt);
    int len = vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);

    if (len <= 0) {
        return;
    }
    if (len >= (int)sizeof buf) {
        len = sizeof buf - 1;
    }

    /* Не помещается целиком — сообщение теряется, цикл не ждёт. */
    uint16_t free = (uint16_t)((tail + TX_SIZE - head - 1u) % TX_SIZE);
    if (len > free) {
        return;
    }
    uint16_t pos = head;
    for (int i = 0; i < len; i++) {
        tx[pos] = (uint8_t)buf[i];
        pos = (uint16_t)((pos + 1u) % TX_SIZE);
    }
    head = pos;

    __disable_irq();
    send_next();
    __enable_irq();
}

int log_getc(void)
{
    if (__HAL_UART_GET_FLAG(&huart2, UART_FLAG_ORE)) {
        __HAL_UART_CLEAR_OREFLAG(&huart2);
    }
    if (!__HAL_UART_GET_FLAG(&huart2, UART_FLAG_RXNE)) {
        return -1;
    }
    return (int)(huart2.Instance->DR & 0xFFu);
}
