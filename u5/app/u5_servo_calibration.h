#ifndef COMPANION_U5_SERVO_CALIBRATION_H
#define COMPANION_U5_SERVO_CALIBRATION_H

#include "u5_servo_hardware_contract.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_SERVO_CALIBRATION_CHANNELS COMPANION_U5_SERVO_CHANNEL_COUNT

typedef struct {
    int16_t zero_offset_deg;
    int8_t direction;
    uint16_t min_pulse_us;
    uint16_t neutral_pulse_us;
    uint16_t max_pulse_us;
    int16_t soft_min_deg;
    int16_t soft_max_deg;
} companion_u5_servo_channel_calibration_t;

typedef struct {
    companion_u5_servo_channel_calibration_t channels[COMPANION_U5_SERVO_CALIBRATION_CHANNELS];
    bool calibrated[COMPANION_U5_SERVO_CALIBRATION_CHANNELS];
    bool initialized;
} companion_u5_servo_calibration_t;

/* Initializes all channels as uncalibrated. No physical default is assumed. */
bool companion_u5_servo_calibration_init(companion_u5_servo_calibration_t *calibration);
bool companion_u5_servo_calibration_set_channel(
    companion_u5_servo_calibration_t *calibration, uint32_t channel,
    const companion_u5_servo_channel_calibration_t *channel_calibration);
bool companion_u5_servo_calibration_ready(const companion_u5_servo_calibration_t *calibration);

#endif
