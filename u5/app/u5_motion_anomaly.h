#ifndef COMPANION_U5_MOTION_ANOMALY_H
#define COMPANION_U5_MOTION_ANOMALY_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int32_t free_fall_max_magnitude_mg;
    int32_t collision_min_magnitude_mg;
    int16_t tip_over_angle_deg100;
    int16_t tip_over_clear_angle_deg100;
    uint8_t tip_over_debounce_samples;
    uint32_t maximum_sample_age_ms;
} companion_u5_motion_anomaly_config_t;

typedef struct {
    bool valid;
    bool calibrated;
    uint32_t sampled_at_ms;
    int32_t acceleration_mg[3];
} companion_u5_motion_anomaly_sample_t;

typedef enum {
    COMPANION_U5_MOTION_ANOMALY_NONE = 0,
    COMPANION_U5_MOTION_ANOMALY_INVALID_SAMPLE,
    COMPANION_U5_MOTION_ANOMALY_UNCALIBRATED,
    COMPANION_U5_MOTION_ANOMALY_STALE_SAMPLE,
    COMPANION_U5_MOTION_ANOMALY_FREE_FALL,
    COMPANION_U5_MOTION_ANOMALY_COLLISION,
    COMPANION_U5_MOTION_ANOMALY_TIP_OVER,
    COMPANION_U5_MOTION_ANOMALY_LATCHED
} companion_u5_motion_anomaly_event_t;

typedef struct {
    companion_u5_motion_anomaly_config_t config;
    uint8_t tip_over_samples;
    companion_u5_motion_anomaly_event_t last_event;
    uint32_t event_count;
    bool initialized;
    bool fault_latched;
    bool neutral_requested;
} companion_u5_motion_anomaly_t;

bool companion_u5_motion_anomaly_init(companion_u5_motion_anomaly_t *anomaly,
                                      const companion_u5_motion_anomaly_config_t *config);
bool companion_u5_motion_anomaly_update(companion_u5_motion_anomaly_t *anomaly,
                                        const companion_u5_motion_anomaly_sample_t *sample,
                                        uint32_t now_ms,
                                        companion_u5_motion_anomaly_event_t *event);
bool companion_u5_motion_anomaly_reset(companion_u5_motion_anomaly_t *anomaly);

#endif
