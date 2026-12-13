#include "u5_servo_calibration.h"

#include <stddef.h>

static bool valid_channel(const companion_u5_servo_channel_calibration_t *channel_calibration) {
    return channel_calibration != NULL &&
           (channel_calibration->direction == 1 || channel_calibration->direction == -1) &&
           channel_calibration->min_pulse_us < channel_calibration->neutral_pulse_us &&
           channel_calibration->neutral_pulse_us < channel_calibration->max_pulse_us &&
           channel_calibration->soft_min_deg < channel_calibration->soft_max_deg;
}

bool companion_u5_servo_calibration_init(companion_u5_servo_calibration_t *calibration) {
    if (calibration == NULL)
        return false;
    *calibration = (companion_u5_servo_calibration_t){.initialized = true};
    return true;
}

bool companion_u5_servo_calibration_set_channel(
    companion_u5_servo_calibration_t *calibration, uint32_t channel,
    const companion_u5_servo_channel_calibration_t *channel_calibration) {
    if (calibration == NULL || !calibration->initialized ||
        channel >= COMPANION_U5_SERVO_CALIBRATION_CHANNELS || !valid_channel(channel_calibration))
        return false;
    calibration->channels[channel] = *channel_calibration;
    calibration->calibrated[channel] = true;
    return true;
}

bool companion_u5_servo_calibration_ready(const companion_u5_servo_calibration_t *calibration) {
    if (calibration == NULL || !calibration->initialized)
        return false;
    for (uint32_t channel = 0U; channel < COMPANION_U5_SERVO_CALIBRATION_CHANNELS; ++channel) {
        if (!calibration->calibrated[channel])
            return false;
    }
    return true;
}
