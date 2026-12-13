#include "u5_foot_trajectory.h"

#include <math.h>
#include <stddef.h>

#define COMPANION_U5_TWO_PI 6.28318530717958647692f
#define COMPANION_U5_PI 3.14159265358979323846f

static bool valid_config(const companion_u5_foot_trajectory_config_t *config) {
    return config != NULL && isfinite(config->stride_mm) && isfinite(config->lift_mm) &&
           isfinite(config->cadence_hz) && config->stride_mm > 0.0f &&
           config->stride_mm <= 200.0f && config->lift_mm >= 0.0f && config->lift_mm <= 100.0f &&
           config->cadence_hz > 0.0f && config->cadence_hz <= 10.0f;
}

static float smoothstep(float t) { return t * t * (3.0f - 2.0f * t); }
static float smoothstep_derivative(float t) { return 6.0f * t * (1.0f - t); }

bool companion_u5_foot_trajectory_sample(const companion_u5_foot_trajectory_config_t *config,
                                         float phase,
                                         companion_u5_foot_trajectory_sample_t *sample) {
    companion_u5_foot_trajectory_sample_t candidate;
    float local;
    float position;
    float derivative;

    if (sample == NULL || !valid_config(config) || !isfinite(phase) || phase < 0.0f ||
        phase >= 1.0f)
        return false;
    if (phase < 0.5f) {
        local = phase * 2.0f;
        position = smoothstep(local);
        derivative = smoothstep_derivative(local) * 2.0f;
        candidate.x_mm = config->stride_mm * (0.5f - position);
        candidate.z_mm = 0.0f;
        candidate.vx_mm_s = -config->stride_mm * derivative * config->cadence_hz;
        candidate.vz_mm_s = 0.0f;
    } else {
        local = (phase - 0.5f) * 2.0f;
        position = smoothstep(local);
        derivative = smoothstep_derivative(local) * 2.0f;
        candidate.x_mm = config->stride_mm * (-0.5f + position);
        candidate.z_mm = config->lift_mm * sinf(COMPANION_U5_PI * local);
        candidate.vx_mm_s = config->stride_mm * derivative * config->cadence_hz;
        candidate.vz_mm_s = config->lift_mm * COMPANION_U5_PI * cosf(COMPANION_U5_PI * local) *
                            2.0f * config->cadence_hz;
    }
    if (!isfinite(candidate.x_mm) || !isfinite(candidate.z_mm) || !isfinite(candidate.vx_mm_s) ||
        !isfinite(candidate.vz_mm_s))
        return false;
    *sample = candidate;
    return true;
}

bool companion_u5_foot_trajectory_advance(const companion_u5_foot_trajectory_config_t *config,
                                          float dt_s, float *phase,
                                          companion_u5_foot_trajectory_sample_t *sample) {
    float next;
    if (phase == NULL || !isfinite(dt_s) || dt_s < 0.0f || dt_s > 1.0f || !isfinite(*phase) ||
        *phase < 0.0f || *phase >= 1.0f || !valid_config(config))
        return false;
    next = *phase + dt_s * config->cadence_hz;
    next -= floorf(next);
    if (!companion_u5_foot_trajectory_sample(config, next, sample))
        return false;
    *phase = next;
    return true;
}
