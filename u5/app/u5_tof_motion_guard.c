#include "u5_tof_motion_guard.h"

#include <stddef.h>

static bool valid(const companion_u5_tof_motion_guard_config_t *c) {
    return c != NULL && c->stop_distance_mm > 0U && c->stop_distance_mm < c->limit_distance_mm &&
           c->max_distance_age_ms > 0U && c->stop_confirmations > 0U;
}

bool companion_u5_tof_motion_guard_init(companion_u5_tof_motion_guard_t *guard,
                                        const companion_u5_tof_motion_guard_config_t *config) {
    if (guard == NULL || !valid(config))
        return false;
    guard->config = *config;
    guard->state = COMPANION_U5_MOTION_SENSOR_FAULT;
    guard->close_samples = 0U;
    guard->initialized = true;
    return true;
}

companion_u5_motion_guard_state_t
companion_u5_tof_motion_guard_update(companion_u5_tof_motion_guard_t *guard, bool measurement_valid,
                                     uint16_t distance_mm, uint32_t measured_at_ms,
                                     uint32_t now_ms) {
    uint32_t age;
    if (guard == NULL || !guard->initialized)
        return COMPANION_U5_MOTION_SENSOR_FAULT;
    age = now_ms - measured_at_ms;
    if (!measurement_valid || age > guard->config.max_distance_age_ms) {
        guard->close_samples = 0U;
        guard->state = COMPANION_U5_MOTION_SENSOR_FAULT;
        return guard->state;
    }
    if (distance_mm <= guard->config.stop_distance_mm) {
        if (guard->close_samples < guard->config.stop_confirmations)
            ++guard->close_samples;
        guard->state = guard->close_samples >= guard->config.stop_confirmations
                           ? COMPANION_U5_MOTION_STOPPED
                           : COMPANION_U5_MOTION_LIMITED;
    } else {
        guard->close_samples = 0U;
        guard->state = distance_mm < guard->config.limit_distance_mm ? COMPANION_U5_MOTION_LIMITED
                                                                     : COMPANION_U5_MOTION_CLEAR;
    }
    return guard->state;
}

uint16_t
companion_u5_tof_motion_guard_speed_permille(const companion_u5_tof_motion_guard_t *guard) {
    if (guard == NULL || !guard->initialized || guard->state == COMPANION_U5_MOTION_STOPPED ||
        guard->state == COMPANION_U5_MOTION_SENSOR_FAULT)
        return 0U;
    if (guard->state == COMPANION_U5_MOTION_LIMITED)
        return 300U;
    return 1000U;
}
