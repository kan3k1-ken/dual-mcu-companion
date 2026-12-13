#include "u5_leg_motion.h"

#include <math.h>
#include <stddef.h>

static bool valid_origin(const companion_u5_leg_motion_config_t *config) {
    return config != NULL && isfinite(config->origin_x_mm) && isfinite(config->origin_z_mm);
}

bool companion_u5_leg_motion_sample(const companion_u5_leg_motion_config_t *config, float phase,
                                    companion_u5_leg_motion_sample_t *sample) {
    companion_u5_leg_motion_sample_t candidate;

    if (sample == NULL || !valid_origin(config) ||
        !companion_u5_foot_trajectory_sample(&config->trajectory, phase, &candidate.foot))
        return false;
    if (!companion_u5_leg_kinematics_solve(
            &config->kinematics, config->origin_x_mm + candidate.foot.x_mm,
            config->origin_z_mm + candidate.foot.z_mm, &candidate.angles))
        return false;
    if (!isfinite(candidate.angles.hip_deg) || !isfinite(candidate.angles.knee_deg))
        return false;
    *sample = candidate;
    return true;
}
