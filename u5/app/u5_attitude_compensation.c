#include "u5_attitude_compensation.h"

#include <stddef.h>
#include <math.h>

static int32_t clamp_i32(int32_t value, int32_t minimum, int32_t maximum) {
    if (value < minimum)
        return minimum;
    if (value > maximum)
        return maximum;
    return value;
}

static bool config_valid(const companion_u5_attitude_config_t *config) {
    return config != NULL && config->maximum_tilt_deg100 > 0 &&
           config->maximum_tilt_deg100 <= 4500 && config->pitch_gain_permille >= 0 &&
           config->pitch_gain_permille <= 1000 && config->roll_gain_permille >= 0 &&
           config->roll_gain_permille <= 1000 && config->maximum_sample_age_ms > 0U;
}

bool companion_u5_attitude_compensation_init(companion_u5_attitude_compensation_t *compensation,
                                             const companion_u5_attitude_config_t *config) {
    if (compensation == NULL || !config_valid(config))
        return false;
    *compensation = (companion_u5_attitude_compensation_t){0};
    compensation->config = *config;
    compensation->initialized = true;
    return true;
}

bool companion_u5_attitude_compensation_update(companion_u5_attitude_compensation_t *compensation,
                                               const companion_u5_imu_projection_t *projection,
                                               uint32_t now_ms) {
    if (compensation == NULL || projection == NULL || !compensation->initialized ||
        !projection->valid || !projection->stable ||
        (uint32_t)(now_ms - projection->sampled_at_ms) >=
            compensation->config.maximum_sample_age_ms) {
        return false;
    }
    compensation->projection = *projection;
    return true;
}

bool companion_u5_attitude_compensation_transform_point(
    const companion_u5_attitude_compensation_t *compensation, float x_mm, float y_mm, float z_mm,
    uint32_t now_ms, float *transformed_x_mm, float *transformed_y_mm, float *transformed_z_mm) {
    float pitch;
    float roll;
    float sin_pitch;
    float cos_pitch;
    float sin_roll;
    float cos_roll;
    float rx_y;
    float rx_z;
    float out_x;
    float out_y;
    float out_z;
    if (compensation == NULL || transformed_x_mm == NULL || transformed_y_mm == NULL ||
        transformed_z_mm == NULL || !compensation->initialized || !compensation->projection.valid ||
        !compensation->projection.stable || !isfinite(x_mm) || !isfinite(y_mm) || !isfinite(z_mm) ||
        (uint32_t)(now_ms - compensation->projection.sampled_at_ms) >=
            compensation->config.maximum_sample_age_ms)
        return false;
    pitch = (float)clamp_i32(compensation->projection.pitch_deg100,
                             -compensation->config.maximum_tilt_deg100,
                             compensation->config.maximum_tilt_deg100) *
            (float)compensation->config.pitch_gain_permille / 100000.0f * 3.14159265358979323846f /
            180.0f;
    roll = (float)clamp_i32(compensation->projection.roll_deg100,
                            -compensation->config.maximum_tilt_deg100,
                            compensation->config.maximum_tilt_deg100) *
           (float)compensation->config.roll_gain_permille / 100000.0f * 3.14159265358979323846f /
           180.0f;
    sin_pitch = sinf(-pitch);
    cos_pitch = cosf(-pitch);
    sin_roll = sinf(-roll);
    cos_roll = cosf(-roll);
    rx_y = cos_roll * y_mm - sin_roll * z_mm;
    rx_z = sin_roll * y_mm + cos_roll * z_mm;
    out_x = cos_pitch * x_mm + sin_pitch * rx_z;
    out_y = rx_y;
    out_z = -sin_pitch * x_mm + cos_pitch * rx_z;
    if (!isfinite(sin_pitch) || !isfinite(cos_pitch) || !isfinite(sin_roll) ||
        !isfinite(cos_roll) || !isfinite(out_x) || !isfinite(out_y) || !isfinite(out_z))
        return false;
    *transformed_x_mm = out_x;
    *transformed_y_mm = out_y;
    *transformed_z_mm = out_z;
    return true;
}

bool companion_u5_attitude_compensation_apply(
    const companion_u5_attitude_compensation_t *compensation,
    const companion_u5_actuator_state_t *state, uint32_t now_ms,
    int16_t corrected_deg[COMPANION_U5_ACTUATOR_CHANNELS]) {
    if (compensation == NULL || state == NULL || corrected_deg == NULL ||
        !compensation->initialized || !compensation->projection.valid ||
        !compensation->projection.stable ||
        (uint32_t)(now_ms - compensation->projection.sampled_at_ms) >=
            compensation->config.maximum_sample_age_ms)
        return false;
    for (uint32_t i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i)
        corrected_deg[i] = state->current_deg[i];
    return true;
}
