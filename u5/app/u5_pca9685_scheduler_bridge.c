#include "u5_pca9685_scheduler_bridge.h"

#include <stddef.h>

bool companion_u5_pca9685_scheduler_bridge_init(companion_u5_pca9685_scheduler_bridge_t *bridge,
                                                companion_u5_servo_pwm_scheduler_t *scheduler,
                                                companion_u5_pca9685_target_adapter_t *adapter) {
    if (bridge == NULL || scheduler == NULL || adapter == NULL || !scheduler->initialized ||
        !adapter->initialized || adapter->faulted)
        return false;
    *bridge = (companion_u5_pca9685_scheduler_bridge_t){.scheduler = scheduler, .adapter = adapter};
    return true;
}

bool companion_u5_pca9685_scheduler_bridge_service(
    companion_u5_pca9685_scheduler_bridge_t *bridge) {
    companion_u5_servo_pwm_frame_t frame;
    uint16_t pulses[COMPANION_U5_PCA9685_CHANNELS];
    uint32_t i;
    if (bridge == NULL || bridge->scheduler == NULL || bridge->adapter == NULL ||
        !bridge->scheduler->initialized || !bridge->adapter->initialized ||
        bridge->adapter->faulted ||
        !companion_u5_servo_pwm_scheduler_take_pending(bridge->scheduler, &frame))
        return false;
    if (frame.period_ticks != 20000U) {
        bridge->rejected_frames++;
        companion_u5_servo_pwm_scheduler_complete(bridge->scheduler);
        return false;
    }
    for (i = 0U; i < COMPANION_U5_PCA9685_CHANNELS; ++i) {
        if (frame.compare_ticks[i] > UINT16_MAX) {
            bridge->rejected_frames++;
            companion_u5_servo_pwm_scheduler_complete(bridge->scheduler);
            return false;
        }
        pulses[i] = (uint16_t)frame.compare_ticks[i];
    }
    if (!companion_u5_pca9685_target_adapter_write_frame(bridge->adapter, pulses)) {
        bridge->rejected_frames++;
        companion_u5_servo_pwm_scheduler_complete(bridge->scheduler);
        return false;
    }
    if (bridge->adapter->output_safety != NULL && !bridge->adapter->output_safety->enabled &&
        !companion_u5_servo_output_safety_enable(bridge->adapter->output_safety)) {
        bridge->rejected_frames++;
        companion_u5_pca9685_target_adapter_abort(bridge->adapter);
        companion_u5_servo_pwm_scheduler_complete(bridge->scheduler);
        return false;
    }
    bridge->consumed_frames++;
    companion_u5_servo_pwm_scheduler_complete(bridge->scheduler);
    return true;
}

bool companion_u5_pca9685_scheduler_bridge_abort(companion_u5_pca9685_scheduler_bridge_t *bridge) {
    return bridge != NULL && bridge->adapter != NULL &&
           companion_u5_pca9685_target_adapter_abort(bridge->adapter);
}

bool companion_u5_pca9685_scheduler_bridge_stop_neutral(
    companion_u5_pca9685_scheduler_bridge_t *bridge) {
    uint16_t neutral[COMPANION_U5_PCA9685_CHANNELS];
    if (bridge == NULL || bridge->adapter == NULL || !bridge->adapter->initialized)
        return false;
    if (bridge->adapter->output_safety != NULL) {
        if (!companion_u5_pca9685_scheduler_bridge_abort(bridge)) {
            bridge->neutral_stop_failures++;
            return false;
        }
        bridge->neutral_stop_events++;
        return true;
    }
    if (bridge->adapter->faulted) {
        bridge->neutral_stop_failures++;
        return false;
    }
    {
        const uint32_t midpoint = ((uint32_t)bridge->adapter->config.min_pulse_us +
                                   (uint32_t)bridge->adapter->config.max_pulse_us) /
                                  2U;
        if (midpoint > UINT16_MAX)
            return false;
        for (uint32_t channel = 0U; channel < COMPANION_U5_PCA9685_CHANNELS; ++channel)
            neutral[channel] = (uint16_t)midpoint;
    }
    if (!companion_u5_pca9685_target_adapter_write_frame(bridge->adapter, neutral)) {
        bridge->neutral_stop_failures++;
        companion_u5_pca9685_scheduler_bridge_abort(bridge);
        return false;
    }
    bridge->neutral_stop_events++;
    companion_u5_pca9685_scheduler_bridge_abort(bridge);
    return true;
}
