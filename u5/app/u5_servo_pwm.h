#ifndef COMPANION_U5_SERVO_PWM_H
#define COMPANION_U5_SERVO_PWM_H

#include <stdbool.h>
#include <stdint.h>
#include "u5_actuator_runtime.h"

typedef struct {
    uint16_t min_pulse_us;
    uint16_t max_pulse_us;
    uint16_t neutral_pulse_us;
    int16_t min_angle_deg;
    int16_t max_angle_deg;
    bool invert[COMPANION_U5_ACTUATOR_CHANNELS];
} companion_u5_servo_pwm_config_t;

/* Platform-neutral timer frame contract. The target adapter maps these
 * compare values to one hardware timer/DMA channel group. */
typedef struct {
    uint32_t timer_hz;
    uint32_t frame_period_us;
    uint32_t maximum_update_age_ms;
} companion_u5_servo_pwm_frame_config_t;

typedef struct {
    uint32_t period_ticks;
    uint32_t compare_ticks[COMPANION_U5_ACTUATOR_CHANNELS];
    uint32_t generated_at_ms;
} companion_u5_servo_pwm_frame_t;

bool companion_u5_servo_pwm_angles_to_pulses(
    const companion_u5_servo_pwm_config_t *config,
    const int16_t angles_deg[COMPANION_U5_ACTUATOR_CHANNELS],
    uint16_t pulses_us[COMPANION_U5_ACTUATOR_CHANNELS]);

bool companion_u5_servo_pwm_build_frame(const companion_u5_servo_pwm_frame_config_t *config,
                                        const uint16_t pulses_us[COMPANION_U5_ACTUATOR_CHANNELS],
                                        uint32_t now_ms, companion_u5_servo_pwm_frame_t *frame);

bool companion_u5_servo_pwm_frame_is_fresh(const companion_u5_servo_pwm_frame_config_t *config,
                                           const companion_u5_servo_pwm_frame_t *frame,
                                           uint32_t now_ms);

#endif
