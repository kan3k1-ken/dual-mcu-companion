#include "u5_servo_pwm_scheduler.h"

#include <stddef.h>

static const companion_u5_servo_pwm_frame_config_t default_frame_config = {
    .timer_hz = 1000000U, .frame_period_us = 20000U, .maximum_update_age_ms = 100U};

bool companion_u5_servo_pwm_scheduler_init(companion_u5_servo_pwm_scheduler_t *scheduler) {
    if (scheduler == NULL)
        return false;
    *scheduler = (companion_u5_servo_pwm_scheduler_t){.initialized = true};
    return true;
}

bool companion_u5_servo_pwm_scheduler_submit(companion_u5_servo_pwm_scheduler_t *scheduler,
                                             const companion_u5_servo_pwm_frame_t *frame) {
    uint8_t slot;
    if (scheduler == NULL || frame == NULL || !scheduler->initialized)
        return false;
    if (scheduler->has_pending) {
        scheduler->dropped++;
        return false;
    }
    slot = (uint8_t)(scheduler->active ^ 1U);
    scheduler->frames[slot] = *frame;
    scheduler->pending = slot;
    scheduler->has_pending = true;
    scheduler->submitted++;
    return true;
}

bool companion_u5_servo_pwm_scheduler_submit_pulses(
    companion_u5_servo_pwm_scheduler_t *scheduler,
    const uint16_t pulses_us[COMPANION_U5_ACTUATOR_CHANNELS], uint32_t now_ms) {
    companion_u5_servo_pwm_frame_t frame;
    if (scheduler == NULL || pulses_us == NULL ||
        !companion_u5_servo_pwm_build_frame(&default_frame_config, pulses_us, now_ms, &frame))
        return false;
    return companion_u5_servo_pwm_scheduler_submit(scheduler, &frame);
}

bool companion_u5_servo_pwm_scheduler_take_pending(companion_u5_servo_pwm_scheduler_t *scheduler,
                                                   companion_u5_servo_pwm_frame_t *frame) {
    if (scheduler == NULL || frame == NULL || !scheduler->initialized || !scheduler->has_pending)
        return false;
    *frame = scheduler->frames[scheduler->pending];
    scheduler->active = scheduler->pending;
    scheduler->has_pending = false;
    return true;
}

void companion_u5_servo_pwm_scheduler_complete(companion_u5_servo_pwm_scheduler_t *scheduler) {
    if (scheduler != NULL && scheduler->initialized)
        scheduler->completed++;
}
