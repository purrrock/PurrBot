/*
 * Если кварц HSE не запустился (бывает на клонах Blue Pill), вместо зависания
 * в Error_Handler() работаем от HSI через PLL на 64 МГц.
 *
 * Подменяем HAL_RCC_OscConfig() опцией линкера --wrap (см. CMakeLists.txt),
 * поэтому сгенерированный CubeMX код менять не нужно.
 */
#include "clock_fallback.h"

#include "stm32f1xx_hal.h"

static bool hse_failed;

HAL_StatusTypeDef __real_HAL_RCC_OscConfig(RCC_OscInitTypeDef *osc);
HAL_StatusTypeDef __wrap_HAL_RCC_OscConfig(RCC_OscInitTypeDef *osc);

HAL_StatusTypeDef __wrap_HAL_RCC_OscConfig(RCC_OscInitTypeDef *osc)
{
    HAL_StatusTypeDef status = __real_HAL_RCC_OscConfig(osc);

    if (status == HAL_OK || !(osc->OscillatorType & RCC_OSCILLATORTYPE_HSE)) {
        return status;
    }

    RCC_OscInitTypeDef alt = *osc;
    alt.OscillatorType &= ~RCC_OSCILLATORTYPE_HSE; /* HSI уже работает */
    alt.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
    alt.PLL.PLLMUL = RCC_PLL_MUL16;
    hse_failed = true;
    return __real_HAL_RCC_OscConfig(&alt);
}

bool clock_hse_failed(void)
{
    return hse_failed;
}
