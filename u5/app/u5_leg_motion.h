#ifndef COMPANION_U5_LEG_MOTION_H
#define COMPANION_U5_LEG_MOTION_H

#include "u5_foot_trajectory.h"
#include "u5_leg_kinematics.h"

typedef struct {
    companion_u5_foot_trajectory_config_t trajectory;
    companion_u5_leg_kinematics_config_t kinematics;
    float origin_x_mm;
    float origin_z_mm;
} companion_u5_leg_motion_config_t;

typedef struct {
    companion_u5_foot_trajectory_sample_t foot;
    companion_u5_leg_angles_t angles;
} companion_u5_leg_motion_sample_t;

bool companion_u5_leg_motion_sample(const companion_u5_leg_motion_config_t *config, float phase,
                                    companion_u5_leg_motion_sample_t *sample);

#endif
