#ifndef COMPANION_U5_PCA9685_TARGET_BOOTSTRAP_H
#define COMPANION_U5_PCA9685_TARGET_BOOTSTRAP_H

#include "u5_pca9685_target_adapter.h"
#include "u5_servo_output_safety.h"

#include <stdbool.h>

typedef struct {
    companion_u5_servo_output_safety_t output_safety;
    companion_u5_pca9685_target_adapter_t adapter;
    bool initialized;
} companion_u5_pca9685_target_bootstrap_t;

bool companion_u5_pca9685_target_bootstrap_init(
    companion_u5_pca9685_target_bootstrap_t *bootstrap,
    const companion_u5_pca9685_config_t *config);
void companion_u5_pca9685_target_bootstrap_abort(
    companion_u5_pca9685_target_bootstrap_t *bootstrap);

#endif
