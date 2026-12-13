#ifndef COMPANION_U5_PCA9685_SCHEDULER_BRIDGE_H
#define COMPANION_U5_PCA9685_SCHEDULER_BRIDGE_H

#include "u5_pca9685_target_adapter.h"
#include "u5_servo_pwm_scheduler.h"

typedef struct {
    companion_u5_servo_pwm_scheduler_t *scheduler;
    companion_u5_pca9685_target_adapter_t *adapter;
    uint32_t consumed_frames;
    uint32_t rejected_frames;
    uint32_t neutral_stop_events;
    uint32_t neutral_stop_failures;
} companion_u5_pca9685_scheduler_bridge_t;

bool companion_u5_pca9685_scheduler_bridge_init(companion_u5_pca9685_scheduler_bridge_t *bridge,
                                                companion_u5_servo_pwm_scheduler_t *scheduler,
                                                companion_u5_pca9685_target_adapter_t *adapter);
bool companion_u5_pca9685_scheduler_bridge_service(companion_u5_pca9685_scheduler_bridge_t *bridge);
/* Returns the adapter's cutoff callback result while keeping faults latched. */
bool companion_u5_pca9685_scheduler_bridge_abort(companion_u5_pca9685_scheduler_bridge_t *bridge);
bool companion_u5_pca9685_scheduler_bridge_stop_neutral(
    companion_u5_pca9685_scheduler_bridge_t *bridge);

#endif
