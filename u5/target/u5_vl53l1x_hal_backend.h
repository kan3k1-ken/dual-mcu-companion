#ifndef COMPANION_U5_VL53L1X_HAL_BACKEND_H
#define COMPANION_U5_VL53L1X_HAL_BACKEND_H

#include "u5_vl53l1x_target_backend.h"

#include <stdbool.h>
#include <stdint.h>

/* Bind the portable ToF backend to the CubeMX-owned I2C2 and XSHUT symbols.
 * Call only after HAL, GPIO and I2C2 initialization has completed. */
bool companion_u5_vl53l1x_hal_backend_init(companion_u5_vl53l1x_target_backend_t *backend,
                                           const companion_u5_vl53l1x_target_config_t *config);

uint32_t companion_u5_vl53l1x_hal_failure_status(void);
uint32_t companion_u5_vl53l1x_hal_failure_error(void);

#endif
