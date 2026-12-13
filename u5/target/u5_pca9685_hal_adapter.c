#include "u5_pca9685_hal_adapter.h"

#include "i2c.h"
#include "main.h"

#define COMPANION_U5_PCA9685_I2C_TIMEOUT_MS 20U

static bool valid_address(uint8_t address) { return address >= 0x03U && address <= 0x77U; }

bool companion_u5_pca9685_hal_write(void *context, uint8_t address, const uint8_t *bytes,
                                    size_t length) {
    (void)context;
    if (!valid_address(address) || bytes == NULL || length == 0U || length > UINT16_MAX)
        return false;
    return HAL_I2C_Master_Transmit(&hi2c2, (uint16_t)address << 1U, (uint8_t *)bytes,
                                   (uint16_t)length, COMPANION_U5_PCA9685_I2C_TIMEOUT_MS) == HAL_OK;
}

bool companion_u5_pca9685_hal_read(void *context, uint8_t address, uint8_t reg, uint8_t *value) {
    (void)context;
    if (!valid_address(address) || value == NULL)
        return false;
    return HAL_I2C_Mem_Read(&hi2c2, (uint16_t)address << 1U, reg, I2C_MEMADD_SIZE_8BIT, value,
                            1U, COMPANION_U5_PCA9685_I2C_TIMEOUT_MS) == HAL_OK;
}

bool companion_u5_pca9685_hal_delay_us(void *context, uint32_t delay_us) {
    (void)context;
    if (delay_us == 0U)
        return true;
    HAL_Delay((delay_us + 999U) / 1000U);
    return true;
}

bool companion_u5_pca9685_hal_set_output_enabled(void *context, bool enabled) {
    (void)context;
    HAL_GPIO_WritePin(PCA9685_OE_GPIO_Port, PCA9685_OE_Pin,
                      enabled ? GPIO_PIN_RESET : GPIO_PIN_SET);
    return true;
}
