#ifndef LOG_H
#define LOG_H

/* Отладочный вывод в USART2 (PA2), 115200 8N1. Из прерываний не вызывать. */
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Принятый из терминала байт или -1, если ничего нет. Не блокирует. */
int log_getc(void);

#endif
