/*
 * VL53L0X: перенос на C драйвера Pololu (github.com/pololu/vl53l0x-arduino),
 * основанного на API ST. Лицензии MIT (Pololu) и BSD (STMicroelectronics):
 * Docs/ThirdParty/VL53L0X_LICENSE.txt.
 */
#include "vl53l0x.h"

#include <stddef.h>

#include "i2c.h"
#include "main.h"

#define I2C_TIMEOUT_MS  5u
#define WAIT_MS         100u

/* Ошибка шины запоминается и проверяется в конце настройки. */
static uint8_t dev;
static bool ok;

static const uint8_t tuning[][2] = {
    {0xFF, 0x01}, {0x00, 0x00}, {0xFF, 0x00}, {0x09, 0x00}, {0x10, 0x00},
    {0x11, 0x00}, {0x24, 0x01}, {0x25, 0xFF}, {0x75, 0x00}, {0xFF, 0x01},
    {0x4E, 0x2C}, {0x48, 0x00}, {0x30, 0x20}, {0xFF, 0x00}, {0x30, 0x09},
    {0x54, 0x00}, {0x31, 0x04}, {0x32, 0x03}, {0x40, 0x83}, {0x46, 0x25},
    {0x60, 0x00}, {0x27, 0x00}, {0x50, 0x06}, {0x51, 0x00}, {0x52, 0x96},
    {0x56, 0x08}, {0x57, 0x30}, {0x61, 0x00}, {0x62, 0x00}, {0x64, 0x00},
    {0x65, 0x00}, {0x66, 0xA0}, {0xFF, 0x01}, {0x22, 0x32}, {0x47, 0x14},
    {0x49, 0xFF}, {0x4A, 0x00}, {0xFF, 0x00}, {0x7A, 0x0A}, {0x7B, 0x00},
    {0x78, 0x21}, {0xFF, 0x01}, {0x23, 0x34}, {0x42, 0x00}, {0x44, 0xFF},
    {0x45, 0x26}, {0x46, 0x05}, {0x40, 0x40}, {0x0E, 0x06}, {0x20, 0x1A},
    {0x43, 0x40}, {0xFF, 0x00}, {0x34, 0x03}, {0x35, 0x44}, {0xFF, 0x01},
    {0x31, 0x04}, {0x4B, 0x09}, {0x4C, 0x05}, {0x4D, 0x04}, {0xFF, 0x00},
    {0x44, 0x00}, {0x45, 0x20}, {0x47, 0x08}, {0x48, 0x28}, {0x67, 0x00},
    {0x70, 0x04}, {0x71, 0x01}, {0x72, 0xFE}, {0x76, 0x00}, {0x77, 0x00},
    {0xFF, 0x01}, {0x0D, 0x01}, {0xFF, 0x00}, {0x80, 0x01}, {0x01, 0xF8},
    {0xFF, 0x01}, {0x8E, 0x01}, {0x00, 0x01}, {0xFF, 0x00}, {0x80, 0x00},
};

static void recover(void)
{
    HAL_I2C_DeInit(&hi2c2);
    MX_I2C2_Init();
}

static void write_multi(uint8_t reg, const uint8_t *data, uint16_t len)
{
    if (ok && HAL_I2C_Mem_Write(&hi2c2, (uint16_t)(dev << 1), reg,
                                I2C_MEMADD_SIZE_8BIT, (uint8_t *)data, len,
                                I2C_TIMEOUT_MS) != HAL_OK) {
        ok = false;
        recover();
    }
}

static void read_multi(uint8_t reg, uint8_t *data, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++) {
        data[i] = 0;
    }
    if (ok && HAL_I2C_Mem_Read(&hi2c2, (uint16_t)(dev << 1), reg,
                               I2C_MEMADD_SIZE_8BIT, data, len,
                               I2C_TIMEOUT_MS) != HAL_OK) {
        ok = false;
        recover();
    }
}

static void wr(uint8_t reg, uint8_t value)
{
    write_multi(reg, &value, 1);
}

static void wr16(uint8_t reg, uint16_t value)
{
    uint8_t data[2] = {(uint8_t)(value >> 8), (uint8_t)value};

    write_multi(reg, data, 2);
}

static uint8_t rd(uint8_t reg)
{
    uint8_t value;

    read_multi(reg, &value, 1);
    return value;
}

static uint16_t rd16(uint8_t reg)
{
    uint8_t data[2];

    read_multi(reg, data, 2);
    return (uint16_t)((data[0] << 8) | data[1]);
}

/* Ждать, пока (reg & mask) != 0. */
static bool wait_bits(uint8_t reg, uint8_t mask)
{
    uint32_t start = HAL_GetTick();

    while ((rd(reg) & mask) == 0u) {
        if (!ok || HAL_GetTick() - start >= WAIT_MS) {
            return false;
        }
    }
    return true;
}

static bool spad_info(uint8_t *count, bool *aperture)
{
    wr(0x80, 0x01); wr(0xFF, 0x01); wr(0x00, 0x00);
    wr(0xFF, 0x06);
    wr(0x83, rd(0x83) | 0x04);
    wr(0xFF, 0x07); wr(0x81, 0x01); wr(0x80, 0x01);
    wr(0x94, 0x6B); wr(0x83, 0x00);
    if (!wait_bits(0x83, 0xFF)) {
        return false;
    }
    wr(0x83, 0x01);
    uint8_t value = rd(0x92);

    *count = value & 0x7Fu;
    *aperture = (value & 0x80u) != 0u;
    wr(0x81, 0x00); wr(0xFF, 0x06);
    wr(0x83, rd(0x83) & (uint8_t)~0x04u);
    wr(0xFF, 0x01); wr(0x00, 0x01); wr(0xFF, 0x00); wr(0x80, 0x00);
    return ok;
}

/* Время одного макропериода и перевод таймаутов (как в API ST). */
static uint32_t macro_ns(uint8_t vcsel_pclks)
{
    return ((uint32_t)2304u * vcsel_pclks * 1655u + 500u) / 1000u;
}

static uint32_t mclks_to_us(uint32_t mclks, uint8_t pclks)
{
    return (mclks * macro_ns(pclks) + 500u) / 1000u;
}

static uint32_t decode_timeout(uint16_t value)
{
    return (uint32_t)(uint16_t)((value & 0xFFu) << (value >> 8)) + 1u;
}

static uint16_t encode_timeout(uint32_t mclks)
{
    if (mclks == 0u) {
        return 0;
    }
    uint32_t low = mclks - 1u;
    uint16_t high = 0;

    while (low > 0xFFu) {
        low >>= 1;
        high++;
    }
    return (uint16_t)((high << 8) | low);
}

/*
 * Бюджет измерения при включённых DSS, pre-range и final-range
 * (SYSTEM_SEQUENCE_CONFIG = 0xE8). Отключение TCC и MSRC освобождает время,
 * его отдаём final-range.
 */
static bool apply_budget(uint32_t budget_us)
{
    uint8_t pre_pclks = (uint8_t)((rd(0x50) + 1u) << 1);
    uint8_t final_pclks = (uint8_t)((rd(0x70) + 1u) << 1);
    uint32_t msrc_us = mclks_to_us(rd(0x46) + 1u, pre_pclks);
    uint32_t pre_mclks = decode_timeout(rd16(0x51));
    uint32_t used = 1910u + 960u + 2u * (msrc_us + 690u)
                    + mclks_to_us(pre_mclks, pre_pclks) + 660u + 550u;

    if (!ok || used > budget_us) {
        return false;
    }
    uint32_t ns = macro_ns(final_pclks);
    uint32_t mclks = ((budget_us - used) * 1000u + ns / 2u) / ns + pre_mclks;

    wr16(0x71, encode_timeout(mclks));
    return ok;
}

/* Бюджет с настройками после сброса (TCC, DSS, MSRC включены не все). */
static uint32_t current_budget(void)
{
    uint8_t steps = rd(0x01);
    uint8_t pre_pclks = (uint8_t)((rd(0x50) + 1u) << 1);
    uint8_t final_pclks = (uint8_t)((rd(0x70) + 1u) << 1);
    uint32_t msrc_us = mclks_to_us(rd(0x46) + 1u, pre_pclks);
    uint32_t pre_mclks = decode_timeout(rd16(0x51));
    uint32_t final_mclks = decode_timeout(rd16(0x71));
    uint32_t budget = 1910u + 960u;

    if (steps & 0x10u) { /* TCC */
        budget += msrc_us + 590u;
    }
    if (steps & 0x08u) { /* DSS */
        budget += 2u * (msrc_us + 690u);
    } else if (steps & 0x04u) { /* MSRC */
        budget += msrc_us + 660u;
    }
    if (steps & 0x40u) { /* pre-range */
        budget += mclks_to_us(pre_mclks, pre_pclks) + 660u;
        final_mclks -= pre_mclks;
    }
    if (steps & 0x80u) { /* final-range */
        budget += mclks_to_us(final_mclks, final_pclks) + 550u;
    }
    return budget;
}

static bool calibrate(uint8_t sequence, uint8_t vhv)
{
    wr(0x01, sequence);
    wr(0x00, (uint8_t)(0x01u | vhv));
    if (!wait_bits(0x13, 0x07)) {
        return false;
    }
    wr(0x0B, 0x01);
    wr(0x00, 0x00);
    return ok;
}

static bool init(void)
{
    if (rd(0xC0) != 0xEEu) { /* model id */
        return false;
    }
    /*
     * Центральный не сбрасывается вместе с STM32 и может ещё измерять:
     * остановить и дождаться конца измерения (около 33 мс).
     */
    wr(0x00, 0x01); wr(0xFF, 0x01); wr(0x00, 0x00);
    wr(0x91, 0x00); wr(0x00, 0x01); wr(0xFF, 0x00);
    HAL_Delay(40);
    wr(0x0B, 0x01);

    wr(0x89, rd(0x89) | 0x01); /* уровни I2C 2,8 В и выше */
    wr(0x88, 0x00);
    wr(0x80, 0x01); wr(0xFF, 0x01); wr(0x00, 0x00);
    uint8_t stop_variable = rd(0x91);

    wr(0x00, 0x01); wr(0xFF, 0x00); wr(0x80, 0x00);
    wr(0x60, rd(0x60) | 0x12);
    wr16(0x44, 32); /* порог сигнала 0,25 Мcps, формат 9.7 */
    wr(0x01, 0xFF);

    uint8_t spad_count;
    bool aperture;

    if (!spad_info(&spad_count, &aperture)) {
        return false;
    }
    uint8_t map[6];

    read_multi(0xB0, map, sizeof map);
    wr(0xFF, 0x01); wr(0x4F, 0x00); wr(0x4E, 0x2C);
    wr(0xFF, 0x00); wr(0xB6, 0xB4);

    uint8_t first = aperture ? 12u : 0u, enabled = 0;

    for (uint8_t i = 0; i < 48u; i++) {
        if (i < first || enabled == spad_count) {
            map[i / 8u] &= (uint8_t)~(1u << (i % 8u));
        } else if ((map[i / 8u] >> (i % 8u)) & 1u) {
            enabled++;
        }
    }
    write_multi(0xB0, map, sizeof map);

    for (size_t i = 0; i < sizeof tuning / sizeof tuning[0]; i++) {
        wr(tuning[i][0], tuning[i][1]);
    }
    wr(0x0A, 0x04);                       /* прерывание: новое измерение */
    wr(0x84, rd(0x84) & (uint8_t)~0x10u); /* активный низкий */
    wr(0x0B, 0x01);

    uint32_t budget = current_budget();

    wr(0x01, 0xE8);
    if (!apply_budget(budget) || !calibrate(0x01, 0x40) || !calibrate(0x02, 0x00)) {
        return false;
    }
    wr(0x01, 0xE8);

    /* Непрерывное измерение без пауз. */
    wr(0x80, 0x01); wr(0xFF, 0x01); wr(0x00, 0x00);
    wr(0x91, stop_variable);
    wr(0x00, 0x01); wr(0xFF, 0x00); wr(0x80, 0x00);
    wr(0x00, 0x02);
    return ok;
}

void vl_xshut(vl_xshut_t side, bool enable)
{
    /* Open drain: 1 - отпустить (подтяжка на модуле), 0 - сброс. */
    GPIO_PinState state = enable ? GPIO_PIN_SET : GPIO_PIN_RESET;

    if (side == VL_XSHUT_LEFT) {
        HAL_GPIO_WritePin(TOF_XSHUT_L_GPIO_Port, TOF_XSHUT_L_Pin, state);
    } else {
        HAL_GPIO_WritePin(TOF_XSHUT_R_GPIO_Port, TOF_XSHUT_R_Pin, state);
    }
}

void vl_delay_ms(uint32_t ms)
{
    HAL_Delay(ms);
}

bool vl_probe(uint8_t addr)
{
    if (HAL_I2C_IsDeviceReady(&hi2c2, (uint16_t)(addr << 1), 1,
                              I2C_TIMEOUT_MS) == HAL_OK) {
        return true;
    }
    /* NACK - обычный ответ; сбрасываем, только если шина осталась занята. */
    if (__HAL_I2C_GET_FLAG(&hi2c2, I2C_FLAG_BUSY)) {
        recover();
    }
    return false;
}

bool vl_set_address(uint8_t addr, uint8_t new_addr)
{
    dev = addr;
    ok = true;
    wr(0x8A, new_addr & 0x7Fu);
    return ok;
}

bool vl_start(uint8_t addr)
{
    dev = addr;
    ok = true;
    return init();
}

int vl_read(uint8_t addr, uint16_t *mm, uint8_t *status)
{
    uint8_t data[12];

    dev = addr;
    ok = true;
    uint8_t irq = rd(0x13);

    if (!ok) {
        return -1;
    }
    if ((irq & 0x07u) == 0u) {
        return 0;
    }
    read_multi(0x14, data, sizeof data);
    wr(0x0B, 0x01);
    if (!ok) {
        return -1;
    }
    *status = (data[0] >> 3) & 0x0Fu;
    *mm = (uint16_t)((data[10] << 8) | data[11]);
    return 1;
}
