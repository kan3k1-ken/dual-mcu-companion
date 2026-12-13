#include "u5_servo_pwm.h"

#include <stddef.h>

static bool valid(const companion_u5_servo_pwm_config_t *c) {
    return c != NULL && c->min_pulse_us < c->neutral_pulse_us &&
           c->neutral_pulse_us < c->max_pulse_us && c->min_angle_deg < c->max_angle_deg;
}

static int16_t clamp_angle(const companion_u5_servo_pwm_config_t *c, int16_t angle) {
    if (angle < c->min_angle_deg)
        return c->min_angle_deg;
    if (angle > c->max_angle_deg)
        return c->max_angle_deg;
    return angle;
}

bool companion_u5_servo_pwm_angles_to_pulses(
    const companion_u5_servo_pwm_config_t *config,
    const int16_t angles_deg[COMPANION_U5_ACTUATOR_CHANNELS],
    uint16_t pulses_us[COMPANION_U5_ACTUATOR_CHANNELS]) {
    uint32_t i;
    int32_t angle_span;
    uint32_t pulse_span;
    if (!valid(config) || angles_deg == NULL || pulses_us == NULL)
        return false;
    angle_span = (int32_t)config->max_angle_deg - config->min_angle_deg;
    pulse_span = (uint32_t)config->max_pulse_us - config->min_pulse_us;
    for (i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i) {
        int32_t angle = clamp_angle(config, angles_deg[i]);
        int32_t offset = angle - config->min_angle_deg;
        uint32_t pulse = config->min_pulse_us + (uint32_t)((offset * pulse_span) / angle_span);
        if (config->invert[i])
            pulse = (uint32_t)config->max_pulse_us - (pulse - config->min_pulse_us);
        pulses_us[i] = (uint16_t)pulse;
    }
    return true;
}

static bool frame_config_valid(const companion_u5_servo_pwm_frame_config_t *c) {
    return c != NULL && c->timer_hz > 0U && c->frame_period_us >= 20000U &&
           c->frame_period_us <= 100000U && c->maximum_update_age_ms > 0U;
}

bool companion_u5_servo_pwm_build_frame(const companion_u5_servo_pwm_frame_config_t *config,
                                        const uint16_t pulses_us[COMPANION_U5_ACTUATOR_CHANNELS],
                                        uint32_t now_ms, companion_u5_servo_pwm_frame_t *frame) {
    uint64_t period_ticks;
    if (!frame_config_valid(config) || pulses_us == NULL || frame == NULL)
        return false;
    period_ticks = ((uint64_t)config->timer_hz * config->frame_period_us) / 1000000U;
    if (period_ticks == 0U || period_ticks > UINT32_MAX)
        return false;
    for (uint32_t i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i) {
        if (pulses_us[i] == 0U || pulses_us[i] > config->frame_period_us)
            return false;
        uint64_t compare = ((uint64_t)config->timer_hz * pulses_us[i]) / 1000000U;
        if (compare == 0U || compare >= period_ticks || compare > UINT32_MAX)
            return false;
        frame->compare_ticks[i] = (uint32_t)compare;
    }
    frame->period_ticks = (uint32_t)period_ticks;
    frame->generated_at_ms = now_ms;
    return true;
}

bool companion_u5_servo_pwm_frame_is_fresh(const companion_u5_servo_pwm_frame_config_t *config,
                                           const companion_u5_servo_pwm_frame_t *frame,
                                           uint32_t now_ms) {
    return frame_config_valid(config) && frame != NULL &&
           (uint32_t)(now_ms - frame->generated_at_ms) <= config->maximum_update_age_ms;
}
