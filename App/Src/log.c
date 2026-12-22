#include "log.h"

#include <stdarg.h>
#include <stdio.h>

#include "usart.h"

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
    HAL_UART_Transmit(&huart2, (uint8_t *)buf, (uint16_t)len, 50);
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
