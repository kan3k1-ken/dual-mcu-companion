#ifndef COMPANION_U5_SERVO_PWM_SCHEDULER_H
#define COMPANION_U5_SERVO_PWM_SCHEDULER_H

#include "u5_servo_pwm.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    companion_u5_servo_pwm_frame_t frames[2];
    uint32_t submitted;
    uint32_t completed;
    uint32_t dropped;
    uint8_t active;
    uint8_t pending;
    bool has_pending;
    bool initialized;
} companion_u5_servo_pwm_scheduler_t;

bool companion_u5_servo_pwm_scheduler_init(companion_u5_servo_pwm_scheduler_t *scheduler);
bool companion_u5_servo_pwm_scheduler_submit(companion_u5_servo_pwm_scheduler_t *scheduler,
                                             const companion_u5_servo_pwm_frame_t *frame);
bool companion_u5_servo_pwm_scheduler_submit_pulses(
    companion_u5_servo_pwm_scheduler_t *scheduler,
    const uint16_t pulses_us[COMPANION_U5_ACTUATOR_CHANNELS], uint32_t now_ms);
bool companion_u5_servo_pwm_scheduler_take_pending(companion_u5_servo_pwm_scheduler_t *scheduler,
                                                   companion_u5_servo_pwm_frame_t *frame);
void companion_u5_servo_pwm_scheduler_complete(companion_u5_servo_pwm_scheduler_t *scheduler);

#endif
