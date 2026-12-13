#ifndef COMPANION_U5_PCA9685_HAL_ADAPTER_H
#define COMPANION_U5_PCA9685_HAL_ADAPTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool companion_u5_pca9685_hal_write(void *context, uint8_t address, const uint8_t *bytes,
                                    size_t length);
bool companion_u5_pca9685_hal_read(void *context, uint8_t address, uint8_t reg, uint8_t *value);
bool companion_u5_pca9685_hal_delay_us(void *context, uint32_t delay_us);
bool companion_u5_pca9685_hal_set_output_enabled(void *context, bool enabled);

#endif
