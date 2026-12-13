#include "u5_servo_output_safety.h"
#include "u5_servo_calibration.h"

#include <stddef.h>

bool companion_u5_servo_output_safety_init(
    companion_u5_servo_output_safety_t *safety,
    companion_u5_servo_output_enable_write_fn write_output_enable, void *context) {
    if (safety == NULL || write_output_enable == NULL)
        return false;
    *safety = (companion_u5_servo_output_safety_t){.write_output_enable = write_output_enable,
                                                   .context = context};
    if (!write_output_enable(context, false)) {
        safety->fault_latched = true;
        return false;
    }
    return true;
}

bool companion_u5_servo_output_safety_mark_configured(companion_u5_servo_output_safety_t *safety) {
    if (safety == NULL || safety->fault_latched)
        return false;
    safety->configured = true;
    return true;
}

bool companion_u5_servo_output_safety_accept_calibration(
    companion_u5_servo_output_safety_t *safety,
    const companion_u5_servo_calibration_t *calibration) {
    if (safety == NULL || !safety->configured || safety->fault_latched ||
        !companion_u5_servo_calibration_ready(calibration))
        return false;
    safety->calibration_accepted = true;
    return true;
}

bool companion_u5_servo_output_safety_enable(companion_u5_servo_output_safety_t *safety) {
    if (safety == NULL || !safety->configured || !safety->calibration_accepted ||
        safety->fault_latched)
        return false;
    if (!safety->write_output_enable(safety->context, true)) {
        safety->fault_latched = true;
        safety->enabled = false;
        return false;
    }
    safety->enabled = true;
    return true;
}

bool companion_u5_servo_output_safety_latch_fault(companion_u5_servo_output_safety_t *safety) {
    bool disabled;
    if (safety == NULL || safety->write_output_enable == NULL)
        return false;
    safety->fault_latched = true;
    safety->enabled = false;
    disabled = safety->write_output_enable(safety->context, false);
    return disabled;
}
