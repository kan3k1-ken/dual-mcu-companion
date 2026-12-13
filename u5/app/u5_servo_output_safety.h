#ifndef COMPANION_U5_SERVO_OUTPUT_SAFETY_H
#define COMPANION_U5_SERVO_OUTPUT_SAFETY_H

#include "u5_servo_calibration.h"

#include <stdbool.h>

typedef bool (*companion_u5_servo_output_enable_write_fn)(void *context, bool enabled);

typedef struct {
    companion_u5_servo_output_enable_write_fn write_output_enable;
    void *context;
    bool configured;
    bool calibration_accepted;
    bool enabled;
    bool fault_latched;
} companion_u5_servo_output_safety_t;

bool companion_u5_servo_output_safety_init(
    companion_u5_servo_output_safety_t *safety,
    companion_u5_servo_output_enable_write_fn write_output_enable, void *context);
bool companion_u5_servo_output_safety_mark_configured(companion_u5_servo_output_safety_t *safety);
bool companion_u5_servo_output_safety_accept_calibration(
    companion_u5_servo_output_safety_t *safety,
    const companion_u5_servo_calibration_t *calibration);
bool companion_u5_servo_output_safety_enable(companion_u5_servo_output_safety_t *safety);
bool companion_u5_servo_output_safety_latch_fault(companion_u5_servo_output_safety_t *safety);

#endif
