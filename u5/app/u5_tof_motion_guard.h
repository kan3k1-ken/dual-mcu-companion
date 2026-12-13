#ifndef COMPANION_U5_TOF_MOTION_GUARD_H
#define COMPANION_U5_TOF_MOTION_GUARD_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_MOTION_CLEAR = 0,
    COMPANION_U5_MOTION_LIMITED,
    COMPANION_U5_MOTION_STOPPED,
    COMPANION_U5_MOTION_SENSOR_FAULT
} companion_u5_motion_guard_state_t;

typedef struct {
    uint16_t stop_distance_mm;
    uint16_t limit_distance_mm;
    uint16_t max_distance_age_ms;
    uint8_t stop_confirmations;
} companion_u5_tof_motion_guard_config_t;

typedef struct {
    companion_u5_tof_motion_guard_config_t config;
    companion_u5_motion_guard_state_t state;
    uint8_t close_samples;
    bool initialized;
} companion_u5_tof_motion_guard_t;

bool companion_u5_tof_motion_guard_init(companion_u5_tof_motion_guard_t *guard,
                                        const companion_u5_tof_motion_guard_config_t *config);
companion_u5_motion_guard_state_t
companion_u5_tof_motion_guard_update(companion_u5_tof_motion_guard_t *guard, bool measurement_valid,
                                     uint16_t distance_mm, uint32_t measured_at_ms,
                                     uint32_t now_ms);
uint16_t companion_u5_tof_motion_guard_speed_permille(const companion_u5_tof_motion_guard_t *guard);

#endif
