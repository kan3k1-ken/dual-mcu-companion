#include "u5_leg_kinematics_3dof.h"

#include <math.h>
#include <stddef.h>

#define COMPANION_U5_PI 3.14159265358979323846f
#define COMPANION_U5_RAD_TO_DEG (180.0f / COMPANION_U5_PI)

static bool valid_config(const companion_u5_leg_kinematics_3dof_config_t *config) {
    return config != NULL && isfinite(config->coxa_mm) && isfinite(config->femur_mm) &&
           isfinite(config->tibia_mm) && isfinite(config->coxa_zero_deg) &&
           isfinite(config->femur_zero_deg) && isfinite(config->tibia_zero_deg) &&
           isfinite(config->coxa_min_deg) && isfinite(config->coxa_max_deg) &&
           isfinite(config->femur_min_deg) && isfinite(config->femur_max_deg) &&
           isfinite(config->tibia_min_deg) && isfinite(config->tibia_max_deg) &&
           config->coxa_mm > 0.0f && config->femur_mm > 0.0f && config->tibia_mm > 0.0f &&
           config->coxa_direction != 0 && config->femur_direction != 0 &&
           config->tibia_direction != 0 && config->coxa_min_deg <= config->coxa_max_deg &&
           config->femur_min_deg <= config->femur_max_deg &&
           config->tibia_min_deg <= config->tibia_max_deg;
}

static float clamp_unit(float value) {
    if (value < -1.0f)
        return -1.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

static bool in_range(float value, float minimum, float maximum) {
    return isfinite(value) && value >= minimum && value <= maximum;
}

bool companion_u5_leg_kinematics_3dof_solve(const companion_u5_leg_kinematics_3dof_config_t *config,
                                            float x_mm, float y_mm, float z_mm,
                                            companion_u5_leg_angles_3dof_t *angles) {
    float radial;
    float planar_x;
    float distance_sq;
    float knee_internal;
    float femur_internal;
    companion_u5_leg_angles_3dof_t candidate;

    if (angles == NULL || !valid_config(config) || !isfinite(x_mm) || !isfinite(y_mm) ||
        !isfinite(z_mm))
        return false;

    radial = sqrtf(x_mm * x_mm + y_mm * y_mm);
    planar_x = radial - config->coxa_mm;
    distance_sq = planar_x * planar_x + z_mm * z_mm;
    if (!isfinite(radial) || !isfinite(planar_x) || !isfinite(distance_sq) || radial <= 0.0f ||
        distance_sq <= 0.0f ||
        distance_sq >
            (config->femur_mm + config->tibia_mm) * (config->femur_mm + config->tibia_mm) ||
        distance_sq < (config->femur_mm - config->tibia_mm) * (config->femur_mm - config->tibia_mm))
        return false;

    knee_internal = acosf(clamp_unit(
        (distance_sq - config->femur_mm * config->femur_mm - config->tibia_mm * config->tibia_mm) /
        (2.0f * config->femur_mm * config->tibia_mm)));
    femur_internal =
        atan2f(z_mm, planar_x) - atan2f(config->tibia_mm * sinf(knee_internal),
                                        config->femur_mm + config->tibia_mm * cosf(knee_internal));
    candidate.coxa_deg = config->coxa_zero_deg + (float)config->coxa_direction *
                                                     atan2f(y_mm, x_mm) * COMPANION_U5_RAD_TO_DEG;
    candidate.femur_deg = config->femur_zero_deg +
                          (float)config->femur_direction * femur_internal * COMPANION_U5_RAD_TO_DEG;
    candidate.tibia_deg =
        config->tibia_zero_deg +
        (float)config->tibia_direction * (knee_internal * COMPANION_U5_RAD_TO_DEG - 90.0f);
    if (!in_range(candidate.coxa_deg, config->coxa_min_deg, config->coxa_max_deg) ||
        !in_range(candidate.femur_deg, config->femur_min_deg, config->femur_max_deg) ||
        !in_range(candidate.tibia_deg, config->tibia_min_deg, config->tibia_max_deg))
        return false;

    *angles = candidate;
    return true;
}
