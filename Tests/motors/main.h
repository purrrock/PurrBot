/* Заглушка main.h для test_motors.c. */
#ifndef MAIN_H
#define MAIN_H

#include <stdint.h>

typedef enum { GPIO_PIN_RESET, GPIO_PIN_SET } GPIO_PinState;

#define MOTORS_EEP_GPIO_Port 0
#define MOTORS_EEP_Pin       1
#define MOTORS_ULT_GPIO_Port 0
#define MOTORS_ULT_Pin       2

uint32_t HAL_GetTick(void);
GPIO_PinState HAL_GPIO_ReadPin(int port, int pin);
void HAL_GPIO_WritePin(int port, int pin, GPIO_PinState state);

#endif
