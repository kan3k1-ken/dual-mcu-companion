#include "u5_motion_anomaly.h"

#include <math.h>
#include <stddef.h>

static bool config_valid(const companion_u5_motion_anomaly_config_t *config) {
    return config != NULL && config->free_fall_max_magnitude_mg >= 0 &&
           config->collision_min_magnitude_mg > config->free_fall_max_magnitude_mg &&
           config->tip_over_angle_deg100 > 0 && config->tip_over_angle_deg100 <= 9000 &&
           config->tip_over_clear_angle_deg100 >= 0 &&
           config->tip_over_clear_angle_deg100 < config->tip_over_angle_deg100 &&
           config->tip_over_debounce_samples > 0U && config->maximum_sample_age_ms > 0U;
}

static int32_t magnitude_mg(const companion_u5_motion_anomaly_sample_t *sample) {
    /* Convert before squaring: three int32 axes can overflow int64_t when
     * squared and summed, which would make this safety classifier undefined. */
    const double x = (double)sample->acceleration_mg[0];
    const double y = (double)sample->acceleration_mg[1];
    const double z = (double)sample->acceleration_mg[2];
    const double magnitude = sqrt(x * x + y * y + z * z);
    if (!isfinite(magnitude) || magnitude > (double)INT32_MAX)
        return INT32_MAX;
    return (int32_t)(magnitude + 0.5);
}

static int32_t tilt_angle_deg100(const companion_u5_motion_anomaly_sample_t *sample) {
    const double horizontal =
        hypot((double)sample->acceleration_mg[0], (double)sample->acceleration_mg[1]);
    const double angle = atan2(horizontal, fabs((double)sample->acceleration_mg[2])) *
                         (18000.0 / 3.14159265358979323846);
    if (!isfinite(angle) || angle > (double)INT32_MAX)
        return INT32_MAX;
    return (int32_t)(angle + 0.5);
}

static companion_u5_motion_anomaly_event_t reject(companion_u5_motion_anomaly_t *anomaly,
                                                  companion_u5_motion_anomaly_event_t event) {
    anomaly->fault_latched = true;
    anomaly->neutral_requested = true;
    anomaly->last_event = event;
    ++anomaly->event_count;
    return event;
}

bool companion_u5_motion_anomaly_init(companion_u5_motion_anomaly_t *anomaly,
                                      const companion_u5_motion_anomaly_config_t *config) {
    if (anomaly == NULL || !config_valid(config))
        return false;
    *anomaly = (companion_u5_motion_anomaly_t){.config = *config, .initialized = true};
    return true;
}

bool companion_u5_motion_anomaly_update(companion_u5_motion_anomaly_t *anomaly,
                                        const companion_u5_motion_anomaly_sample_t *sample,
                                        uint32_t now_ms,
                                        companion_u5_motion_anomaly_event_t *event) {
    int32_t magnitude;
    int32_t tilt;
    if (anomaly == NULL || event == NULL || !anomaly->initialized || sample == NULL)
        return false;
    if (anomaly->fault_latched) {
        *event = COMPANION_U5_MOTION_ANOMALY_LATCHED;
        return true;
    }
    if (!sample->valid) {
        *event = reject(anomaly, COMPANION_U5_MOTION_ANOMALY_INVALID_SAMPLE);
        return true;
    }
    if (!sample->calibrated) {
        *event = reject(anomaly, COMPANION_U5_MOTION_ANOMALY_UNCALIBRATED);
        return true;
    }
    if ((uint32_t)(now_ms - sample->sampled_at_ms) > anomaly->config.maximum_sample_age_ms) {
        *event = reject(anomaly, COMPANION_U5_MOTION_ANOMALY_STALE_SAMPLE);
        return true;
    }
    magnitude = magnitude_mg(sample);
    if (magnitude <= anomaly->config.free_fall_max_magnitude_mg) {
        *event = reject(anomaly, COMPANION_U5_MOTION_ANOMALY_FREE_FALL);
        return true;
    }
    if (magnitude >= anomaly->config.collision_min_magnitude_mg) {
        *event = reject(anomaly, COMPANION_U5_MOTION_ANOMALY_COLLISION);
        return true;
    }
    tilt = tilt_angle_deg100(sample);
    if (tilt >= anomaly->config.tip_over_angle_deg100) {
        if (anomaly->tip_over_samples < anomaly->config.tip_over_debounce_samples)
            ++anomaly->tip_over_samples;
        if (anomaly->tip_over_samples >= anomaly->config.tip_over_debounce_samples) {
            *event = reject(anomaly, COMPANION_U5_MOTION_ANOMALY_TIP_OVER);
            return true;
        }
    } else if (tilt <= anomaly->config.tip_over_clear_angle_deg100) {
        anomaly->tip_over_samples = 0U;
    }
    *event = COMPANION_U5_MOTION_ANOMALY_NONE;
    return true;
}

bool companion_u5_motion_anomaly_reset(companion_u5_motion_anomaly_t *anomaly) {
    if (anomaly == NULL || !anomaly->initialized)
        return false;
    anomaly->tip_over_samples = 0U;
    anomaly->fault_latched = false;
    anomaly->neutral_requested = false;
    return true;
}
