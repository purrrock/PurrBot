/* MPU-6050 по I2C2, блокирующий обмен с коротким таймаутом. */
#include "mpu6050.h"

#include "i2c.h"

#define ADDR            (0x68u << 1) /* AD0 на GND или не подключён */
#define REG_SMPLRT_DIV  0x19u
#define REG_CONFIG      0x1Au
#define REG_GYRO_CFG    0x1Bu
#define REG_ACCEL_CFG   0x1Cu
#define REG_ACCEL_OUT   0x3Bu
#define REG_PWR_MGMT_1  0x6Bu
#define REG_WHO_AM_I    0x75u
#define WHO_AM_I_VALUE  0x68u
#define TIMEOUT_MS      5u

static bool read_regs(uint8_t reg, uint8_t *data, uint16_t len)
{
    return HAL_I2C_Mem_Read(&hi2c2, ADDR, reg, I2C_MEMADD_SIZE_8BIT, data, len,
                            TIMEOUT_MS) == HAL_OK;
}

static bool write_reg(uint8_t reg, uint8_t value)
{
    return HAL_I2C_Mem_Write(&hi2c2, ADDR, reg, I2C_MEMADD_SIZE_8BIT, &value, 1,
                             TIMEOUT_MS) == HAL_OK;
}

/* F103 умеет застревать в BUSY после сбоя: переинициализация это снимает. */
static void recover(void)
{
    HAL_I2C_DeInit(&hi2c2);
    MX_I2C2_Init();
}

bool mpu6050_init(uint8_t *who)
{
    *who = 0;
    if (!read_regs(REG_WHO_AM_I, who, 1)) {
        *who = 0;
        recover();
        return false;
    }
    if (*who != WHO_AM_I_VALUE) {
        return false;
    }
    /* Разбудить (тактирование от гироскопа X), 200 Гц, фильтр 44 Гц,
     * +-500 град/с, +-2 g. */
    if (write_reg(REG_PWR_MGMT_1, 0x01) && write_reg(REG_CONFIG, 0x03)
        && write_reg(REG_SMPLRT_DIV, 4) && write_reg(REG_GYRO_CFG, 0x08)
        && write_reg(REG_ACCEL_CFG, 0x00)) {
        return true;
    }
    recover();
    return false;
}

bool mpu6050_read(imu_sample_t *s)
{
    uint8_t frame[IMU_FRAME_SIZE];

    if (!read_regs(REG_ACCEL_OUT, frame, sizeof frame)) {
        recover();
        return false;
    }
    imu_decode(frame, s);
    return true;
}
