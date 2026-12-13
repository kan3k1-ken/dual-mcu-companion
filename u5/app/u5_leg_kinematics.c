#include "u5_leg_kinematics.h"

#include <math.h>
#include <stddef.h>

#define COMPANION_U5_PI 3.14159265358979323846f

static bool finite_config(const companion_u5_leg_kinematics_config_t *config) {
    return config != NULL && isfinite(config->upper_leg_mm) && isfinite(config->lower_leg_mm) &&
           isfinite(config->hip_zero_deg) && isfinite(config->knee_zero_deg) &&
           isfinite(config->hip_min_deg) && isfinite(config->hip_max_deg) &&
           isfinite(config->knee_min_deg) && isfinite(config->knee_max_deg) &&
           config->upper_leg_mm > 0.0f && config->lower_leg_mm > 0.0f &&
           config->hip_direction != 0 && config->knee_direction != 0 &&
           config->hip_min_deg <= config->hip_max_deg &&
           config->knee_min_deg <= config->knee_max_deg;
}

static float clamp_unit(float value) {
    if (value < -1.0f)
        return -1.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

bool companion_u5_leg_kinematics_solve(const companion_u5_leg_kinematics_config_t *config,
                                       float x_mm, float z_mm, companion_u5_leg_angles_t *angles) {
    float l1;
    float l2;
    float distance_sq;
    float knee_internal;
    float hip_internal;
    float hip_mechanical;
    float knee_mechanical;
    companion_u5_leg_angles_t candidate;

    if (angles == NULL || !finite_config(config) || !isfinite(x_mm) || !isfinite(z_mm))
        return false;

    l1 = config->upper_leg_mm;
    l2 = config->lower_leg_mm;
    distance_sq = x_mm * x_mm + z_mm * z_mm;
    if (!isfinite(distance_sq) || distance_sq <= 0.0f || distance_sq > (l1 + l2) * (l1 + l2) ||
        distance_sq < (l1 - l2) * (l1 - l2))
        return false;

    knee_internal = acosf(clamp_unit((distance_sq - l1 * l1 - l2 * l2) / (2.0f * l1 * l2)));
    hip_internal =
        atan2f(z_mm, x_mm) - atan2f(l2 * sinf(knee_internal), l1 + l2 * cosf(knee_internal));
    hip_mechanical = hip_internal * (180.0f / COMPANION_U5_PI);
    /* A 90-degree internal bend is the configured neutral knee pose. */
    knee_mechanical = knee_internal * (180.0f / COMPANION_U5_PI) - 90.0f;
    candidate.hip_deg = config->hip_zero_deg + (float)config->hip_direction * hip_mechanical;
    candidate.knee_deg = config->knee_zero_deg + (float)config->knee_direction * knee_mechanical;
    if (!isfinite(candidate.hip_deg) || !isfinite(candidate.knee_deg) ||
        candidate.hip_deg < config->hip_min_deg || candidate.hip_deg > config->hip_max_deg ||
        candidate.knee_deg < config->knee_min_deg || candidate.knee_deg > config->knee_max_deg)
        return false;

    *angles = candidate;
    return true;
}
