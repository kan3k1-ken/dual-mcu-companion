#include "u5_pca9685_target_bootstrap.h"

#include "u5_pca9685_hal_adapter.h"

#include <stddef.h>

bool companion_u5_pca9685_target_bootstrap_init(
    companion_u5_pca9685_target_bootstrap_t *bootstrap,
    const companion_u5_pca9685_config_t *config) {
    if (bootstrap == NULL || config == NULL)
        return false;
    *bootstrap = (companion_u5_pca9685_target_bootstrap_t){0};
    if (!companion_u5_servo_output_safety_init(
            &bootstrap->output_safety, companion_u5_pca9685_hal_set_output_enabled, NULL) ||
        !companion_u5_pca9685_target_adapter_init_ex(
            &bootstrap->adapter, config, companion_u5_pca9685_hal_write,
            companion_u5_pca9685_hal_read, companion_u5_pca9685_hal_delay_us, NULL) ||
        !companion_u5_pca9685_target_adapter_bind_output_safety(&bootstrap->adapter,
                                                                 &bootstrap->output_safety)) {
        companion_u5_pca9685_target_bootstrap_abort(bootstrap);
        return false;
    }
    bootstrap->initialized = true;
    return true;
}

void companion_u5_pca9685_target_bootstrap_abort(
    companion_u5_pca9685_target_bootstrap_t *bootstrap) {
    if (bootstrap == NULL)
        return;
    companion_u5_pca9685_target_adapter_abort(&bootstrap->adapter);
    (void)companion_u5_servo_output_safety_latch_fault(&bootstrap->output_safety);
    bootstrap->initialized = false;
}
